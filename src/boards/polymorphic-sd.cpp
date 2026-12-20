#include "boards/polymorphic-sd.h"

#include "boards/floppy-drive.h"
#include "core/bus.h"
#include "core/clock.h"
#include "core/statefile.h"
#include "host/media.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace altair {

namespace {

// ---- port B, the inputs ----
constexpr uint8_t kTrack0  = 0x10;
constexpr uint8_t kProtect = 0x20;

// ---- port C, the outputs, and the one input ----
constexpr uint8_t kStrobe  = 0x04;  // SCTR-, low in the sector pulse
constexpr uint8_t kMotor   = 0x08;
constexpr uint8_t kWrite   = 0x10;
constexpr uint8_t kRead    = 0x20;
constexpr uint8_t kStepIn  = 0x40;
constexpr uint8_t kStep    = 0x80;

constexpr uint8_t kPortAIn = 0x10;  // the mode word: port A is an input

constexpr uint8_t  kSyncCode = 0xE6;
constexpr uint8_t  kIdle     = 0xFF;  // between sectors
constexpr uint64_t kCharUs   = 64;

// "drive2" -> 2, or -1.
int driveIndex(const std::string& unit, int count) {
    if (unit.size() != 6 || unit.rfind("drive", 0) != 0) return -1;
    const int i = unit[5] - '0';
    return (i >= 0 && i < count) ? i : -1;
}

bool isOn(const std::string& v) { return v == "true" || v == "1" || v == "yes" || v == "on"; }

} // namespace

PolySdBoard::PolySdBoard() {
    spindle_.configure(kRpm, kSectors);
    ssda_.setDcd(true);
    ssda_.setCts(true);
    setPortB();
}

PolySdBoard::~PolySdBoard() {
    if (clock_) clock_->cancel(wake_);
}

// ---------------------------------------------------------------------------
// The ports. IC18 looks at A7 to A4, and A3 picks the chip.
// ---------------------------------------------------------------------------
bool PolySdBoard::decodes(const BusCycle& c) const {
    if (!enabled_) return false;
    if (c.type != Cycle::IoRead && c.type != Cycle::IoWrite) return false;
    return (c.port() & 0xF0) == 0x20;
}

std::vector<MapEntry> PolySdBoard::ioMap() const {
    return {
        {0x20, 0x27, "6852", "status/control 1, then data. The pair repeats four times"},
        {0x28, 0x2F, "8255", "drive, sector, lines, mode. The four repeat once"},
    };
}

uint8_t PolySdBoard::read(const BusCycle& c) {
    settle();
    const uint8_t port = c.port();
    if (!(port & 8)) return ssda_.read((port & 1) != 0);
    const uint8_t v = ppi_.read(port & 3);
    intChanged();  // a read of port B takes the sector, and the request goes with it
    return v;
}

void PolySdBoard::write(const BusCycle& c) {
    settle();
    const uint8_t port = c.port();
    if (!(port & 8)) {
        ssda_.write((port & 1) != 0, c.data);
        return;
    }
    const uint8_t before = ppi_.levelC();
    ppi_.write(port & 3, c.data);
    followLines(before);
    intChanged();
}

// ---------------------------------------------------------------------------
// The lines of the 8255.
// ---------------------------------------------------------------------------

// The number is binary, and 0 is no drive. With port A an input, nothing drives the two lines,
// and the board treats that as no drive.
int PolySdBoard::selected() const {
    if (ppi_.control() & kPortAIn) return -1;
    return (ppi_.outA() & 3) - 1;
}

bool PolySdBoard::turning() const {
    const int n = selected();
    return clock_ && n >= 0 && drive_[(size_t)n].img && control(kMotor);
}

void PolySdBoard::followLines(uint8_t before) {
    const uint8_t after = ppi_.levelC();

    // Read ends at once. Write ends at a sector pulse (reference 4).
    if (readGate_ && !(after & kRead)) {
        readGate_ = false;
        ssda_.setDcd(true);
    }
    if (selected() != sel_ || turning() != (wake_ != Clock::kNone)) driveChanged();
    if ((after & kStep) && !(before & kStep)) step((after & kStepIn) != 0);
    setPortB();
}

// A different drive, or the motor, or a disk that came or went. The sector that was passing is
// over. The next characters come after the next pulse.
void PolySdBoard::driveChanged() {
    endSector();
    sel_ = selected();
    setPortB();
    rearm();
}

