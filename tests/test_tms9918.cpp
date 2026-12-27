#include "test.h"

#include "chips/tms9918.h"
#include "core/statefile.h"

#include <cmath>
#include <cstdint>
#include <initializer_list>

using namespace altair;

// The TMS9918/9918A VDP (chips/tms9918.h) through its MODE pin, with no board and no bus.
// Every expected value is from reference/TMS9918A Video Display Processor.md.

namespace {

using V = Tms9918::Variant;

struct Rig {
    Tms9918 c;
    Surface s{Tms9918::kWidth, Tms9918::kHeight, PixelFormat::Indexed8};
    explicit Rig(V v = V::Tms9918A) : c{v} {}

    void reg(int n, uint8_t v) {
        c.write(true, v);
        c.write(true, (uint8_t)(0x80 | n));
    }
    void regs(std::initializer_list<uint8_t> v) {
        int n = 0;
        for (uint8_t b : v) reg(n++, b);
    }
    void setWrite(uint16_t a) {
        c.write(true, (uint8_t)a);
        c.write(true, (uint8_t)(0x40 | (a >> 8)));
    }
    void setRead(uint16_t a) {
        c.write(true, (uint8_t)a);
        c.write(true, (uint8_t)(a >> 8));
    }
    void poke(uint16_t a, std::initializer_list<uint8_t> v) {
        setWrite(a);
        for (uint8_t b : v) c.write(false, b);
    }
    void fill(uint16_t a, int n, uint8_t v) {
        setWrite(a);
        while (n--) c.write(false, v);
    }
    uint8_t data() { return c.read(false); }
    uint8_t status() { return c.read(true); }

    // Paint, then look at pixels of the active area (x from its left edge in graphics modes).
    void paint() {
        s.clear(0xEE);  // a pixel that render() misses stands out
        c.render(s);
    }
    int raw(int x, int y) { return s.pixels()[(size_t)(y * s.width() + x)]; }
    int px(int x, int line) { return raw(Tms9918::kLeft + x, Tms9918::kTop + line); }
    int tx(int x, int line) { return raw(Tms9918::kTextLeft + x, Tms9918::kTop + line); }
    // Eight pixels as a pattern byte: 1 where the pixel is `color`.
    int row(int x, int line, int color) {
        int v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 1) | (px(x + i, line) == color);
        return v;
    }
};

// Graphics I from the Guide's example values, on a blue backdrop: names 1400H, colors 2000H,
// patterns 0800H, sprite attributes 1000H, sprite patterns 0000H. The sprite list is empty.
struct G1 : Rig {
    explicit G1(uint8_t r1 = 0xC0, V v = V::Tms9918A) : Rig(v) {
        regs({0x00, r1, 0x05, 0x80, 0x01, 0x20, 0x00, 0x04});
        poke(0x1000, {0xD0});
    }
    void sprite(int n, uint8_t y, uint8_t x, uint8_t name, uint8_t tag) {
        poke((uint16_t)(0x1000 + n * 4), {y, x, name, tag});
    }
    void end(int n) { poke((uint16_t)(0x1000 + n * 4), {0xD0}); }
    // One frame, and the status it leaves.
    uint8_t frame() {
        c.verticalBlank();
        return status();
    }
};

