#include "test.h"

#include "boards/s100-memory.h"
#include "core/debug.h"
#include "core/machine.h"

#include <filesystem>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

// The memory fast path (DESIGN.md 4.7, Bus::memRead). While a guest runs, the bus moves the
// bytes of a plain RAM or ROM page itself. It must be impossible to tell, so each machine
// here is run three ways and the results are compared:
//
//   Fast      as a guest runs
//   Watched   with an observer that does nothing, which forces the full path
//   Verified  with setVerify(true), which forces it too and checks every cycle
//
// The RAM counts the calls to its read() and write(). That is how a test knows WHICH path
// ran: without it, a fast path that never switched on would pass every comparison.

using namespace altair;

namespace {

enum class Path { Fast, Watched, Verified };

class CountedRam : public MemoryBoard {
public:
    uint64_t calls = 0;
    uint8_t read(const BusCycle& c) override { ++calls; return MemoryBoard::read(c); }
    void write(const BusCycle& c) override { ++calls; MemoryBoard::write(c); }
};

// A card with three ports, for the things that happen in the middle of a run.
//   OUT 20: put another card in the machine (odd) or take it out (even): the decode changes
//   OUT 21: take the bus for one byte, copied from 0200+n to 0300+n
//   OUT 22: throw, as a broken board would
class SwitchBoard : public Board {
public:
    Board* other = nullptr;

    SwitchBoard() { mover_.s = this; }
    std::string type() const override { return "test-switch"; }
    std::vector<Property> properties() override { return {}; }
    bool decodes(const BusCycle& c) const override {
        return c.type == Cycle::IoWrite && c.port() >= 0x20 && c.port() <= 0x22;
    }
    void write(const BusCycle& c) override {
        if (c.port() == 0x20) other->setEnabled(c.data & 1);
        if (c.port() == 0x21) { hold_ = true; holdChanged(); }
        if (c.port() == 0x22) throw std::runtime_error("broken board");
    }
    bool requestsBus() const override { return hold_; }
    BusMaster* busMaster() override { return &mover_; }

private:
    struct Mover : public BusMaster {
        SwitchBoard* s = nullptr;
        StepResult step(Bus& bus) override {
            bus.memWrite((uint16_t)(0x0300 + s->n_), bus.memRead((uint16_t)(0x0200 + s->n_)));
            ++s->n_;
            s->hold_ = false;
            s->holdChanged();
            return {8, RunStatus::Ok};
        }
    } mover_;
    uint8_t n_ = 0;
    bool hold_ = false;
};

// A card that watches the backplane and counts what goes by.
class Watcher : public Board {
public:
    uint64_t seen = 0;
    std::string type() const override { return "test-watcher"; }
    std::vector<Property> properties() override { return {}; }
    bool wantsSnoop() const override { return true; }
    void snoop(const BusCycle&) override { ++seen; }
};

Region ramAt(uint16_t at, uint32_t size) {
    Region r;
    r.at = at;
    r.size = size;
    return r;
}

// 0000-3FFF RAM (ram0), with a boot PROM over 2000-20FF (rom0).
// 3000-30FF and 5000-50FF RAM (ram1), when OUT 20 has it in the machine: the first is
// contention with ram0, and the second is an empty page without it. 9000 is always empty.
struct Rig {
    Machine m;
    CountedRam* ram0 = nullptr;
    MemoryBoard* rom0 = nullptr;
    CountedRam* ram1 = nullptr;

    explicit Rig(Path p, const char* honors = "all") {
        std::string err;
        ram0 = addCounted("ram0");
        ram0->addRegion(ramAt(0x0000, 0x4000), err);
        setProperty(*ram0, "honors_phantom", honors, err);

        rom0 = dynamic_cast<MemoryBoard*>(m.add("memory", "rom0", err));
        Region x = ramAt(0x2000, 0);
        x.kind = RegionKind::Rom;
        x.mount = "builtin:dbl";
        x.relocate = true;
        CHECK(rom0->addRegion(x, err), ("the PROM mounts: " + err).c_str());

        ram1 = addCounted("ram1");
        ram1->addRegion(ramAt(0x3000, 0x100), err);
        ram1->addRegion(ramAt(0x5000, 0x100), err);

        auto sw = std::make_unique<SwitchBoard>();
        sw->id = "sw0";
        sw->other = ram1;
        m.adopt(std::move(sw));

        m.add("8080", "cpu0", err);
        m.bus.setContentionPolicy(Contention::Silent);
        m.power();
        boot();
        if (p == Path::Watched) m.bus.observe([](const BusCycle&) {});
        if (p == Path::Verified) m.bus.setVerify(true);
    }

