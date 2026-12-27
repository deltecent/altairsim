#include "test.h"

#include "chips/ay38910.h"
#include "core/statefile.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace altair;

// The AY-3-8910 PSG (chips/ay38910.h) through its bus functions, with no board and no bus.
// Expected values are from reference/AY-3-8910 Programmable Sound Generator.md, including the
// assumptions that its last section lists.

namespace {

using Pcm = std::vector<int16_t>;

// The chip, the CPU and the samples all at 1 MHz: one T-state is one chip clock is one
// sample, so a sample shows the output during one clock.
constexpr uint32_t kHz = 1000000;

struct Rig {
    Ay38910  c;
    uint64_t t = 0;
    explicit Rig(uint32_t clockHz = kHz, long long cpuHz = kHz) : c(clockHz) {
        c.setCpuHz(0, cpuHz);
    }
    void set(uint8_t r, uint8_t v) {
        c.latch(r);
        c.write(t, v);
    }
    uint8_t get(uint8_t r) {
        c.latch(r);
        return c.read();
    }
    Pcm run(uint64_t dt, int rate = (int)kHz) {
        Pcm out;
        t += dt;
        c.render(t, rate, out);
        return out;
    }
    void skip(uint64_t dt) {
        t += dt;
        c.skipTo(t);
    }
};

// What one channel at D/A level `n` puts in a sample: a third of full scale, 3 dB a step.
int dac(int n) {
    return n ? (int)std::lround(32767.0 / 3 * std::pow(2.0, (n - 15) / 2.0)) : 0;
}

bool within(int a, int b, int by) { return std::abs(a - b) <= by; }

// The D/A level of a sample with one channel sounding.
int levelOf(int16_t s) {
    for (int n = 0; n < 16; ++n)
        if (within(s, dac(n), 1)) return n;
    return -1;
}

// The sample numbers at which the output changes.
std::vector<size_t> edges(const Pcm& p) {
    std::vector<size_t> e;
    for (size_t i = 1; i < p.size(); ++i)
        if (p[i] != p[i - 1]) e.push_back(i);
    return e;
}

// Every edge `gap` after the last, and at least `least` of them.
bool evenly(const Pcm& p, size_t gap, size_t least) {
    const auto e = edges(p);
    for (size_t i = 1; i < e.size(); ++i)
        if (e[i] - e[i - 1] != gap) return false;
    return e.size() >= least;
}

void registers() {
    Rig g;
    const uint8_t mask[16] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
                              0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF};
    // FFH in the mixer register makes both ports outputs, so they hold what is written.
    for (int i = 0; i < 16; ++i) g.set((uint8_t)i, 0xFF);
    bool ones = true;
    for (int i = 0; i < 16; ++i) ones = ones && g.get((uint8_t)i) == mask[i];
    CHECK(ones, "each register keeps its own bits, and an unused bit reads 0");

    for (int i = 0; i < 16; ++i)
        if (i != 7) g.set((uint8_t)i, (uint8_t)(i + 1));
    bool own = true;
    for (int i = 0; i < 16; ++i)
        if (i != 7) own = own && g.get((uint8_t)i) == (uint8_t)(i + 1);
    CHECK(own, "sixteen separate registers");

    g.c.latch(2);
    g.c.write(0, 0x11);
    g.c.write(0, 0x22);
    CHECK(g.c.read() == 0x22 && g.c.read() == 0x22 && g.get(3) == 4,
          "the register number does not increment");

    // The chip select in the high four bits.
    g.set(0x0B, 0x5A);
    g.c.latch(2);
    g.c.latch(0x1B);
    CHECK(g.c.read() == 0xFF, "a latch with a wrong high bit leaves the chip unselected");
    CHECK(g.c.selected() == 2, "and does not take the register number");
    g.c.write(0, 0x77);
    CHECK(g.get(2) == 0x22 && g.get(0x0B) == 0x5A, "an unselected chip ignores a write");
    bool none = true;
    for (int b = 0x10; b < 0x100; b <<= 1) {
        g.c.latch((uint8_t)(b | 2));
        none = none && g.c.read() == 0xFF;
    }
    CHECK(none, "each of the high four bits must be 0");
    g.c.latch(2);
    CHECK(g.c.read() == 0x22, "a good latch selects it again");
}

