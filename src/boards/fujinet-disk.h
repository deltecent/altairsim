#pragma once
//
// The FujiNet S-100 board's disk controller (reference/FujiNet S-100.md, section 4).
//
// To the guest it is an 88-DCDD, or an 88-MDS minidisk: the same three registers, the same bits.
// Behind them there is no drive. The board keeps 24 tracks in memory, fills them from FujiNet one
// sector at a time, and sends back the sectors that the guest writes. Its closest relative is the
// FDC+ serial drive (farmtek-fdcplus.h), and it differs from that board in these ways:
//
//   - a sector the guest wrote is ready to send at the NEXT sector read, step, select or RESET*,
//     not at write enable;
//   - RESET* deselects the drive;
//   - a drive that is selected before its disk is known becomes ready when the disk is known.
//
// FujiDisk knows nothing about the bus, the link or a socket. The board gives it the guest's
// reads and writes and the time, asks it for the next request, and gives it the reply.
//
// TWO CLOCKS. What the guest can read back is emulated time: the sector rate, the step time and
// the minidisk's motor. What only decides when the link talks is host time: retries and mount
// checks. Forgetting tracks after a pause needs both. Host time alone would forget the track
// under the head while the operator looks at a stopped machine, and emulated time alone would do
// it in the middle of a slow transfer on a machine with no speed limit.

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace altair {

class StateWriter;  // core/statefile.h
class StateReader;

class FujiDisk {
public:
    static constexpr int kDrives     = 8;
    static constexpr int kSector     = 137;
    static constexpr int kMaxSectors = 32;  // on a track
    static constexpr int kSlots      = 24;  // tracks in memory
    static constexpr int kWriteTries = 3;   // more, after the first

    static constexpr uint64_t kRetryNs = 200'000'000;    // after a read that failed
    static constexpr uint64_t kCheckNs = 1'000'000'000;  // between two mount checks of a drive

    // Emulated time: T-states, and how many make a second. The rate can change in a run.
    struct Time {
        uint64_t t  = 0;
        uint64_t hz = 2'000'000;
    };

    FujiDisk();

    // ---- the guest: `reg` is the port, 0 to 3 ----

    uint8_t read(int reg, Time now);
    void    write(int reg, uint8_t v, Time now);
    void    reset(Time now);  // RESET*: tracks and mounts stay

    // ---- the link ----

    struct Request {
        enum class Kind { Read, Write, Geometry };
        Kind                         kind   = Kind::Geometry;
        int                          drive  = 0;
        int                          track  = 0;
        int                          sector = 0;
        uint32_t                     block  = 0;
        std::array<uint8_t, kSector> data{};  // Write
    };

    // The next request to send, or nothing. Exactly one is outstanding until reply(). Mount
    // checks come only when `checks` is true.
    std::optional<Request> next(bool checks, uint64_t hostNs);

    // The answer to it. `good` is false for a NAK, a timeout or a lost connection.
    void reply(bool good, std::span<const uint8_t> payload, uint64_t hostNs);

    // Any disk can be another one now: forget every track and check every mount.
    void forget();

    // The connection is gone: also drop what is not sent.
    void linkChanged(const char* why = "the connection to FujiNet ended");

    // The time passed. Call it when the machine is pumped.
    void pass(Time now, uint64_t hostNs);

    // A sector the guest wrote is not with FujiNet yet.
    bool dirty() const;

    // The machine or the connection ends. No sector read will come to end the write in progress,
    // and nobody waits for the sectors that are not read yet.
    void finishWrite();

    // A sector that the guest wrote will never reach the disk. The guest is not told: the real
    // board does not tell it either.
    std::function<void(int drive, int track, int sector, const char* why)> onLost;

    // The registers, where each head is, the track under the head, and the sectors that are not
    // with FujiNet yet. The other tracks are read again, and every mount is checked again.
    void serialize(StateWriter& w) const;
    void deserialize(StateReader& r);

    // ---- for SHOW and for tests ----

    enum class Mount { Unknown, None, Disk };
    struct Drive {
        Mount                   mount   = Mount::Unknown;
        int                     tracks  = 0;
        int                     sectors = 0;     // on a track: 32, or 16 for a minidisk
        int                     track   = 0;     // where the head is
        bool                    check   = true;  // a mount check is wanted
        std::optional<uint64_t> checkedAt;       // host time

        bool mini() const { return sectors == 16; }
    };
    const Drive& drive(int n) const { return drives_[static_cast<size_t>(n & 7)]; }
    int          selected() const { return sel_; }

    // The guest can do nothing until FujiNet answers. False once FujiNet refused the read.
    bool waiting() const;

private:
    struct Track {
        int      drive  = -1;  // -1 = the slot is empty
        int      number = 0;
        bool     stale  = false;  // from before forget(): only its dirty sectors matter
        bool     fetch  = false;  // sectors of it are wanted
        bool     busy   = false;  // the request that is out is for this track
        uint32_t have   = 0;      // a bit for each sector in memory
        uint32_t dirty  = 0;      // a bit for each sector to send
        uint64_t used   = 0;
        uint64_t retryAt = 0;     // host time; 0 = the last read was good
        std::array<uint8_t, kMaxSectors * kSector> data{};

        bool idle() const { return !busy && !fetch && !dirty; }
    };

    static uint32_t all(const Drive& d) { return d.mini() ? 0xFFFFu : 0xFFFFFFFFu; }

    bool   ready() const { return sel_ >= 0 && !(status_ & 0x08); }
    Drive& cur() { return drives_[static_cast<size_t>(sel_)]; }
    Track& slot() { return tracks_[static_cast<size_t>(at_)]; }

    void    sync(Time now);  // the board's own timers, up to now
    void    notReady();
    void    becomeReady(Time now);
    void    touch();
    void    select(uint8_t v, Time now);
    void    command(uint8_t v, Time now);
    uint8_t position();
    uint8_t dataIn();
    void    dataOut(uint8_t v);
    void    endWrite();
    void    leaveSector(const char* why);

    int     find(int drive, int track) const;
    int     claim(int drive, int track);
    void    dropDrive(int drive, const char* why);
    void    geometry(Drive& d, bool good, std::span<const uint8_t> p);
    Request ask(Request::Kind kind, size_t slot, uint32_t among);
    void    loseSectors(Track& t, const char* why);
    void    lost(const Track& t, int sector, const char* why) const;

    std::array<Drive, kDrives> drives_{};
    std::vector<Track>         tracks_;
    uint64_t                   uses_ = 0;

    // ---- the registers, as the guest reads them ----
    uint8_t status_   = 0xFF;  // every flag is asserted LOW
    uint8_t position_ = 0xFF;
    uint8_t data_     = 0x00;

    int  sel_    = -1;     // the drive selected
    bool loaded_ = false;  // the head

    // ---- the sector that the guest reads or writes ----
    int  at_      = -1;  // its slot
    int  sector_  = 0;
    int  pointer_ = 0;
    int  count_   = 0;
    bool writing_ = false;  // write enable was given
    bool wrote_   = false;  // and the sector is written in part

    // ---- emulated time ----
    uint64_t last_     = 0;
    uint64_t tickAt_   = 0;
    bool     tick_     = false;  // a sector time passed since the last sector
    uint64_t stepEnd_  = 0;
    bool     stepping_ = false;
    uint64_t idleT_    = 0;      // since the last activity, without the time spent waiting
    bool     waited_   = false;  // waiting() at the last sync()

    // ---- host time ----
    bool     touched_  = true;   // activity since the last pass()
    uint64_t idleFrom_ = 0;      // when it was
    bool     dropped_  = false;  // the tracks were forgotten since then

    std::optional<Request> out_;
    size_t                 outSlot_  = 0;
    int                    failures_ = 0;
};

}  // namespace altair