    CountedRam* addCounted(const char* id) {
        auto b = std::make_unique<CountedRam>();
        b->id = id;
        return static_cast<CountedRam*>(m.adopt(std::move(b)));
    }

    // Straight into the chips: a bus cycle here would count as one of the guest's.
    void load(uint16_t at, std::initializer_list<uint8_t> code) {
        for (uint8_t b : code) ram0->poke(at++, b);
    }

    void boot() {
        load(0x0100, {
            0x31, 0x00, 0x08,  // 0100       LXI  SP,0800
            0x21, 0x00, 0x20,  // 0103       LXI  H,2000   ; the PROM
            0x06, 0x00,        // 0106       MVI  B,0
            0x7E,              // 0108 LOOP: MOV  A,M      ; read the PROM
            0x36, 0x55,        // 0109       MVI  M,55     ; write to it
            0x86,              // 010B       ADD  M
            0xF5,              // 010C       PUSH PSW
            0xD1,              // 010D       POP  D
            0x32, 0x00, 0x90,  // 010E       STA  9000     ; nobody there
            0x3A, 0x00, 0x90,  // 0111       LDA  9000
            0x78,              // 0114       MOV  A,B
            0xD3, 0x20,        // 0115       OUT  20       ; ram1 in or out
            0x32, 0x01, 0x30,  // 0117       STA  3001     ; one RAM there, or two
            0x32, 0x01, 0x50,  // 011A       STA  5001     ; one RAM there, or none
            0x3A, 0x01, 0x30,  // 011D       LDA  3001
            0x3A, 0x01, 0x50,  // 0120       LDA  5001
            0xB2,              // 0123       ORA  D
            0xD3, 0x21,        // 0124       OUT  21       ; one byte of DMA
            0x2C,              // 0126       INR  L
            0x04,              // 0127       INR  B
            0xC2, 0x08, 0x01,  // 0128       JNZ  LOOP
            0x76,              // 012B       HLT
        });
        m.cpu()->setPc(0x0100);
    }

    uint64_t calls() const { return ram0->calls + ram1->calls; }
};

bool same(const CycleRec& a, const CycleRec& b) {
    return a.t == b.t && a.type == b.type && a.addr == b.addr && a.master == b.master &&
           a.responder == b.responder && a.data == b.data && a.status == b.status &&
           a.phantom == b.phantom && a.dma == b.dma && a.contended == b.contended;
}

// Everything that a guest or an operator could see of the two machines.
std::string difference(Machine& a, Machine& b) {
    if (a.clock.now() != b.clock.now()) return "T-states";
    auto ra = a.cpu()->registers(), rb = b.cpu()->registers();
    for (size_t i = 0; i < ra.size(); ++i)
        if (ra[i].get() != rb[i].get()) return "register " + ra[i].name;

    for (const char* id : {"ram0", "rom0", "ram1"}) {
        auto* x = dynamic_cast<MemoryBoard*>(a.find(id));
        auto* y = dynamic_cast<MemoryBoard*>(b.find(id));
        for (size_t i = 0; i < x->storeSize(); ++i)
            if (x->storeAt(i) != y->storeAt(i)) return std::string("memory of ") + id;
    }

    auto ca = a.debug.history(100000), cb = b.debug.history(100000);
    if (ca.empty() || ca.size() != cb.size()) return "bus history size";
    for (size_t i = 0; i < ca.size(); ++i)
        if (!same(ca[i], cb[i])) return "bus history " + std::to_string(i);

    auto ia = a.debug.insnHistory(100000), ib = b.debug.insnHistory(100000);
    if (ia.empty() || ia.size() != ib.size()) return "CPU history size";
    for (size_t i = 0; i < ia.size(); ++i)
        if (ia[i].pc != ib[i].pc || ia[i].regs != ib[i].regs || ia[i].nbytes != ib[i].nbytes ||
            ia[i].bytes != ib[i].bytes)
            return "CPU history " + std::to_string(i);
    return "";
}

// Run `script` on all three machines, then compare.
template <typename Script>
void compare(const std::string& what, const char* honors, Script script) {
    Rig fast(Path::Fast, honors), watched(Path::Watched, honors), verified(Path::Verified, honors);
    script(fast);
    script(watched);
    script(verified);
    std::string d = difference(fast.m, watched.m);
    CHECK(d.empty(), (what + ": the fast path differs from the full one in " + d).c_str());
    d = difference(watched.m, verified.m);
    CHECK(d.empty(), (what + ": the full path differs when verified, in " + d).c_str());
    CHECK(verified.calls() == watched.calls(), (what + ": verify checks every cycle").c_str());
    CHECK(fast.calls() < watched.calls() / 4, (what + ": most cycles took the fast path").c_str());
}

}  // namespace

