#pragma once
//
// The FujiNet S-100 board, Rev0 -- docs/boards/fujinet-s100.md.
//
// A modern board: an RP2354B answers the bus, and an ESP32-S3 runs FujiNet. Here the ESP32-S3 is
// `fujinet-pc`, a program on the host or on another computer, and the USB link between the two
// chips is a TCP connection to it.
//
// THIS IS THE FIRST OF THE BOARD'S FOUR BLOCKS: the PIPE, four I/O ports that carry FujiBus
// packets between the guest and FujiNet. The boot page, the disk controller and the 2SIO are not
// here yet.
//
// The work is in two parts. FujiLink (boards/fujinet-link.h) has the rules of the link, and knows
// nothing about the bus or the host. This class has the registers, the two queues behind them,
// and the endpoint.
//
// THE BOARD NEVER HOLDS THE PROCESSOR FOR THE NETWORK. A port access works on the queues only.
// All host I/O is in pump().

#include "boards/fujinet-link.h"
#include "core/board.h"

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
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;

    void reset(Reset) override;
    void power() override;
    void pump() override;

    std::vector<Property>    properties() override;
    std::vector<std::string> statusLines() const override;
    std::vector<MapEntry>    ioMap() const override;
    std::vector<UnitDef>     units() const override;
    ByteStream*              unitStream(const std::string& unit) override;
    bool connect(const std::string& unit, const std::string& ep, std::string& err) override;
    bool disconnect(const std::string& unit, std::string& err) override;

    uint64_t rxBytes() const override { return rxBytes_; }
    uint64_t emptyPolls() const override { return emptyPolls_; }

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
    // An entry on its way to FujiNet: a byte, or a FLUSH that keeps its place among the bytes.
    using Entry = uint16_t;
    static constexpr Entry kFlush = 0x100;

    uint64_t hostNs() const;
    uint8_t  tick() const;
    uint8_t  status();
    uint8_t  getc();
    void     putc(uint8_t b);
    void     control(uint8_t v);
    void     feed();        // move the guest's entries into the link, as far as it takes them
    void     takeReply();   // move the guest's reply into GETC
    void     emptyPipe();
    void     redial(uint64_t now);
    bool     applyEndpoint(const std::string& endpoint, std::string& err);
    bool     plugged() const { return connectSpec_ != "null"; }

    uint16_t port_ = 0xA0;

    FujiLink link_;

    std::deque<Entry>   toFuji_;
    size_t              flushes_ = 0;  // how many of toFuji_ are kFlush
    std::deque<uint8_t> toGuest_;
    uint8_t             last_ = 0x00;  // what GETC gives again when it is empty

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
};

}  // namespace altair
