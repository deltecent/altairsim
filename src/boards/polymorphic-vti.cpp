#include "boards/polymorphic-vti.h"
#include "boards/polymorphic-vti-font.h"

#include "core/statefile.h"
#include "host/display.h"
#include "host/endpoint.h"

#include <cstring>
#include <random>

namespace altair {
namespace {

// The injected host video service (setDisplay), borrowed. Null on the bench and in a
// headless build with nothing wired.
Display* g_display = nullptr;

// The injected endpoint resolver (setResolver), borrowed.
EndpointResolver g_resolver;

// The cell, from reference §4: 10 dots by 15 sweeps. A character has three dark dots and
// then the ROM's seven. A graphics cell is 2 x 3 blocks, with no gap to the next cell.
constexpr int kCellW     = 10;
constexpr int kCellH     = 15;
constexpr int kDarkDots  = kCellW - vtifont::kCols;
constexpr int kBlockDots = 5;  // a block is 5 dots wide and 5 sweeps high

// Each sweep is drawn twice. 240 sweeps of 640 dots would be a wide, flat picture, and the
// tube showed them 4:3.
constexpr int kLinesPerSweep = 2;

// Index 0 = dark, 1 = bright. The board sends one video signal and the monitor gave it a
// color. The manuals name none, so this is the VDM-1's green.
constexpr Color kPalette[2] = {{0x00, 0x00, 0x00, 0xFF}, {0x33, 0xFF, 0x66, 0xFF}};

// One sweep of a cell: ten dots, bit 9 at the left, 1 = bright.
uint16_t cellRow(uint8_t code, int sweep) {
    if (code & 0x80) return vtifont::glyphRow(code, sweep);

    // Bits 5, 4, 3 are the left column from the top down, and 2, 1, 0 the right one. A 0
    // BIT IS BRIGHT. Bit 6 has no effect.
    const int block = sweep / kBlockDots;
    uint16_t  dots  = 0;
    if (!(code & (0x20 >> block))) dots |= 0x3E0;
    if (!(code & (0x04 >> block))) dots |= 0x01F;
    return dots;
}
static_assert(kDarkDots == 3 && kCellW == 2 * kBlockDots && kCellH == 3 * kBlockDots);

} // namespace

void VtiBoard::setDisplay(Display* d) { g_display = d; }
void VtiBoard::setResolver(EndpointResolver r) { g_resolver = std::move(r); }

VtiBoard::VtiBoard() : kb_(std::make_unique<NullStream>()) { fillRam(); }

// The same policy, and the same wording, as MemoryBoard's `fill`/`seed`.
void VtiBoard::fillRam() {
    std::mt19937_64 rng(seed_ ^ 0x9E3779B97F4A7C15ULL);
    for (auto& b : vram_) b = (fill_ == Fill::Zero) ? 0x00 : (uint8_t)(rng() & 0xFF);
}

// ---------------------------------------------------------------------------
// Bus: the 1K of RAM, and the four input ports that the same switches select. No IoWrite:
// the port decode needs sINP (reference §2), so an OUT reaches nothing on this board.
// ---------------------------------------------------------------------------
bool VtiBoard::decodes(const BusCycle& c) const {
    if (!enabled_) return false;
    switch (c.type) {
        case Cycle::MemRead:
        case Cycle::MemWrite:
            return (c.addr & 0xFC00) == base_;
        case Cycle::IoRead:
            return (c.port() & 0xFC) == basePort();
        default:
            return false;
    }
}

uint8_t VtiBoard::read(const BusCycle& c) {
    if (c.type == Cycle::MemRead) return vram_[c.addr & (kBytes - 1)];

    if (c.port() & 1) {
        // A guest waiting for a key polls here. With no key latched it is waiting
        // (Board::emptyPolls, #948); the line hears of it too, for the console's own count
        // (#861). The key still comes in through pump(): this only asks.
        if (!kbHave_) {
            ++kbEmptyPolls_;
            kb_->readable();
        }
        return statusByte();
    }

    // The data read selects the 8212, and that is the only thing that clears its request.
    // The latch keeps its byte.
    kbHave_ = false;
    intChanged();
    return kbData_;
}

void VtiBoard::write(const BusCycle& c) {
    if (c.type != Cycle::MemWrite) return;
    // Only a byte that changes a cell on the screen owes the host a frame.
    const uint16_t off = (uint16_t)(c.addr & (kBytes - 1));
    if (off % kCols < shownCols_ && vram_[off] != c.data) dirty_ = true;
    vram_[off] = c.data;
}

bool VtiBoard::peek(uint16_t addr, uint8_t& out) const {
    if ((addr & 0xFC00) != base_) return false;
    out = vram_[addr & (kBytes - 1)];
    return true;
}

// ---------------------------------------------------------------------------
// Lifecycle.
// ---------------------------------------------------------------------------
void VtiBoard::power() {
    fillRam();
    kbRx_  = 0;
    dirty_ = true;  // the new RAM shows
}

// POC* is the only reset wire on the board: it clears the 8212 and its request. RESET* goes
// nowhere, and neither one reaches the video RAM.
void VtiBoard::reset(Reset r) {
    if (r != Reset::PowerOn) return;
    kbData_ = 0;
    kbHave_ = false;
    intChanged();
}

// ---------------------------------------------------------------------------
// The host turn. Once per time slice, on the main thread -- never inside a bus cycle.
// ---------------------------------------------------------------------------
//
// The keyboard comes first: neither of the two gates below may hold back a key. Neither
// gate clears `dirty_`, so a deferred change is still owed.
void VtiBoard::pump() {
    kb_->pump();
    latchKeyboard();

    if (!g_display) return;
    if (!dirty_) return;
    if (!g_display->wantsFrame()) return;
    render();
}

// The whole picture, every frame: a Surface's contents are undefined on entry.
void VtiBoard::render() {
    const int w = kCols * kCellW;
    const int h = kRows * kCellH * kLinesPerSweep;  // 640 x 480
    // `this` keys this board's own window (issue #234); id titles it; videoWidth_ sizes it.
    Surface* s = g_display->acquire(this, id, w, h, PixelFormat::Indexed8, videoWidth_);
    if (!s) return;
    g_display->setPalette(this, kPalette);

    uint8_t* px = s->pixels().data();
    for (int row = 0; row < kRows; ++row) {
        const uint8_t* text = vram_ + row * kCols;
        for (int sweep = 0; sweep < kCellH; ++sweep) {
            uint8_t* line = px + (size_t)(row * kCellH + sweep) * kLinesPerSweep * w;
            uint8_t* p    = line;
            for (int col = 0; col < kCols; ++col) {
                const uint16_t dots = col < shownCols_ ? cellRow(text[col], sweep) : 0;
                for (int x = kCellW - 1; x >= 0; --x) *p++ = (dots >> x) & 1;
            }
            std::memcpy(line + w, line, (size_t)w);
        }
    }

    dirty_ = false;
    g_display->present(this, s);
}

// The real latch takes a new key over an old one. Here the line holds the byte back until
// the request is clear, so text the host sends ahead of the guest is not lost (DESIGN.md 7.1).
void VtiBoard::latchKeyboard() {
    if (kbHave_) return;
    if (!kb_->readable()) return;
    uint8_t b = 0;
    if (kb_->read(&b, 1) != 1) return;
    kbData_ = b;  // all eight bits: the board does not mask bit 7
    kbHave_ = true;
    ++kbRx_;
    intChanged();
}

// ---------------------------------------------------------------------------
// SNAPSHOT / RESTORE.
// ---------------------------------------------------------------------------
void VtiBoard::serialize(StateWriter& w) const {
    Board::serialize(w);
    w.raw(vram_, kBytes);
    w.u8(kbData_);
    w.u8(kbHave_ ? 1 : 0);
    w.u64(kbRx_);
}

void VtiBoard::deserialize(StateReader& r) {
    Board::deserialize(r);
    r.raw(vram_, kBytes);
    kbData_ = r.u8();
    kbHave_ = r.u8() != 0;
    kbRx_   = r.u64();
    dirty_  = true;  // the restored screen owes the host a full redraw
}

// ---------------------------------------------------------------------------
// Host connect / units.
// ---------------------------------------------------------------------------
bool VtiBoard::connect(const std::string& unit, const std::string& endpoint, std::string& err) {
    if (unit != "keyboard") {
        err = "polyvti has no unit '" + unit + "' -- keyboard";
        return false;
    }
    if (!g_resolver) {
        err = "no endpoint resolver installed";
        return false;
    }
    // A machine-file in:/out: PATH is relative to the machine file; rebase the copy the
    // resolver opens. The `connect` unit property routes here too.
    std::vector<std::string> paths;
    auto s = openEndpoint(
        g_resolver, endpoint, [this](const std::string& p) { return resolvePath(p); }, err,
        &paths);
    if (!s) {
        for (const std::string& p : paths) err += pathNote(p);
        return false;
    }
    kb_ = std::move(s);
    return true;
}

bool VtiBoard::disconnect(const std::string& unit, std::string& err) {
    if (unit != "keyboard") {
        err = "polyvti has no unit '" + unit + "' -- keyboard";
        return false;
    }
    kb_ = std::make_unique<NullStream>();
    return true;
}

std::vector<UnitDef> VtiBoard::units() const {
    return {{"keyboard", UnitKind::Serial, kb_->describe()}};
}

std::vector<Property> VtiBoard::boardUnitProperties(const std::string& unit) {
    if (unit != "keyboard") return {};
    std::vector<Property> p;
    Property x;
    x.name = "connect";
    x.help = "The endpoint on the other end of the keyboard line (CONNECT sets this)";
    x.kind = Kind::Str;
    x.get  = [this] { return Value::ofStr(kb_->describe()); };
    x.set  = [this](const Value& v, std::string& err) { return connect("keyboard", v.s(), err); };
    p.push_back(std::move(x));
    return p;
}

// ---------------------------------------------------------------------------
// Reflection.
// ---------------------------------------------------------------------------
std::vector<Property> VtiBoard::properties() {
    std::vector<Property> p;
    {
        Property x;
        x.name  = "base";
        x.help  = "Video RAM base address, a 1K block. Its high byte is also the keyboard data "
                  "port, and the status port is the next one up";
        x.kind  = Kind::Int;
        x.radix = 16;
        x.min   = 0;
        x.max   = 0xFC00;
        x.get   = [this] { return Value::ofInt(base_); };
        x.set   = [this](const Value& v, std::string& err) {
            if (v.i() & 0x3FF) {
                err = "the VTI's six switches select a 1K block -- base must be a multiple "
                      "of 0x400";
                return false;
            }
            base_ = (uint16_t)v.i();
            return true;
        };
        p.push_back(std::move(x));
    }
    p.push_back(irqJumperProperty(
        "interrupt",
        "Keyboard interrupt line (JMP2): a key pulls it until the data port is read. No vector",
        irq_));
    {
        Property x;
        x.name    = "columns";
        x.help    = "Characters shown on each line (JMP4). At 32 the second half of each "
                    "64-byte line is dark";
        x.kind    = Kind::Enum;
        x.choices = {"64", "32"};
        x.get     = [this] { return Value::ofStr(std::to_string(shownCols_)); };
        x.set     = [this](const Value& v, std::string&) {
            shownCols_ = (v.s() == "32") ? 32 : 64;
            dirty_     = true;
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "fill";
        x.help    = "Video RAM at power-on: zero | random (real RAM is not zeroed)";
        x.kind    = Kind::Enum;
        x.choices = {"zero", "random"};
        x.get     = [this] { return Value::ofStr(fill_ == Fill::Zero ? "zero" : "random"); };
        x.set     = [this](const Value& v, std::string&) {
            fill_ = (v.s() == "zero") ? Fill::Zero : Fill::Random;
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "seed";
        x.help = "Seed for fill=random. The same seed fills the RAM the same way at every "
                 "POWER, so a run is repeatable; change it for a different pattern";
        x.kind = Kind::Int;
        x.get  = [this] { return Value::ofInt((long long)seed_); };
        x.set  = [this](const Value& v, std::string&) {
            seed_ = (uint64_t)v.i();
            return true;
        };
        p.push_back(std::move(x));
    }
    p.push_back(Display::widthProperty(videoWidth_));
    return p;
}

std::vector<MapEntry> VtiBoard::memMap() const {
    return {{(uint32_t)base_, (uint32_t)base_ + kBytes - 1, "read/write",
             "VTI video RAM (16x64)"}};
}

std::vector<MapEntry> VtiBoard::ioMap() const {
    const uint32_t p = basePort();
    return {
        {p, p, "read", "VTI -- keyboard data"},
        {p + 1, p + 1, "read", "VTI -- keyboard status (D0 = 0: key waiting)"},
        {p + 2, p + 2, "read", "VTI -- keyboard data (bit 1 is not decoded)"},
        {p + 3, p + 3, "read", "VTI -- keyboard status (bit 1 is not decoded)"},
    };
}

} // namespace altair