void hostSide() {
    SECTION("TMS9918 -- a register takes two setup bytes, the data first");
    {
        Rig r;
        r.c.write(true, 0xC3);
        CHECK(r.c.reg(1) == 0, "the first byte alone changes nothing");
        r.c.write(true, 0x81);
        CHECK(r.c.reg(1) == 0xC3, "the second byte writes C3H to R1 (EDA's example)");
        r.c.write(true, 0x5A);
        r.c.write(true, 0xFF);
        CHECK(r.c.reg(7) == 0x5A, "bits 6-3 of the second byte are don't care");
        for (int i = 0; i < 8; ++i) r.reg(i, 0xFF);
        const uint8_t want[8] = {0x03, 0xFB, 0x0F, 0xFF, 0x07, 0x7F, 0x07, 0xFF};
        bool ok = true;
        for (int i = 0; i < 8; ++i) ok = ok && r.c.reg(i) == want[i];
        CHECK(ok, "each register keeps only the bits it has");
    }

    SECTION("TMS9918 -- VRAM: low address byte first, 01 to write and 00 to read");
    {
        Rig r;
        r.reg(1, 0x80);
        r.c.write(true, 0x1C);
        r.c.write(true, 0x70);
        r.c.write(false, 0x5A);
        CHECK(r.c.vram(0x301C) == 0x5A, "5AH at 301CH (EDA's example)");
        CHECK(r.c.address() == 0x301D, "the address moved on");
        r.poke(0x0100, {1, 2, 3});
        r.setRead(0x0100);
        CHECK(r.c.address() == 0x0101, "a read address fetches the first byte at once");
        CHECK(r.data() == 1 && r.data() == 2 && r.data() == 3, "and the bytes come in order");
        CHECK(r.c.address() == 0x0104, "with the address one ahead of the processor");
    }

    SECTION("TMS9918 -- reads come from the buffer, not from the address");
    {
        Rig r;
        r.reg(1, 0x80);
        r.poke(0x0200, {0xAA, 0xBB, 0xCC});
        r.setRead(0x0200);
        r.setWrite(0x0201);
        CHECK(r.data() == 0xAA, "a write address leaves the buffer alone");
        CHECK(r.data() == 0xBB, "and the read after it fetched from the new address");
        r.setWrite(0x0300);
        r.c.write(false, 0x77);
        CHECK(r.data() == 0x77, "a data write lands in the buffer too");
    }

    SECTION("TMS9918 -- the address is 14 bits and wraps");
    {
        Rig r;
        r.reg(1, 0x80);
        r.poke(0x3FFF, {0x11, 0x22});
        CHECK(r.c.vram(0x3FFF) == 0x11 && r.c.vram(0x0000) == 0x22, "3FFFH is followed by 0000H");
        r.setRead(0x3FFF);
        CHECK(r.data() == 0x11 && r.data() == 0x22, "on a read as well");
    }

    SECTION("TMS9918 -- any other access puts the setup pair back to the first byte");
    {
        Rig r;
        r.reg(1, 0x80);
        r.c.write(true, 0x99);
        r.status();
        r.reg(7, 0x12);
        CHECK(r.c.reg(7) == 0x12, "a status read");
        r.c.write(true, 0x99);
        r.data();
        r.reg(7, 0x34);
        CHECK(r.c.reg(7) == 0x34, "a data read");
        r.c.write(true, 0x99);
        r.c.write(false, 0);
        r.reg(7, 0x56);
        CHECK(r.c.reg(7) == 0x56, "a data write");
    }

    SECTION("TMS9918 -- 4K addressing reaches the same RAM in another order");
    {
        Rig r;
        r.poke(0x0040, {0x40});
        r.poke(0x1000, {0x10});
        r.poke(0x2000, {0x20});
        r.setRead(0x0040);
        CHECK(r.data() == 0x40, "one setting is consistent with itself");
        r.reg(1, 0x80);
        CHECK(r.c.vram(0x0080) == 0x40, "address bit 6 went out as bit 7");
        CHECK(r.c.vram(0x0040) == 0x10, "bit 12 as bit 6");
        CHECK(r.c.vram(0x2000) == 0x20, "and bit 13 stays");
        r.reg(1, 0x00);
        bool seen[0x4000] = {};
        bool unique = true;
        r.reg(1, 0x80);
        for (int a = 0; a < 0x4000; ++a) r.poke((uint16_t)a, {(uint8_t)a});
        r.reg(1, 0x00);
        r.fill(0, 0x4000, 0xA5);
        r.reg(1, 0x80);
        for (int a = 0; a < 0x4000; ++a) {
            seen[a] = r.c.vram((uint16_t)a) == 0xA5;
            unique  = unique && seen[a];
        }
        CHECK(unique, "every byte of the 16K is reached once");
    }
}