void ports() {
    Rig g;
    CHECK(g.get(0x0E) == 0xFF && g.get(0x0F) == 0xFF, "an input with nothing connected reads 1s");
    g.c.setPins(0, 0x12);
    g.c.setPins(1, 0x34);
    CHECK(g.get(0x0E) == 0x12 && g.get(0x0F) == 0x34, "an input port follows its pins");
    g.set(0x0E, 0x55);
    CHECK(g.get(0x0E) == 0x12, "a write to an input port does not stay");

    g.set(7, 0x40);
    g.set(0x0E, 0xA5);
    g.set(0x0F, 0xA5);
    CHECK(g.get(0x0E) == 0xA5 && g.get(0x0F) == 0x34, "mixer bit 6 makes port A the output");
    g.c.setPins(0, 0x99);
    CHECK(g.get(0x0E) == 0xA5, "an output port does not follow the pins");
    g.set(7, 0x80);
    g.set(0x0F, 0x5A);
    CHECK(g.get(0x0F) == 0x5A, "mixer bit 7 makes port B the output");
    CHECK(g.get(0x0E) == 0x99, "a port that becomes an input follows the pins at once");
    g.set(7, 0x40);
    CHECK(g.get(0x0E) == 0x99, "and the value it had as an output is gone");
}

void tone() {
    // Half a period is 8 x TP clocks.
    for (int tp : {1, 2, 5, 255, 256, 0x321, 4095}) {
        Rig g;
        g.set(0, (uint8_t)tp);
        g.set(1, (uint8_t)(tp >> 8));
        g.set(7, 0x3E);
        g.set(8, 15);
        const Pcm p = g.run((uint64_t)tp * 8 * 9 + 4);
        CHECK(evenly(p, (size_t)tp * 8, 9), "a tone changes level every 8 x TP clocks");
        CHECK(*std::min_element(p.begin(), p.end()) == 0 &&
                  within(*std::max_element(p.begin(), p.end()), dac(15), 1),
              "between zero and the channel's level");
    }
    {
        Rig g;
        g.set(7, 0x3E);
        g.set(8, 15);
        CHECK(evenly(g.run(400), 8, 40), "a period of 0 acts as 1");
    }
    // Each channel has its own period and its own enable.
    for (int ch = 0; ch < 3; ++ch) {
        Rig g;
        for (int i = 0; i < 3; ++i) g.set((uint8_t)(2 * i), (uint8_t)(10 * (i + 1)));
        g.set(7, (uint8_t)(0x3F & ~(1 << ch)));
        g.set((uint8_t)(8 + ch), 15);
        CHECK(evenly(g.run(4000), (size_t)(80 * (ch + 1)), 10), "each channel has its own tone");
    }
    // A shorter period than the count so far ends the count on the next tick.
    {
        Rig g;
        g.set(1, 0x0F);
        g.set(7, 0x3E);
        g.set(8, 15);
        CHECK(edges(g.run(8000)).empty(), "a long period, no edge yet");
        g.set(1, 0);
        g.set(0, 4);
        const auto e = edges(g.run(200));
        CHECK(e.size() >= 5 && e[0] <= 8 && e[1] - e[0] == 32, "a new period takes effect at once");
    }
    // The real clock: 440 Hz is a period of 254 at 1.789772 MHz (GI's formula gives 440.4).
    {
        Rig g(1789772, 2000000);
        g.set(0, 254);
        g.set(7, 0x3E);
        g.set(8, 15);
        const Pcm p = g.run(2000000, 48000);
        int rises = 0;
        for (size_t i = 1; i < p.size(); ++i) rises += p[i - 1] < 5000 && p[i] >= 5000;
        CHECK(within(rises, 440, 1), "TP = 254 at 1.789772 MHz is 440 Hz");
        CHECK(within((int)p.size(), 48000, 1), "one second makes one second of samples");
    }
}

