#include "boards/fujinet-disk.h"

#include "core/statefile.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace altair {

namespace {

// Status, asserted LOW. Bit 5 (interrupts on) always reads 1: the bus has no PINTE line. For the
// same reason the interrupt commands, 10h and 20h, do nothing here.
constexpr uint8_t kWrite  = 0x01;  // enter new write data
constexpr uint8_t kMove   = 0x02;  // the head can move
constexpr uint8_t kHead   = 0x04;  // the head is loaded
constexpr uint8_t kTrack0 = 0x40;
constexpr uint8_t kData   = 0x80;  // new read data
constexpr uint8_t kSelected = 0xE5;  // after a select: ready, the head can move, nothing else

constexpr uint64_t kSectorUs8 = 5'208, kSectorUs5 = 12'500;
constexpr uint64_t kStepUs8 = 10'500, kStepUs5 = 50'000, kStepUsFast = 260;
constexpr uint64_t kForgetUs8 = 1'300'000, kForgetUs5 = 1'600'000;
constexpr uint64_t kMotorUs5   = 6'400'000;
constexpr int      kLastFloppy = 76;  // a step to or from a track above it is fast
constexpr int      kLastTrack  = 0x0FFF;

uint64_t ticks(uint64_t us, FujiDisk::Time now) {
    return std::max<uint64_t>(now.hz * us / 1'000'000, 1);
}

uint64_t sectorTime(const FujiDisk::Drive& d, FujiDisk::Time now) {
    return ticks(d.mini() ? kSectorUs5 : kSectorUs8, now);
}

int lowest(uint32_t bits) { return std::countr_zero(bits); }

uint32_t bit(int sector) { return 1u << sector; }

}  // namespace

FujiDisk::FujiDisk() : tracks_(kSlots) {}

// ---- the guest ----

uint8_t FujiDisk::read(int reg, Time now) {
    switch (reg) {
    case 0: sync(now); return status_;
    case 1: sync(now); return position();
    case 2: return dataIn();
    default: return 0x00;
    }
}

void FujiDisk::write(int reg, uint8_t v, Time now) {
    switch (reg) {
    case 0: sync(now); return select(v, now);
    case 1: sync(now); return command(v, now);
    case 2: return dataOut(v);
    default: return;
    }
}

void FujiDisk::reset(Time now) {
    sync(now);
    endWrite();
    notReady();
    sel_ = -1;
}

// The board's timers run whether or not the guest looks. We read them late.
void FujiDisk::sync(Time now) {
    const uint64_t passed = now.t - last_;
    last_ = now.t;
    if (sel_ < 0) return;

    if (cur().mount != Mount::Disk) {
        if (ready()) notReady();
        return;
    }
    if (!ready()) return becomeReady(now);

    if (now.t >= tickAt_) {
        const uint64_t period = sectorTime(cur(), now);
        tick_ = true;
        tickAt_ += period;
        if (now.t >= tickAt_) tickAt_ = now.t + period;
    }
    if (stepping_ && now.t >= stepEnd_) {
        stepping_ = false;
        status_ &= static_cast<uint8_t>(~kMove);
        if (loaded_) status_ &= static_cast<uint8_t>(~kHead);
    }

    // THE TIME SPENT WAITING FOR FUJINET DOES NOT COUNT. The real board counts it, and there it
    // is a few milliseconds. Here emulated time can run much faster than FujiNet answers, and the
    // motor would stop before a sector arrives.
    const bool wait = waiting();
    if (!wait && !waited_) idleT_ += passed;
    waited_ = wait;
    if (cur().mini() && idleT_ >= ticks(kMotorUs5, now)) {
        dropDrive(sel_, "the motor stopped before the write ended");
        notReady();
        sel_ = -1;
    }
}

void FujiDisk::notReady() {
    leaveSector("the drive is not ready");
    status_   = 0xFF;
    position_ = 0xFF;
    loaded_   = false;
    tick_     = false;
}

// The drive is selected and its disk is known.
void FujiDisk::becomeReady(Time now) {
    status_ = kSelected;
    if (cur().track == 0) status_ &= static_cast<uint8_t>(~kTrack0);
    if (cur().mini()) {  // its head is always loaded
        status_ &= static_cast<uint8_t>(~kHead);
        loaded_ = true;
    }
    tickAt_ = now.t + sectorTime(cur(), now);
    waited_ = false;
    touch();
}

