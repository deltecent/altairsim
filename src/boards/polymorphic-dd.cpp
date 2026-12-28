#include "boards/polymorphic-dd.h"

#include "boards/floppy-drive.h"
#include "core/bus.h"
#include "core/statefile.h"
#include "host/media.h"

#include <algorithm>
#include <filesystem>

namespace altair {

namespace {

// ---- the control area (reference section 7) ----
constexpr uint16_t kAddr   = 0x1C00;  // first sector, low byte first. FAh puts the size here
constexpr uint16_t kUnit   = 0x1C02;
constexpr uint16_t kPages  = 0x1C03;
constexpr uint16_t kStatus = 0x1C04;
constexpr uint16_t kSwitch = 0x1C05;  // 00h = page 0, else page 1
constexpr uint16_t kTries  = 0x1C07;
constexpr uint16_t kSeeks  = 0x1C08;
constexpr uint16_t kSoft2  = 0x1C09;  // soft error counts: 02h, then 03h
constexpr uint16_t kSoft3  = 0x1C0A;
constexpr uint16_t kTable  = 0x1C0D;  // the drive table, 6 bytes
constexpr uint16_t kPage0  = 0x1CFE;
constexpr uint16_t kPage1  = 0x1DFF;

// ---- values of the state byte ----
constexpr uint8_t kDone    = 0x00;
constexpr uint8_t kWorking = 0xCF;
constexpr uint8_t kAck     = 0xFE;
constexpr uint8_t kRead    = 0xFC;
constexpr uint8_t kWrite   = 0xFB;
constexpr uint8_t kDiskSize = 0xFA;
constexpr uint8_t kRStart  = 0xF9;
constexpr uint8_t kWStart  = 0xF8;
constexpr uint8_t kExec    = 0xF7;

// ---- error codes (reference section 11) ----
constexpr uint8_t kErrParam   = 0x01;
constexpr uint8_t kErrHeader  = 0x02;
constexpr uint8_t kErrCrc     = 0x03;
constexpr uint8_t kErrProtect = 0x05;
constexpr uint8_t kErrNoDisk  = 0x06;
constexpr uint8_t kErrBoard   = 0x0A;
constexpr uint8_t kErrCommand = 0xCE;  // a command that is not F7h-FAh (01A1h)

// The four drive tables of the ROM (reference 13.5). Power-up copies one to 1C0Dh.
constexpr std::array<uint8_t, 6> kTableOneSide = {0x19, 0x4B, 0x0A, 0x23, 0xE8, 0x03};  // 07DAh
constexpr std::array<uint8_t, 6> kTableSlow    = {0x19, 0x32, 0x0F, 0x23, 0xE8, 0x03};  // 07E0h
constexpr std::array<uint8_t, 6> kTableFast    = {0x05, 0x23, 0x0F, 0x23, 0xFA, 0x00};  // 07E6h
constexpr std::array<uint8_t, 6> kTable77      = {0x1E, 0x4B, 0x0A, 0x4D, 0xDC, 0x05};  // 07ECh

// "drive2" -> 2, or -1.
int driveIndex(const std::string& unit, int count) {
    if (unit.size() != 6 || unit.rfind("drive", 0) != 0) return -1;
    const int i = unit[5] - '0';
    return (i >= 0 && i < count) ? i : -1;
}

bool isOn(const std::string& v) { return v == "true" || v == "1" || v == "yes" || v == "on"; }

std::string hex2(uint8_t v) {
    static const char* d = "0123456789ABCDEF";
    return std::string{d[v >> 4], d[v & 15]} + "h";
}

} // namespace

PolyDdBoard::PolyDdBoard() {
    for (auto& d : drive_)
        d.faults.refuse(FaultKind::Write, "the model of this board cannot fail a write");
    power();
}

PolyDdBoard::~PolyDdBoard() = default;

// ---------------------------------------------------------------------------
// Bus: the window is memory, 1C00-1EFF.
// ---------------------------------------------------------------------------
bool PolyDdBoard::decodes(const BusCycle& c) const {
    if (c.type != Cycle::MemRead && c.type != Cycle::MemWrite) return false;
    return c.addr >= kBase && c.addr < kBase + kSize;
}

uint8_t PolyDdBoard::read(const BusCycle& c) { return ram_[(size_t)(c.addr - kBase)]; }

bool PolyDdBoard::peek(uint16_t addr, uint8_t& out) const {
    if (addr < kBase || addr >= kBase + kSize) return false;
    out = ram_[(size_t)(addr - kBase)];
    return true;
}

void PolyDdBoard::write(const BusCycle& c) {
    if (c.type != Cycle::MemWrite) return;
    at(c.addr) = c.data;
    if (c.addr == kStatus) command(c.data);
}

std::vector<MapEntry> PolyDdBoard::memMap() const {
    return {{kBase, kBase + kSize - 1, "read/write",
             "PolyMorphic DD -- control area and two pages"}};
}

// ---------------------------------------------------------------------------
// The state byte. The host owns it below D0h, and the board at D0h and above.
// ---------------------------------------------------------------------------
void PolyDdBoard::command(uint8_t v) {
    if (auto* dc = debugChannel(); dc && dc->on(COMMAND))
        dbg::line(*dc) << "host " << hex2(v) << (xfer_.on ? " (in a transfer)" : "") << "\n";

    if (xfer_.on) {  // 0371h: the board waits for a page command
        if (v == kWorking || v == kDone) return;
        if (v == kRead || v == kWrite) { page(v); return; }
        xfer_.on = false;               // any other value ends the transfer and stays,
        if (v == kAck) at(kStatus) = kDone;  // ..and the main loop clears FEh
        return;
    }

    if (v == kAck) { at(kStatus) = kDone; return; }  // 0111h
    if (v < 0xD0) return;                           // the host's own value
    if (v == kExec) { at(kStatus) = kErrBoard; return; }
    if (v == kDiskSize) {                             // 0140h
        at(kAddr)     = (uint8_t)(sectors() & 0xFF);
        at(kAddr + 1) = (uint8_t)(sectors() >> 8);
        at(kStatus)   = kDone;
        return;
    }
    startTransfer(v);
}

// 014Bh-01AFh. The checks come in the ROM's order. A command that passes them and is not F8h or
// F9h gets CEh.
void PolyDdBoard::startTransfer(uint8_t v) {
    const uint8_t  unit  = at(kUnit);
    const uint8_t  count = at(kPages);
    const uint32_t lsn   = (uint32_t)at(kAddr) | ((uint32_t)at(kAddr + 1) << 8);
    if (unit == 0 || unit >= 4 || count == 0 || lsn + count > 0xFFFF ||
        lsn + count > (uint32_t)sectors()) {
        at(kStatus) = kErrParam;
        return;
    }
    if (v != kWStart && v != kRStart) { at(kStatus) = kErrCommand; return; }

    xfer_.on    = true;
    xfer_.cmd   = v;
    xfer_.unit  = unit - 1;
    xfer_.lsn   = (uint16_t)lsn;
    xfer_.left  = count;
    xfer_.track = -1;
    at(kStatus) = kDone;
}

// 0384h. One page: the board reads PageSwitch, says WORKING, and moves 257 bytes.
void PolyDdBoard::page(uint8_t v) {
    Drive&      d     = drive_[(size_t)xfer_.unit];
    const int   track = xfer_.lsn / kPerTrack;
    const int   s     = xfer_.lsn % kPerTrack;
    const int   last  = std::min(s + xfer_.left - 1, kPerTrack - 1);
    uint8_t*    buf   = &ram_[(size_t)((at(kSwitch) ? kPage1 : kPage0) - kBase)];
    const bool  read  = xfer_.cmd == kRStart;

    if (track != xfer_.track) {  // the first page of this track
        xfer_.track = track;
        xfer_.first = s;
        if (read) {
            if (!checkRead(track, s, last)) return;
        } else {
            // 022Eh: a write of half a physical sector needs the other half from the disk.
            if (!d.img) { finish(kErrNoDisk); return; }
            if ((s & 1) && !checkRead(track, s - 1, s - 1)) return;
            if (!(last & 1) && !checkRead(track, last + 1, last + 1)) return;
            for (int i = 0; i < kPerTrack; ++i)
                readData(d, track * kPerTrack + i, &xfer_.pages[(size_t)i * kData]);
        }
    }

    at(kStatus) = kWorking;
    uint8_t* slot = &xfer_.pages[(size_t)s * kData];
    if (v == kRead) {
        if (read) readData(d, xfer_.lsn, slot);
        std::copy(slot, slot + kData, buf);
        uint8_t sum = 0;
        for (size_t i = 0; i < kData; ++i) sum = (uint8_t)(sum + buf[i]);
        buf[kData] = (uint8_t)~sum;
    } else if (!read) {  // FBh in a read moves the page into the track buffer, and no further
        std::copy(buf, buf + kData, slot);
        uint8_t sum = 0;
        for (size_t i = 0; i < kData; ++i) sum = (uint8_t)(sum + buf[i]);
        if (buf[kData] != (uint8_t)~sum && !d.oddSaid) {
            d.oddSaid = true;
            say(driveName(xfer_.unit) + ": the guest wrote a page with a wrong checksum at sector " +
                std::to_string(xfer_.lsn) + ". The image holds only the data, so a read gives "
                "the right one");
        }
    }

    ++xfer_.lsn;
    --xfer_.left;
    if (!read && (s == last) && !flushWrite()) return;
    if (xfer_.left == 0) finish(kDone);
}

// Reads sectors from..to of a logical track, as 0285h does before it gives the first page.
bool PolyDdBoard::checkRead(int track, int from, int to) {
    Drive& d = drive_[(size_t)xfer_.unit];
    if (!d.img) { finish(kErrNoDisk); return false; }
    for (int p = from / 2; p <= to / 2; ++p)
        if (!readPhysical(d, track, p)) return false;
    return true;
}

// One physical sector, with the ROM's tries. A failed try counts as a soft error (0301h).
bool PolyDdBoard::readPhysical(Drive& d, int track, int p) {
    const int cyl  = track % tracks_;
    const int side = track / tracks_;

    bool written = true;
    for (int half = 0; half < 2; ++half) {
        std::array<uint8_t, kData> tmp{};
        size_t n = kData;
        if (!d.img->readSector(track, 0, p * 2 + half, tmp.data(), &n)) written = false;
    }

    const int tries = 2 * (at(kTries) ? at(kTries) : 256);
    uint8_t   err   = 0;
    for (int t = 0; t < tries; ++t) {
        err = written ? 0 : kErrHeader;
        for (FaultKind k : {FaultKind::Missing, FaultKind::Id, FaultKind::Data}) {
            if (err) break;
            if (DiskFault* f = d.faults.find(cyl, side, p, k)) {
                useFault(*f, track, p);
                err = (k == FaultKind::Data) ? kErrCrc : kErrHeader;
            }
        }
        if (!err) return true;
        ++at(err == kErrCrc ? kSoft3 : kSoft2);
    }
    finish(err);
    return false;
}

void PolyDdBoard::readData(Drive& d, int lsn, uint8_t* out) {
    std::fill(out, out + kData, 0);
    size_t n = kData;
    if (d.img) d.img->readSector(lsn / kPerTrack, 0, lsn % kPerTrack, out, &n);
}

// 0427h: the track's part of the transfer goes onto the disk before the board goes on.
bool PolyDdBoard::flushWrite() {
    Drive& d = drive_[(size_t)xfer_.unit];
    if (!d.img) { finish(kErrNoDisk); return false; }
    if (d.img->readOnly()) {
        if (!d.roSaid) {
            d.roSaid = true;
            say(driveName(xfer_.unit) + " is write-protected, so the guest gets error 05");
        }
        finish(kErrProtect);
        return false;
    }
    const int track = xfer_.track;
    const int last  = (xfer_.lsn - 1) % kPerTrack;
    // The board writes whole physical sectors, but the half that the host did not send holds what
    // the disk had, so only the sectors sent change the image.
    for (int s = xfer_.first; s <= last; ++s) {
        size_t n = kData;
        if (!d.img->writeSector(track, 0, s, &xfer_.pages[(size_t)s * kData], &n)) {
            say(driveName(xfer_.unit) + ": write failed at sector " +
                std::to_string(track * kPerTrack + s));
            break;
        }
    }
    d.img->sync();
    return true;
}

void PolyDdBoard::finish(uint8_t status) {
    xfer_.on    = false;
    at(kStatus) = status;
    if (auto* dc = debugChannel(); dc && dc->on(COMMAND))
        dbg::line(*dc) << "board " << hex2(status) << "\n";
}

void PolyDdBoard::useFault(DiskFault& f, int track, int p) {
    DiskFaults::use(f);
    if (auto* dc = debugChannel(); dc && dc->on(FAULT))
        dbg::line(*dc) << faultKindName(f.kind) << " fault at track " << track << " sector " << p
                       << " (" << f.hits << " hits)\n";
}

// ---------------------------------------------------------------------------
// Reset and power. The board answers POC* only. Power-on is the state at the end of the ROM's
// self test (0000h-0105h).
// ---------------------------------------------------------------------------
void PolyDdBoard::reset(Reset r) {
    if (r != Reset::PowerOn) return;
    ram_.fill(0);
    xfer_       = Transfer{};
    at(kTries)  = 0x0A;
    at(kSeeks)  = 0x02;
    // 00E4h: the program looks at the 77-track strap, then the sides, then the timing.
    tracks_ = trackStrap_;
    const auto& table = tracks_ == 77 ? kTable77
                        : sides_ == 1 ? kTableOneSide
                        : fastStrap_  ? kTableFast
                                      : kTableSlow;
    std::copy(table.begin(), table.end(), ram_.begin() + (kTable - kBase));
    at(kStatus) = kDone;
}

void PolyDdBoard::power() { reset(Reset::PowerOn); }

// ---------------------------------------------------------------------------
// The straps. SET moves a strap and nothing else: the shared RAM and a transfer go on as they are.
// ---------------------------------------------------------------------------
bool PolyDdBoard::drivesEmpty(std::string& err) const {
    for (int i = 0; i < kDrives; ++i)
        if (drive_[(size_t)i].img) {
            err = "drive" + std::to_string(i) + " still has a disk in it";
            return false;
        }
    return true;
}

std::vector<Property> PolyDdBoard::properties() {
    std::vector<Property> p;
    {
        Property x;
        x.name  = "sides";
        x.help  = "Sides of the drives (IC50 pin 15). A one-sided disk has 700 sectors. Remove the "
                  "disks before you change it";
        x.kind  = Kind::Int;
        x.radix = 10;
        x.min   = 1;
        x.max   = 2;
        x.get   = [this] { return Value::ofInt(sides_); };
        x.set   = [this](const Value& v, std::string& err) {
            if (v.i() == sides_) return true;
            if (!drivesEmpty(err)) return false;
            sides_ = (int)v.i();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "tracks";
        x.help    = "Tracks on each side (IC50 pin 13), read at power-on. 77 is for the Micropolis "
                    "1015 MOD II, a one-sided drive. Remove the disks before you change it";
        x.kind    = Kind::Enum;
        x.choices = {"35", "77"};
        x.get     = [this] { return Value::ofStr(std::to_string(trackStrap_)); };
        x.set     = [this](const Value& v, std::string& err) {
            const int n = v.s() == "77" ? 77 : 35;
            if (n == trackStrap_) return true;
            if (!drivesEmpty(err)) return false;
            trackStrap_ = n;
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "timing";
        x.help    = "Drive table for two-sided drives with 35 tracks (IC50 pin 4), read at power-on. "
                    "It changes only the bytes at 1C0D";
        x.kind    = Kind::Enum;
        x.choices = {"slow", "fast"};
        x.get     = [this] { return Value::ofStr(fastStrap_ ? "fast" : "slow"); };
        x.set     = [this](const Value& v, std::string&) {
            fastStrap_ = v.s() == "fast";
            return true;
        };
        p.push_back(std::move(x));
    }
    return p;
}

// ---------------------------------------------------------------------------
// SNAPSHOT / RESTORE (DESIGN.md 13). The disk images do not travel.
// ---------------------------------------------------------------------------
void PolyDdBoard::serialize(StateWriter& w) const {
    Board::serialize(w);
    w.u8((uint8_t)tracks_);
    w.raw(ram_.data(), ram_.size());
    w.boolean(xfer_.on);
    w.u8(xfer_.cmd);
    w.u8((uint8_t)xfer_.unit);
    w.u16(xfer_.lsn);
    w.u16(xfer_.left);
    w.u8((uint8_t)(xfer_.track + 1));
    w.u8((uint8_t)xfer_.first);
    w.raw(xfer_.pages.data(), xfer_.pages.size());
    for (const auto& d : drive_) {
        w.boolean(d.roSaid);
        w.boolean(d.oddSaid);
        d.faults.serialize(w);
    }
}

// Each index is held in its range, so a damaged file cannot reach past the end of an array.
void PolyDdBoard::deserialize(StateReader& r) {
    Board::deserialize(r);
    tracks_ = r.u8() == 77 ? 77 : 35;
    r.raw(ram_.data(), ram_.size());
    xfer_.on    = r.boolean();
    xfer_.cmd   = r.u8();
    xfer_.unit  = std::min<int>(r.u8(), kDrives - 1);
    xfer_.lsn   = std::min<uint16_t>(r.u16(), (uint16_t)(sectors() - 1));
    xfer_.left  = std::min<uint16_t>(r.u16(), (uint16_t)(sectors() - xfer_.lsn));
    xfer_.track = std::min<int>(r.u8(), sides_ * tracks_) - 1;
    xfer_.first = std::min<int>(r.u8(), kPerTrack - 1);
    r.raw(xfer_.pages.data(), xfer_.pages.size());
    if (xfer_.left == 0) xfer_.on = false;
    for (auto& d : drive_) {
        d.roSaid  = r.boolean();
        d.oddSaid = r.boolean();
        d.faults.deserialize(r);
    }
}

// ---------------------------------------------------------------------------
// Media. An empty file is a blank disk, and it grows as the guest writes.
// ---------------------------------------------------------------------------
bool PolyDdBoard::probe(Drive& d, std::string& err) const {
    // The straps as they are now: a disk that goes in after SET is for the next power-up.
    const int      tracks = sides_ * trackStrap_;
    const uint64_t bytes  = (uint64_t)tracks * kPerTrack * kData;
    const uint64_t got    = d.img->size();
    if (!sizeMatches(got, bytes) && (got > bytes || got % kData != 0)) {
        err = "a " + std::to_string(got) + "-byte image is not a disk for this board, which takes " +
              std::to_string(bytes) + " bytes (sides=" + std::to_string(sides_) + ", tracks=" +
              std::to_string(trackStrap_) + ", 20 sectors of 256 bytes on a track)";
        return false;
    }
    // Before that power-up, the program can still use the larger track count. Give it the room.
    const int room = sides_ * std::max(trackStrap_, tracks_);
    d.img->init(room, 1, /*interleaved=*/false);
    d.img->initFormat(0, room - 1, 0, 0, Density::DD, kPerTrack, (int)kData,
                      /*startSector=*/0);
    d.img->setExtendsOnWrite(true);
    return true;
}

std::vector<UnitDef> PolyDdBoard::units() const {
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

bool PolyDdBoard::mount(const std::string& unit, const std::string& path, bool ro,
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
    fresh.faults.refuse(FaultKind::Write, "the model of this board cannot fail a write");
    if (!probe(fresh, err)) return false;
    drive_[(size_t)i] = std::move(fresh);

    if (drive_[(size_t)i].img->readOnlyForced())
        say(driveName(i) + " mounted write-protected, because the host will not let us write " +
            path);
    return true;
}

bool PolyDdBoard::unmount(const std::string& unit, std::string& err) {
    const int i = driveIndex(unit, kDrives);
    if (i < 0) { err = "no unit `" + unit + "` on " + id; return false; }

    Drive& d = drive_[(size_t)i];
    if (!d.img) { err = id + ":" + unit + " is empty"; return false; }
    d.img->sync();
    Drive empty;
    empty.faults.refuse(FaultKind::Write, "the model of this board cannot fail a write");
    d = std::move(empty);
    return true;
}

std::vector<std::string> PolyDdBoard::drainLog() {
    auto out = std::move(log_);
    log_.clear();
    return out;
}

// ---------------------------------------------------------------------------
// The [[board.drive]] table.
// ---------------------------------------------------------------------------
std::vector<Property> PolyDdBoard::subUnitProperties(const std::string& table) const {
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
        x.help    = "Write-protect the disk. A write gets error 05, and the disk keeps its bytes";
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

bool PolyDdBoard::addSubUnit(const std::string& table, const KeyValues& kv, std::string& err) {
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

bool PolyDdBoard::takesFaults(const std::string& unit) const {
    return driveIndex(unit, kDrives) >= 0;
}

DiskFaults* PolyDdBoard::faults(const std::string& unit) {
    const int i = driveIndex(unit, kDrives);
    return (i >= 0 && drive_[(size_t)i].img) ? &drive_[(size_t)i].faults : nullptr;
}

// An empty drive writes no table.
std::vector<Board::SubUnit> PolyDdBoard::subUnits() const {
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
