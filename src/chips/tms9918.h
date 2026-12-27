#pragma once
//
// Texas Instruments TMS9918 / TMS9918A -- the Video Display Processor (VDP). A CHIP, NOT A
// CARD (DESIGN.md 7.8). The EDA Color Video & Sound Generator carries one; the next board
// with a VDP gets it for free. Modeled from TI's data manual
// (reference/TMS9918A Video Display Processor.md), NOT from any one program that drives it.
//
// It knows nothing about S-100 and nothing about ports. The board decodes two locations and
// forwards each access with the MODE pin: 0 = VRAM data, 1 = setup bytes and status.
//
// ---------------------------------------------------------------------------
// THE HOST SIDE
//
//   MODE   write                                  read
//    0     VRAM data, then address + 1            the read buffer, then the next byte is fetched
//    1     setup byte: the low byte first, then   the status register; clears F, 5S and C
//          1xxxxrrr  register r := first byte
//          01aaaaaa  address, to WRITE VRAM
//          00aaaaaa  address, to READ VRAM (fetches the first byte at once)
//
//   - Any access except the first setup byte returns the pair to "first byte". An interrupt
//     routine that reads the status between the two bytes of a pair breaks the pair.
//   - A data write also lands in the read buffer.
//   - R1 bit 7 selects the order in which address bits reach the RAM. The chip here always
//     has 16 KB; with the bit clear (4 KB) the same 16 KB is reached in another order, so
//     bytes written in one setting are elsewhere in the other. A program sets R1 first.
//
// THE FRAME
//
//   The board owns time. It calls verticalBlank() once per frame, kFrameHz times a second,
//   at the end of the last active line. That is the ONE moment the sprite flags are worked
//   out, from the registers and VRAM as they are then, whether or not a picture is drawn: a
//   game that polls the coincidence flag must work with no window. A change in the middle of
//   a frame is therefore not seen as a split screen.
//
// THE PICTURE
//
//   render() paints Indexed8 pixels, 0-15, TI's own color codes, for palette(). Index 0 is
//   black: it is what shows when every plane is transparent. The size is the visible raster
//   with its border, and is the same in every mode.
//
// WHERE TI IS SILENT (each is marked in the reference file)
//
//   - What the TMS9918 does with the Graphics II bit: it is ignored here.
//   - The mode-bit combinations TI does not define follow Sean Young's tests of real parts.
//   - External video (R0 bit 0): the bit is stored and there is no such input.
//   - The access time limits: no access is ever too fast.
// ---------------------------------------------------------------------------

#include "host/display.h"  // Surface, Color

#include <array>
#include <cstdint>

namespace altair {

class StateWriter;  // core/statefile.h -- SNAPSHOT/RESTORE
class StateReader;

class Tms9918 {
public:
    // The "A" added Graphics II and is otherwise a plug-in replacement.
    enum class Variant { Tms9918, Tms9918A };

    // Raster: 342 pixel clocks x 262 lines, a pixel clock of crystal / 2.
    static constexpr double kCrystalHz = 10738635.0;
    static constexpr double kFrameHz   = kCrystalHz / 2 / (342.0 * 262.0);  // 59.92

    static constexpr int kActiveWidth  = 256;
    static constexpr int kActiveHeight = 192;
    static constexpr int kTextWidth    = 240;
    static constexpr int kLeft         = 13;  // borders, data manual Table 3-3
    static constexpr int kRight        = 15;
    static constexpr int kTextLeft     = 19;
    static constexpr int kTop          = 27;
    static constexpr int kBottom       = 24;
    static constexpr int kWidth        = kLeft + kActiveWidth + kRight;    // 284
    static constexpr int kHeight       = kTop + kActiveHeight + kBottom;   // 243

    // Status register bits.
    static constexpr uint8_t kF  = 0x80;  // frame: the interrupt flag
    static constexpr uint8_t k5S = 0x40;  // five sprites on a line; bits 4-0 = the fifth
    static constexpr uint8_t kC  = 0x20;  // two sprites overlap

    explicit Tms9918(Variant v = Variant::Tms9918A) : variant_(v) {}

    // Which part is in the socket. Registers and VRAM are kept.
    void    setVariant(Variant v);
    Variant variant() const { return variant_; }

    // ---- THE HOST SIDE. `mode` is the MODE pin. ----
    uint8_t read(bool mode);
    void    write(bool mode, uint8_t v);

    // The RESET pin: R0 = R1 = 0 (display blank, interrupt off) and the status cleared. TI
    // gives no state for the rest, so R2-R7, the address and VRAM are kept. A board that
    // loses power makes a new chip.
    void reset();

    // The INT pin, in true sense: F and R1 bit 5. A level, not a pulse.
    bool irq() const { return (status_ & kF) && (reg_[1] & 0x20); }

    // ---- THE VIDEO SIDE ----

    // The end of the last active line: work out the sprite flags, then set F.
    void verticalBlank();

    // Paint the whole picture. `s` must be Indexed8, kWidth x kHeight.
    void render(Surface& s) const;

    // The 16 colors, calculated from the data manual's Table 2-3.
    static const std::array<Color, 16>& palette();

    // Could the picture differ from the last one? The question does not consume the answer:
    // a frame the host refuses is still owed. clearDirty() is for a frame that was drawn.
    bool dirty() const { return dirty_; }
    void clearDirty() { dirty_ = false; }

    // ---- For tests and SHOW: no side effects ----
    uint8_t  reg(int n) const { return reg_[n & 7]; }
    uint8_t  status() const { return status_; }
    uint16_t address() const { return addr_; }
    uint8_t  vram(uint16_t a) const { return vram_[phys(a)]; }

    // SNAPSHOT/RESTORE (DESIGN.md 13). The variant is the board's property, not state.
    void serialize(StateWriter& w) const;
    void deserialize(StateReader& r);

private:
    static constexpr uint16_t kAddrMask = 0x3FFF;

    // The sprites on one line: up to four that show, and the fifth if there is one.
    struct SpriteLine {
        int      n = 0;
        int      fifth = -1;
        int      x[4] = {};      // left edge, -32..255
        uint32_t bits[4] = {};   // the row's pixels, bit 31 = the left edge
        uint8_t  color[4] = {};
    };

    bool m1() const { return reg_[1] & 0x10; }                                       // Text
    bool m2() const { return reg_[1] & 0x08; }                                       // Multicolor
    bool m3() const { return variant_ == Variant::Tms9918A && (reg_[0] & 0x02); }    // Graphics II
    bool displayOn() const { return reg_[1] & 0x40; }
    bool spritesOn() const { return displayOn() && !m1(); }

    uint16_t   phys(uint16_t a) const;
    void       store(uint8_t v);
    void       fetch();
    void       setReg(int n, uint8_t v);
    uint16_t   patternAddr(int line, uint8_t name) const;
    int        spriteCount() const;   // entries before the D0H that ends the list
    SpriteLine spritesOnLine(int line, int count) const;
    void       patternLine(int line, uint8_t* out) const;
    void       textLine(int line, uint8_t* out) const;
    void       spriteLine(int line, int count, uint8_t* out) const;

    Variant  variant_;
    uint8_t  vram_[0x4000] = {};
    uint8_t  reg_[8] = {};
    uint8_t  status_ = 0;
    uint16_t addr_ = 0;
    uint8_t  buffer_ = 0;       // the read-ahead byte
    uint8_t  first_ = 0;        // the first setup byte, held for the second
    bool     second_ = false;   // the next setup byte is the second
    bool     dirty_ = true;     // a new chip owes the host one frame
};

} // namespace altair
