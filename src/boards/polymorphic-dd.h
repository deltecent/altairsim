#pragma once
//
// PolyMorphic Systems 5.25" double density disk controller (DSDD) of the System 88 8813 and 8810.
// See reference/PolyMorphic Systems Double Density Disk Controllers.md, sections 7 and 13.
//
// THE BOARD IS A MODEL OF ITS PROGRAM. The real board has its own Z80, ROM 035095, dynamic RAM and
// a 2652. The host never sees them: it writes a command into the board's RAM and reads the answer
// there. So this file is the shared RAM and what ROM 035095 does with it. The model works when the
// host writes the state byte 1C04h, and it has finished before the next host cycle. The ROM
// addresses in the comments are where the ROM does the same thing.
//
//   1C00-1EFF  the window: the control area and the two pages. Nothing else on the host bus.
//
// The 8.1 PROM 035115 looks for the 8" board at 1FE0h-1FEFh, so this board does not answer there.
//
// WHAT THE MODEL DOES NOT DO (docs/boards/polymorphic-dd.md, Limitations):
//
//   - F7h (run code at 1D00h) answers error 0Ah. The model cannot run Z80 code.
//   - No self test: the board is ready (1C04h = 00h) at power-on.
//   - No track buffer. A read comes from the image, and a write goes to it at the end of each
//     track of the transfer, as 0427h does. The ROM's 5 s idle routine (0630h) writes nothing.
//
// THE STRAPS on IC50 (reference section 13.5) are for all three drives:
//
//   sides   pin 15. The ROM reads it each time it needs the size, so a change works at once.
//   tracks  pin 13, and
//   timing  pin 4. The ROM reads them at power-up, to choose the drive table for 1C0Dh.
//
// THE IMAGE HOLDS THE DATA ALONE: 256 bytes for each sector, in logical sector order. A disk has
// sides x tracks x 20 sectors: 1400 with the default straps. The board makes the
// checksum byte of a page on a read. A sector past the end of a short image was never written,
// so it has no header and reads as error 02h. The file grows as the guest writes.
//
// BAD SECTORS (host/diskfaults.h). The address is <cylinder>/<side>/<sector>, and the sector is
// the PHYSICAL sector, 0-9: one physical sector holds two logical ones.
//
//   data     the CRC fails: error 03h
//   id       the header check fails: error 02h
//   missing  no header comes: error 02h
//
// `write` is refused. A read tries a bad sector 2 x (1C07h) times, so a count fault with a
// smaller count recovers. Each failed try adds one to 1C09h (02h) or 1C0Ah (03h), as 0301h does.

#include "core/board.h"
#include "host/disk.h"
#include "host/diskfaults.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace altair {

class PolyDdBoard : public Board {
public:
    PolyDdBoard();
    ~PolyDdBoard() override;

    std::string type() const override { return "polydd"; }

    bool    decodes(const BusCycle& c) const override;
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;
    bool    peek(uint16_t addr, uint8_t& out) const override;

    void reset(Reset r) override;
    void power() override;

    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    std::vector<Property> properties() override;
    std::vector<MapEntry> memMap() const override;

    // `SET dd0 DEBUG=command` traces each command and its answer. `DEBUG=fault` writes a line
    // each time a bad sector is used.
    std::vector<std::string> debugFlags() const override { return {"command", "fault"}; }
    enum DebugFlag { COMMAND = 0, FAULT = 1 };

    bool        takesFaults(const std::string& unit) const override;
    DiskFaults* faults(const std::string& unit) override;

    std::vector<UnitDef> units() const override;
    bool mount(const std::string& unit, const std::string& path, bool ro, std::string& err) override;
    bool unmount(const std::string& unit, std::string& err) override;

    std::vector<std::string> subUnitTables() const override { return {"drive"}; }
    std::vector<Property>    subUnitProperties(const std::string& table) const override;
    std::vector<SubUnit>     subUnits() const override;

    std::vector<std::string> drainLog() override;

    // ---- the host's view (reference section 7) ----
    static constexpr uint16_t kBase = 0x1C00;
    static constexpr uint16_t kSize = 0x0300;  // 1C00-1EFF

protected:
    bool addSubUnit(const std::string& table, const KeyValues& kv, std::string& err) override;

private:
    static constexpr int    kDrives   = 3;
    static constexpr int    kPerTrack = 20;  // logical sectors on one side of a cylinder
    static constexpr size_t kData     = 256;

    struct Drive {
        std::unique_ptr<DiskImage> img;
        std::string path;
        bool        roSaid  = false;  // each of these is said once for a disk
        bool        oddSaid = false;
        DiskFaults  faults;           // MOUNT clears them: they belong to the disk
    };

    // A read or write in progress, from F8h/F9h to its last page.
    struct Transfer {
        bool     on      = false;
        uint8_t  cmd     = 0;      // F8h write, F9h read
        int      unit    = 0;      // 0-2
        uint16_t lsn     = 0;      // the next page's sector
        uint16_t left    = 0;      // pages still to move
        int      track   = -1;     // the logical track that a read has checked, or -1
        int      first   = 0;      // a write: the first sector of this track's part
        std::array<uint8_t, kPerTrack * kData> pages{};  // a write: this track's pages
    };

    void command(uint8_t v);
    void startTransfer(uint8_t v);
    void page(uint8_t v);
    bool checkRead(int track, int from, int to);  // sectors from..to of the track; false = error set
    bool flushWrite();                            // false = error set
    bool readPhysical(Drive& d, int track, int p);
    void readData(Drive& d, int lsn, uint8_t* out);
    void finish(uint8_t status);
    void useFault(DiskFault& f, int track, int p);

    uint8_t& at(uint16_t addr) { return ram_[(size_t)(addr - kBase)]; }
    void     say(std::string s) { log_.push_back(std::move(s)); }
    std::string driveName(int n) const { return id + ":drive" + std::to_string(n); }
    bool     probe(Drive& d, std::string& err) const;
    bool     drivesEmpty(std::string& err) const;  // false = err names the drive with a disk

    // The size that the program uses, from the track count that it took at power-up.
    int sectors() const { return sides_ * tracks_ * kPerTrack; }

    int  sides_       = 2;
    int  trackStrap_  = 35;     // `tracks`: the strap as it is now
    bool fastStrap_   = false;  // `timing`
    int  tracks_      = 35;     // tracks on a side, as the last power-up read the strap

    std::array<uint8_t, kSize>  ram_{};
    Transfer                    xfer_;
    std::array<Drive, kDrives>  drive_;
    std::vector<std::string>    log_;
};

} // namespace altair