void FujiDisk::touch() {
    idleT_   = 0;
    touched_ = true;
    dropped_ = false;
}

void FujiDisk::select(uint8_t v, Time now) {
    endWrite();
    notReady();
    sel_ = -1;
    if (v & 0x80) return;
    sel_        = v & 0x07;
    cur().check = true;
    if (cur().mount == Mount::Disk) becomeReady(now);
}

void FujiDisk::command(uint8_t v, Time now) {
    if (!ready()) return;
    Drive&     d    = cur();
    const bool mini = d.mini();

    if ((v & 0x0F) && !mini) position_ = 0xFF;

    if (v & 0x03) {
        endWrite();
        at_       = -1;
        position_ = 0xFF;
        status_ |= kMove | kHead;
        touch();
        const int was = d.track;
        if (v & 0x02) {  // out wins over in
            d.track = std::max(was - 1, 0);
            if (was == 1) status_ &= static_cast<uint8_t>(~kTrack0);
        } else {
            d.track = std::min(was + 1, kLastTrack);
            status_ |= kTrack0;
        }
        const bool fast = std::max(was, d.track) > kLastFloppy;
        stepping_ = true;
        stepEnd_  = now.t + ticks(mini ? kStepUs5 : fast ? kStepUsFast : kStepUs8, now);
    }
    if ((v & 0x08) && !mini) {
        loaded_ = false;
        status_ |= kHead;
    }
    if (v & 0x04) {  // on a minidisk it only keeps the motor on
        touch();
        if (!mini) {
            loaded_ = true;
            status_ &= static_cast<uint8_t>(~kHead);
        }
    }
    if (v & 0x80) {
        status_ &= static_cast<uint8_t>(~kWrite);
        writing_ = true;
        wrote_   = false;
    }
}

// The guest gets the register as it is. What it holds next is worked out after that.
uint8_t FujiDisk::position() {
    const uint8_t v = position_;
    endWrite();
    if (!ready()) return v;
    Drive& d = cur();
    if (!d.mini()) touch();

    // Sector true was in the value that the guest got: this is its sector now.
    if (!(v & 0x01) && at_ >= 0) {
        sector_  = (v >> 1) & (d.sectors - 1);
        pointer_ = 0;
        count_   = 0;
        data_    = slot().data[static_cast<size_t>(sector_ * kSector)];
        status_ &= static_cast<uint8_t>(~kData);
    }

    int n = find(sel_, d.track);
    if (n < 0 && d.track < d.tracks) n = claim(sel_, d.track);
    if (n < 0) {
        position_ = 0xFF;
        return v;
    }
    Track& t = tracks_[static_cast<size_t>(n)];
    t.used   = ++uses_;
    if (t.have != all(d)) t.fetch = true;

    // The next sector comes when its time has passed AND it is in memory. Until then the old one
    // stays, without sector true.
    const int s = ((position_ >> 1) + 1) & (d.sectors - 1);
    if (tick_ && (t.have & bit(s))) {
        position_ = static_cast<uint8_t>(0xC0 | (s << 1));
        tick_     = false;
        at_       = n;
    } else {
        position_ |= 0x01;
    }
    return v;
}

// The register moves on past the end of the sector, into the next one of the track.
uint8_t FujiDisk::dataIn() {
    const uint8_t v = data_;
    if (at_ < 0) return v;
    if (++count_ >= kSector) status_ |= kData;
    const size_t at = static_cast<size_t>(sector_ * kSector + ++pointer_);
    data_ = at < slot().data.size() ? slot().data[at] : 0x00;
    return v;
}

// The last byte makes the sector whole, and it can go to FujiNet. Write enable stays on.
//
// The pointer has its own check: a restored state can have one that does not match the count.
void FujiDisk::dataOut(uint8_t v) {
    if (!writing_ || at_ < 0 || count_ >= kSector || pointer_ >= kSector) return;
    ++count_;
    slot().data[static_cast<size_t>(sector_ * kSector + pointer_++)] = v;
    wrote_ = pointer_ < kSector;
    if (!wrote_) slot().dirty |= bit(sector_);
}

// A sector written in part goes to FujiNet now. The bytes that the guest did not write are the
// old ones. dataOut() already marked a whole sector.
void FujiDisk::endWrite() {
    if (!writing_) return;
    status_ |= kWrite;
    if (wrote_ && at_ >= 0) slot().dirty |= bit(sector_);
    writing_ = wrote_ = false;
}