// The noise bits by the recurrence, apart from the chip's shift register: the register starts
// at 1, and each new bit is the bit 17 back XOR the bit 14 back.
std::vector<int> noiseBits(size_t n) {
    std::vector<int> b(17, 0);
    b[0] = 1;
    while (b.size() < n) b.push_back(b[b.size() - 17] ^ b[b.size() - 14]);
    return b;
}

void noise() {
    const auto want = noiseBits(131071 + 400);
    for (int np : {0, 1, 7, 31}) {
        Rig g;
        g.set(6, (uint8_t)np);
        g.set(7, 0x37);
        g.set(8, 15);
        const size_t len = 16 * (size_t)std::max(np, 1);
        const Pcm p = g.run(len * 400);
        bool same = true;
        for (size_t i = 0; i < p.size(); ++i) same = same && (p[i] > 0) == (want[i / len] == 1);
        CHECK(same && p.size() == len * 400, "noise takes its next bit every 16 x NP clocks");
    }
    // It repeats after 2^17 - 1 bits, and not at once.
    {
        Rig g;
        g.set(6, 1);
        g.set(7, 0x37);
        g.set(8, 15);
        const Pcm a = g.run(16 * 300);
        g.skip(16 * (131071 - 300));
        CHECK(g.run(16 * 300) == a, "the noise repeats after 131071 bits");
        g.skip(16 * (131071 * 3 - 300));
        CHECK(g.run(16 * 300) == a, "and a skip over several repeats keeps its place");
        g.skip(16 * 5000);
        CHECK(g.run(16 * 300) != a, "and not before");
    }
}

void mixer() {
    // Channel A: the tone is TP = 3 (24 clocks a half), the noise is NP = 1 (16 clocks a bit).
    const size_t n = 16 * 2000;
    auto play = [&](uint8_t mix) {
        Rig g;
        g.set(0, 3);
        g.set(6, 1);
        g.set(7, mix);
        g.set(8, 15);
        return g.run(n);
    };
    const Pcm tone = play(0x3E), hiss = play(0x37), both = play(0x36), off = play(0x3F);
    bool andOk = true, flat = true;
    for (size_t i = 0; i < n; ++i) {
        andOk = andOk && (both[i] > 0) == (tone[i] > 0 && hiss[i] > 0);
        flat  = flat && levelOf(off[i]) == 15;
    }
    CHECK(andOk, "tone and noise both on: high when both are high");
    CHECK(flat, "tone and noise both off: a steady level, not silence");
    CHECK(both != tone && both != hiss, "the two do mix");

    for (int ch = 0; ch < 3; ++ch) {
        Rig g;
        g.set((uint8_t)(2 * ch), 200);
        g.set(6, 1);
        g.set(7, (uint8_t)(0x3F & ~(8 << ch)));
        g.set((uint8_t)(8 + ch), 15);
        CHECK(g.run(n) == hiss, "each channel has its own noise enable, and one noise source");
    }
}

void amplitude() {
    for (int n = 0; n < 16; ++n) {
        Rig g;
        g.set(7, 0x3F);
        g.set(9, (uint8_t)n);
        const Pcm p = g.run(20);
        CHECK(within(p[10], dac(n), 1), "the D/A has 3 dB steps, and level 0 is zero");
    }
    Rig g;
    g.set(7, 0x3F);
    g.set(8, 15);
    g.set(9, 13);
    g.set(10, 11);
    CHECK(within(g.run(20)[10], dac(15) + dac(13) + dac(11), 2), "the three channels add");
    g.set(9, 15);
    g.set(10, 15);
    CHECK(g.run(20)[10] == 32767, "three channels at the top are full scale");
}

// The level at step `i` after a write of `shape`, from the table in section 8.
int envLevel(int shape, int i) {
    const int down = 15 - i % 16, up = i % 16, cycle = i / 16;
    if (shape < 8) return cycle ? 0 : (shape < 4 ? down : up);
    switch (shape) {
    case 0x8: return down;
    case 0x9: return cycle ? 0 : down;
    case 0xA: return cycle % 2 ? up : down;
    case 0xB: return cycle ? 15 : down;
    case 0xC: return up;
    case 0xD: return cycle ? 15 : up;
    case 0xE: return cycle % 2 ? down : up;
    default:  return cycle ? 0 : up;
    }
}