void frameAndReset() {
    SECTION("TMS9918 -- F, IE and the INT pin");
    {
        Rig r;
        r.c.verticalBlank();
        CHECK(!r.c.irq(), "F without IE does not interrupt");
        CHECK(r.c.status() & Tms9918::kF, "but F is set, blank or not, so a program can poll");
        r.reg(1, 0x20);
        CHECK(r.c.irq(), "IE set while F = 1 raises INT at once");
        r.reg(1, 0x00);
        CHECK(!r.c.irq(), "and IE off drops it");
        r.reg(1, 0x20);
        CHECK(r.status() & Tms9918::kF, "the status read returns F");
        CHECK(!r.c.irq() && !(r.status() & Tms9918::kF), "and clears it, and INT with it");
    }

    SECTION("TMS9918 -- the frame rate is 342 x 262 pixel clocks");
    CHECK(std::fabs(Tms9918::kFrameHz - 59.9227) < 0.001, "59.92 Hz");
    CHECK(Tms9918::kWidth == 284 && Tms9918::kHeight == 243, "284 x 243 with the border");

    SECTION("TMS9918 -- reset clears R0, R1 and the flags, and keeps the rest");
    {
        G1 r(0xE0);
        r.reg(0, 0x02);
        r.sprite(0, 9, 0, 0, 1);
        r.end(1);
        r.c.verticalBlank();
        r.c.write(true, 0x55);
        r.c.clearDirty();
        r.c.reset();
        CHECK(r.c.reg(0) == 0 && r.c.reg(1) == 0 && r.c.status() == 0 && !r.c.irq(),
              "blank, interrupt off, flags clear");
        CHECK(r.c.reg(2) == 0x05 && r.c.reg(7) == 0x04, "R2-R7 stay");
        CHECK(r.c.dirty(), "the blank screen is owed");
        r.reg(7, 0x0E);
        CHECK(r.c.reg(7) == 0x0E, "and half a setup pair is forgotten");
    }

    SECTION("TMS9918 -- dirty: only a change is owed, and only drawing it pays");
    {
        G1 r;
        CHECK(r.c.dirty(), "a new chip owes a frame");
        r.c.clearDirty();
        r.reg(7, 0x04);
        r.poke(0x1000, {0xD0});
        r.status();
        r.setRead(0);
        r.data();
        CHECK(!r.c.dirty(), "the same values and reads change nothing");
        r.poke(0x1400, {1});
        CHECK(r.c.dirty() && r.c.dirty(), "a VRAM change does, and asking does not consume it");
        r.c.clearDirty();
        r.reg(7, 0x05);
        CHECK(r.c.dirty(), "so does a register");
        r.c.clearDirty();
        r.c.setVariant(V::Tms9918);
        CHECK(r.c.dirty(), "and another part in the socket");
    }
}