void PolySdBoard::step(bool in) {
    const int n = selected();
    if (n < 0) return;
    Drive& d = drive_[(size_t)n];
    d.track  = std::clamp(d.track + (in ? 1 : -1), 0, kTracks - 1);
    if (auto* dc = debugChannel(); dc && dc->on(SEEK))
        dbg::line(*dc) << "step drive" << n << " track " << d.track << "\n";
}

// The pins, which the 8255 latches at the pulse. With no drive selected, the pull-ups make both
// drive signals false.
void PolySdBoard::setPortB() {
    uint8_t   v = (uint8_t)sector_;
    const int n = selected();
    if (n >= 0) {
        const Drive& d = drive_[(size_t)n];
        if (d.track == 0) v |= kTrack0;
        if (d.img && d.img->readOnly()) v |= kProtect;
    }
    ppi_.pinB = v;
}

// ---------------------------------------------------------------------------
// The sector pulse. See the header.
// ---------------------------------------------------------------------------
void PolySdBoard::rearm() {
    if (!clock_) return;
    clock_->cancel(wake_);
    wake_ = Clock::kNone;
    if (turning()) wake_ = clock_->at(spindle_.nextBoundary(*clock_), [this] { sectorPulse(); });
}

void PolySdBoard::sectorPulse() {
    wake_ = Clock::kNone;
    settle();
    endSector();

    Drive& d     = drive_[(size_t)sel_];
    sector_      = spindle_.sectorAt(*clock_);
    sectorStart_ = now();
    charPos_     = 0;
    passTrack_   = d.track;
    passFault_   = -1;
    passing_     = true;
    frameLoaded_ = false;

    setPortB();
    ppi_.setPinC((uint8_t)~kStrobe);
    ppi_.setPinC(0xFF);

    readGate_  = control(kRead);
    writeGate_ = control(kWrite);
    ssda_.setDcd(!readGate_);
    ssda_.setCts(!writeGate_);

    if (readGate_ && !writeGate_) {
        for (FaultKind k : {FaultKind::Missing, FaultKind::Id, FaultKind::Data})
            if (d.faults.find(passTrack_, 0, sector_, k)) {
                passFault_ = (int)k;
                break;
            }
        if (auto* dc = debugChannel(); dc && dc->on(SECTOR))
            dbg::line(*dc) << "read drive" << sel_ << " track " << passTrack_ << " sector "
                           << sector_ << "\n";
    }
    intChanged();
    rearm();
}

// ---------------------------------------------------------------------------
// The characters. Number k is complete (k + 1) x 64 us after the pulse.
// ---------------------------------------------------------------------------
void PolySdBoard::settle() {
    if (!passing_ || !clock_ || now() < sectorStart_) return;
    const uint64_t done = (now() - sectorStart_) * 1000000 / (kCharUs * (uint64_t)clock_->hz());
    const int      last = (int)std::min<uint64_t>(done, kPerSector);
    for (; charPos_ < last; ++charPos_) {
        const size_t pos = (size_t)charPos_;
        if (writeGate_) written_[pos] = (uint8_t)ssda_.transmit();
        if (readGate_) {
            const bool synced = ssda_.synced();
            ssda_.receive(trackCharacter(pos));
            countFault(pos, synced);
        }
    }
}

std::array<uint8_t, 2> PolySdBoard::checksum(const uint8_t* data) {
    uint16_t sum = 0;
    for (size_t i = 0; i < kData; i += 2) sum = (uint16_t)(sum + data[i] + (data[i + 1] << 8));
    sum = (uint16_t)~sum;
    return {(uint8_t)sum, (uint8_t)(sum >> 8)};
}

// The sector that passes, as DISK75 writes it (reference 7). A sector that the image does not
// have was never written, so it has no sync.
void PolySdBoard::loadFrame() {
    frameLoaded_ = true;
    frame_.fill(0);
    std::array<uint8_t, kData> data{};
    size_t n = data.size();
    if (!drive_[(size_t)sel_].img->readSector(passTrack_, 0, sector_, data.data(), &n)) return;

    frame_[kId]     = (uint8_t)(0x80 | sector_);
    frame_[kId + 1] = (uint8_t)passTrack_;
    std::copy(data.begin(), data.end(), frame_.begin() + (std::ptrdiff_t)kBody);
    const auto sum   = checksum(data.data());
    frame_[kSum]     = sum[0];
    frame_[kSum + 1] = sum[1];
    if (passFault_ != (int)FaultKind::Missing) frame_[kSync] = frame_[kSync + 1] = kSyncCode;
    if (passFault_ == (int)FaultKind::Id) frame_[kId + 1] ^= 0xFF;
    if (passFault_ == (int)FaultKind::Data) {
        frame_[kSum] ^= 0xFF;
        frame_[kSum + 1] ^= 0xFF;
    }
}

