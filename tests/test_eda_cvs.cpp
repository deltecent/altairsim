#include "test.h"

#include "boards/eda-cvs.h"
#include "boards/s100-memory.h"
#include "core/debug.h"
#include "core/machine.h"
#include "core/statefile.h"
#include "host/audio.h"
#include "host/display_null.h"
#include "host/joystick.h"
#include "host/speaker.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

using namespace altair;

// The EDA Color Video & Sound Generator (boards/eda-cvs.h) through real bus cycles. The two
// chips have suites of their own (tms9918, ay38910). Expected values are from
// reference/EDA_Video_Sound.md.

namespace {

using Pcm = std::vector<int16_t>;

// An Audio that keeps what it is given and reports the queue depth the test sets.
struct StubAudio : public Audio {
    std::map<Owner, Pcm> voices;
    size_t depth = 1000;   // neither dry nor deep

    int    rate() const override { return 44100; }
    bool   available() const override { return true; }
    void   push(Owner o, std::span<const int16_t> s) override {
        voices[o].insert(voices[o].end(), s.begin(), s.end());
    }
    size_t queued(Owner) const override { return depth; }
    Pcm    only() const { return voices.size() == 1 ? voices.begin()->second : Pcm{}; }
};

// A Joystick with the sticks the test sets, which counts the polls.
struct StubJoystick : public Joystick {
    int        n = 0;   // how many gamepads there are
    StickState sticks[2];
    StickState kbd;
    int        polls = 0;

    void        poll() override { ++polls; }
    int         count() const override { return n; }
    StickState  stick(int i) const override { return i >= 0 && i < n ? sticks[i] : StickState{}; }
    StickState  keyboardStick() const override { return kbd; }
    std::string name(int) const override { return "Test Pad"; }
};

// One frame is 342 x 262 x 2 periods of a 10.738635 MHz crystal: 33376.3 ticks of the 2 MHz
// bus clock, so the first frame has ended at tick 33377.
constexpr uint64_t kFrameTick = 33377;

// The board with a host clock that the test sets. `hz` 0 is flat out.
struct Rig {
    Machine      m;
    NullDisplay  disp;
    StubAudio    aud;
    EdaCvsBoard* b    = nullptr;
    uint64_t     ns   = 5000000000ull;
    uint64_t     step = 0;   // added at each look at the host clock

    explicit Rig(long long hz = 2000000) {
        std::string err;
        m.bus.setVerify(true);
        m.bus.busClock().setHostNs([this] { return ns += step; });
        b = dynamic_cast<EdaCvsBoard*>(m.add("edacvs", "cvs0", err));
        EdaCvsBoard::setDisplay(&disp);
        Speaker::setAudio(&aud);
        m.clock.setHz(hz);
        m.power();
    }
    // Both are process-global, and die with the rig.
    ~Rig() {
        EdaCvsBoard::setDisplay(nullptr);
        Speaker::setAudio(nullptr);
    }

