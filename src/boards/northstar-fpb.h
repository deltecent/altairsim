#pragma once
//
// North Star FPB-A -- a hardware floating point board for BCD arithmetic (1977). See
// reference/NorthStar FPB-A Manual.md and docs/boards/northstar-fpb.md. The arithmetic
// is in northstar-fpb-math.h; this file is the bus side.
//
// MEMORY-MAPPED, READS ONLY. The board owns the 16 bytes xFF0-xFFF, where the jumpers
// set x (A15-A12). A read of xFF2 is RESTART. A read of xFF1 is DATAIN: the status
// byte, then the result. The manual gives no write function, so writes are not decoded.
//
// THE OPERANDS ARE SNOOPED, NOT WRITTEN. After RESTART, every memory read that is not an
// opcode fetch (SM1) and not a DMA cycle (pHLDA) is the next byte: the command byte,
// then N bytes of the right operand, then N bytes of the left. The board does not drive
// those reads -- it takes the byte that some memory board drove. So an instruction's own
// operand bytes count (the immediate byte of MVI, the address bytes of LDA), and the
// manual's programs are written around that.
//
// A READ OF THE BOARD'S OWN BLOCK IS NOT AN OPERAND. The board drives those reads.
//
// THE ANSWER IS READY AT ONCE. The first DATAIN read after the last left byte gives
// RD = 1. The real board takes some microseconds, and a guest polls DATAIN until RD = 1,
// so a guest written for the board sees the same bytes.
//
// THE PAGE DECODE IS NOT UNIFORM: 16 bytes of one page. The memory board decodes whole
// pages, so RAM must end at xF00, or it decodes the block too.
//
// TWO DECODES. `decode = fpb-a` is the board in the manual: RESTART at xFF2, DATAIN at xFF1.
// `decode = horizon` is RESTART at xFFE, DATAIN at xFFD. That is the board every NS DOS
// FPBASIC expects, at EFF0, in the MDS/FPB/PROM area above E800 of a 56K Horizon. No
// manual for that board has been found. North Star BASIC 5 (p. 15) tells an owner with
// other FPB addresses to consult the factory, and the disks are the evidence.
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
    // result not yet read. The base address and the decode are config.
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
    uint16_t restartAddr() const { return (uint16_t)(base_ + (horizon_ ? 0xE : 0x2)); }
    uint16_t datainAddr() const { return (uint16_t)(base_ + (horizon_ ? 0xD : 0x1)); }
    int need() const { return 1 + 2 * fpbBytes(cmd_); }  // command + right + left
    void take(uint8_t byte);

    uint16_t base_  = 0xDFF0;  // jumpers 15..12 = G G H G, the standard setting
    bool     horizon_ = false; // decode = horizon: RESTART +E, DATAIN +D
    Phase    phase_ = Phase::Idle;
    uint8_t  cmd_   = 0;       // the command byte of this operation
    int      taken_ = 0;       // bytes taken since RESTART, the command included
    FpbValue right_{}, left_{};
    FpbResult result_;
    int      out_ = 0;         // DATAIN reads since RD: 0 = status next, 1..N = result
};

} // namespace altair
