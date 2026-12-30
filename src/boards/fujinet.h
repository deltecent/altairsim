#pragma once
//
// The FujiNet S-100 board, Rev0 -- docs/boards/fujinet-s100.md.
//
// A modern board: an RP2354B answers the bus, and an ESP32-S3 runs FujiNet. Here the ESP32-S3 is
// `fujinet-pc`, a program on the host or on another computer, and the USB link between the two
// chips is a TCP connection to it.
//
// THREE OF THE BOARD'S FOUR BLOCKS ARE HERE. The PIPE is four I/O ports that carry FujiBus packets
// between the guest and FujiNet. The BOOT PAGE is 256 bytes of read-only memory that starts the
// machine, with the PHANTOM* and power-on jump switches that go with it. Its code gives LOAD, and
// the board sends a program from its own flash through the pipe. The DISK CONTROLLER looks like an
// 88-DCDD at 08, and its drives are FujiNet's disk slots. The 2SIO is not here yet.
//
// The work is in three parts. FujiLink (boards/fujinet-link.h) has the rules of the link, and
// FujiDisk (boards/fujinet-disk.h) has the disk registers and the tracks in memory. Neither knows
// anything about the bus or the host, or about the other. This class has the pipe's registers,
// the two queues behind them, and the endpoint, and it carries the disks' requests to the link.
//
// THE BOARD NEVER HOLDS THE PROCESSOR FOR THE NETWORK. A port access works on memory only.
// All host I/O is in pump().

#include "boards/fujinet-disk.h"
#include "boards/fujinet-link.h"
#include "core/board.h"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace altair {

class FujiNetBoard : public Board {
public:
    FujiNetBoard();
    ~FujiNetBoard() override;

    std::string type() const override { return "fujinet"; }

    bool    decodes(const BusCycle& c) const override;
    bool    assertsPhantom(const BusCycle& c) const override;
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;
    bool    peek(uint16_t addr, uint8_t& out) const override;

    // Only while the power-on jump counts its three reads: the bus has no fast path while any
    // board snoops.
    bool wantsSnoop() const override { return jumpLeft_ > 0; }
    void snoop(const BusCycle& c) override;
    void configChanged() override;

    void reset(Reset) override;
    void power() override;
    void pump() override;

    std::vector<Property>    properties() override;
    std::vector<std::string> statusLines() const override;
    std::vector<MapEntry>    ioMap() const override;
    std::vector<MapEntry>    memMap() const override;
    std::vector<UnitDef>     units() const override;
    ByteStream*              unitStream(const std::string& unit) override;
    bool connect(const std::string& unit, const std::string& ep, std::string& err) override;
    bool disconnect(const std::string& unit, std::string& err) override;

    // GETC, and the sectors that arrive for the disk controller.
    uint64_t rxBytes() const override { return rxBytes_; }
    uint64_t emptyPolls() const override { return emptyPolls_; }

    std::vector<std::string> debugFlags() const override { return {"disk"}; }
    std::vector<std::string> drainLog() override;

    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    using EndpointResolver =
        std::function<std::unique_ptr<ByteStream>(const std::string&, std::string&)>;
    static void setResolver(EndpointResolver r);

    // The HOST clock behind TICK, the link's timeouts and the redial, in nanoseconds. Defaults to
    // steady_clock; a test drives it.
    void setHostNs(std::function<uint64_t()> f);

    static constexpr size_t   kQueue     = 4096;  // entries, each direction
    static constexpr uint64_t kRedialMin = 250 * FujiLink::kMs;
    static constexpr uint64_t kRedialMax = 4'000 * FujiLink::kMs;

private:
    // An entry on its way to FujiNet: a byte, or a mark that keeps its place among the bytes.
    using Entry = uint16_t;
    static constexpr Entry kFlush = 0x100;
    static constexpr Entry kLoad  = 0x200;  // | the image, 0-7

    enum DebugFlag : unsigned { DISK };  // in the order of debugFlags()

    // Sectors that the guest wrote and that never reached the disk: one line for the operator.
    struct Lost {
        int         drive = 0, track = 0, sector = 0;  // the first one
        std::string why;
        int         count = 1;
    };

    // An image that LOAD sends. The bytes are as stored.
    struct BootImage {
        std::string          mount;  // as the operator wrote it
        std::vector<uint8_t> bytes;
        uint16_t             at = 0;  // the load address, and the entry
    };

    uint64_t hostNs() const;
    uint8_t  tick() const;
    uint8_t  status();
    uint8_t  getc();
    void     putc(uint8_t b);
    void     control(uint8_t v);
    bool     memByte(uint16_t addr, uint8_t& out) const;  // what a memory read gets, if anything
    void     burnPage();  // the boot page, for this `page` and `port`
    void     feed();        // move the guest's entries into the link, as far as it takes them
    void     takeReply();   // move the guest's reply into GETC
    void     mark(Entry e);  // FLUSH or LOAD: GETC is empty at once, the rest in its turn
    bool     readImage(BootImage& img, const std::string& mount, std::string& err) const;
    void     startLoad(int n);
    void     stopLoad();
    void     topUp();  // move the image that LOAD sends into GETC, as far as there is room
    void     emptyPipe();
    void     redial(uint64_t now);
    bool     applyEndpoint(const std::string& endpoint, std::string& err);
    bool     plugged() const { return connectSpec_ != "null"; }

    bool             atDisk(const BusCycle& c) const;  // the controller's ports
    FujiDisk::Time   diskTime() const;
    void             newDisk();     // as after power-on
    void             askDisk(bool idle);
    void             sendWrites();  // every written sector goes to FujiNet now
    void             unplug();      // the connection is gone

    // The switches.
    uint16_t port_    = 0xA0;
    uint16_t page_    = 0xFF00;
    bool     fdc_     = false;
    bool     rom_     = false;
    bool     phantom_ = false;
    bool     jump_    = false;
    uint8_t  console_ = 0;  // C1 C0: 0 = 2SIO, 1 = 88-SIO, 2 = SIO-2. For the images only

    std::array<BootImage, 2> images_;  // 0 = CONFIG, 1 = the loader

    std::array<uint8_t, 256> boot_{};
    bool                     romOff_   = false;  // the guest gave ROMOFF. Until RESET*
    int                      jumpLeft_ = 0;      // reads that the power-on jump still answers

    FujiLink link_;
    FujiDisk disk_;

    std::deque<Entry>   toFuji_;
    size_t              marks_ = 0;  // how many of toFuji_ are not bytes
    std::deque<uint8_t> toGuest_;
    uint8_t             last_ = 0x00;  // what GETC gives again when it is empty

    // A LOAD that is not all in GETC yet: the header and the image, and how far it is.
    int                  loading_ = -1;
    std::vector<uint8_t> load_;
    size_t               loadAt_ = 0;

    std::function<uint64_t()> hostNs_;
    uint64_t                  tickZero_ = 0;  // when TICK was 0

    std::unique_ptr<ByteStream> stream_;
    std::string                 connectSpec_ = "null";
    bool                        dials_       = false;  // the endpoint calls out: redial it
    bool                        saidDown_    = false;  // the operator knows that nobody answers
    uint64_t                    backoff_     = kRedialMin;
    uint64_t                    nextDial_    = 0;

    uint64_t rxBytes_    = 0;
    uint64_t emptyPolls_ = 0;
    bool     wrote_      = false;  // PUTC since the last STATUS read

    std::vector<std::string> log_;
    std::vector<Lost>        lost_;
};

}  // namespace altair