    void    out(uint8_t port, uint8_t v) { m.bus.ioWrite(port, v); }
    uint8_t in(uint8_t port) { return m.bus.ioRead(port); }
    bool    set(const char* key, const char* v) {
        std::string err;
        return setProperty(*b, key, v, err);
    }
    void vdp(int n, uint8_t v) {
        out(0x83, v);
        out(0x83, (uint8_t)(0x80 | n));
    }
    void psg(uint8_t n, uint8_t v) {
        out(0x80, n);
        out(0x81, v);
    }
    // Run `total` T-states, with a host turn every `slice`.
    void go(uint64_t total, uint64_t slice) {
        while (total) {
            const uint64_t dt = std::min(total, slice);
            m.clock.advance(dt);
            b->pump();
            total -= dt;
        }
    }
    size_t heard() const { return aud.only().size(); }
};

// A processor and RAM as well: what a guest program needs.
struct CpuRig : Rig {
    explicit CpuRig(long long hz = 2000000) : Rig(hz) {
        std::string err;
        auto*  mem = dynamic_cast<MemoryBoard*>(m.add("memory", "mem0", err));
        Region r;
        r.kind = RegionKind::Ram;
        r.at   = 0;
        r.size = 0x1000;
        mem->addRegion(r, err);
        // The crystal is the processor board's own, and power applies it.
        setProperty(*m.add("8080", "cpu0", err), "clock_hz", std::to_string(hz), err);
        m.power();
    }
    RunResult run(std::initializer_list<uint8_t> code) {
        uint16_t a = 0;
        for (uint8_t v : code) m.bus.memWrite(a++, v);
        m.cpu()->reset(Reset::Bus);   // the last program ended in a HLT
        m.cpu()->setPc(0);
        return m.debug.run(100000);
    }
};

bool decodes(EdaCvsBoard* b, Cycle type, uint32_t addr) {
    BusCycle c;
    c.type = type;
    c.addr = addr;
    return b->decodes(c);
}

bool block(EdaCvsBoard* b, uint8_t base) {
    bool ok = true;
    for (int p = 0; p < 256; ++p) {
        const bool in = p >= base && p < base + 4;
        ok = ok && decodes(b, Cycle::IoRead, (uint32_t)p) == in &&
             decodes(b, Cycle::IoWrite, (uint32_t)p) == in;
    }
    return ok;
}

int peak(const Pcm& v, size_t from = 0) {
    int p = 0;
    for (size_t i = from; i < v.size(); ++i) p = std::max(p, std::abs((int)v[i]));
    return p;
}

double mean(const Pcm& v, size_t from) {
    double s = 0;
    for (size_t i = from; i < v.size(); ++i) s += v[i];
    return s / (double)(v.size() - from);
}

int rises(const Pcm& v) {
    int n = 0;
    for (size_t i = 1; i < v.size(); ++i) n += v[i - 1] < 0 && v[i] >= 0;
    return n;
}

void ports() {
    SECTION("EDA CVS -- four ports at the base, and no memory");
    Rig g;
    CHECK(block(g.b, 0x80), "80-83 for IN and OUT, and no other port");
    CHECK(!decodes(g.b, Cycle::MemRead, 0x80) && !decodes(g.b, Cycle::MemWrite, 0x80),
          "no memory address");
    CHECK(!g.set("port", "82") && !g.set("port", "81") && !g.set("port", "100"),
          "a base that is not a multiple of 4, or is over FF, is refused");
    CHECK(block(g.b, 0x80), "and the block has not moved");
    CHECK(g.set("port", "0") && block(g.b, 0x00), "the lowest base");
    CHECK(g.set("port", "FC") && block(g.b, 0xFC), "the highest base");
    g.out(0xFC, 2);
    g.out(0xFD, 0x5A);
    CHECK(g.in(0xFC) == 0x5A, "the PSG moved with it");
    g.out(0xFF, 0x34);
    g.out(0xFF, 0x87);
    CHECK(g.b->vdp().reg(7) == 0x34, "and the VDP");
    const auto map = g.b->ioMap();
    CHECK(map.size() == 4 && map[0].lo == 0xFC && map[3].hi == 0xFF, "SHOW gives the new ports");

    g.b->setEnabled(false);
    CHECK(!decodes(g.b, Cycle::IoRead, 0xFC) && !decodes(g.b, Cycle::IoWrite, 0xFF),
          "a disabled board drives nothing");

    Rig h;
    h.psg(0, 0x11);
    h.vdp(7, 0x22);
    CHECK(h.b->psg().reg(0) == 0x11 && h.b->vdp().reg(7) == 0x22, "A1 selects the chip");
    CHECK(h.in(0x81) == 0xFF, "IN BASE+1: the PSG is inactive");
    CHECK(h.in(0x80) == 0x11, "and stays on the same register");
}

void manualExamples() {
    SECTION("EDA CVS -- the manual's own examples (pp. 3-8, 3-9)");
    CpuRig g;
    RunResult r = g.run({0x3E, 0xC3, 0xD3, 0x83, 0x3E, 0x01, 0xF6, 0x80, 0xD3, 0x83, 0x76});
    CHECK(r.why == StopReason::Halted && g.b->vdp().reg(1) == 0xC3, "C3 to VDP register 1");
    g.run({0x3E, 0x1C, 0xD3, 0x83, 0x3E, 0x30, 0xF6, 0x40, 0xD3, 0x83,
           0x3E, 0x5A, 0xD3, 0x82, 0x76});
    CHECK(g.b->vdp().vram(0x301C) == 0x5A, "5A to video RAM at 301C");
    CHECK(g.b->vdp().address() == 0x301D, "and the address goes up by one");
    g.run({0x3E, 0x0B, 0xD3, 0x80, 0x3E, 0xB3, 0xD3, 0x81, 0x76});
    CHECK(g.b->psg().reg(0x0B) == 0xB3, "B3 to PSG register 0B");
    g.psg(6, 0x15);
    g.out(0x80, 0);
    g.run({0x3E, 0x06, 0xD3, 0x80, 0xDB, 0x80, 0x32, 0x00, 0x08, 0x76});
    CHECK(g.m.bus.memRead(0x0800) == 0x15, "read PSG register 6");
    // The table on p. 3-9: an address for reading, then IN BASE+2.
    g.run({0x3E, 0x1C, 0xD3, 0x83, 0x3E, 0x30, 0xD3, 0x83, 0xDB, 0x82, 0x32, 0x00, 0x08, 0x76});
    CHECK(g.m.bus.memRead(0x0800) == 0x5A, "read video RAM at 301C");
}

void frames() {
    SECTION("EDA CVS -- a frame is 262 lines of the board's own crystal");
    {
        CHECK(EdaCvsBoard::framesAt(kFrameTick - 1) == 0 && EdaCvsBoard::framesAt(kFrameTick) == 1,
              "the first ends at tick 33377");
        CHECK(EdaCvsBoard::framesAt(2000000ull * 179208) == 10738635, "59.92 a second, exactly");
        bool ok = true;
        for (uint64_t f : {1ull, 2ull, 3ull, 1000ull, 10738634ull, 10738635ull, 10738636ull,
                           50000000000ull}) {
            const uint64_t t = EdaCvsBoard::tickOf(f);
            ok = ok && EdaCvsBoard::framesAt(t) == f && EdaCvsBoard::framesAt(t - 1) == f - 1;
        }
        CHECK(ok, "tickOf() is the first tick of each count, near and far");
    }
    for (long long hz : {2000000ll, 4000000ll}) {
        Rig g(hz);
        const uint64_t t = kFrameTick * (uint64_t)hz / 2000000;
        g.m.clock.advance(t - 1);
        CHECK((g.in(0x83) & 0x80) == 0, "paced: polled just before the end, no flag");
        g.m.clock.advance(1);
        CHECK((g.in(0x83) & 0x80) != 0, "at the end, the flag");
        CHECK((g.in(0x83) & 0x80) == 0, "and the read cleared it");
        CHECK(g.m.clock.queued() == 0, "with nothing queued for a guest that polls");
    }
    {
        Rig g(0);
        g.m.clock.advance(50000000);
        CHECK((g.in(0x83) & 0x80) == 0, "flat out: T-states do not make a frame");
        g.ns += kFrameTick * 500 - 1;
        CHECK((g.in(0x83) & 0x80) == 0, "just before the end in host time");
        g.ns += 1;
        CHECK((g.in(0x83) & 0x80) != 0, "and at the end");
        g.ns += 1000000000;
        CHECK((g.in(0x83) & 0x80) != 0 && (g.in(0x83) & 0x80) == 0, "many missed frames are one flag");
    }
    {
        // Two sprites in one place, from video RAM that is all zero but for one pattern.
        Rig g;
        g.vdp(1, 0xC0);
        g.vdp(5, 0x10);                     // attributes at 0800: sprites 0 to 31 at 0,0
        g.vdp(6, 0x00);
        g.out(0x83, 0x00);
        g.out(0x83, 0x40);
        for (int i = 0; i < 8; ++i) g.out(0x82, 0xFF);
        g.m.clock.advance(kFrameTick);
        g.vdp(1, 0x80);                     // the display off, after the frame has ended
        CHECK((g.in(0x83) & 0x20) != 0, "the sprite flags are from the frame, not from a later write");
        g.m.clock.advance(kFrameTick);
        CHECK((g.in(0x83) & 0x20) == 0, "and the next frame has the write");
    }
}

void interrupt() {
    SECTION("EDA CVS -- the interrupt: J4, register 1, and the status read");
    {
        Rig g;
        g.vdp(1, 0xE0);
        CHECK(g.m.clock.queued() == 0, "J4 open: nothing is queued");
        g.m.clock.advance(kFrameTick * 3);
        g.b->pump();
        CHECK(g.b->vdp().irq() && g.m.bus.viLines() == 0 && !g.m.bus.intPending(),
              "the chip asks, and no line on the bus moves");
        CHECK(!g.set("interrupt", "int"), "J4 has no position for pin 73");
        bool each = true;
        for (int i = 0; i < 8; ++i)
            each = each && g.set("interrupt", ("vi" + std::to_string(i)).c_str()) &&
                   g.m.bus.viLines() == (1 << i);
        CHECK(each, "VI0 to VI7, one at a time");
        CHECK(g.set("interrupt", "none") && g.m.bus.viLines() == 0, "and open again");
    }
    for (long long hz : {2000000ll, 4000000ll}) {
        Rig g(hz);
        const uint64_t t = kFrameTick * (uint64_t)hz / 2000000;
        g.set("interrupt", "vi2");
        CHECK(g.m.clock.queued() == 0, "jumpered but not enabled: nothing is queued");
        g.vdp(1, 0xE0);
        CHECK(g.m.clock.queued() == 1, "enabled: the end of the frame is");
        g.m.clock.advance(t - 1);
        CHECK(g.m.bus.viLines() == 0, "not yet");
        g.m.clock.advance(1);
        CHECK(g.m.bus.viLines() == 0x04, "the line goes up with no access from the bus");
        CHECK(g.m.clock.queued() == 0, "and nothing is queued while it is up");
        g.m.clock.advance(100);
        g.vdp(1, 0xC0);
        CHECK(g.m.bus.viLines() == 0, "the enable bit takes it down");
        g.vdp(1, 0xE0);
        CHECK(g.m.bus.viLines() == 0x04, "and it comes back: the flag is still up");
        CHECK((g.in(0x83) & 0x80) != 0 && g.m.bus.viLines() == 0, "the status read clears it");
        CHECK(g.m.clock.queued() == 1, "and the next one is on its way");
        g.m.clock.advance(EdaCvsBoard::tickOf(2) * (uint64_t)hz / 2000000 - g.m.clock.now());
        CHECK(g.m.bus.viLines() == 0x04, "one frame after the first, not after the read");
        g.in(0x83);
        g.vdp(1, 0xC0);
        CHECK(g.m.clock.queued() == 0, "disabled: nothing is queued");
    }
    SECTION("EDA CVS -- a guest that toggles the interrupt faster than a frame still sees frames");
    for (long long hz : {2000000ll, 0ll}) {
        Rig g(hz);
        g.set("interrupt", "vi0");
        int seen = 0;
        for (int i = 0; i < 1000; ++i) {   // one second, a millisecond at a time
            g.m.clock.advance(2000);
            g.ns += 1000000;
            g.vdp(1, 0xC0);
            g.vdp(1, 0xE0);
            if (g.m.bus.viLines()) {
                ++seen;
                g.in(0x83);
            }
        }
        CHECK(seen == 59, "59 whole frames in one second");
    }
    {
        Rig g;                              // the rate changes in the middle of a frame
        g.set("interrupt", "vi0");
        g.vdp(1, 0xE0);
        g.m.clock.advance(10000);
        g.m.clock.setHz(4000000);
        g.b->pump();
        g.m.clock.advance((kFrameTick - 10000) * 2 - 1);
        CHECK(g.m.bus.viLines() == 0, "a new processor rate does not move the frame");
        g.m.clock.advance(1);
        CHECK(g.m.bus.viLines() == 1, "it ends at the same moment of real time");

        Rig h(4000000);                     // and to a lower rate
        h.vdp(1, 0xE0);
        CHECK(h.m.clock.queued() == 0 && h.set("interrupt", "vi0") && h.m.clock.queued() == 1,
              "a jumper fitted after the enable starts the wait");
        h.m.clock.advance(20000);
        h.m.clock.setHz(2000000);
        h.b->pump();
        h.m.clock.advance(kFrameTick - 10000 - 1);
        CHECK(h.m.bus.viLines() == 0, "a lower rate does not move it either");
        h.m.clock.advance(1);
        CHECK(h.m.bus.viLines() == 1, "the same moment again");
    }
}

void halt() {
    SECTION("EDA CVS -- a HLT ends the run, unless an interrupt is on its way");
    for (long long hz : {2000000ll, 0ll}) {
        // MVI A,E0 / OUT 83 / MVI A,81 / OUT 83 / HLT: the VDP's interrupt enabled.
        const std::initializer_list<uint8_t> on = {0x3E, 0xE0, 0xD3, 0x83, 0x3E,
                                                   0x81, 0xD3, 0x83, 0x76};
        CpuRig a(hz);
        a.step = 1000;
        RunResult r = a.run(on);
        CHECK(r.why == StopReason::Halted && a.m.clock.now() < 1000, "J4 open: it stops at once");

        CpuRig c(hz);
        c.step = 1000;
        c.set("interrupt", "vi1");
        r = c.run({0x76});
        CHECK(r.why == StopReason::Halted && c.m.clock.now() < 1000,
              "the interrupt not enabled: at once too");

        CpuRig d(hz);
        d.step = 5000000;
        d.set("interrupt", "vi1");
        r = d.run(on);
        CHECK(r.why == StopReason::Halted && d.m.bus.viLines() == 0x02,
              "enabled and jumpered: it waits for the interrupt");
        if (hz) CHECK(d.m.clock.now() >= kFrameTick, "the length of a frame");
    }
}

void waitState() {
    SECTION("EDA CVS -- the wait state (J5, J6)");
    Rig g;
    auto cost = [&g] {
        std::string s;
        g.m.bus.takeWaitStates();
        for (uint8_t p = 0x80; p < 0x84; ++p) {
            g.in(p);
            s += std::to_string(g.m.bus.takeWaitStates());
            g.out(p, 0);
            s += std::to_string(g.m.bus.takeWaitStates());
        }
        return s;
    };
    CHECK(cost() == "00000000", "none by default");
    CHECK(g.set("wait", "on") && cost() == "11111111", "on: one for each access, IN and OUT");
    g.in(0x84);
    CHECK(g.m.bus.takeWaitStates() == 0, "and none for another board's port");
}

void lifecycle() {
    SECTION("EDA CVS -- NPOC resets the chips, RESET* does not reach them");
    {
        Rig g;
        g.set("interrupt", "vi0");
        g.vdp(1, 0xE0);
        g.vdp(7, 0x35);
        g.out(0x83, 0x00);
        g.out(0x83, 0x40);
        g.out(0x82, 0x99);
        g.psg(8, 0x0F);
        g.m.clock.advance(kFrameTick);
        g.b->reset(Reset::Bus);
        CHECK(g.b->vdp().reg(1) == 0xE0 && g.b->psg().reg(8) == 0x0F && g.m.bus.viLines() == 1,
              "the front-panel RESET changes nothing");
        g.b->reset(Reset::PowerOn);
        CHECK(g.b->vdp().reg(1) == 0 && g.b->psg().reg(8) == 0 && g.m.bus.viLines() == 0,
              "NPOC clears both chips and the interrupt");
        CHECK(g.b->vdp().vram(0) == 0x99 && g.b->vdp().reg(7) == 0x35, "and not the video RAM");
        CHECK(g.m.clock.queued() == 0, "and cancels the frame");
        g.vdp(1, 0xE0);
        g.set("vdp", "9918");
        g.m.power();
        CHECK(g.b->vdp().vram(0) == 0 && g.b->vdp().reg(7) == 0, "power loses the video RAM");
        CHECK(g.b->vdp().variant() == Tms9918::Variant::Tms9918, "and not the chip in the socket");
        CHECK(g.m.clock.queued() == 0, "with nothing queued");
        g.m.clock.advance(kFrameTick - 1);
        CHECK((g.in(0x83) & 0x80) == 0, "the frames count from the power");
        g.m.clock.advance(1);
        CHECK((g.in(0x83) & 0x80) != 0, "and the first ends when it should");
    }
    SECTION("EDA CVS -- a snapshot carries both chips");
    {
        Rig g;
        g.set("interrupt", "vi3");
        g.vdp(1, 0xE0);
        g.vdp(7, 0x05);
        g.out(0x83, 0x34);
        g.out(0x83, 0x52);
        g.out(0x82, 0x77);
        g.psg(0, 0xFE);
        g.psg(8, 0x0F);
        g.out(0x83, 0x12);                 // the first byte of a pair
        StateWriter w;
        g.b->serialize(w);

        Rig h;
        h.set("interrupt", "vi3");
        StateReader r(w.data());
        h.b->deserialize(r);
        CHECK(r.ok() && r.remaining() == 0, "the reader takes all that the writer wrote");
        CHECK(h.b->vdp().vram(0x1234) == 0x77 && h.b->vdp().reg(1) == 0xE0, "the VDP");
        CHECK(h.b->psg().reg(0) == 0xFE && h.in(0x80) == 0x0F, "the PSG and its latch");
        CHECK(h.m.clock.queued() == 1, "the interrupt is on its way");
        h.out(0x83, 0x87);
        CHECK(h.b->vdp().reg(7) == 0x12, "the pair goes on with its second byte");
        h.m.clock.advance(kFrameTick);
        CHECK(h.m.bus.viLines() == 0x08, "and comes");
        StateReader r2(w.data());
        h.b->deserialize(r2);
        CHECK(h.m.bus.viLines() == 0, "a snapshot with the flag down takes the line down");
    }
}

void video() {
    SECTION("EDA CVS -- the picture");
    Rig g;
    g.vdp(1, 0xC0);
    g.vdp(7, 0x05);
    g.b->pump();
    const Surface* s = g.disp.surface(g.b);
    CHECK(s && s->width() == 284 && s->height() == 243 && s->format() == PixelFormat::Indexed8,
          "284 by 243 with the border");
    if (!s) return;
    auto all = [&s](uint8_t v) {
        auto p = s->pixels();
        return std::all_of(p.begin(), p.end(), [v](uint8_t x) { return x == v; });
    };
    CHECK(all(5), "the checkout's empty light blue screen");
    CHECK(g.disp.palette(g.b).size() == 16, "sixteen colors");
    const uint64_t n = g.disp.frames(g.b);
    g.b->pump();
    CHECK(g.disp.frames(g.b) == n, "no new picture when nothing changed");
    g.vdp(7, 0x0A);
    g.b->pump();
    CHECK(g.disp.frames(g.b) == n + 1 && all(10), "and the dark yellow one");

    // Graphics II with a set pattern at 0000 and white on black at 2000: one cell of white.
    g.vdp(0, 0x02);
    g.vdp(2, 0x0E);
    g.vdp(3, 0xFF);
    g.vdp(4, 0x03);
    g.out(0x83, 0x00);
    g.out(0x83, 0x40);
    for (int i = 0; i < 8; ++i) g.out(0x82, 0xFF);
    g.out(0x83, 0x00);
    g.out(0x83, 0x60);
    for (int i = 0; i < 8; ++i) g.out(0x82, 0xF1);
    g.b->pump();
    auto cell = [&s] { return (int)s->pixels()[(size_t)(27 * 284 + 13)]; };
    CHECK(cell() == 15, "Graphics II on the 9918A");
    CHECK(g.b->statusLines()[0].find("Graphics II,") != std::string::npos, "and SHOW names it");
    const uint64_t k = g.disp.frames(g.b);
    CHECK(g.set("vdp", "9918"), "the original chip in the socket");
    g.b->pump();
    CHECK(g.disp.frames(g.b) == k + 1, "is a new picture");
    CHECK(g.b->statusLines()[0].find("Graphics I,") != std::string::npos, "with no Graphics II");
    CHECK(!g.set("vdp", "9928"), "and no other chip fits");
}

void sound() {
    SECTION("EDA CVS -- the sound");
    // Channel A at register value 254: 1789772 / 16 / 254 = 440.4 Hz.
    auto a440 = [](Rig& g) {
        g.psg(0, 254);
        g.psg(7, 0x3E);
        g.psg(8, 0x0F);
    };
    auto play = [&a440](uint64_t slice, const char* db = "0", long long hz = 2000000) {
        Rig g(hz);
        g.set("volume", db);
        a440(g);
        g.go((uint64_t)hz, slice);
        return g.aud.only();
    };
    const Pcm s = play(20000);
    CHECK(s.size() >= 44099 && s.size() <= 44100, "one second of samples in one second");
    CHECK(std::abs(rises(s) - 440) <= 1, "440 Hz, from the board's own clock");
    CHECK(std::abs(rises(play(20000, "0", 4000000)) - 440) <= 1, "and at 4 MHz too");
    CHECK(peak(s) > 4000, "it is loud enough to hear");
    CHECK(std::abs(mean(s, 4410)) < 20, "and swings about zero, which the chip's output does not");
    CHECK(play(7777) == s, "the same samples however the time is sliced");
    const double ratio = (double)peak(play(20000, "-6")) / peak(s);
    CHECK(ratio > 0.45 && ratio < 0.55, "the volume property scales it");
    {
        Rig g(0);
        a440(g);
        g.go(2000000, 20000);
        CHECK(g.aud.voices.empty(), "flat out nothing is played");
        CHECK(g.b->statusLines().back().find("no crystal") != std::string::npos, "and SHOW says why");
    }
    {
        Rig g;                              // a steady level: tone and noise off, full volume
        g.psg(7, 0x3F);
        g.go(1000, 1000);
        g.psg(8, 0x0F);
        g.go(200000, 20000);                // 100 ms
        const Pcm p = g.aud.only();
        CHECK(peak(p) > 8000, "the step is heard");
        CHECK(p.size() > 4000 && peak(p, p.size() - 2000) <= 1, "and the capacitor takes it to zero");
        // C33 and C34 are in parallel: 500 uF into 8 ohms is 4 ms. 1/e of the step is left then.
        const size_t top = (size_t)(std::max_element(p.begin(), p.end()) - p.begin());
        const size_t at  = top + 44100 * 4 / 1000;
        const double left = at < p.size() ? (double)p[at] / p[top] : 0;
        CHECK(left > 0.35 && left < 0.39, "with the time constant of both capacitors");
        g.go(2000000, 20000);
        const size_t n = g.heard();
        g.go(2000000, 20000);
        CHECK(g.heard() == n, "a level that only sits there is not played");
        CHECK(g.b->statusLines().back().find("silent") != std::string::npos, "and SHOW says silent");
        for (int i = 0; i < 100; ++i) {     // a wave from the volume register alone
            g.psg(8, i & 1 ? 0x0F : 0);
            g.go(2000, 2000);
        }
        CHECK(g.heard() > n + 4000, "a program that plays through the volume register is heard");
    }
    {
        Rig g;                              // the capacitor is charged after a restore
        g.psg(7, 0x3F);
        g.psg(8, 0x0F);
        StateWriter w;
        g.b->serialize(w);
        Rig h;
        StateReader r(w.data());
        h.b->deserialize(r);
        h.go(20000, 20000);
        CHECK(h.aud.voices.empty(), "a restored steady level is not played");
        h.psg(2, 254);
        h.psg(7, 0x3D);
        h.psg(9, 0x04);
        h.go(200000, 20000);
        CHECK(h.heard() > 4000 && peak(h.aud.only()) < 1000,
              "and a quiet tone on another channel starts with no step");
    }
    {
        Rig g;
        g.psg(0x0E, 0x55);                  // the I/O ports make no sound
        g.go(100000, 20000);
        CHECK(g.aud.voices.empty(), "a write to an I/O port plays nothing");
        a440(g);
        g.aud.depth = 0;
        g.go(20000, 20000);
        CHECK(g.heard() > 44100 / 20 + 400, "a dry device gets a moment of rest first");
        g.psg(8, 0);
        g.go(4000000, 20000);
        g.aud.depth = 1000;
        const size_t n = g.heard();
        g.go(200000, 20000);
        CHECK(g.heard() == n, "volume 0 is silence");
    }
}

// The board with two gamepads. A program sets R7 to 10xxxxxx, then writes R15 and reads R14.
struct JoyRig : Rig {
    StubJoystick joy;

