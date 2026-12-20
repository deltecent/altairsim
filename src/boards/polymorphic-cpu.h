#pragma once
//
// The PolyMorphic Systems processor board of the POLY 88 and System 88 --
// docs/boards/polymorphic-cpu.md, from reference/PolyMorphic Systems 8080 CPU.md ("ref"
// below). Where its sources disagree, the Rev C schematic decides.
//
// One board is the 8080, three ROM sockets, 512 bytes of RAM, an 8251, a vectored interrupt
// encoder, a line clock and a single-step circuit. So it is a Cpu8080Board that also answers
// bus cycles, the same shape as the Vector Graphic ZCB (vector-zcb.h).
//
//   - MEMORY AND PORTS MOVE TOGETHER. An 8080 puts the port number on A15-A8 too, and one
//     decoder sees both, so `base` gives the 4K of memory and the 16 ports. A read of either
//     comes from the board and the bus data is ignored. The board owns the whole 4K: an empty
//     socket reads FF and hides a memory board at that address.
//
//   - A WRITE ALSO GOES TO THE BUS. The on-board RAM takes its copy in snoop().
//
//   - THE INTERRUPT ENCODER FEEDS THE 8080 DIRECTLY. Pin 73 is not connected. VI7 is the
//     highest, and VIn gives RST 7-n. That is the reverse of the MITS 88-VI. The encoder has
//     no latch: the vector is read at the acknowledge, and with no request left it is RST 7.
//
//   - SINGLE STEP. A write to port 0C disables the encoder and counts two opcode fetches. The
//     second raises INT, and a disabled encoder reads as RST 7. The end of the acknowledge
//     turns the encoder on again.
//
//   - THE LINE CLOCK is a latch that each cycle of the AC line sets. Only a write to port 8
//     clears it. Paced, it keeps real time (core/hostticker.h). Flat out, it ticks every
//     hz / line_hz T-states, the same time the disk turns in, so the disk ROM's waits
//     agree with the disk (issue #1025).
//
//   - ONE 8251, TWO DEVICES. Latch bit D4 selects the cassette or the printer, and the other
//     device gets none of the lines. LineSelect is that gating.

#include "boards/mits-88cpu.h"
#include "chips/intel8251.h"
#include "core/hostticker.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace altair {

class PolyCpuBoard : public Cpu8080Board {
public:
    PolyCpuBoard();
    ~PolyCpuBoard() override;

    std::string type() const override { return "polycpu"; }

    // ---- the bus ----
    bool    decodes(const BusCycle& c) const override;
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;
    bool    peek(uint16_t addr, uint8_t& out) const override;
    bool    readsOnBoard(const BusCycle& c) const override { return decodes(c); }
    bool    assertsPhantom(const BusCycle& c) const override;

    // The clocked half: the RAM's copy of a write, the single-step count, and the end of the
    // interrupt acknowledge.
    bool wantsSnoop() const override { return true; }
    void snoop(const BusCycle& c) override;
    bool latchesWrite(const BusCycle& c) const override {
        return c.type == Cycle::MemWrite && onRam(c.addr);
    }

    // ---- interrupts ----
    uint8_t assertsVi() const override;
    bool    watchesVi() const override { return true; }
    int     intWinner() const override;
    int     viRst(int line) const override { return 7 - line; }

    void reset(Reset r) override;
    void power() override;
    void pump() override;
    void configChanged() override;
    void clockAttached() override;

    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    uint64_t rxBytes() const override { return u_.rxBytes(); }
    uint64_t emptyPolls() const override { return u_.emptyPolls(); }
    std::vector<std::string> drainLog() override;

    std::vector<Property> properties() override;
    std::vector<UnitDef>  units() const override;
    std::vector<Property> boardUnitProperties(const std::string& unit) override;
    std::vector<MapEntry> ioMap() const override;
    std::vector<MapEntry> memMap() const override;

    std::vector<std::string> subUnitTables() const override { return {"socket"}; }
    std::vector<Property>    subUnitProperties(const std::string& table) const override;
    std::vector<SubUnit>     subUnits() const override;