uint8_t PolySdBoard::trackCharacter(size_t pos) {
    if (writeGate_ || pos >= kFrame) return kIdle;
    if (!frameLoaded_) loadFrame();
    return frame_[pos];
}

void PolySdBoard::countFault(size_t pos, bool synced) {
    if (passFault_ < 0) return;
    const FaultKind k = (FaultKind)passFault_;
    const bool hit = k == FaultKind::Missing ? pos == kSync + 1
                   : k == FaultKind::Id      ? synced && pos == kId + 1
                                             : synced && pos == kSum;
    if (!hit) return;
    if (DiskFault* f = drive_[(size_t)sel_].faults.find(passTrack_, 0, sector_, k))
        useFault(*f, passTrack_, sector_);
}

void PolySdBoard::useFault(DiskFault& f, int track, int sector) {
    DiskFaults::use(f);
    if (auto* dc = debugChannel(); dc && dc->on(FAULT)) {
        dbg::line(*dc) << "fault drive" << sel_ << " " << track << "/0/" << sector << " "
                       << faultKindName(f.kind) << " hit " << f.hits;
        if (!f.hard()) dbg::out() << ", " << f.left << " left";
        dbg::out() << "\n";
    }
}

// ---------------------------------------------------------------------------
// The end of a sector: the next pulse, or the disk stops.
// ---------------------------------------------------------------------------
void PolySdBoard::endSector() {
    if (!passing_) return;
    passing_ = false;
    if (writeGate_) storeSector(drive_[(size_t)sel_]);
}

void PolySdBoard::storeSector(Drive& d) {
    if (!d.img) return;
    const std::string where = "track " + std::to_string(passTrack_) + " sector " +
                              std::to_string(sector_);
    if (auto* dc = debugChannel(); dc && dc->on(SECTOR))
        dbg::line(*dc) << "write drive" << sel_ << " " << where << "\n";

    if (d.img->readOnly()) {
        if (!d.roSaid) {
            d.roSaid = true;
            say(driveName(sel_) + " is write-protected, so the guest's writes are discarded");
        }
        return;
    }
    if (DiskFault* f = d.faults.find(passTrack_, 0, sector_, FaultKind::Write)) {
        useFault(*f, passTrack_, sector_);
        return;
    }

    // The guest can start late, and then the 6852 sends FF first. The sync says where it began.
    const size_t sent = (size_t)charPos_;
    size_t       sync = 0;
    while (sync + 1 < sent && !(written_[sync] == kSyncCode && written_[sync + 1] == kSyncCode))
        ++sync;
    const size_t header = sync + 2, body = header + 2, sum = body + kData;
    if (sum > sent) {
        if (!d.lostSaid) {
            d.lostSaid = true;
            say(driveName(sel_) + ": the guest wrote no complete sector at " + where +
                ", so the image did not change");
        }
        return;
    }

    const auto want = checksum(&written_[body]);
    const bool same = sum + 2 <= sent && written_[header] == (uint8_t)(0x80 | sector_) &&
                      written_[header + 1] == (uint8_t)passTrack_ && written_[sum] == want[0] &&
                      written_[sum + 1] == want[1];
    if (!same && !d.oddSaid) {
        d.oddSaid = true;
        say(driveName(sel_) + ": the guest wrote a different header or checksum at " + where +
            ". The image holds only the data, so a read gives the standard ones");
    }

    size_t n = kData;
    if (!d.img->writeSector(passTrack_, 0, sector_, &written_[body], &n)) {
        say(driveName(sel_) + ": write failed at " + where);
        return;
    }
    d.img->sync();
}

// ---------------------------------------------------------------------------
// Reset and power. The heads stay where they are.
// ---------------------------------------------------------------------------
void PolySdBoard::reset(Reset r) {
    if (r != Reset::PowerOn) return;
    endSector();
    ppi_.reset();
    ssda_.reset();
    ssda_.setDcd(true);
    ssda_.setCts(true);
    readGate_ = writeGate_ = false;
    sector_   = 0;
    driveChanged();
    intChanged();
}

