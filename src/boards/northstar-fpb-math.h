#pragma once
//
// The arithmetic of the North Star FPB-A floating point board, with no bus in it.
// reference/NorthStar FPB-A Manual.md: the value format is §4.3, the four routines are §7.
//
// A VALUE IS IN BUS ORDER, the order the bytes cross the bus: byte 0 is the sign (bit 7)
// and the excess-64 decimal exponent (bits 6-0), then P/2 bytes of packed BCD with the
// LEAST significant digit pair first. The value is 0.Dp...D1 x 10^(EXP-64). A first byte
// with EXP = 0 is zero.
//
// THE BOARD IS DIGIT-SERIAL BCD, and these routines follow the manual's steps, not a
// float. The registers are P + 2 digits wide: one overflow digit above the fraction and
// one rounding digit below it. Rounding is half up on that one digit, and nothing below
// it is kept. Here each register is a 64-bit integer that holds those P + 2 digits, which
// gives the same digits the hardware loop does.
//
// THE MANUAL LEAVES SOME THINGS OPEN, and each choice here is listed in
// docs/boards/northstar-fpb.md:
//   - OPER 0 and 5-F are not defined. They return zero with no error flag, so the
//     manual's own power-on dummy operation (OPER 0) is harmless.
//   - An odd PREC uses PREC - 1 digits. PREC 0 has no fraction, and returns zero.
//   - Zero is any first byte with EXP = 0, whatever the sign bit.
//   - Multiply: the manual's step 3 ("if the overflow digit is zero, shift left one
//     digit") reads correctly only if the last multiplier digit is added and not shifted
//     out. That is the reading here, so a small product still has its rounding digit.

#include <array>
#include <cstdint>

namespace altair {

// The status byte (§4.2). RD is set by the board; the error bits come from fpbOperate().
constexpr uint8_t kFpbReady     = 0x80;
constexpr uint8_t kFpbOverflow  = 0x08;
constexpr uint8_t kFpbUnderflow = 0x04;
constexpr uint8_t kFpbDivZero   = 0x02;

// The OPER codes (§4.1).
constexpr uint8_t kFpbAdd = 1, kFpbSub = 2, kFpbMul = 3, kFpbDiv = 4;

// The most bytes in one value: 14 digits, so 1 + 7.
constexpr int kFpbMaxBytes = 8;

using FpbValue = std::array<uint8_t, kFpbMaxBytes>;  // bytes past N are zero

// Digits of precision for a command byte: the high nibble, rounded down to even.
int fpbDigits(uint8_t command);

// Bytes in each operand and in the result for a command byte: N = 1 + P/2.
int fpbBytes(uint8_t command);

struct FpbResult {
    FpbValue value{};   // N bytes, bus order
    uint8_t  flags = 0; // kFpbOverflow, kFpbUnderflow, kFpbDivZero; never kFpbReady
};

// Do the operation in the command's low nibble: result = left OP right.
FpbResult fpbOperate(uint8_t command, const FpbValue& left, const FpbValue& right);

} // namespace altair