void envelope() {
    for (int shape = 0; shape < 16; ++shape) {
        Rig g;
        g.set(7, 0x3F);
        g.set(8, 0x10);
        g.set(0x0B, 3);
        g.set(0x0D, (uint8_t)shape);
        const Pcm p = g.run(16 * 3 * 80);
        bool same = true;
        for (size_t i = 0; i < p.size(); ++i)
            same = same && levelOf(p[i]) == envLevel(shape, (int)(i / 48));
        CHECK(same && p.size() == 48 * 80, "an envelope shape, five cycles, 16 x EP clocks a step");

        // The same place reached by a skip, a long way on.
        Rig a;
        a.set(7, 0x3F);
        a.set(8, 0x10);
        a.set(0x0B, 3);
        a.set(0x0D, (uint8_t)shape);
        a.skip(48 * 1605 + 10);
        CHECK(levelOf(a.run(1)[0]) == envLevel(shape, 1605), "and the same after a long skip");
    }
    {
        Rig g;
        g.set(7, 0x3F);
        g.set(8, 0x10);
        g.set(0x0D, 0x0C);
        CHECK(levelOf(g.run(16 * 5 + 8).back()) == 5, "an envelope period of 0 acts as 1");
    }
    {
        Rig g;
        g.set(7, 0x3F);
        g.set(8, 0x10);
        g.set(0x0C, 1);
        g.set(0x0D, 0x0C);
        const Pcm p = g.run(4096 * 3);
        const auto e = edges(p);
        CHECK(e.size() == 2 && e[1] - e[0] == 4096, "the coarse envelope period is the high byte");
    }
    // A write to the shape register starts it again, the same value included.
    {
        Rig g;
        g.set(7, 0x3F);
        g.set(8, 0x10);
        g.set(0x0B, 2);
        g.set(0x0D, 0);
        CHECK(levelOf(g.run(32 * 40).back()) == 0, "a one-cycle envelope has ended");
        g.set(0x0D, 0);
        const Pcm p = g.run(32 * 16);
        CHECK(levelOf(p[0]) == 15 && levelOf(p[32 * 4 + 4]) == 11, "the same shape again restarts it");
        g.set(0x0B, 2);
        CHECK(levelOf(g.run(8).back()) == 0, "a write to the period does not");

        // In the middle of a cycle, and of a step.
        g.set(0x0B, 20);
        g.set(0x0D, 0);
        g.run(320 * 5 + 200);
        g.set(0x0D, 0);
        const Pcm q = g.run(320 * 3);
        const auto e = edges(q);
        CHECK(levelOf(q[0]) == 15 && e.size() == 2 && within((int)e[0], 320, 16) && e[1] - e[0] == 320,
              "a restart begins with a whole first step");
    }
    // Bit 4 chooses the envelope, and the low bits then do not matter.
    {
        Rig g;
        g.set(7, 0x3F);
        g.set(0x0C, 0xFF);
        g.set(0x0D, 0x0D);
        g.set(8, 0x1F);
        CHECK(levelOf(g.run(10).back()) == 0, "an amplitude of 1FH follows the envelope");
        g.set(8, 0x0F);
        CHECK(levelOf(g.run(10).back()) == 15, "an amplitude of 0FH does not");
    }
}

