#pragma once
//
// North Star FPB-A -- a hardware floating point board for BCD arithmetic (1977). See
// reference/NorthStar FPB-A Manual.md and docs/boards/northstar-fpb.md. The arithmetic
// is in northstar-fpb-math.h; this file is the bus side.
//
// MEMORY-MAPPED, READS ONLY. The board uses the 16 bytes xFF0-xFFF, where the jumpers
// set x (A15-A12). A read of xFF2 is RESTART. A read of xFF1 is DATAIN: the status
// byte, then the result. Both are aliased in the block (see ALIASES below). The manual gives
// no write function, so writes are not decoded.
//
// THE OPERANDS ARE SNOOPED, NOT WRITTEN. After RESTART, every memory read that is not an
// opcode fetch (SM1) and not a DMA cycle (pHLDA) is the next byte: the command byte,
// then N bytes of the right operand, then N bytes of the left. The board does not drive
// those reads -- it takes the byte that some memory board drove. So an instruction's own
// operand bytes count (the immediate byte of MVI, the address bytes of LDA), and the
// manual's programs are written around that.
//
// A READ OF THE BOARD'S OWN BLOCK IS NOT AN OPERAND. This is the model's choice, and the
// schematic does not settle it: ARGS-AV has no address input (issue #1108).
//
// THE BUSY RESPONSE IS ONE BIT. An open-collector gate pulls DI7 low, and nothing drives
// the other seven lines (schematic, p. 24), so a busy DATAIN reads 7F. The eight drivers
// are on only when the operation is done.
//
// THE ANSWER IS READY AT ONCE. The first DATAIN read after the last left byte gives
// RD = 1. The real board takes some microseconds, and a guest polls DATAIN until RD = 1,
// so a guest written for the board sees the same bytes.
//
// THE PAGE DECODE IS NOT UNIFORM: 16 bytes of one page. The memory board decodes whole
// pages, so RAM must end at xF00, or it decodes the block too.
//
// ALIASES. The schematic (Rev 5 manual, Appendix C, p. 25) decodes A15-A4 only. Inside the
// block, A1 alone makes GO (RESTART) and A0 alone drives the busy/done response (DATAIN):
//   A1 A0 = 0 1   DATAIN    xFF1, xFF5, xFF9, xFFD
//   A1 A0 = 1 0   RESTART   xFF2, xFF6, xFFA, xFFE, and the board drives nothing
//   A1 A0 = 1 1   both: the read gives the response, and the board restarts
//   A1 A0 = 0 0   nothing, and the board drives nothing
// The manual's text gives xFF2 and xFF1 only. Every FPBASIC found reads EFFE and polls EFFD.
//
// NO RESET LINE. The manual's list of S-100 signals has no RESET* and no POC*, so a bus
// reset does not touch the board. Only a RESTART read, or power, starts it over.

#include "boards/northstar-fpb-math.h"
#include "core/board.h"

#include <cstdint>
#include <string>
#include <vector>

namespace altair {

class NorthStarFpb : public Board {
public:
    std::string type() const override { return "fpb"; }

    bool decodes(const BusCycle& c) const override;
    bool decodeIsPageUniform() const override { return false; }
    bool wantsSnoop() const override { return true; }
    uint8_t read(const BusCycle& c) override;
    void snoop(const BusCycle& c) override;
    // peek() stays false: a DATAIN read consumes a result byte.

    void power() override;

    // SNAPSHOT/RESTORE (DESIGN.md 13): where the operation is, the bytes taken, and the
    // result not yet read. The base address is config.
    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    std::vector<Property> properties() override;
    std::vector<std::string> statusLines() const override;
    std::vector<MapEntry> memMap() const override;

    // The three states of one operation.
    enum class Phase : uint8_t {
        Idle,    // after power, before the first RESTART
        Intake,  // RESTART seen: taking the command and the operands
        Done,    // the result is ready at DATAIN
    };
    Phase phase() const { return phase_; }

private:
    // Inside the block only: A1 is RESTART and A0 is DATAIN (ALIASES above).
    static bool isRestart(uint16_t addr) { return (addr & 0x2) != 0; }
    static bool isDatain(uint16_t addr) { return (addr & 0x1) != 0; }
    int need() const { return 1 + 2 * fpbBytes(cmd_); }  // command + right + left
    void take(uint8_t byte);

    static constexpr uint8_t kFpbBusy = 0x7F;  // DI7 low (RD = 0), DI6..DI0 floating high

    uint16_t base_  = 0xDFF0;  // jumpers 15..12 = G G H G, the standard setting
    Phase    phase_ = Phase::Idle;
    uint8_t  cmd_   = 0;       // the command byte of this operation
    int      taken_ = 0;       // bytes taken since RESTART, the command included
    FpbValue right_{}, left_{};
    FpbResult result_;
    int      out_ = 0;         // DATAIN reads since RD: 0 = status next, 1..N = result
};

} // namespace altair
