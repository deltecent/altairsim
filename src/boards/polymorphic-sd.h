#pragma once
//
// PolyMorphic Systems single-density disk controller -- the 5.25" controller of the POLY 88 and
// the System 88: 35 tracks of 10 hard sectors, and up to three drives.
// See reference/PolyMorphic Systems Single Density Disk Controller.md.
//
//   20-27  the 6852. Only A0 reaches it, so the pair 20/21 repeats four times
//   28-2F  the 8255. A2 is not decoded, so 28-2B repeats once
//
// THE BOARD HAS NO JUMPERS, so it has no properties. The ports are 20-2F and the interrupt is VI5.
//
// THE GUEST MOVES EVERY BYTE. The 6852 changes bytes to bits and the 8255 holds the control lines.
// Both are the chips in src/chips. This file is what is between them and the drive: the sector
// pulse, the two gates and the characters on the track.
//
// THE SECTOR PULSE IS THE ONE CLOCK EVENT. It latches port B of the 8255, makes the interrupt and
// opens the gates. It comes only while a selected drive turns a disk, so an idle board lets the
// machine stand down. The pulse has no width here.
//
// THE CHARACTERS ARE WORKED OUT AT EACH ACCESS. One passes the head each 64 us, counted from the
// pulse. No guest can see a character arrive except through a port, so settle() gives the 6852
// every character since the last access, and nothing is queued for each byte.
//
// THE IMAGE HOLDS THE DATA ALONE: 35 x 10 x 256 bytes. The board makes the sync characters, the
// two header bytes and the checksum on a read. On a write it finds the 256 data bytes in what the
// guest sent and stores those. A header or a checksum that differs from the one the board would
// make has no place in the image, so the board says so once for each drive.
//
// BAD SECTORS (host/diskfaults.h). The address is <track>/0/<sector>:
//
//   data     both checksum bytes read inverted. The data is intact, and the sum fails.
//   id       the track byte reads inverted, so the header check fails.
//   missing  there are no sync characters, so the 6852 never finds the sector.
//   write    the drive does not write. The old bytes stay, and the guest is not told.
//
// One kind for each read, in the order missing, id, data, and it is chosen at the sector pulse. A
// hit counts when the 6852 takes the bad character. A missing hit counts when the place of the
// sync passes with the read gate on.

#include "chips/intel8255.h"
#include "chips/mc6852.h"
#include "core/board.h"
#include "core/spindle.h"
#include "host/disk.h"
#include "host/diskfaults.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace altair {

class PolySdBoard : public Board {
public:
    PolySdBoard();
    ~PolySdBoard() override;

    std::string type() const override { return "polysd"; }

    bool    decodes(const BusCycle& c) const override;
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;

    uint8_t assertsVi() const override { return ppi_.intrB() ? viBit(IrqJumper::Vi5) : 0; }

    // POC* only. The board does not connect the front-panel RESET*.
    void reset(Reset r) override;
    void power() override;

    // SNAPSHOT/RESTORE (DESIGN.md 13). sectorStart_ is an absolute T-state, which stays valid
    // because the Clock's time travels too. The disk images do not travel.
    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    std::vector<Property> properties() override { return {}; }  // no jumpers. See above
    std::vector<MapEntry> ioMap() const override;

    // `SET sd0 DEBUG=sector` traces each sector read and written. `DEBUG=seek` traces head steps.
    // `DEBUG=fault` writes a line each time a bad sector is used.
    std::vector<std::string> debugFlags() const override { return {"sector", "seek", "fault"}; }
    enum DebugFlag { SECTOR = 0, SEEK = 1, FAULT = 2 };

    bool        takesFaults(const std::string& unit) const override;
    DiskFaults* faults(const std::string& unit) override;

    std::vector<UnitDef> units() const override;
    bool mount(const std::string& unit, const std::string& path, bool ro, std::string& err) override;
    bool unmount(const std::string& unit, std::string& err) override;

    std::vector<std::string> subUnitTables() const override { return {"drive"}; }
    std::vector<Property>    subUnitProperties(const std::string& table) const override;
    std::vector<SubUnit>     subUnits() const override;

    std::vector<std::string> drainLog() override;

    // ---- For tests. ----
    int  driveTrack(int n) const { return drive_[(size_t)n].track; }
    bool readGate() const { return readGate_; }
    bool writeGate() const { return writeGate_; }

protected:
    bool addSubUnit(const std::string& table, const KeyValues& kv, std::string& err) override;

private:
    static constexpr int    kDrives  = 3;
    static constexpr int    kTracks  = 35;
    static constexpr int    kSectors = 10;
    static constexpr int    kRpm     = 300;
    static constexpr size_t kData    = 256;

    // The sector on the track, in characters from the pulse.
    static constexpr size_t kSync  = 10;            // the first of two, after ten 00
    static constexpr size_t kId    = kSync + 2;     // the sector number, then the track
    static constexpr size_t kBody  = kId + 2;
    static constexpr size_t kSum   = kBody + kData;  // low, then high
    static constexpr size_t kFrame = kSum + 2;
    static constexpr int    kPerSector = 312;       // 20 ms in whole characters of 64 us

    struct Drive {
        std::unique_ptr<DiskImage> img;
        std::string path;
        int         track    = 0;
        bool        roSaid   = false;  // each of these is said once for a disk
        bool        oddSaid  = false;
        bool        lostSaid = false;
        DiskFaults  faults;            // MOUNT clears them: they belong to the disk
    };

    uint64_t now() const { return clock_ ? clock_->now() : 0; }
    bool     control(uint8_t bit) const { return (ppi_.levelC() & bit) != 0; }
    int      selected() const;         // 0 to 2, or -1
    bool     turning() const;          // a disk turns in the selected drive

    void    settle();
    void    followLines(uint8_t before);
    void    driveChanged();
    void    sectorPulse();
    void    endSector();
    void    storeSector(Drive& d);
    void    step(bool in);
    void    setPortB();
    uint8_t trackCharacter(size_t pos);
    void    loadFrame();
    void    countFault(size_t pos, bool synced);
    void    useFault(DiskFault& f, int track, int sector);
    void    rearm();
    void    say(std::string s) { log_.push_back(std::move(s)); }
    std::string driveName(int n) const { return id + ":drive" + std::to_string(n); }
    bool    probe(Drive& d, std::string& err) const;
    static std::array<uint8_t, 2> checksum(const uint8_t* data);

    Mc6852    ssda_;
    Intel8255 ppi_;
    Spindle   spindle_;                // all the drives turn together

    // ---- runtime state (travels in a snapshot) ----
    int      sel_         = -1;        // the drive that the sector below belongs to
    bool     passing_     = false;     // characters pass the head. A pulse starts them
    bool     readGate_    = false;
    bool     writeGate_   = false;
    int      sector_      = 0;         // the sector counter
    int      passTrack_   = 0;
    int      passFault_   = -1;        // the FaultKind of this pass, or -1
    uint64_t sectorStart_ = 0;         // the T-state of the pulse
    int      charPos_     = 0;         // characters since the pulse that the 6852 has had
    std::array<uint8_t, kPerSector> written_{};  // what the guest sent, with the gate on

    std::array<Drive, kDrives> drive_;

    // The sector that passes, as characters. It is made again after a RESTORE.
    bool frameLoaded_ = false;
    std::array<uint8_t, kFrame> frame_{};

    Clock::Handle wake_ = Clock::kNone;
    std::vector<std::string> log_;
};

} // namespace altair
