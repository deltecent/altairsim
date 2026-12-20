// HostTicker (core/hostticker.h; issues #825, #827 and #1025).
//
// The default keeps real time: flat out, host time fires the tick and T-states do not.
// followEmulatedWhenFree() turns that round for a tick the guest times its I/O against:
// flat out, the tick comes every period of T-states at the clock's hz, and host time
// never fires one. Paced, the two are the same.

#include "core/clock.h"
#include "core/hostticker.h"
#include "test.h"

#include <cstdint>

using namespace altair;

namespace {

struct Rig {
    Clock      clk;
    HostTicker t;
    uint64_t   ns    = 1000000000;  // host time; only differences matter
    int        fired = 0;

    Rig(long long hz, bool emulated) {
        clk.setHz(hz);  // 0 = flat out
        t.setHostNs([this] { return ns; });
        t.followEmulatedWhenFree(emulated);
        t.start(&clk, 60, 1, [this] { ++fired; });
    }
};

}  // namespace

void test_hostticker() {
    SECTION("HostTicker -- real time by default, emulated time flat out when asked");

    const uint64_t cycle = 2000000 / 60;  // one tick at 60 Hz, at the flat-out hz

    {
        Rig r(0, false);
        r.clk.advance(cycle * 100);
        r.t.pump(&r.clk);
        CHECK(r.fired == 0, "default, flat out: T-states alone fire no tick");
        r.ns += 17000000;
        r.t.pump(&r.clk);
        CHECK(r.fired == 1, "and 17 ms of host time fires one");
    }
    {
        Rig r(0, true);
        r.clk.advance(cycle - 1);
        CHECK(r.fired == 0, "emulated, flat out: under one period of T-states fires none");
        r.clk.advance(1);
        CHECK(r.fired == 1, "and one period fires one");
        r.clk.advance(cycle * 9);
        CHECK(r.fired == 10, "every period fires one");
        r.ns += 1000000000;
        r.t.pump(&r.clk);
        CHECK(r.fired == 10, "a second of host time fires none");
        CHECK(r.t.running(), "the deadline stays armed");
    }
    {
        Rig r(1000000, true);
        r.clk.advance(1000000 / 60 - 1);
        CHECK(r.fired == 0, "emulated, paced: under one period fires none");
        r.clk.advance(1);
        CHECK(r.fired == 1, "and one period at the crystal fires one, as by default");
    }
    {
        // A switch from flat out to paced in the middle of a run: the host schedule was
        // kept at host time, so pump() finds no tick late.
        Rig r(0, true);
        r.ns += 5000000000ull;
        r.clk.advance(cycle * 3);
        CHECK(r.fired == 3, "emulated, flat out: three periods, three ticks");
        r.clk.setHz(1000000);
        r.t.pump(&r.clk);
        CHECK(r.fired == 3, "after a switch to paced, pump() fires no tick that is not late");
    }
}