void patternModes() {
    SECTION("TMS9918 -- blank shows the backdrop everywhere");
    {
        G1 r(0x80);
        r.fill(0x2000, 32, 0xF1);
        r.paint();
        bool all = true;
        for (uint8_t p : r.s.pixels()) all = all && p == 4;
        CHECK(all, "every pixel is R7's low half");
    }

    SECTION("TMS9918 -- Graphics I");
    {
        G1 r;
        r.poke(0x1400 + 2 * 32 + 5, {0x43});                // row 2, column 5: name 43H
        r.poke(0x0800 + 0x43 * 8, {0xA5, 0, 0, 0, 0, 0, 0, 0x81});
        r.poke(0x2000 + (0x43 >> 3), {0xF6});               // white on dark red
        r.paint();
        CHECK(r.row(40, 16, 15) == 0xA5, "top row: bit 7 is the left pixel, 1 = color 1");
        CHECK(r.row(40, 16, 6) == 0x5A, "0 = color 0");
        CHECK(r.row(40, 23, 15) == 0x81, "row 7 of the pattern is line 23");
        CHECK(r.row(48, 16, 4) == 0xFF, "the next name has colors 0,0: the backdrop shows");
        CHECK(r.raw(12, 27) == 4 && r.raw(0, 0) == 4 && r.raw(283, 242) == 4, "and the border");
        r.poke(0x2000 + (0x43 >> 3), {0x06});
        r.paint();
        CHECK(r.row(40, 16, 4) == 0xA5, "color 1 = 0 is transparent");
    }

    SECTION("TMS9918 -- the active area is 256 x 192, 13 from the left and 27 from the top");
    {
        G1 r;
        r.fill(0x0800, 8, 0xFF);
        r.poke(0x2000, {0xF0});  // name 0, everywhere, white
        r.paint();
        CHECK(r.raw(13, 27) == 15 && r.raw(268, 218) == 15, "its corners");
        CHECK(r.raw(12, 27) == 4 && r.raw(13, 26) == 4, "border above and left");
        CHECK(r.raw(269, 218) == 4 && r.raw(268, 219) == 4, "border below and right");
    }

    SECTION("TMS9918 -- Graphics II: a pattern and a color byte for every line, in thirds");
    {
        Rig r;
        r.regs({0x02, 0xC2, 0x0E, 0xFF, 0x03, 0x76, 0x03, 0x0F});  // the Guide's values
        r.poke(0x3B00, {0xD0});
        r.poke(0x3800, {7});            // third 0
        r.poke(0x3800 + 8 * 32, {7});   // third 1
        r.poke(0x3800 + 16 * 32, {7});  // third 2
        r.poke(0x0000 + 7 * 8, {0xF0, 0x0F});
        r.poke(0x0800 + 7 * 8, {0xCC});
        r.poke(0x1000 + 7 * 8, {0x33});
        r.poke(0x2000 + 7 * 8, {0x21, 0x43});
        r.poke(0x2800 + 7 * 8, {0x65});
        r.poke(0x3000 + 7 * 8, {0x87});
        r.paint();
        CHECK(r.row(0, 0, 2) == 0xF0 && r.row(0, 0, 1) == 0x0F, "line 0: its own two colors");
        CHECK(r.row(0, 1, 4) == 0x0F && r.row(0, 1, 3) == 0xF0, "line 1: another two");
        CHECK(r.row(0, 64, 6) == 0xCC && r.row(0, 64, 5) == 0x33, "the middle third");
        CHECK(r.row(0, 128, 8) == 0x33 && r.row(0, 128, 7) == 0xCC, "the bottom third");

        r.reg(4, 0x02);  // bit 0 clear: the middle third uses the first patterns
        r.paint();
        CHECK(r.row(0, 64, 6) == 0xF0, "R4 bit 0 masks the middle third");
        CHECK(r.row(0, 128, 8) == 0x33, "and not the bottom");
        r.regs({0x02, 0xC2, 0x0E, 0x9F, 0x03});  // R3 bits 6-5 clear: colors of the first third
        r.paint();
        CHECK(r.row(0, 64, 2) == 0xCC && r.row(0, 128, 2) == 0x33, "R3 masks the color number");
    }

    SECTION("TMS9918 -- Graphics II with the tables the other way round: R3 = 7FH, R4 = 07H");
    {
        Rig r;
        r.regs({0x02, 0xC0, 0x0E, 0x7F, 0x07, 0x76, 0x03, 0x0F});
        r.poke(0x3B00, {0xD0});
        r.poke(0x3800, {1});
        r.poke(0x2000 + 8, {0x3C});
        r.poke(0x0000 + 8, {0x92});
        r.paint();
        CHECK(r.row(0, 0, 9) == 0x3C && r.row(0, 0, 2) == 0xC3, "patterns 2000H, colors 0000H");
    }

    SECTION("TMS9918 -- the original part has no Graphics II and ignores the bit");
    {
        G1 r(0xC0, V::Tms9918);
        r.reg(0, 0x02);
        r.poke(0x1400 + 8 * 32, {9});    // middle third
        r.poke(0x0800 + 9 * 8, {0x5A});
        r.poke(0x2000 + 1, {0xF1});
        r.paint();
        CHECK(r.row(0, 64, 15) == 0x5A, "M3 = 1 still shows Graphics I");
        r.c.setVariant(V::Tms9918A);
        r.paint();
        CHECK(r.row(0, 64, 15) != 0x5A, "and the 9918A, with the same registers, does not");
    }

    SECTION("TMS9918 -- Multicolor: the byte is two 4 x 4 squares");
    {
        G1 r(0xC8);
        r.poke(0x1400, {2});
        r.poke(0x1400 + 32, {2});
        r.poke(0x1400 + 3 * 32, {2});
        r.poke(0x1400 + 4 * 32, {2});
        r.poke(0x0800 + 2 * 8, {0x12, 0x35, 0x67, 0x89, 0xAB, 0xCD, 0xEF, 0x02});
        r.paint();
        CHECK(r.row(0, 0, 1) == 0xF0 && r.row(0, 0, 2) == 0x0F, "the high half is the left square");
        CHECK(r.row(0, 3, 1) == 0xF0 && r.row(0, 4, 3) == 0xF0 && r.row(0, 7, 5) == 0x0F,
              "four lines each");
        CHECK(r.row(0, 8, 6) == 0xF0 && r.row(0, 12, 9) == 0x0F, "name row 1 uses bytes 2 and 3");
        CHECK(r.row(0, 24, 14) == 0xF0, "name row 3 uses bytes 6 and 7");
        CHECK(r.row(0, 28, 4) == 0xF0 && r.row(0, 28, 2) == 0x0F, "a 0 half shows the backdrop");
        CHECK(r.row(0, 32, 1) == 0xF0, "name row 4 starts again at byte 0");
    }

    SECTION("TMS9918 -- Text: 40 columns of six pixels in the two colors of R7");
    {
        Rig r;
        r.regs({0x00, 0xD0, 0x02, 0x00, 0x00, 0x00, 0x00, 0xF5});  // the Guide's values
        r.poke(0x0800 + 40 + 39, {0x41});                          // row 1, column 39
        r.poke(0x41 * 8, {0x87, 0xFF});
        r.paint();
        const int x = 39 * 6;
        CHECK(r.tx(x, 8) == 15 && r.tx(x + 1, 8) == 5 && r.tx(x + 4, 8) == 5 && r.tx(x + 5, 8) == 15,
              "the top six bits are shown, bit 7 first");
        CHECK(r.tx(x + 5, 9) == 15 && r.tx(x + 6, 9) == 5, "bits 1 and 0 are not");
        CHECK(r.raw(258, 27 + 9) == 15 && r.raw(259, 27 + 9) == 5, "25 pixels of border at the right");
        r.fill(0x0000, 8, 0x80);
        r.paint();
        CHECK(r.raw(18, 27) == 5 && r.raw(19, 27) == 15, "and 19 at the left");
    }

    SECTION("TMS9918 -- the mode bits TI does not define");
    {
        Rig r;
        r.regs({0x02, 0xD0, 0x02, 0x00, 0x03, 0x00, 0x00, 0xF5});  // M1 + M3
        r.fill(0x1800, 8, 0);
        r.reg(2, 0x06);                                            // names at 1800H, all 0
        r.fill(0x0000, 8, 0x80);
        r.fill(0x0800, 8, 0x40);
        r.fill(0x1000, 8, 0x20);
        r.paint();
        CHECK(r.tx(0, 0) == 15 && r.tx(1, 64) == 15 && r.tx(2, 128) == 15 && r.tx(0, 64) == 5,
              "M1 + M3: Text with a pattern table for each third");
        r.regs({0x00, 0xD8});  // M1 + M2
        r.paint();
        CHECK(r.tx(0, 0) == 15 && r.tx(3, 100) == 15 && r.tx(4, 0) == 5 && r.tx(5, 191) == 5 &&
                  r.tx(6, 0) == 15,
              "M1 + M2: bars, four pixels on and two off");
        r.regs({0x02, 0xC8});  // M2 + M3
        r.poke(0x0000, {0x12});
        r.poke(0x0800, {0x34});
        r.poke(0x0000 + 0x80, {0xD0});
        r.paint();
        CHECK(r.px(0, 0) == 1 && r.px(0, 64) == 3, "M2 + M3: Multicolor with a table for each third");
    }
}