void timing() {
    // A write is heard at its own T-state, however late the sound is made.
    {
        Rig g;
        g.set(7, 0x3F);
        g.c.latch(8);
        g.c.write(100, 15);
        g.c.write(237, 0);
        const Pcm p = g.run(400);
        const auto e = edges(p);
        CHECK(e == (std::vector<size_t>{100, 237}), "a write is heard at its T-state");
        CHECK(g.c.reg(8) == 0, "and the register reads the newest value");
    }
    // Each sample is an average.
    {
        Rig g;
        g.set(7, 0x3F);
        g.c.latch(8);
        g.c.write(130, 15);
        const Pcm p = g.run(300, 10000);
        CHECK(p.size() == 3 && p[0] == 0 && within(p[1], dac(15) * 7 / 10, 1) &&
                  within(p[2], dac(15), 1),
              "a level that starts 30% into a sample gives it 70%");
    }
    // One slice or many: the same samples. The rates share no factor with the clock.
    for (int rate : {44100, 48000}) {
        auto play = [&](uint64_t cut) {
            Rig g(1789772, 2000000);
            Pcm all;
            const uint8_t score[][2] = {{0, 100}, {2, 77},  {4, 3},    {6, 5},    {7, 0x28}, {8, 15},
                                        {9, 0x10}, {10, 12}, {0x0B, 9}, {0x0D, 14}, {0, 51},  {0x0D, 10},
                                        {7, 0x07}, {1, 1},  {0x0B, 1}, {6, 0}};
            uint64_t next = 0;
            size_t   i    = 0;
            const uint64_t end = 400000;
            while (g.t < end) {
                const uint64_t stop = std::min(end, g.t + cut);
                for (; i < 16 && next <= stop; ++i, next += 9973) {
                    g.c.latch(score[i][0]);
                    g.c.write(next, score[i][1]);
                }
                const Pcm p = g.run(stop - g.t, rate);
                all.insert(all.end(), p.begin(), p.end());
            }
            return all;
        };
        const Pcm whole = play(400000);
        CHECK(within((int)whole.size(), rate / 5, 1) && edges(whole).size() > 1000, "a busy score");
        CHECK(play(7) == whole && play(1000) == whole && play(33333) == whole,
              "short slices and one long slice give equal samples");
    }
    // A skip leaves the generators where playing would have.
    {
        Rig a, b;
        for (Rig* g : {&a, &b}) {
            g->set(0, 7);
            g->set(2, 200);
            g->set(6, 3);
            g->set(7, 0x24);
            g->set(8, 15);
            g->set(9, 0x10);
            g->set(0x0B, 5);
            g->set(0x0D, 0x0A);
            g->c.latch(0);
            g->c.write(5003, 9);   // while the time is being skipped
            g->c.write(20011, 4);  // shorter than the count may be
        }
        a.run(123457);
        b.skip(123457);
        CHECK(a.run(20000) == b.run(20000), "after a skip, the sound continues as if it was played");
        b.skip(uint64_t{1} << 50);
        CHECK(b.run(1000).size() == 1000, "a skip of any length returns");
        const uint64_t t = b.t;
        Pcm none;
        b.c.render(t - 500, (int)kHz, none);
        CHECK(none.empty(), "time does not run back");
    }
    // The CPU's speed changes, and the pitch does not.
    {
        Rig g;
        g.set(0, 10);
        g.set(7, 0x3E);
        g.set(8, 15);
        g.run(1000);
        g.c.setCpuHz(g.t, 4 * (long long)kHz);
        const Pcm p = g.run(8000);
        CHECK(p.size() == 2000 && evenly(p, 80, 20), "the chip has its own clock");
        g.set(7, 0x3F);
        g.c.latch(8);
        g.c.write(g.t + 400, 0);
        CHECK(edges(g.run(800)) == std::vector<size_t>{100}, "a write is timed at the new speed");
    }
    // Many changes of speed lose no clocks.
    {
        Ay38910 c(1789772);
        uint64_t t = 0;
        c.setCpuHz(0, 2000000);
        for (int i = 0; i < 1000; ++i) {
            const long long hz = i % 2 ? 2000000 : 4000000;
            t += (uint64_t)(i % 2 ? 4000 : 2000);  // one millisecond at the rate until now
            c.setCpuHz(t, hz);
        }
        Pcm out;
        c.render(t, 48000, out);
        CHECK(within((int)out.size(), 48000, 1), "a second with 1000 changes of speed is a second");
    }
}

