#include "chips/tms9918.h"

#include "core/statefile.h"

#include <algorithm>

namespace altair {

namespace {

// The bits each register has. The others are "don't care" on the part.
constexpr uint8_t kRegMask[8] = {0x03, 0xFB, 0x0F, 0xFF, 0x07, 0x7F, 0x07, 0xFF};

constexpr uint8_t kEndOfSprites = 0xD0;  // a vertical position of 208 ends the list

} // namespace

void Tms9918::setVariant(Variant v) {
    if (v == variant_) return;
    variant_ = v;
    dirty_   = true;
}

void Tms9918::reset() {
    reg_[0] = reg_[1] = 0;
    status_ = 0;
    second_ = false;
    dirty_  = true;
}

// ---------------------------------------------------------------------------
// The host side.
// ---------------------------------------------------------------------------

// Where VRAM address `a` is in the 16 KB. With R1 bit 7 clear the VDP drives the address
// pins for 4K RAMs: bit 12 goes out with the column, and bits 6-11 move up by one.
uint16_t Tms9918::phys(uint16_t a) const {
    a &= kAddrMask;
    if (reg_[1] & 0x80) return a;
    return (uint16_t)((a & 0x203F) | ((a & 0x1000) >> 6) | ((a & 0x0FC0) << 1));
}

void Tms9918::fetch() {
    buffer_ = vram_[phys(addr_)];
    addr_   = (uint16_t)((addr_ + 1) & kAddrMask);
}

void Tms9918::store(uint8_t v) {
    uint8_t& cell = vram_[phys(addr_)];
    if (cell != v) dirty_ = true;
    cell    = v;
    buffer_ = v;
    addr_   = (uint16_t)((addr_ + 1) & kAddrMask);
}

void Tms9918::setReg(int n, uint8_t v) {
    v &= kRegMask[n];
    if (reg_[n] == v) return;
    reg_[n] = v;
    dirty_  = true;
}

uint8_t Tms9918::read(bool mode) {
    second_ = false;
    if (mode) {
        uint8_t v = status_;
        status_ &= (uint8_t)~(kF | k5S | kC);
        return v;
    }
    uint8_t v = buffer_;
    fetch();
    return v;
}

void Tms9918::write(bool mode, uint8_t v) {
    if (!mode) {
        second_ = false;
        store(v);
        return;
    }
    if (!second_) {
        first_  = v;
        second_ = true;
        return;
    }
    second_ = false;
    if (v & 0x80) {
        setReg(v & 7, first_);
        return;
    }
    addr_ = (uint16_t)(((v & 0x3F) << 8) | first_);
    if (!(v & 0x40)) fetch();
}

// ---------------------------------------------------------------------------
// Sprites. Used twice: at vertical blank for the flags, and by render() for the picture.
// ---------------------------------------------------------------------------

int Tms9918::spriteCount() const {
    const uint16_t table = (uint16_t)(reg_[5] << 7);
    for (int i = 0; i < 32; ++i)
        if (vram((uint16_t)(table + i * 4)) == kEndOfSprites) return i;
    return 32;
}

Tms9918::SpriteLine Tms9918::spritesOnLine(int line, int count) const {
    SpriteLine     out;
    const uint16_t table  = (uint16_t)(reg_[5] << 7);
    const bool     big    = reg_[1] & 0x02;
    const int      mag    = reg_[1] & 0x01;
    const int      height = (big ? 16 : 8) << mag;

    for (int i = 0; i < count; ++i) {
        const uint16_t entry = (uint16_t)(table + i * 4);
        // One line late: position 0 is line 1, and FFH is line 0.
        int row = (line - vram(entry) - 1) & 0xFF;
        if (row >= height) continue;
        // A sprite takes one of the four places even if it is transparent or off the side.
        if (out.n == 4) {
            out.fifth = i;
            break;
        }
        row >>= mag;
        const uint8_t tag  = vram((uint16_t)(entry + 3));
        uint8_t       name = vram((uint16_t)(entry + 2));
        if (big) name &= 0xFC;
        const uint16_t pat  = (uint16_t)((reg_[6] << 11) + name * 8 + row);
        uint32_t       bits = (uint32_t)vram(pat) << 24;
        if (big) bits |= (uint32_t)vram((uint16_t)(pat + 16)) << 16;
        if (mag) {
            uint32_t wide = 0;
            for (int b = 0; b < 16; ++b)
                if (bits & (0x80000000u >> b)) wide |= 0xC0000000u >> (2 * b);
            bits = wide;
        }
        out.x[out.n]     = vram((uint16_t)(entry + 1)) - ((tag & 0x80) ? 32 : 0);
        out.bits[out.n]  = bits;
        out.color[out.n] = tag & 0x0F;
        ++out.n;
    }
    return out;
}

void Tms9918::verticalBlank() {
    if (spritesOn()) {
        const int count    = spriteCount();
        int       fifth    = -1;
        bool      overlap  = false;
        for (int line = 0; line < kActiveHeight; ++line) {
            const SpriteLine s = spritesOnLine(line, count);
            if (fifth < 0) fifth = s.fifth;  // the highest line with five wins
            // Any color counts, and so do pixels off the side of the screen.
            for (int i = 0; i < s.n && !overlap; ++i)
                for (int j = i + 1; j < s.n; ++j) {
                    const int d = s.x[j] - s.x[i];
                    if (d <= -32 || d >= 32) continue;
                    if (d >= 0 ? (s.bits[i] & (s.bits[j] >> d)) : ((s.bits[i] >> -d) & s.bits[j]))
                        overlap = true;
                }
        }
        if (overlap) status_ |= kC;
        // 5S is set only while F is clear, and it keeps the first number until it is read.
        // With no fifth sprite the field holds the last entry the VDP looked at.
        if (!(status_ & (kF | k5S))) {
            const int number = fifth >= 0 ? fifth : std::min(count, 31);
            status_ = (uint8_t)((status_ & ~0x1F) | number | (fifth >= 0 ? k5S : 0));
        }
    }
    status_ |= kF;
}

// ---------------------------------------------------------------------------
// The picture.
// ---------------------------------------------------------------------------

// The pattern byte's address in the 8-line modes. With M3, each third of the screen has its
// own 256 patterns, and the low two bits of R4 are a mask on the third.
uint16_t Tms9918::patternAddr(int line, uint8_t name) const {
    const int y = line & 7;
    if (!m3()) return (uint16_t)((reg_[4] << 11) + name * 8 + y);
    const int third = (line >> 6) & reg_[4] & 3;
    return (uint16_t)(((reg_[4] & 4) << 11) + (third << 11) + name * 8 + y);
}

// Graphics I, Graphics II and Multicolor: 32 names of 8 pixels. `out` has 256 pixels. Color 0
// is left as 0 here; the caller puts the backdrop in.
void Tms9918::patternLine(int line, uint8_t* out) const {
    const uint16_t names = (uint16_t)((reg_[2] << 10) + (line >> 3) * 32);
    for (int col = 0; col < 32; ++col) {
        const uint8_t name = vram((uint16_t)(names + col));
        uint8_t       dots, colors;
        if (m2()) {
            // The byte IS the two colors, for four lines. Each name row uses its own pair.
            const int pair = ((line >> 3) & 3) * 2 + ((line & 7) >> 2);
            colors = vram((uint16_t)(patternAddr(line & ~7, name) + pair));
            dots   = 0xF0;
        } else {
            dots = vram(patternAddr(line, name));
            if (m3()) {
                // R3 bit 7 is the table; bits 6-0 mask the top 7 of the 10-bit pattern number.
                const int n = (((line >> 6) << 8) | name) & (((reg_[3] & 0x7F) << 3) | 7);
                colors = vram((uint16_t)(((reg_[3] & 0x80) << 6) + n * 8 + (line & 7)));
            } else {
                colors = vram((uint16_t)((reg_[3] << 6) + (name >> 3)));
            }
        }
        for (int b = 0; b < 8; ++b)
            *out++ = (dots & (0x80 >> b)) ? (uint8_t)(colors >> 4) : (uint8_t)(colors & 0x0F);
    }
}

// Text: 40 names of 6 pixels, in the two colors of R7. `out` has 240 pixels.
void Tms9918::textLine(int line, uint8_t* out) const {
    const uint8_t  ink   = reg_[7] >> 4;
    const uint16_t names = (uint16_t)((reg_[2] << 10) + (line >> 3) * 40);
    for (int col = 0; col < 40; ++col) {
        // M1 with M2 is not a TI mode. The part shows bars, four pixels of six, from no table.
        const uint8_t dots =
            m2() ? 0xF0 : vram(patternAddr(line, vram((uint16_t)(names + col))));
        for (int b = 0; b < 6; ++b) *out++ = (dots & (0x80 >> b)) ? ink : 0;
    }
}

void Tms9918::spriteLine(int line, int count, uint8_t* out) const {
    const SpriteLine s = spritesOnLine(line, count);
    // Back to front, so the lowest number ends on top. A transparent sprite hides nothing.
    for (int i = s.n - 1; i >= 0; --i) {
        if (!s.color[i]) continue;
        for (int b = 0; b < 32; ++b) {
            const int x = s.x[i] + b;
            if (x >= 0 && x < kActiveWidth && (s.bits[i] & (0x80000000u >> b))) out[x] = s.color[i];
        }
    }
}

void Tms9918::render(Surface& s) const {
    if (s.format() != PixelFormat::Indexed8 || s.width() != kWidth || s.height() != kHeight) return;
    const uint8_t backdrop = reg_[7] & 0x0F;
    s.clear(backdrop);
    if (!displayOn()) return;

    const int  left  = m1() ? kTextLeft : kLeft;
    const int  width = m1() ? kTextWidth : kActiveWidth;
    const int  count = spritesOn() ? spriteCount() : 0;
    uint8_t*   px    = s.pixels().data();
    for (int line = 0; line < kActiveHeight; ++line) {
        uint8_t* out = px + (size_t)(kTop + line) * (size_t)s.pitch() + left;
        if (m1())
            textLine(line, out);
        else
            patternLine(line, out);
        for (int x = 0; x < width; ++x)
            if (!out[x]) out[x] = backdrop;
        if (count) spriteLine(line, count, out);
    }
}

// R = Y + (R-Y) - .47, B the same, and G from the NTSC luminance sum. Light red's red is
// over 1.0 and is clipped.
const std::array<Color, 16>& Tms9918::palette() {
    static const std::array<Color, 16> colors = {{
        {0x00, 0x00, 0x00},  // 0 transparent: black, when nothing is behind it
        {0x00, 0x00, 0x00},  // 1 black
        {0x21, 0xC8, 0x42},  // 2 medium green
        {0x5E, 0xDC, 0x78},  // 3 light green
        {0x54, 0x55, 0xED},  // 4 dark blue
        {0x7D, 0x76, 0xFC},  // 5 light blue
        {0xD4, 0x52, 0x4D},  // 6 dark red
        {0x42, 0xEC, 0xF5},  // 7 cyan
        {0xFC, 0x55, 0x54},  // 8 medium red
        {0xFF, 0x79, 0x78},  // 9 light red
        {0xD4, 0xC1, 0x54},  // A dark yellow
        {0xE6, 0xCE, 0x80},  // B light yellow
        {0x21, 0xB0, 0x3B},  // C dark green
        {0xC9, 0x5B, 0xBA},  // D magenta
        {0xCC, 0xCC, 0xCC},  // E gray
        {0xFF, 0xFF, 0xFF},  // F white
    }};
    return colors;
}

// ---------------------------------------------------------------------------
// SNAPSHOT / RESTORE.
// ---------------------------------------------------------------------------
void Tms9918::serialize(StateWriter& w) const {
    w.raw(vram_, sizeof vram_);
    w.raw(reg_, sizeof reg_);
    w.u8(status_);
    w.u16(addr_);
    w.u8(buffer_);
    w.u8(first_);
    w.boolean(second_);
}

void Tms9918::deserialize(StateReader& r) {
    r.raw(vram_, sizeof vram_);
    r.raw(reg_, sizeof reg_);
    for (int i = 0; i < 8; ++i) reg_[i] &= kRegMask[i];
    status_ = r.u8();
    addr_   = (uint16_t)(r.u16() & kAddrMask);
    buffer_ = r.u8();
    first_  = r.u8();
    second_ = r.boolean();
    dirty_  = true;
}

} // namespace altair