void sprites() {
    SECTION("TMS9918 -- a sprite's vertical position is one line late");
    {
        G1 r;
        r.poke(8, {0xC1, 0x3C});  // sprite pattern 1
        r.sprite(0, 0, 16, 1, 0x0F);
        r.end(1);
        r.paint();
        CHECK(r.row(16, 0, 15) == 0 && r.row(16, 1, 15) == 0xC1 && r.row(16, 2, 15) == 0x3C,
              "position 0 is line 1");
        r.sprite(0, 0xFF, 16, 1, 0x0F);
        r.paint();
        CHECK(r.row(16, 0, 15) == 0xC1, "FFH is line 0");
        r.sprite(0, 0xFE, 16, 1, 0x0F);
        r.paint();
        CHECK(r.row(16, 0, 15) == 0x3C, "FEH has its top line above the screen");
    }

    SECTION("TMS9918 -- 208 ends the list");
    {
        G1 r;
        r.fill(0, 8, 0xFF);
        r.sprite(0, 9, 0, 0, 15);
        r.sprite(1, 0xD0, 0, 0, 15);
        r.sprite(2, 9, 32, 0, 15);
        r.end(3);
        r.paint();
        CHECK(r.px(0, 10) == 15 && r.px(32, 10) == 4, "sprite 2 is after it and does not show");
        r.sprite(1, 0xD1, 0, 0, 15);
        r.paint();
        CHECK(r.px(32, 10) == 15, "209 is only a position below the screen");
    }

    SECTION("TMS9918 -- 16 x 16 sprites: four patterns, left half first, name in steps of 4");
    {
        G1 r(0xC2);
        r.fill(0, 64, 0);
        r.poke(32, {0x81});       // block 0: left, top
        r.poke(32 + 15, {0x42});  // left, bottom row
        r.poke(32 + 16, {0x24});  // right, top
        r.poke(32 + 31, {0x18});  // right, bottom row
        r.sprite(0, 9, 100, 7, 15);  // name 7 AND FCH = 4
        r.end(1);
        r.paint();
        CHECK(r.row(100, 10, 15) == 0x81 && r.row(108, 10, 15) == 0x24, "the top row");
        CHECK(r.row(100, 25, 15) == 0x42 && r.row(108, 25, 15) == 0x18, "the bottom row");
        CHECK(r.row(100, 26, 15) == 0, "and no more");
    }

    SECTION("TMS9918 -- MAG doubles both ways");
    {
        G1 r(0xC1);
        r.poke(0, {0xA0, 0x01, 0, 0, 0, 0, 0, 0x80});
        r.sprite(0, 9, 100, 0, 15);
        r.end(1);
        r.paint();
        CHECK(r.row(100, 10, 15) == 0xCC && r.row(100, 11, 15) == 0xCC, "each pixel is 2 x 2");
        CHECK(r.row(108, 12, 15) == 0x03, "the last pixel ends at 16");
        CHECK(r.row(100, 25, 15) == 0xC0 && r.row(100, 26, 15) == 0, "16 lines");
        r.reg(1, 0xC3);
        r.fill(0, 32, 0xFF);
        r.paint();
        CHECK(r.px(100, 10) == 15 && r.px(131, 41) == 15 && r.px(132, 41) == 4 && r.px(131, 42) == 4,
              "with SIZE it is 32 x 32");
    }

    SECTION("TMS9918 -- the sides clip, and early clock moves 32 to the left");
    {
        G1 r;
        r.fill(0, 8, 0xFF);
        r.sprite(0, 9, 252, 0, 15);
        r.sprite(1, 29, 28, 0, 0x8F);
        r.sprite(2, 49, 40, 0, 0x8F);
        r.end(3);
        r.paint();
        CHECK(r.px(251, 10) == 4 && r.px(252, 10) == 15 && r.px(255, 10) == 15, "right edge");
        CHECK(r.raw(269, 37) == 4 && r.px(0, 10) == 4 && r.px(0, 11) == 4, "no wrap, not in the border");
        CHECK(r.px(3, 30) == 15 && r.px(4, 30) == 4 && r.raw(12, 57) == 4, "28 - 32 = -4: half shows");
        CHECK(r.px(8, 50) == 15 && r.px(7, 50) == 4, "40 - 32 = 8");
    }

    SECTION("TMS9918 -- the lowest number is in front, and a transparent sprite hides nothing");
    {
        G1 r;
        r.fill(0, 8, 0xFF);
        r.sprite(0, 9, 0, 0, 0);
        r.sprite(1, 9, 0, 0, 8);
        r.sprite(2, 9, 4, 0, 9);
        r.end(3);
        r.paint();
        CHECK(r.px(0, 10) == 8 && r.px(7, 10) == 8 && r.px(8, 10) == 9, "1 over 2, through 0");
    }

    SECTION("TMS9918 -- four on a line; the fifth is hidden there and reported");
    {
        G1 r;
        r.fill(0, 8, 0xFF);
        for (int i = 0; i < 4; ++i) r.sprite(i, 9, (uint8_t)(i * 16), 0, 15);
        r.end(4);
        CHECK(r.frame() == (Tms9918::kF | 4), "four are fine; the field holds the last entry");
        r.sprite(4, 13, 64, 0, 15);
        r.sprite(5, 10, 80, 0, 15);
        r.end(6);
        r.paint();
        CHECK(r.px(64, 14) == 4 && r.px(64, 17) == 4, "hidden on the lines it shares");
        CHECK(r.px(64, 18) == 15, "and shown below them");
        CHECK(r.frame() == (Tms9918::kF | Tms9918::k5S | 5),
              "sprite 5 is the fifth on line 11, above sprite 4's first line");

        r.sprite(0, 9, 0, 0, 0);     // transparent
        r.sprite(1, 9, 0, 0, 0x8F);  // off the left side
        CHECK((r.frame() & 0x5F) == (Tms9918::k5S | 5), "both still take a place");
    }

    SECTION("TMS9918 -- 5S needs F clear, and keeps its number until it is read");
    {
        G1 r;
        r.fill(0, 8, 0xFF);
        r.end(0);
        r.c.verticalBlank();
        for (int i = 0; i < 5; ++i) r.sprite(i, 9, (uint8_t)(i * 16), 0, 15);
        r.end(5);
        r.c.verticalBlank();
        CHECK(!(r.c.status() & Tms9918::k5S), "F was never read: no 5S");
        r.status();
        r.c.verticalBlank();
        CHECK((r.c.status() & 0x5F) == (Tms9918::k5S | 4), "after a read, sprite 4 is reported");
        r.end(0);
        r.c.verticalBlank();
        CHECK((r.status() & 0x5F) == (Tms9918::k5S | 4), "and it stays until the read");
        CHECK(!(r.status() & Tms9918::k5S), "which clears it");
    }

    SECTION("TMS9918 -- coincidence is two 1 bits on one pixel");
    {
        G1 r;
        r.poke(0, {0xF0, 0, 0, 0, 0, 0, 0, 0});
        r.poke(8, {0x0F, 0, 0, 0, 0, 0, 0, 0});
        r.sprite(0, 9, 100, 0, 15);
        r.sprite(1, 9, 100, 1, 15);
        r.end(2);
        CHECK(!(r.frame() & Tms9918::kC), "boxes that overlap with no shared pixel do not count");
        r.sprite(1, 9, 99, 1, 15);
        CHECK(r.frame() & Tms9918::kC, "one pixel does");
        r.sprite(0, 9, 99, 1, 15);
        r.sprite(1, 9, 100, 0, 15);
        CHECK(r.frame() & Tms9918::kC, "in either order");
        CHECK(!(r.status() & Tms9918::kC), "and the read cleared it");
        r.sprite(0, 9, 99, 1, 0);
        r.sprite(1, 9, 100, 0, 0);
        CHECK(r.frame() & Tms9918::kC, "transparent sprites count");
        r.sprite(0, 9, 0, 0, 0x8F);
        r.sprite(1, 9, 0, 0, 0x8F);
        CHECK(r.frame() & Tms9918::kC, "and so do two off the side of the screen");
        r.sprite(0, 200, 0, 0, 15);
        r.sprite(1, 200, 0, 0, 15);
        CHECK(!(r.frame() & Tms9918::kC), "two below the last line are never scanned");
        r.sprite(0, 9, 0, 0, 15);
        r.end(1);
        r.sprite(2, 9, 0, 0, 15);
        CHECK(!(r.frame() & Tms9918::kC), "one after 208 is not processed");
    }

    SECTION("TMS9918 -- a sprite that the four-on-a-line rule removes cannot collide");
    {
        G1 r;
        r.poke(0, {0xFF, 0, 0, 0, 0, 0, 0, 0});
        for (int i = 0; i < 4; ++i) r.sprite(i, 9, (uint8_t)(i * 16), 0, 15);
        r.sprite(4, 9, 0, 0, 15);
        r.end(5);
        CHECK(!(r.frame() & Tms9918::kC), "the fifth lies on the first and C stays clear");
    }

    SECTION("TMS9918 -- no sprites in Text or on a blank screen");
    {
        G1 r;
        r.fill(0, 8, 0xFF);
        for (int i = 0; i < 5; ++i) r.sprite(i, 9, 0, 0, 15);
        r.end(5);
        r.reg(1, 0x80);
        CHECK(r.frame() == Tms9918::kF, "blank: only F");
        r.reg(1, 0xD0);
        CHECK(r.frame() == Tms9918::kF, "Text: only F");
        r.reg(7, 0x04);
        r.paint();
        CHECK(r.tx(0, 10) != 15, "and nothing is drawn");
        r.reg(1, 0xC0);
        CHECK((r.frame() & 0x60) == 0x60, "the same list in Graphics I sets both flags");
    }
}