// The board forgets the sector under the head. If the guest wrote only a part of it, that data is
// gone. A whole sector waits in its track.
void FujiDisk::leaveSector(const char* why) {
    if (writing_ && wrote_ && at_ >= 0) lost(slot(), sector_, why);
    at_ = -1;
}

// ---- the tracks in memory ----

int FujiDisk::find(int drive, int track) const {
    for (int i = 0; i < kSlots; ++i) {
        const Track& t = tracks_[static_cast<size_t>(i)];
        if (t.drive == drive && t.number == track && !t.stale) return i;
    }
    return -1;
}

// An empty slot, or the one that was not used for the longest time. -1 if work waits in all.
int FujiDisk::claim(int drive, int track) {
    int best = -1;
    uint64_t oldest = 0;
    for (int i = 0; i < kSlots; ++i) {
        const Track& t = tracks_[static_cast<size_t>(i)];
        if (!t.idle()) continue;
        const uint64_t used = t.drive < 0 || t.stale ? 0 : t.used;
        if (best < 0 || used < oldest) {
            best   = i;
            oldest = used;
        }
    }
    if (best < 0) return -1;
    Track& t  = tracks_[static_cast<size_t>(best)];
    t.drive   = drive;
    t.number  = track;
    t.stale   = false;
    t.have    = 0;
    t.fetch   = true;
    t.retryAt = 0;
    return best;
}

void FujiDisk::dropDrive(int drive, const char* why) {
    leaveSector(why);
    for (Track& t : tracks_)
        if (t.drive == drive && t.idle()) t.drive = -1;
    drives_[static_cast<size_t>(drive)].check = true;
}

void FujiDisk::forget() {
    leaveSector("the disk can be another one now");
    for (Track& t : tracks_) {
        t.stale = true;
        t.fetch = false;
    }
    for (Drive& d : drives_) {
        d.check = true;
        d.checkedAt.reset();
    }
}

void FujiDisk::finishWrite() {
    endWrite();
    for (Track& t : tracks_) t.fetch = false;
}

void FujiDisk::linkChanged(const char* why) {
    if (out_ && out_->kind == Request::Kind::Write)
        lost(tracks_[outSlot_], out_->sector, why);
    out_.reset();
    failures_ = 0;
    leaveSector(why);
    for (Track& t : tracks_) {
        t.busy = false;
        loseSectors(t, why);
    }
    for (Drive& d : drives_) d.mount = Mount::Unknown;
    forget();
}