void PolySdBoard::power() { reset(Reset::PowerOn); }

void PolySdBoard::serialize(StateWriter& w) const {
    Board::serialize(w);
    ssda_.serialize(w);
    ppi_.serialize(w);
    w.u8((uint8_t)(sel_ + 1));
    w.boolean(passing_);
    w.boolean(readGate_);
    w.boolean(writeGate_);
    w.u8((uint8_t)sector_);
    w.u8((uint8_t)passTrack_);
    w.u8((uint8_t)(passFault_ + 1));
    w.u64(sectorStart_);
    w.u32((uint32_t)charPos_);
    w.raw(written_.data(), written_.size());
    for (const auto& d : drive_) {
        w.u8((uint8_t)d.track);
        w.boolean(d.roSaid);
        w.boolean(d.oddSaid);
        w.boolean(d.lostSaid);
        d.faults.serialize(w);
    }
}

// Each index is held in its range, so a damaged file cannot reach past the end of an array.
void PolySdBoard::deserialize(StateReader& r) {
    Board::deserialize(r);
    ssda_.deserialize(r);
    ppi_.deserialize(r);
    sel_         = std::min<int>(r.u8(), kDrives) - 1;
    passing_     = r.boolean();
    readGate_    = r.boolean();
    writeGate_   = r.boolean();
    sector_      = std::min<int>(r.u8(), kSectors - 1);
    passTrack_   = std::min<int>(r.u8(), kTracks - 1);
    passFault_   = std::min<int>(r.u8(), 4) - 1;
    sectorStart_ = r.u64();
    charPos_     = (int)std::min<uint32_t>(r.u32(), (uint32_t)kPerSector);
    r.raw(written_.data(), written_.size());
    for (auto& d : drive_) {
        d.track    = std::min<int>(r.u8(), kTracks - 1);
        d.roSaid   = r.boolean();
        d.oddSaid  = r.boolean();
        d.lostSaid = r.boolean();
        d.faults.deserialize(r);
    }
    frameLoaded_ = false;
    if (!turning()) passing_ = false;  // the disk is not in the drive now
    setPortB();
    intChanged();
    rearm();
}

// ---------------------------------------------------------------------------
// Media. An empty file is a blank disk, and it grows as the guest writes. A file that ends at a
// whole sector is a disk that a guest has written in part.
// ---------------------------------------------------------------------------
bool PolySdBoard::probe(Drive& d, std::string& err) const {
    constexpr uint64_t kBytes = (uint64_t)kTracks * kSectors * kData;
    const uint64_t     got    = d.img->size();
    if (!sizeMatches(got, kBytes) && (got > kBytes || got % kData != 0)) {
        err = "a " + std::to_string(got) + "-byte image is not a disk for this board, which takes " +
              std::to_string(kBytes) + " bytes (35 tracks, 10 sectors, 256 bytes)";
        return false;
    }
    d.img->init(kTracks, 1, /*interleaved=*/false);
    d.img->initFormat(0, kTracks - 1, 0, 0, Density::SD, kSectors, (int)kData, /*startSector=*/0);
    d.img->setExtendsOnWrite(true);
    return true;
}

std::vector<UnitDef> PolySdBoard::units() const {
    std::vector<UnitDef> u;
    for (int i = 0; i < kDrives; ++i) {
        const Drive& d = drive_[(size_t)i];
        UnitDef x;
        x.name  = "drive" + std::to_string(i);
        x.kind  = UnitKind::Disk;
        x.state = d.img ? d.path : "(empty)";
        if (d.img) {
            x.readOnly       = d.img->readOnly();
            x.readOnlyForced = d.img->readOnlyForced();
        }
        u.push_back(std::move(x));
    }
    return u;
}

bool PolySdBoard::mount(const std::string& unit, const std::string& path, bool ro,
                        std::string& err) {
    const int i = driveIndex(unit, kDrives);
    if (i < 0) {
        err = "no unit `" + unit + "` on " + id + " (it has drive0..drive2)";
        return false;
    }

    auto media = openMedia(resolvePath(path), ro, err);
    if (!media) { err += pathNote(path); return false; }

    Drive fresh;  // a refused image leaves the old disk in the drive
    fresh.img  = std::make_unique<DiskImage>(std::move(media));
    fresh.path = path;
    if (!probe(fresh, err)) return false;

    Drive& d = drive_[(size_t)i];
    if (sel_ == i) { settle(); endSector(); }
    fresh.track = d.track;  // the head does not move
    d           = std::move(fresh);

    if (d.img->readOnlyForced())
        say(driveName(i) + " mounted write-protected, because the host will not let us write " +
            path);
    if (sel_ == i) driveChanged();
    return true;
}