void theRest() {
    SECTION("TMS9918 -- the palette is Table 2-3, through its own arithmetic");
    {
        // Y, R-Y, B-Y for colors 1-15.
        const double t[15][3] = {
            {0, .47, .47},     {.53, .07, .20}, {.67, .17, .27}, {.40, .40, 1.0}, {.53, .43, .93},
            {.47, .83, .30},   {.73, 0, .70},   {.53, .93, .27}, {.67, .93, .27}, {.73, .57, .07},
            {.80, .57, .17},   {.47, .13, .23}, {.53, .73, .67}, {.80, .47, .47}, {1.0, .47, .47}};
        const auto& p  = Tms9918::palette();
        bool        ok = p[0].r == 0 && p[0].g == 0 && p[0].b == 0;
        for (int i = 0; i < 15; ++i) {
            const double y = t[i][0], r = y + t[i][1] - .47, b = y + t[i][2] - .47;
            const double g = (y - .299 * r - .114 * b) / .587;
            auto within = [](double v, uint8_t c) {
                return std::fabs(std::fmin(1.0, std::fmax(0.0, v)) * 255 - c) <= 1.0;
            };
            const Color& c = p[(size_t)i + 1];
            ok = ok && within(r, c.r) && within(g, c.g) && within(b, c.b) && c.a == 255;
        }
        CHECK(ok, "all sixteen, within one step");
    }

    SECTION("TMS9918 -- a snapshot carries the registers, VRAM, buffer and half a setup pair");
    {
        G1 r(0xE0);
        r.poke(0x0123, {0x42, 0x43});
        r.setRead(0x0123);
        r.c.verticalBlank();
        r.c.write(true, 0x0E);
        StateWriter w;
        r.c.serialize(w);

        Rig         q;
        StateReader in(w.data());
        q.c.clearDirty();
        q.c.deserialize(in);
        CHECK(in.ok() && in.remaining() == 0, "it reads back whole");
        CHECK(q.c.dirty(), "and owes the host a frame");
        CHECK(q.c.irq() && q.c.reg(2) == 0x05, "the registers and F");
        q.c.write(true, 0x87);
        CHECK(q.c.reg(7) == 0x0E, "the second setup byte completes the pair");
        CHECK(q.data() == 0x42 && q.data() == 0x43, "the buffer and the address");
    }

    SECTION("TMS9918 -- render refuses a surface of another shape");
    {
        G1      r;
        Surface tiny(16, 16, PixelFormat::Indexed8);
        tiny.clear(7);
        r.c.render(tiny);
        CHECK(tiny.pixels()[0] == 7, "nothing is written");
    }
}

} // namespace

void test_tms9918() {
    hostSide();
    frameAndReset();
    patternModes();
    sprites();
    theRest();
}