void FujiDisk::pass(Time now, uint64_t hostNs) {
    sync(now);
    if (touched_) idleFrom_ = hostNs;
    touched_ = false;
    if (!ready() || dropped_) return;

    // Forgetting is how the board sees a disk that was changed at FujiNet.
    const bool mini = cur().mini();
    if (!mini && loaded_) return;
    // A minidisk waits for the end of a sector. Its motor does not: see sync().
    if (mini && writing_ && pointer_ < kSector) return;
    const uint64_t us = mini ? kForgetUs5 : kForgetUs8;
    if (idleT_ < ticks(us, now) || hostNs - idleFrom_ < us * 1'000) return;
    dropDrive(sel_, "the drive was idle before the write ended");
    dropped_ = true;
}

bool FujiDisk::waiting() const {
    if (sel_ < 0) return false;
    const Drive& d = drives_[static_cast<size_t>(sel_)];
    if (d.mount != Mount::Disk) return d.mount == Mount::Unknown;
    const int n = find(sel_, d.track);
    if (n < 0) return false;
    const Track& t = tracks_[static_cast<size_t>(n)];
    return t.fetch && t.have != all(d) && t.retryAt == 0;
}

bool FujiDisk::dirty() const {
    if (out_ && out_->kind == Request::Kind::Write) return true;
    return std::any_of(tracks_.begin(), tracks_.end(), [](const Track& t) { return t.dirty != 0; });
}

// ---- the link ----

FujiDisk::Request FujiDisk::ask(Request::Kind kind, size_t slot, uint32_t among) {
    Track&  t = tracks_[slot];
    Request r;
    r.kind   = kind;
    r.drive  = t.drive;
    r.track  = t.number;
    r.sector = lowest(among);
    r.block  = static_cast<uint32_t>(
        t.number * drives_[static_cast<size_t>(t.drive)].sectors + r.sector);
    if (kind == Request::Kind::Write) {
        t.dirty &= ~bit(r.sector);
        std::copy_n(t.data.begin() + r.sector * kSector, kSector, r.data.begin());
    }
    t.busy   = true;
    outSlot_ = slot;
    return r;
}

std::optional<FujiDisk::Request> FujiDisk::next(bool checks, uint64_t hostNs) {
    if (out_) return std::nullopt;

    // Reads first, for the track used last: the guest waits for it.
    std::optional<size_t> best;
    for (size_t i = 0; i < tracks_.size(); ++i) {
        Track& t = tracks_[i];
        if (!t.fetch) continue;
        const Drive& d = drives_[static_cast<size_t>(t.drive)];
        if (d.mount == Mount::Unknown) continue;
        if (d.mount == Mount::None || t.number >= d.tracks || t.have == all(d)) {
            t.fetch = false;
            continue;
        }
        if (hostNs >= t.retryAt && (!best || t.used > tracks_[*best].used)) best = i;
    }
    if (best) {
        const Track& t = tracks_[*best];
        const uint32_t missing = all(drives_[static_cast<size_t>(t.drive)]) & ~t.have;
        return out_ = ask(Request::Kind::Read, *best, missing);
    }

    for (size_t i = 0; i < tracks_.size(); ++i) {
        Track& t = tracks_[i];
        if (!t.dirty) continue;
        if (drives_[static_cast<size_t>(t.drive)].mount == Mount::Disk)
            return out_ = ask(Request::Kind::Write, i, t.dirty);
        loseSectors(t, "the drive has no disk");
    }

    for (int n = 0; checks && n < kDrives; ++n) {
        Drive& d = drives_[static_cast<size_t>(n)];
        if (!d.check && d.mount != Mount::Unknown) continue;
        if (d.checkedAt && hostNs - *d.checkedAt < kCheckNs) continue;
        d.check     = false;
        d.checkedAt = hostNs;
        Request r;
        r.drive = n;
        return out_ = r;
    }
    return std::nullopt;
}

void FujiDisk::reply(bool good, std::span<const uint8_t> payload, uint64_t hostNs) {
    if (!out_) return;
    const Request r = *std::exchange(out_, std::nullopt);
    Drive&        d = drives_[static_cast<size_t>(r.drive)];
    if (r.kind == Request::Kind::Geometry) return geometry(d, good, payload);

    Track& t = tracks_[outSlot_];
    t.busy   = false;
    if (r.kind == Request::Kind::Read) {
        if (good && payload.size() == kSector) {
            std::copy(payload.begin(), payload.end(), t.data.begin() + r.sector * kSector);
            t.have |= bit(r.sector);
            t.retryAt = 0;
        } else {
            t.retryAt = hostNs + kRetryNs;
            d.check   = true;
        }
        return;
    }
    if (good) {
        failures_ = 0;
    } else if (++failures_ <= kWriteTries) {
        t.dirty |= bit(r.sector);
    } else {
        failures_ = 0;
        lost(t, r.sector, "FujiNet refused the write");
    }
}

// The reply to the geometry command. The 16-bit values are high byte first.
void FujiDisk::geometry(Drive& d, bool good, std::span<const uint8_t> p) {
    d.mount = Mount::None;
    if (!good || p.size() < 8) return;
    const int sectors = p[2] << 8 | p[3];
    const int size    = p[6] << 8 | p[7];
    if (size != kSector || (sectors != 16 && sectors != kMaxSectors)) return;

    // Another kind of disk: what is in memory cannot be part of it.
    if (d.sectors != 0 && d.sectors != sectors) {
        const int n = static_cast<int>(&d - drives_.data());
        if (sel_ == n) notReady();
        for (Track& t : tracks_) {
            if (t.drive != n) continue;
            loseSectors(t, "the disk is another one now");
            t.stale = true;
            t.fetch = false;
        }
    }
    d.mount   = Mount::Disk;
    d.tracks  = p[0] ? p[0] : 2048;
    d.sectors = sectors;
}

void FujiDisk::loseSectors(Track& t, const char* why) {
    for (; t.dirty; t.dirty &= t.dirty - 1) lost(t, lowest(t.dirty), why);
}

void FujiDisk::lost(const Track& t, int sector, const char* why) const {
    if (onLost) onLost(t.drive, t.number, sector, why);
}

// ---- SNAPSHOT and RESTORE ----
//
// Host time does not travel: the retries, the mount checks and the pause start again. A write
// that is with FujiNet has no answer yet, so it travels as one that is not sent.

void FujiDisk::serialize(StateWriter& w) const {
    w.u8(status_);
    w.u8(position_);
    w.u8(data_);
    w.u8(static_cast<uint8_t>(sel_));
    w.boolean(loaded_);
    w.u8(static_cast<uint8_t>(sector_));
    w.u16(static_cast<uint16_t>(pointer_));
    w.u16(static_cast<uint16_t>(count_));
    w.boolean(writing_);
    w.boolean(wrote_);
    w.u64(last_);
    w.u64(tickAt_);
    w.boolean(tick_);
    w.u64(stepEnd_);
    w.boolean(stepping_);
    w.u64(idleT_);
    w.boolean(waited_);
    for (const Drive& d : drives_) {
        w.u8(static_cast<uint8_t>(d.mount));
        w.u16(static_cast<uint16_t>(d.tracks));
        w.u8(static_cast<uint8_t>(d.sectors));
        w.u16(static_cast<uint16_t>(d.track));
    }

    const auto unsent = [this](size_t i) {
        const bool out = out_ && out_->kind == Request::Kind::Write && outSlot_ == i;
        return tracks_[i].dirty | (out ? bit(out_->sector) : 0u);
    };
    const auto travels = [&](size_t i) { return static_cast<int>(i) == at_ || unsent(i) != 0; };
    int        n       = 0;
    for (size_t i = 0; i < tracks_.size(); ++i) n += travels(i);
    w.u8(static_cast<uint8_t>(n));
    for (size_t i = 0; i < tracks_.size(); ++i) {
        if (!travels(i)) continue;
        const Track& t = tracks_[i];
        w.boolean(static_cast<int>(i) == at_);
        w.u8(static_cast<uint8_t>(t.drive));
        w.u16(static_cast<uint16_t>(t.number));
        w.boolean(t.stale);
        w.u32(t.have);
        w.u32(unsent(i));
        w.raw(t.data.data(), t.data.size());
    }
}

void FujiDisk::deserialize(StateReader& r) {
    status_   = r.u8();
    position_ = r.u8();
    data_     = r.u8();
    sel_      = static_cast<int8_t>(r.u8());
    if (sel_ < 0 || sel_ >= kDrives) sel_ = -1;
    loaded_   = r.boolean();
    sector_   = r.u8() & (kMaxSectors - 1);
    pointer_  = std::min<int>(r.u16(), kMaxSectors * kSector);
    count_    = std::min<int>(r.u16(), kMaxSectors * kSector);
    writing_  = r.boolean();
    wrote_    = r.boolean();
    last_     = r.u64();
    tickAt_   = r.u64();
    tick_     = r.boolean();
    stepEnd_  = r.u64();
    stepping_ = r.boolean();
    idleT_    = r.u64();
    waited_   = r.boolean();
    for (Drive& d : drives_) {
        d         = Drive{};
        d.mount   = static_cast<Mount>(std::min<int>(r.u8(), static_cast<int>(Mount::Disk)));
        d.tracks  = std::min<int>(r.u16(), 2048);
        d.sectors = r.u8();
        if (d.sectors != 16 && d.sectors != kMaxSectors) {
            d.sectors = 0;
            if (d.mount == Mount::Disk) d.mount = Mount::Unknown;
        }
        d.track   = std::min<int>(r.u16(), kLastTrack);
    }

    std::fill(tracks_.begin(), tracks_.end(), Track{});
    at_         = -1;
    const int n = std::min<int>(r.u8(), kSlots);
    for (int i = 0; i < n && r.ok(); ++i) {
        Track& t = tracks_[static_cast<size_t>(i)];
        if (r.boolean()) at_ = i;
        t.drive  = r.u8() & (kDrives - 1);
        t.number = std::min<int>(r.u16(), kLastTrack);
        t.stale  = r.boolean();
        t.have   = r.u32();
        t.dirty  = r.u32();
        t.used   = 1;
        r.raw(t.data.data(), t.data.size());
    }
    uses_ = 1;
    out_.reset();
    failures_ = 0;
    touched_  = true;
    dropped_  = false;
}

}  // namespace altair