void lifecycle() {
    {
        Rig g;
        g.set(0, 5);
        g.set(8, 15);
        g.set(7, 0x3E);
        g.set(6, 9);
        g.run(1003);
        g.c.latch(0x22);
        g.c.reset(g.t);
        bool zero = true;
        for (int i = 0; i < 14; ++i) zero = zero && g.c.reg(i) == 0;
        CHECK(zero && g.c.reg(14) == 0xFF && g.c.reg(15) == 0xFF,
              "a reset sets every register to 0, and both ports are inputs");
        CHECK(g.c.read() == 0 && g.c.selected() == 0, "and register 0 is selected");
        const Pcm p = g.run(500);
        CHECK(p.size() == 500 && edges(p).empty() && p.back() == 0, "and the chip is silent");
    }
    {
        Rig g;
        g.c.setPins(0, 0x42);
        g.set(8, 15);
        g.c.latch(3);
        g.run(5000);
        g.c.power();
        CHECK(g.c.reg(8) == 0 && g.c.selected() == 0 && g.c.reg(14) == 0x42,
              "power clears the chip, and not what drives its pins");
        Pcm p;
        g.c.render(100, (int)kHz, p);
        CHECK(p.size() == 100, "and time starts at 0 again");
    }
    // Snapshots at several moments, with writes that have not been heard yet.
    for (uint64_t at : {70001, 71777, 74444, 77777, 83000, 91234}) {
        Rig a(1789772, 2000000);
        a.set(0, 90);
        a.set(2, 33);
        a.set(6, 4);
        a.set(7, 0x20);
        a.set(8, 14);
        a.set(9, 0x10);
        a.set(0x0B, 40);
        a.set(0x0D, 0x0E);
        a.run(at, 48000);
        a.t += 5000;
        a.set(4, 60);
        a.set(10, 9);
        a.c.latch(0x35);

        StateWriter w;
        a.c.serialize(w);
        Rig b(1789772, 4000000);
        b.set(0, 1);
        StateReader r(w.data());
        b.c.deserialize(r);
        CHECK(r.ok() && r.remaining() == 0, "the reader takes all that the writer wrote");
        bool same = b.c.read() == 0xFF;
        for (int i = 0; i < 16; ++i) same = same && a.c.reg(i) == b.c.reg(i);
        CHECK(same && b.c.selected() == a.c.selected(), "the registers and the latch come back");
        b.t = a.t;
        a.skip(100);
        b.skip(100);
        const Pcm p = a.run(100000, 48000);
        CHECK(edges(p).size() > 100 && b.run(100000, 48000) == p, "the sound goes on from there");
    }
}

// sounding(): will the output change with no more help from the guest?
void soundingQuestion() {
    Rig a;
    CHECK(!a.c.sounding(), "a new chip is silent");
    a.set(7, 0x3F);
    a.set(8, 15);
    CHECK(!a.c.sounding(), "tone and noise off: a steady level");
    a.set(7, 0x3E);
    CHECK(a.c.sounding(), "a tone, before it has been rendered");
    a.run(100);
    CHECK(a.c.sounding(), "and after");
    a.set(8, 0);
    CHECK(!a.c.sounding(), "level 0");
    a.set(9, 15);
    CHECK(!a.c.sounding(), "a level on another channel, whose tone is off");
    a.set(7, 0x2F);
    CHECK(a.c.sounding(), "noise on that channel");

    Rig b;                          // an envelope that ends at 0, and one that ends at 15
    b.set(7, 0x3F);
    b.set(8, 0x10);
    b.set(0x0B, 1);
    b.set(0x0D, 0x00);
    CHECK(b.c.sounding(), "an envelope that still moves, with no tone");
    b.run(16 * 16 + 16);
    CHECK(!b.c.sounding(), "and not once it holds");
    b.set(7, 0x3E);
    CHECK(!b.c.sounding(), "a tone at an envelope held at 0");
    b.set(0x0D, 0x0D);
    b.run(16 * 16 + 16);
    CHECK(b.c.sounding(), "a tone at an envelope held at 15");
    b.set(7, 0x3F);
    b.set(0x0D, 0x0E);
    b.run(100000);
    CHECK(b.c.sounding(), "an envelope that repeats never ends");
    b.c.reset(b.t);
    CHECK(!b.c.sounding(), "a reset is silence");
}

} // namespace

void test_ay38910() {
    SECTION("AY-3-8910 PSG");
    registers();
    ports();
    tone();
    noise();
    mixer();
    amplitude();
    envelope();
    timing();
    soundingQuestion();
    lifecycle();
}