    JoyRig() {
        EdaCvsBoard::setJoystick(&joy);
        joy.n = 2;
    }
    ~JoyRig() { EdaCvsBoard::setJoystick(nullptr); }

    void plug() {
        set("joystick1", "auto");
        set("joystick2", "auto");
        psg(7, 0xBF);
    }
    std::string get(const std::string& name) {
        for (const Property& p : b->properties())
            if (p.name == name) return p.get().s();
        return "?";
    }
    uint8_t stick(uint8_t portB) {
        psg(15, portB);
        out(0x80, 14);
        return in(0x80);
    }
};

constexpr uint8_t kStick1 = 0x2F;   // select 0, pin 8 of stick 1 low
constexpr uint8_t kStick2 = 0x5F;   // select 1, pin 8 of stick 2 low

void joysticks() {
    SECTION("EDA CVS -- with no joystick, P2 is empty");
    {
        JoyRig g;
        g.joy.sticks[0].x       = -32768;
        g.joy.sticks[0].buttons = 0x0F;
        CHECK(g.get("joystick1") == "none" && g.get("joystick2") == "none",
              "both are none until asked for");
        g.psg(7, 0xBF);
        g.go(10000, 1000);
        CHECK(g.stick(kStick1) == 0xFF && g.stick(0x00) == 0xFF && g.stick(kStick2) == 0xFF,
              "port A reads FF for any port B");
        CHECK(g.b->statusLines().size() == 4, "SHOW does not name a joystick");
        CHECK(g.joy.polls == 0, "and the host's sticks are never polled");
    }
    SECTION("EDA CVS -- each direction and trigger has its bit, 0 when pressed");
    {
        const struct {
            int16_t x, y;
            uint8_t buttons, reads;
            const char* what;
        } cases[] = {
            {0, 0, 0, 0xFF, "centered"},
            {0, -32768, 0, 0xFE, "up"},
            {0, 32767, 0, 0xFD, "down"},
            {-32768, 0, 0, 0xFB, "left"},
            {32767, 0, 0, 0xF7, "right"},
            {0, 0, 0x01, 0xEF, "trigger A"},
            {0, 0, 0x02, 0xDF, "trigger B"},
            {0, 0, 0x0C, 0xFF, "buttons 3 and 4 have no wire"},
            {32767, -32768, 0x03, 0xC6, "up, right and both triggers"},
            {-16384, 16384, 0, 0xFF, "half of the travel is not pushed"},
            {-16385, 16385, 0, 0xF9, "past half is"},
        };
        for (int n = 0; n < 2; ++n) {
            JoyRig g;
            g.plug();
            const uint8_t mine = n ? kStick2 : kStick1, other = n ? kStick1 : kStick2;
            for (const auto& c : cases) {
                g.joy.sticks[n].x       = c.x;
                g.joy.sticks[n].y       = c.y;
                g.joy.sticks[n].buttons = c.buttons;
                g.b->pump();
                const std::string who = "stick " + std::to_string(n + 1) + ": " + c.what;
                CHECK(g.stick(mine) == c.reads, who.c_str());
                CHECK(g.stick(other) == 0xFF, (who + ", and the other is centered").c_str());
            }
        }
    }
    SECTION("EDA CVS -- port B selects, reads and drives the sticks inside one host turn");
    {
        JoyRig g;
        g.plug();
        g.joy.sticks[0].y = -32768;
        g.joy.sticks[1].x = 32767;
        g.b->pump();
        const int polls = g.joy.polls;
        CHECK(g.stick(kStick1) == 0xFE && g.stick(kStick2) == 0xF7 && g.stick(kStick1) == 0xFE,
              "IOB6 selects the stick");
        CHECK(g.stick(0x3F) == 0xFF && g.stick(0x7F) == 0xFF, "pin 8 high: no switch reads");
        CHECK(g.stick(0x1F) == 0xFF && g.stick(0x6F) == 0xFF, "and each stick has its own pin 8");
        CHECK(g.stick(0x2E) == 0xEE && g.stick(0x2D) == 0xDE && g.stick(0x23) == 0xFE,
              "IOB0 and IOB1 pull the triggers of stick 1 low, IOB2 and IOB3 do not");
        CHECK(g.stick(0x5B) == 0xE7 && g.stick(0x57) == 0xD7 && g.stick(0x5C) == 0xF7,
              "IOB2 and IOB3 pull those of stick 2, IOB0 and IOB1 do not");
        CHECK(g.stick(0x3C) == 0xCF, "with pin 8 high as well");
        CHECK(g.joy.polls == polls, "no bus cycle polls the host");
        g.b->pump();
        CHECK(g.joy.polls == polls + 1, "a host turn polls it once");
    }
    SECTION("EDA CVS -- a port that is an input is pulled up");
    {
        JoyRig g;
        g.plug();
        g.joy.sticks[0].x = -32768;
        g.joy.sticks[1].x = -32768;
        g.b->pump();
        CHECK(g.stick(kStick1) == 0xFB, "port B drives the circuit");
        g.psg(7, 0x3F);
        g.out(0x80, 14);
        CHECK(g.in(0x80) == 0xFF, "as an input it leaves pin 8 high");
        g.psg(7, 0xFF);
        g.psg(14, 0x55);
        g.b->pump();
        CHECK(g.in(0x80) == 0x55, "port A as an output reads its own register");
        g.psg(7, 0xBF);
        CHECK(g.stick(kStick1) == 0xFB, "and the stick again as an input");
        g.b->reset(Reset::PowerOn);
        g.out(0x80, 14);
        CHECK(g.in(0x80) == 0xFF, "NPOC makes both ports inputs");
        g.psg(7, 0xBF);
        CHECK(g.stick(kStick2) == 0xFB, "a program can start again");
        g.m.power();
        g.out(0x80, 14);
        CHECK(g.in(0x80) == 0xFF, "and so does power");
    }
    SECTION("EDA CVS -- the joystick properties");
    {
        JoyRig g;
        g.psg(7, 0xBF);
        g.joy.sticks[0].x = -32768;
        g.joy.sticks[1].x = 32767;
        g.joy.kbd.y       = -32768;
        CHECK(!g.set("joystick1", "9x") && g.get("joystick1") == "none",
              "a bad value is refused");
        CHECK(g.set("joystick1", "1") && g.stick(kStick1) == 0xF7, "an index, at once");
        CHECK(g.stick(kStick2) == 0xFF, "with nothing in the other connector");
        CHECK(g.set("joystick1", "keyboard") && g.stick(kStick1) == 0xFE, "the keyboard");
        g.joy.n = 1;
        CHECK(g.set("joystick2", "auto") && g.stick(kStick2) == 0xFE,
              "auto takes the keyboard when its gamepad is not there");
        CHECK(g.set("joystick1", "auto") && g.stick(kStick1) == 0xFB, "and the gamepad when it is");
        const auto s = g.b->statusLines();
        CHECK(s.size() == 6 && s[4] == "joystick1 (auto)        -> gamepad 0  \"Test Pad\"",
              "SHOW names the source");
        g.set("joystick1", "none");
        CHECK(g.stick(kStick1) == 0xFF && g.b->statusLines().size() == 5, "none unplugs it");
        CHECK(g.stick(0x2E) == 0xEF, "and leaves the adapter for the other");
        g.set("joystick2", "none");
        CHECK(g.stick(0x2E) == 0xFF, "with both none the adapter is gone");
    }
    SECTION("EDA CVS -- a snapshot does not carry the sticks");
    {
        JoyRig g;
        g.plug();
        g.joy.sticks[0].x = -32768;
        g.b->pump();
        CHECK(g.stick(kStick1) == 0xFB, "left");
        StateWriter w;
        g.b->serialize(w);
        g.joy.sticks[0].x = 32767;
        g.b->pump();
        g.stick(kStick2);
        StateReader r(w.data());
        g.b->deserialize(r);
        CHECK(r.ok() && r.remaining() == 0, "restored");
        CHECK(g.in(0x80) == 0xF7, "port B selects stick 1 again, and it reads as it is now");
    }
}

} // namespace

void test_eda_cvs() {
    ports();
    manualExamples();
    frames();
    interrupt();
    halt();
    waitState();
    lifecycle();
    video();
    sound();
    joysticks();
}
