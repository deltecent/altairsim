#pragma once
//
// PolyMorphic Systems Video Terminal Interface (VTI) -- the screen and the keyboard port
// of a POLY 88 or a System 88, on one S-100 board. 16 lines of 64 characters, scanned out
// of 1K of memory-mapped RAM. See reference/PolyMorphic Systems Video Terminal Interface.md.
//
//   MEMORY   -- 1K of RAM at `base` (default F800), read and write, on any 1K boundary. No
//               wait states, and it does not look at PHANTOM*.
//   I/O      -- THE SAME SIX SWITCHES SELECT THE PORTS. An 8080 puts the port number on
//               A15-A8 too, and the one comparator sees it there: port bits 7-2 must match
//               A15-A10 of the RAM. So there is no `port` property. A RAM at F800 has its
//               keyboard at F8, and one at 8800 has it at 88. Bit 1 is not decoded, so each
//               port appears twice. The decode needs sINP, so an OUT reaches nothing.
//                 bit 0 = 0  data: the 8212 latch, all eight bits. The read clears the request.
//                 bit 0 = 1  status: bit 0 = 0 when a key waits. The read clears nothing.
//   INTERRUPT -- the 8212's request is a level on the line that JMP2 selects (VI2 from the
//               factory) until the data read. The board supplies no vector.
//   KEYBOARD -- the `keyboard` unit, a ByteStream latched in pump().
//   DISPLAY  -- the board paints a Surface in pump() and present()s it, only when a byte
//               that shows has changed. 640x480: 240 sweeps, each drawn twice for the shape
//               of a 4:3 tube. There is no hardware cursor.
//
// This is board 1.2 and later, with the status port. Nothing the guest can read follows the
// raster, so the board keeps no vertical counter.

#include "core/board.h"
#include "host/stream.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace altair {

class Display;  // host/display.h -- injected; the board never learns it is SDL

// Turning an endpoint string into a stream is the monitor's job, not the board's
// (DESIGN.md 7.7). Declared identically to the chip headers'.
using EndpointResolver =
    std::function<std::unique_ptr<ByteStream>(const std::string&, std::string&)>;

class VtiBoard : public Board {
public:
    VtiBoard();

    std::string type() const override { return "polyvti"; }

    bool    decodes(const BusCycle& c) const override;
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;
    bool    peek(uint16_t addr, uint8_t& out) const override;

    bool    assertsInt() const override { return irq_ == IrqJumper::Int && kbHave_; }
    uint8_t assertsVi() const override { return kbHave_ ? viBit(irq_) : 0; }

    void reset(Reset r) override;
    void power() override;
    void pump() override;

    // SNAPSHOT/RESTORE (DESIGN.md 13). The video RAM and the 8212 travel. Restore marks the
    // screen dirty, so the restored picture reaches the host.
    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    std::vector<Property> properties() override;
    std::vector<Property> boardUnitProperties(const std::string& unit) override;
    std::vector<UnitDef>  units() const override;
    std::vector<MapEntry> memMap() const override;
    std::vector<MapEntry> ioMap() const override;

    // A keystroke arriving is live traffic, so the idle policy stands the machine back up
    // for it (Board::rxBytes).
    uint64_t rxBytes() const override { return kbRx_; }
    // The guest found no byte on a status read (Board::emptyPolls, #948).
    uint64_t emptyPolls() const override { return kbEmptyPolls_; }

    bool connect(const std::string& unit, const std::string& endpoint,
                 std::string& err) override;
    bool disconnect(const std::string& unit, std::string& err) override;
    ByteStream* unitStream(const std::string& unit) override {
        return unit == "keyboard" ? kb_.get() : nullptr;
    }

    // The host video service, wired once in main.cpp / tests/main.cpp. Borrowed; the root
    // owns it.
    static void setDisplay(Display* d);

    // The monitor resolves an endpoint string to a stream. Installed in main.cpp and
    // tests/main.cpp.
    static void setResolver(EndpointResolver r);

    // ---- For tests, without a window. ----
    uint8_t vram(uint16_t off) const { return off < kBytes ? vram_[off] : 0xFF; }

private:
    static constexpr uint16_t kBytes = 1024;
    static constexpr int      kCols = 64, kRows = 16;  // every byte is a cell

    void    fillRam();         // new video RAM, per the `fill` policy
    void    latchKeyboard();   // take one byte off the line, from pump() only
    void    render();          // paint the screen into the injected Display
    uint8_t statusByte() const { return kbHave_ ? 0xFE : 0xFF; }
    uint8_t basePort() const { return (uint8_t)(base_ >> 8); }

    uint8_t  vram_[kBytes];
    uint16_t base_ = 0xF800;  // the POLY 88's address

    IrqJumper irq_ = IrqJumper::Vi2;  // JMP2, as the factory set it

    // JMP4. At 32 the second half of each line is dark. A line is still 64 bytes.
    int shownCols_ = 64;

    // Video RAM at power-on. Real RAM is not zeroed, and on this board 00 is a bright cell.
    enum class Fill : uint8_t { Zero, Random };
    Fill     fill_ = Fill::Random;
    uint64_t seed_ = 1;

    int  videoWidth_ = 0;  // host window width in px, 0 = auto (~half the screen)
    bool dirty_ = true;    // true at the start: a fresh board owes the host one frame

    // ---- IC41, the 8212 ----
    std::unique_ptr<ByteStream> kb_;  // never null -- a NullStream stands in
    uint8_t  kbData_ = 0;
    bool     kbHave_ = false;    // the service-request flip-flop
    uint64_t kbRx_   = 0;        // keystrokes latched for the guest -- the idle-traffic signal
    uint64_t kbEmptyPolls_ = 0;  // status reads that found no key (emptyPolls)
};

} // namespace altair