void test_fastpath() {
    SECTION("the memory fast path -- the same machine, and nobody can tell");

    // The program covers a PROM read and write, the PHANTOM* shadow, the stack, an empty
    // page, contention, a decode that changes in the middle of a run, and DMA.
    for (const char* honors : {"all", "read"})
        compare(std::string("honors_phantom=") + honors, honors, [](Rig& g) {
            RunResult r;
            do r = g.m.debug.run(2000, false); while (r.why == StopReason::Steps);
            CHECK(r.why == StopReason::Halted, "the program runs to its HLT");
        });

    {
        // What the three agree on has to be right, too.
        Rig g(Path::Fast, "read");
        const uint8_t prom = g.rom0->storeAt(0x2000);
        g.m.debug.run(0);
        CHECK(g.rom0->storeAt(0x2000) == prom, "a guest cannot write to the PROM");
        CHECK(g.ram0->storeAt(0x2000) == 0x55, "the byte is in the RAM under it: honors_phantom=read");
        CHECK(g.ram1->storeAt(0x5001) == 0xFF, "ram1 has the last byte written while it was in");
        CHECK(g.ram0->storeAt(0x03FF) == g.ram0->storeAt(0x02FF), "and DMA moved its bytes");
    }

    // An instruction in the RAM below the PROM, with its operands in the PROM. CPU HISTORY
    // must show the bytes that the CPU got, not what the RAM holds under the PROM.
    compare("code that runs into another board's page", "all", [](Rig& g) {
        for (uint16_t a = 0x1F00; a < 0x1FFF; ++a) g.ram0->poke(a, 0x00);  // NOPs
        g.ram0->poke(0x1FFF, 0x3A);                                       // LDA <the PROM>
        g.ram0->poke(0x2000, 0xEE);
        g.ram0->poke(0x2001, 0xEE);
        g.m.cpu()->setPc(0x1F00);
        g.m.debug.run(256);
        auto last = g.m.debug.insnHistory(1);
        CHECK(last.size() == 1 && last[0].pc == 0x1FFF && last[0].bytes[0] == 0x3A &&
                  last[0].bytes[1] == g.rom0->storeAt(0x2000) &&
                  last[0].bytes[2] == g.rom0->storeAt(0x2001),
              "the operands come from the PROM");
    });

    SECTION("the memory fast path -- off when somebody watches every cycle");
    {
        Rig g(Path::Fast);
        auto w = std::make_unique<Watcher>();
        w->id = "watch0";
        auto* watch = static_cast<Watcher*>(g.m.adopt(std::move(w)));
        g.m.debug.run(500, false);
        CHECK(watch->seen == g.m.debug.history(100000).size(), "a board that snoops sees them all");
        CHECK(watch->seen > 500, "and there were some");
    }
    {
        // TRACE installs its observer after the run has begun. The run before it is there
        // so that the decode is known, and the fast path is on, when the observer arrives.
        Rig g(Path::Fast);
        g.m.debug.run(100, false);
        g.m.debug.clearHistory();
        std::ostringstream trace;
        g.m.debug.traceTo(&trace, 0);
        g.m.debug.run(100, false);
        size_t lines = 0;
        for (char c : trace.str()) lines += c == '\n';
        CHECK(lines == g.m.debug.history(100000).size() && lines > 100, "TRACE has every cycle");
        g.m.debug.traceTo(nullptr, 0);
        const uint64_t before = g.calls();
        g.m.debug.run(100, false);
        CHECK(g.calls() - before < 50, "and the fast path is back when TRACE has gone");
    }

    SECTION("the memory fast path -- a run is the only time it is on");
    {
        Rig g(Path::Fast);
        g.m.debug.run(3);
        const uint64_t before = g.calls();
        g.m.bus.memRead(0x0100);
        CHECK(g.calls() == before + 1, "outside a run the board answers its own read");
        CHECK(!g.m.bus.lastUnclaimed(), "so the monitor can ask whether a board took a byte");
        g.m.bus.memWrite(0x9000, 1);
        CHECK(g.m.bus.lastUnclaimed(), "and is told when none did");

        // A run that ends with an exception is over, all the same.
        g.load(0x0400, {0xD3, 0x22});  // OUT 22
        g.m.cpu()->setPc(0x0400);
        bool threw = false;
        try {
            g.m.debug.run(0);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        const size_t held = g.m.debug.history(100000).size();
        const uint64_t calls = g.calls();
        g.m.bus.memRead(0x0100);
        CHECK(threw && !g.m.running, "a board that throws ends the run");
        CHECK(g.calls() == calls + 1 && g.m.debug.history(100000).size() == held,
              "and the monitor's next read is not taken for one of the guest's");
    }

    {
        // The bus's own calls, one at a time. The debugger makes several of them together,
        // and then any one of them would hide that another does not switch the path.
        Rig g(Path::Fast);
        Bus& bus = g.m.bus;
        auto fast = [&g, &bus] {
            const uint64_t before = g.calls();
            bus.memRead(0x0100);
            return g.calls() == before;
        };
        CHECK(!fast(), "no run: the full path");
        bus.beginRun(g.m.clock);
        CHECK(fast(), "a run: the fast path");

        bus.setPreAccessVeto([](const BusCycle& c) { return c.addr == 0x0100; });
        bool threw = false;
        try {
            bus.memRead(0x0100);
        } catch (const CycleBreakBefore&) {
            threw = true;
        }
        CHECK(threw, "a veto set in the middle of a run is asked about the next cycle");
        bus.clearPreAccessVeto();
        CHECK(fast(), "fast again without it");

        int seen = 0;
        int h = bus.observe([&seen](const BusCycle&) { ++seen; });
        CHECK(!fast() && seen == 1, "an observer sees the next cycle");
        bus.unobserve(h);
        CHECK(fast() && seen == 1, "fast again without it");

        bus.setVerify(true);
        CHECK(!fast(), "verify checks the next cycle");
        bus.setVerify(false);
        CHECK(fast(), "fast again without it");

        g.ram0->decodeChanged();
        CHECK(!fast(), "a board's decode changed: the next cycle asks the boards");
        CHECK(fast(), "and the one after it is fast");

        bus.endRun();
        CHECK(!fast(), "the run is over: the full path");
    }

    SECTION("the memory fast path -- the store does not move");
    {
        Rig g(Path::Fast);
        uint8_t* at = g.ram0->flatStore();
        CHECK(at != nullptr, "a RAM board offers its store");
        CHECK(MemoryBoard().flatStore() == nullptr, "a board with no region has none to offer");
        std::string err;
        g.ram0->addRegion(ramAt(0x6000, 0x100), err);
        CHECK(g.ram0->flatStore() == at, "a new region leaves it where it was");
        g.m.power();
        CHECK(g.ram0->flatStore() == at, "and so does POWER");
    }

    // POWER loses the RAM, and the bus is not told that the decode changed. It did not.
    compare("POWER, then run", "all", [](Rig& g) {
        g.m.debug.run(500, false);
        g.m.power();
        g.boot();
        g.m.debug.run(3000, false);
    });

    // RESTORE replaces every byte. The guest goes on from the snapshot, in the same RAM.
    compare("RESTORE, then run", "all", [](Rig& g) {
        const std::string path =
            (std::filesystem::temp_directory_path() / "altairsim-fastpath-test.snap").string();
        std::string err;
        std::vector<std::string> notes;
        uint8_t* at = g.ram0->flatStore();
        g.m.debug.run(1000, false);
        CHECK(g.m.snapshot(path, err), ("snapshot: " + err).c_str());
        const uint8_t then = g.ram0->storeAt(0x3001);
        g.m.debug.run(1000, false);
        CHECK(g.ram0->storeAt(0x3001) != then, "the guest changed the RAM after the snapshot");
        CHECK(g.m.restore(path, err, notes), ("restore: " + err).c_str());
        CHECK(g.ram0->storeAt(0x3001) == then, "RESTORE puts the byte back");
        CHECK(g.ram0->flatStore() == at, "in the same store");
        g.m.debug.run(1500, false);
        std::error_code ec;
        std::filesystem::remove(path, ec);
    });

    // BREAK MEM W stops BEFORE the write, so nothing may take the byte first.
    compare("BREAK MEM W, then run", "all", [](Rig& g) {
        g.ram0->poke(0x3001, 0xA5);
        int id = g.m.debug.add(BreakKind::MemWrite, 0x3001, 0x3001);
        RunResult r = g.m.debug.run(0);
        CHECK(r.why == StopReason::Breakpoint && r.pc == 0x0117, "it stops on the STA");
        CHECK(g.ram0->storeAt(0x3001) == 0xA5, "and the byte is not written");
        std::string err;
        CHECK(g.m.debug.remove(id, err), "the breakpoint goes");
        r = g.m.debug.run(0);
        CHECK(r.why == StopReason::Halted, "and the program runs to its HLT");
    });
}