bool PolySdBoard::unmount(const std::string& unit, std::string& err) {
    const int i = driveIndex(unit, kDrives);
    if (i < 0) { err = "no unit `" + unit + "` on " + id; return false; }

    Drive& d = drive_[(size_t)i];
    if (!d.img) { err = id + ":" + unit + " is empty"; return false; }

    if (sel_ == i) { settle(); endSector(); }
    d.img->sync();
    Drive empty;
    empty.track = d.track;
    d           = std::move(empty);
    if (sel_ == i) driveChanged();
    return true;
}

std::vector<std::string> PolySdBoard::drainLog() {
    auto out = std::move(log_);
    log_.clear();
    return out;
}

// ---------------------------------------------------------------------------
// The [[board.drive]] table.
// ---------------------------------------------------------------------------
std::vector<Property> PolySdBoard::subUnitProperties(const std::string& table) const {
    if (table != "drive") return {};
    std::vector<Property> p;
    {
        Property x;
        x.name  = "unit";
        x.help  = "Which drive, 0 to 2. PolyMorphic software calls them 1 to 3";
        x.kind  = Kind::Int;
        x.radix = 10;
        x.min   = 0;
        x.max   = kDrives - 1;
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "mount";
        x.help = "The disk image to put in it. Relative to THIS FILE.";
        x.kind = Kind::Str;
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "readonly";
        x.help    = "Write-protect the disk. The guest reads it at port 29 bit 5, and the disk "
                    "keeps its bytes";
        x.kind    = Kind::Bool;
        x.aliases = {"writeprotect"};
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "create";
        x.help = "Make the disk file (empty) if it is not there, then mount it";
        x.kind = Kind::Bool;
        p.push_back(std::move(x));
    }
    p.push_back(driveFaultsKey());
    return p;
}

bool PolySdBoard::addSubUnit(const std::string& table, const KeyValues& kv, std::string& err) {
    if (table != "drive") {
        err = type() + " has no [[board." + table + "]] table";
        return false;
    }

    int         unit = -1;
    std::string path, faultText;
    bool        ro = false, create = false;
    for (const auto& [k, v] : kv) {
        if (k == "unit") unit = std::stoi(v);
        else if (k == "mount") path = v;
        else if (k == "readonly") ro = isOn(v);
        else if (k == "create") create = isOn(v);
        else if (k == "faults") faultText = v;
    }

    if (unit < 0) {
        err = "[[board.drive]] needs a `unit`";
        return false;
    }
    if (path.empty()) return applyDriveFaults(drive_[(size_t)unit].faults, false, faultText, err);

    if (create) {
        const std::string rp = resolvePath(path);
        std::error_code   ec;
        if (!std::filesystem::exists(rp, ec)) {
            std::string cerr;
            if (!writeHostFile(rp, {}, cerr)) { err = cerr + pathNote(path); return false; }
        }
    }
    if (!mount("drive" + std::to_string(unit), path, ro, err)) return false;
    return applyDriveFaults(drive_[(size_t)unit].faults, true, faultText, err);
}

bool PolySdBoard::takesFaults(const std::string& unit) const {
    return driveIndex(unit, kDrives) >= 0;
}

DiskFaults* PolySdBoard::faults(const std::string& unit) {
    const int i = driveIndex(unit, kDrives);
    return (i >= 0 && drive_[(size_t)i].img) ? &drive_[(size_t)i].faults : nullptr;
}

// An empty drive writes no table.
std::vector<Board::SubUnit> PolySdBoard::subUnits() const {
    std::vector<SubUnit> out;
    for (int i = 0; i < kDrives; ++i) {
        const Drive& d = drive_[(size_t)i];
        if (!d.img) continue;

        SubUnit su;
        su.table = "drive";
        su.fields.push_back({"unit", std::to_string(i), false});
        su.fields.push_back({"mount", d.path, true});
        if (d.img->readOnly()) su.fields.push_back({"readonly", "true", false});
        if (!d.faults.empty()) su.fields.push_back({"faults", d.faults.toText(), true});
        out.push_back(std::move(su));
    }
    return out;
}

} // namespace altair