    bool connect(const std::string& unit, const std::string& endpoint,
                 std::string& err) override;
    bool disconnect(const std::string& unit, std::string& err) override;
    bool connectStream(const std::string& unit, std::unique_ptr<ByteStream> s,
                       std::string& err) override;
    ByteStream* unitStream(const std::string& unit) override;

    static void setResolver(EndpointResolver r);

    // ---- for tests, without going through the bus ----
    uint8_t latch() const { return latch_; }
    bool    stepArmed() const { return stepArmed_; }

protected:
    bool addSubUnit(const std::string& table, const KeyValues& kv, std::string& err) override;

private:
    // THE TWO DEVICES ON THE ONE 8251. The chip holds this stream. Bytes and modem lines go
    // to the selected device, and the other one sees its lines drop.
    class LineSelect : public ByteStream {
    public:
        LineSelect();
        void        plug(int i, std::unique_ptr<ByteStream> s);
        ByteStream& line(int i) const { return *lines_[(size_t)i]; }
        void        select(int i);

        size_t     read(uint8_t* buf, size_t n) override { return now().read(buf, n); }
        bool       readable() const override { return now().readable(); }
        bool       writable() const override { return now().writable(); }
        void       flush() override { now().flush(); }
        LineStatus status() const override { return now().status(); }
        void       setControl(const LineControl& c) override;
        bool       setParams(const LineParams& p, std::string& err) override;
        void       pump() override;

    protected:
        size_t      doWrite(const uint8_t* buf, size_t n) override { return now().write(buf, n); }
        std::string doDescribe() const override { return now().describe(); }

    private:
        ByteStream& now() const { return *lines_[(size_t)sel_]; }

        std::array<std::unique_ptr<ByteStream>, 2> lines_;
        int         sel_ = 0;
        LineControl ctl_;
    };

    static constexpr int kCassette = 0, kPrinter = 1;
    static int unitIndex(const std::string& unit);  // -1 = not a serial unit

    void     setLatch(uint8_t v);
    void     refresh();
    uint64_t nextEdge() const;
    void     armLineClock();
    void     loadProm();
    uint8_t  vector() const;      // the RST that the encoder gives now
    bool     intRequest() const;  // the level on the 8080's INT pin

    uint8_t basePort() const { return (uint8_t)(base_ >> 8); }
    bool    onPort(uint8_t port) const { return (port & 0xF0) == basePort(); }
    // Latch bit D5 removes the memory, and only on a board with the pad H change (ref 8).
    bool memoryOn() const { return !(memDisable_ && (latch_ & 0x20)); }
    bool onMemory(uint16_t a) const { return memoryOn() && (a & 0xF000) == base_; }
    bool onRam(uint16_t a) const { return onMemory(a) && (a & 0x0C00) == kRamAt; }

    static constexpr uint16_t kRamAt   = 0x0C00;
    static constexpr int      kRamSize = 0x200;  // and again at E00: A9 is not decoded
    static constexpr int      kPromSize = 0xC00;
    static constexpr int      kSocketSize = 0x400;

    // ---- the jumpers (config; not serialized) ----
    uint16_t  base_       = 0x0000;          // pads J, R, S
    int       lineHz_     = 60;              // what pin 55 carries
    IrqJumper clockIrq_   = IrqJumper::Vi1;  // pad A, the factory jumper
    IrqJumper serialIrq_  = IrqJumper::Vi3;  // jumper K
    bool      memDisable_ = false;           // trace HH cut, pad H connected
    bool      phantom_    = false;           // a wire from pad J to pin 67

    struct Socket {
        uint16_t    at;
        std::string mount;
    };
    std::vector<Socket> sockets_;
    uint8_t             prom_[kPromSize];

    // ---- runtime state (travels in a snapshot) ----
    uint8_t ram_[kRamSize] = {};
    uint8_t latch_     = 0;      // port 4: D3-D0 rate, D4 device, D5 memory off
    bool    tick_      = false;  // the line clock's latch
    bool    stepArmed_ = false;
    uint8_t stepCount_ = 0;      // opcode fetches since port 0C, up to 2

    LineSelect* lines_ = nullptr;  // owned by u_
    Intel8251   u_{"serial"};
    HostTicker  ticker_;

    std::vector<std::string> log_;
    Clock::Handle            wake_ = Clock::kNone;
};

} // namespace altair
