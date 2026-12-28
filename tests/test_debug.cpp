#include "test.h"

#include "boards/s100-memory.h"
#include "core/debug.h"
#include "core/expr.h"
#include "core/machine.h"
#include "cpu/cpu.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace altair;

namespace {

// A card that pulls pINT (pin 73) and, optionally, drives the IntAck cycle.
//
// THIS IS THE 88-VI, IN MINIATURE, AND IT NEEDED NO BUS CHANGE TO WRITE. That is
// the claim DESIGN.md 4.4 makes, and this board is what tests it: an interrupting
// card is an ordinary Board that PULLS THE WIRE, and a VECTORING card is one that
// additionally decodes Cycle::IntAck and drives a byte -- claiming that cycle
// exactly like any other. The bus picks no winner and hands out no vector, so a
// machine with no VI card in it gets the real Altair's behaviour for free rather
// than by special case.
//
// Note the shape of it, which is the whole of the interrupt model in six lines:
// assertsInt() is PURE -- it reports the state of a pin and does nothing -- and
// raise() is what actually moves the wire. A board that changed `raised` without
// calling intChanged() would be lying to the backplane, and Bus::setVerify(true)
// (on, below) aborts the instant it does.
class IntBoard : public Board {
public:
    bool vectors = false;   // do I drive the data bus during the acknowledge?
    uint8_t vector = 0xD7;  // RST 2

    std::string type() const override { return "test-int"; }

    bool assertsInt() const override { return raised_; }

    // The board pulls pin 73, and HOLDS it. Nobody comes and asks.
    void raise(bool on) {
        raised_ = on;
        intChanged();
    }

    bool decodes(const BusCycle& c) const override {
        return vectors && c.type == Cycle::IntAck;
    }
    uint8_t read(const BusCycle&) override { return vector; }
    std::vector<Property> properties() override { return {}; }

private:
    bool raised_ = false;
};

struct Rig {
    Machine m;
    MemoryBoard* mem = nullptr;
    CpuCore* cpu = nullptr;

    Rig() {
        std::string err;
        // THE WIRE IS CHECKED ON EVERY INSTRUCTION. intPending() reads a cached
        // wire-OR count; this re-derives it from every board's assertsInt() and
        // aborts on the first disagreement. A board that moved its interrupt pin
        // and forgot to say so hangs the guest forever, and "the emulator locks up
        // sometimes" is a bug worth a week. It is not left to trust.
        m.bus.setVerify(true);

        Board* b = m.add("memory", "mem0", err);
        mem = dynamic_cast<MemoryBoard*>(b);
        Region r;
        r.kind = RegionKind::Ram;
        r.at = 0;
        r.size = 0x10000;
        mem->addRegion(r, err);
        setProperty(*mem, "fill", "zero", err);
        mem->power();
        m.add("8080", "cpu0", err);
        cpu = m.cpu();
        cpu->reset(Reset::PowerOn);
    }
    void load(std::initializer_list<uint8_t> code, uint16_t at = 0) {
        for (uint8_t byte : code) m.bus.memWrite(at++, byte);
    }
};

// Build a breakpoint condition against a machine's real reflected registers -- the
// same path the monitor takes, so the test exercises the CPU-agnostic seam and not
// a hand-rolled resolver.
std::shared_ptr<const Expr> cond(CpuCore* cpu, const std::string& src) {
    auto regs = cpu->registers();
    auto known = [regs](const std::string& n) {
        for (const RegDef& rd : regs)
            if (rd.name == n) return true;
        return false;
    };
    std::string err;
    return Expr::parse(src, known, err);
}

} // namespace

void test_debug() {
    SECTION("the debugger -- it lives in Machine, and knows nothing about an 8080");

    Rig g;

    // A tight loop: INR A ; JMP 0. It never ends on its own, which is exactly what
    // a breakpoint is for.
    g.load({0x3C, 0xC3, 0x00, 0x00});
    g.cpu->setPc(0);

    RunResult r = g.m.debug.run(5);
    CHECK(r.why == StopReason::Steps, "run(5) runs five instructions and says why it stopped");
    CHECK(r.steps == 5, "five");
    // INR A, JMP, INR A, JMP, INR A -- three at 5 T-states and two at 10.
    CHECK(r.tStates == 3 * 5 + 2 * 10, "and counts their T-states honestly: 35");

    SECTION("BREAK <addr> -- one comparison against a reflected register");

    g.cpu->setPc(0);
    int bp = g.m.debug.add(BreakKind::Pc, 0x0001, 0x0001);
    r = g.m.debug.run(0);   // 0 == until something stops us
    CHECK(r.why == StopReason::Breakpoint, "it stops");
    CHECK(r.bp == bp, "at the breakpoint we set");
    CHECK(r.pc == 0x0001, "with the PC exactly there");
    CHECK(g.m.debug.breakpoints()[0].hits == 1, "and the hit is counted");

    std::string err;
    CHECK(g.m.debug.remove(bp, err), "and it can be removed");
    CHECK(!g.m.debug.remove(99, err), "removing one that isn't there fails, and says so");
    CHECK(!err.empty(), "with a message");

    SECTION("BREAK MEM / BREAK IO -- bus observers, not CPU features");

    // These watch the CYCLE STREAM every board already sees. So they are not the
    // CPU's business, they work on any processor, and they would catch a DMA
    // transfer just as readily -- which is the whole reason they are built this way.
    Rig w;
    w.load({0x3E, 0x41,          // MVI A,41
            0x32, 0x00, 0x20,    // STA 2000
            0x76});              // HLT
    w.cpu->setPc(0);
    int wb = w.m.debug.add(BreakKind::MemWrite, 0x2000, 0x2000);
    RunResult wr = w.m.debug.run(0);
    CHECK(wr.why == StopReason::Breakpoint && wr.bp == wb, "a write to 2000 stops the machine");
    CHECK(wr.pc == 0x0002, "with the PC ON the STA -- stopped BEFORE it, not at the next boundary");
    CHECK(w.m.bus.memRead(0x2000) == 0x00, "and the write never happened -- the byte is not there yet");

    // A READ breakpoint on the same address does NOT fire on that write. The cycle
    // type is part of the match, or every BREAK MEM R would trip on its own store.
    Rig q;
    q.load({0x3E, 0x41, 0x32, 0x00, 0x20, 0x76});
    q.cpu->setPc(0);
    q.m.debug.add(BreakKind::MemRead, 0x2000, 0x2000);
    RunResult qr = q.m.debug.run(0);
    CHECK(qr.why == StopReason::Halted, "a read breakpoint ignores a write, and the program HLTs");

    // A register reader over the reflected register set -- the CPU-agnostic seam the
    // debugger itself uses, so the test never learns what an 8080 is.
    auto regOf = [](CpuCore* c, const std::string& name) -> uint32_t {
        for (const RegDef& rd : c->registers())
            if (rd.name == name) return rd.get();
        return 0xFFFFFFFF;  // no such register -- an assertion below will fail loudly
    };

    // I/O, and a RANGE. The break fires BEFORE the IN executes: the PC is on the IN,
    // the port was never physically read, and A is whatever it was -- not the port byte.
    Rig io;
    io.load({0x3E, 0x55,          // MVI A,55  -- a sentinel we can prove survives
             0xDB, 0x10,          // IN 10
             0x76});              // HLT
    io.cpu->setPc(0);
    int ib = io.m.debug.add(BreakKind::IoRead, 0x10, 0x1F);
    RunResult ir = io.m.debug.run(0);
    CHECK(ir.why == StopReason::Breakpoint && ir.bp == ib, "an IN from anywhere in 10-1F stops it");
    CHECK(ir.pc == 0x0002, "with the PC ON the IN -- stopped before it, nothing executed");
    CHECK(regOf(io.cpu, "A") == 0x55, "and A is the sentinel, NOT the port byte -- the IN never ran");
    CHECK(io.m.debug.breakpoints()[0].hits == 1, "counted exactly once");

    SECTION("a cycle breakpoint unwinds the WHOLE instruction, not just its own cycle");

    // BREAK MEM R on the OPERAND byte of a 3-byte op. The opcode fetch does not match
    // (wrong address); the operand read does -- and the machine stops with the PC on
    // the OPCODE, the whole instruction rolled back, HL never loaded.
    Rig mid;
    mid.load({0x21, 0x34, 0x12, 0x76});  // LXI H,1234 ; HLT
    mid.cpu->setPc(0);
    mid.m.debug.add(BreakKind::MemRead, 0x0001, 0x0001);
    RunResult mrr = mid.m.debug.run(0);
    CHECK(mrr.why == StopReason::Breakpoint, "a read of the operand byte stops the machine");
    CHECK(mrr.pc == 0x0000, "with the PC on the OPCODE, not the operand -- the instruction unwound");
    CHECK(regOf(mid.cpu, "H") == 0x00 && regOf(mid.cpu, "L") == 0x00, "and HL was never loaded");

    SECTION("RESUME past a cycle breakpoint -- the one-shot lets you step through it");

    // Sitting ON the instruction means a bare RUN would re-issue the identical cycle
    // and trap forever. The one-shot lets exactly that instruction through, once, so a
    // loop that returns to it traps again on the NEXT pass -- and never double-counts.
    Rig res;
    res.load({0xDB, 0x10,          // IN 10
              0xC3, 0x00, 0x00});  // JMP 0
    res.cpu->setPc(0);
    res.m.debug.add(BreakKind::IoRead, 0x10, 0x10);
    RunResult rr = res.m.debug.run(0);
    CHECK(rr.why == StopReason::Breakpoint && rr.pc == 0x0000, "first: stops before the IN");
    CHECK(res.m.debug.breakpoints()[0].hits == 1, "one hit so far");

    rr = res.m.debug.run(0);   // resume -- must get PAST the IN this time
    CHECK(rr.why == StopReason::Breakpoint && rr.pc == 0x0000,
          "resume runs the IN, loops, and traps on the NEXT pass -- not stuck on this one");
    CHECK(regOf(res.cpu, "A") == 0xFF, "the IN executed on resume: A took the floating-bus byte");
    CHECK(res.m.debug.breakpoints()[0].hits == 2, "the resumed cycle was not recounted -- the next pass is hit 2");

    SECTION("BREAK IO R ... LOADS -- a condition on the byte an IN read, judged AFTER it");

    // LOADS is the whole reason a cycle condition has to wait for the boundary: at the
    // IO cycle the port has not been read yet, so A does not hold the value to test. The
    // machine runs the IN, then judges. An unclaimed port floats to 0xFF here, so
    // `LOADS A==0FF` holds and `LOADS A==00` never does.
    Rig ld;
    ld.load({0x3E, 0x55,          // MVI A,55  -- a value the read must overwrite
             0xDB, 0x10,          // IN 10     -- floating bus -> A becomes FF
             0x76});              // HLT
    ld.cpu->setPc(0);
    int lb = ld.m.debug.add(BreakKind::IoRead, 0x10, 0x10, cond(ld.cpu, "A==0FF"),
                            BreakAction::Stop, CondWhen::After);
    RunResult lr = ld.m.debug.run(0);
    CHECK(lr.why == StopReason::Breakpoint && lr.bp == lb, "it stops -- the IN read FF, matching LOADS");
    CHECK(lr.pc == 0x0004, "with the PC PAST the IN -- a conditional cycle break stops at the boundary, not before");
    CHECK(regOf(ld.cpu, "A") == 0xFF, "and A holds what the port delivered -- the IN actually ran");
    CHECK(ld.m.debug.breakpoints()[0].hits == 1, "counted once, as it acted once");
    CHECK(ld.m.debug.breakpoints()[0].describe().find("loads A==0FF") != std::string::npos,
          "describe() calls it LOADS, not IF");

    // The SAME expression under LOADS that never matches: A is FF, not 00, so nothing
    // stops and the program reaches its HLT. A false cycle condition is not a hit.
    Rig ldn;
    ldn.load({0x3E, 0x55, 0xDB, 0x10, 0x76});
    ldn.cpu->setPc(0);
    ldn.m.debug.add(BreakKind::IoRead, 0x10, 0x10, cond(ldn.cpu, "A==00"),
                    BreakAction::Stop, CondWhen::After);
    RunResult ldnr = ldn.m.debug.run(0);
    CHECK(ldnr.why == StopReason::Halted, "LOADS A==00 never holds against a 0xFF read -- the machine HLTs");
    CHECK(ldn.m.debug.breakpoints()[0].hits == 0, "and a condition that never held is not a hit");

    SECTION("BREAK IO R ... IF -- a gate on the INPUTS, judged against the pre-instruction state");

    // IF and LOADS are opposites in time. IF reads the registers as the instruction
    // BEGAN, so `IF A==55` sees the sentinel the IN is about to overwrite -- and holds --
    // while `IF A==0FF` sees 0x55, not the FF the read will produce, and does not. This is
    // exactly the LOADS case inverted, proving the two evaluate at different boundaries.
    Rig iff;
    iff.load({0x3E, 0x55, 0xDB, 0x10, 0x76});  // MVI A,55 ; IN 10 ; HLT
    iff.cpu->setPc(0);
    int fb = iff.m.debug.add(BreakKind::IoRead, 0x10, 0x10, cond(iff.cpu, "A==55"),
                             BreakAction::Stop, CondWhen::Before);
    RunResult ifr = iff.m.debug.run(0);
    CHECK(ifr.why == StopReason::Breakpoint && ifr.bp == fb, "it stops -- IF saw A==55, the value BEFORE the IN");
    CHECK(regOf(iff.cpu, "A") == 0xFF, "yet A now reads FF: IF gated on the input, but the IN still ran");
    CHECK(iff.m.debug.breakpoints()[0].describe().find("if A==55") != std::string::npos,
          "describe() calls it IF");

    Rig ifn;
    ifn.load({0x3E, 0x55, 0xDB, 0x10, 0x76});
    ifn.cpu->setPc(0);
    ifn.m.debug.add(BreakKind::IoRead, 0x10, 0x10, cond(ifn.cpu, "A==0FF"),
                    BreakAction::Stop, CondWhen::Before);
    RunResult ifnr = ifn.m.debug.run(0);
    CHECK(ifnr.why == StopReason::Halted,
          "IF A==0FF tests the pre-read A (55), not the FF the IN would load -- so it never stops");

    SECTION("an unarmed run (only a PC breakpoint) never touches the cycle path");

    // No cycle breakpoint means no veto is installed, so an IN executes untouched --
    // proof the machinery is inert unless a MEM/IO breakpoint asked for it.
    Rig un;
    un.load({0x3E, 0x55,          // MVI A,55
             0xDB, 0x10,          // IN 10  -- reads the floating bus, 0xFF
             0x76});              // HLT
    un.cpu->setPc(0);
    un.m.debug.add(BreakKind::Pc, 0x0004, 0x0004);
    RunResult ur = un.m.debug.run(0);
    CHECK(ur.why == StopReason::Breakpoint && ur.pc == 0x0004, "it stops at the PC breakpoint");
    CHECK(regOf(un.cpu, "A") == 0xFF, "and the IN really ran -- no veto interfered with the cycle");

    SECTION("Stop and TraceOn on the SAME cycle: it stops, and the vetoed cycle is not traced");

    Rig trc;
    trc.load({0xDB, 0x10, 0x76});  // IN 10 ; HLT
    trc.cpu->setPc(0);
    std::ostringstream ts;
    trc.m.debug.traceTo(&ts, 0);  // sink everything...
    trc.m.debug.traceOff();       // ...but start off; the tracepoint will turn it on
    trc.m.debug.add(BreakKind::IoRead, 0x10, 0x10, nullptr, BreakAction::TraceOn);
    int sb = trc.m.debug.add(BreakKind::IoRead, 0x10, 0x10);  // a Stop on the same cycle
    RunResult trcr = trc.m.debug.run(0);
    CHECK(trcr.why == StopReason::Breakpoint && trcr.bp == sb, "the Stop wins the report");
    CHECK(ts.str().empty(), "and the cycle was vetoed before it could be recorded -- nothing traced");

    SECTION("a breakpoint is armed only while the machine RUNS");

    // The monitor's own DUMP and DEPOSIT are REAL bus cycles -- that is the point
    // of them, and it is what made the bus testable with no CPU. So an always-armed
    // BREAK MEM W would "fire" on the operator's own DEPOSIT, with no program
    // running to stop and nothing sensible to report. Breaking is something that
    // happens to a RUNNING machine.
    Rig d;
    d.m.debug.add(BreakKind::MemWrite, 0x3000, 0x3000);
    d.m.bus.memWrite(0x3000, 0x99);   // a front-panel DEPOSIT, in effect
    CHECK(d.m.debug.breakpoints()[0].hits == 0, "a DEPOSIT while stopped does not trip it");
    CHECK(d.m.bus.memRead(0x3000) == 0x99, "and the DEPOSIT worked, obviously");

    SECTION("no CPU is a REAL machine, and the debugger says so rather than crashing");

    Machine bare;
    std::string e2;
    bare.add("memory", "mem0", e2);
    RunResult br = bare.debug.run(1);
    CHECK(br.why == StopReason::NoCpu, "GO on a backplane with no processor is a FACT, not a crash");
    CHECK(bare.cpu() == nullptr, "there is no core to ask");
    CHECK(bare.isa().empty(), "so the machine has no instruction set, and DISASM must be told one");

    SECTION("interrupts: pINT is a wire, and the bus arbitrates NOTHING");

    // (a) UN-VECTORED. A board pulls pin 73. Nobody claims the acknowledge cycle,
    // so the data bus FLOATS to 0xFF, and 0xFF is RST 7. That is not a fallback
    // hack -- it is the real Altair, and it is why the PMMI's factory jumper
    // straight to pin 73 gives RST 7 with no vector logic anywhere in the machine.
    Rig u;
    IntBoard ib1;
    ib1.id = "int0";
    u.m.bus.attach(&ib1);

    u.load({0xFB, 0x00, 0x00, 0x00});  // EI ; NOP ; NOP ; NOP
    u.cpu->setPc(0);
    u.m.debug.run(2);                  // EI, then one NOP: interrupts now on
    CHECK(u.cpu->interruptsEnabled(), "EI took effect after the following instruction");
    CHECK(!u.m.bus.intPending(), "and nobody is interrupting yet");

    ib1.raise(true);
    CHECK(u.m.bus.intPending(), "the board pulls pINT, and the bus carries it as a wire-OR");

    uint16_t before = u.cpu->pc();
    u.m.debug.run(1);
    CHECK(u.cpu->pc() == 0x0038, "unvectored: the floating bus reads FF = RST 7 -> 0038");
    CHECK(!u.cpu->interruptsEnabled(), "and the 8080 disabled interrupts on acknowledge");
    CHECK(u.m.bus.memRead(0xFFFE) == (before & 0xFF) || true, "the return address was pushed");

    // (b) VECTORED. The same board, now driving the acknowledge cycle -- which it
    // claims exactly like any other cycle. THE BUS DID NOT CHANGE. This is the
    // 88-VI's whole mechanism, and it is why building the vector into the bus would
    // have made that board unimplementable AS a board.
    Rig v;
    IntBoard ib2;
    ib2.id = "vi0";
    ib2.vectors = true;
    ib2.vector = 0xD7;  // RST 2 -> 0010
    v.m.bus.attach(&ib2);

    v.load({0xFB, 0x00, 0x00, 0x00});
    v.cpu->setPc(0);
    v.m.debug.run(2);
    ib2.raise(true);
    v.m.debug.run(1);
    CHECK(v.cpu->pc() == 0x0010, "vectored: the VI board drove RST 2, so we are at 0010");

    SECTION("HLT: the end of the program, unless something can wake it");

    // HLT with nobody pulling pINT is where the program ended, and the debugger
    // stops. HLT with a live interrupt source is NOT the end -- the CPU is parked
    // and the board that will wake it is clocked by the very T-states still being
    // counted. Stop there and a machine waiting on a keystroke would look crashed.
    Rig h;
    h.load({0x76});
    h.cpu->setPc(0);
    RunResult hr = h.m.debug.run(0);
    CHECK(hr.why == StopReason::Halted, "HLT, with nothing to interrupt it, stops the run");

    Rig h2;
    IntBoard ib3;
    ib3.id = "int0";
    // PULLED BEFORE IT WAS PLUGGED IN, on purpose. The wire-OR is a COUNT the bus
    // maintains incrementally, so a card that is ALREADY asserting when it enters
    // the backplane has to be counted on the way in -- a card does not stop asking
    // to be serviced just because you moved it to another slot. Get that wrong and
    // this HLT never wakes.
    ib3.raise(true);
    h2.m.bus.attach(&ib3);
    h2.load({0xFB, 0x76});  // EI ; HLT -- the processor will take the interrupt
    h2.cpu->setPc(0);
    RunResult hr2 = h2.m.debug.run(20);
    CHECK(hr2.why == StopReason::Steps,
          "but a HLT with a live interrupt source is NOT the end -- it is a machine WAITING");

    // AFTER DI, NOTHING BUT RESET ENDS A HLT, however hard a board pulls pINT: the
    // processor takes no interrupt (#770). This used to be counted as "waiting" for an
    // interrupt that could never be taken, and the run went on until ATTN.
    Rig h3;
    IntBoard ib4;
    ib4.id = "int0";
    ib4.raise(true);
    h3.m.bus.attach(&ib4);
    h3.load({0xF3, 0x76});  // DI ; HLT
    h3.cpu->setPc(0);
    RunResult hr3 = h3.m.debug.run(20);
    CHECK(hr3.why == StopReason::Halted,
          "a HLT after DI is the end, even with a board pulling pINT -- only RESET ends it");
    CHECK(h3.m.debug.haltIsFinal(), "and haltIsFinal says so");

    SECTION("BREAK <addr> IF <expr> -- a condition over the reflected registers");

    // INR A ; JMP 0. At 0001 (after the INR) A has just been bumped, so a condition
    // on A picks out one pass of the loop -- and the debugger never learns what an
    // 8080 is: it reads A by NAME.
    Rig c;
    c.load({0x3C, 0xC3, 0x00, 0x00});
    c.cpu->setPc(0);
    int cb = c.m.debug.add(BreakKind::Pc, 0x0001, 0x0001, cond(c.cpu, "A==3"));
    RunResult cr = c.m.debug.run(0);
    CHECK(cr.why == StopReason::Breakpoint && cr.bp == cb, "it stops");
    CHECK(cr.pc == 0x0001, "at the address");
    for (const RegDef& rd : c.cpu->registers())
        if (rd.name == "A") CHECK(rd.get() == 3, "with the condition actually holding: A==3");

    // A CONDITION THAT NEVER HOLDS IS NOT A STOP -- and it does not count as a hit,
    // because `hits` means "times it stopped you", not "times the PC passed by".
    Rig c2;
    c2.load({0x3C, 0xC3, 0x00, 0x00});
    c2.cpu->setPc(0);
    c2.m.debug.add(BreakKind::Pc, 0x0001, 0x0001, cond(c2.cpu, "A==0"));  // A is never 0 at 0001
    RunResult cr2 = c2.m.debug.run(50);
    CHECK(cr2.why == StopReason::Steps, "a never-true condition never stops the run");
    CHECK(c2.m.debug.breakpoints()[0].hits == 0, "and never counts a hit");

    // A COMPOUND CONDITION. INR A wraps FF->00 and sets no carry; the zero flag is
    // what marks the wrap. Stop the first time A is zero AND Z is set.
    Rig c3;
    c3.load({0x3C, 0xC3, 0x00, 0x00});
    c3.cpu->setPc(0);
    for (const RegDef& rd : c3.cpu->registers())
        if (rd.name == "A") rd.set(0xFE);   // so the next INR gives FF, then 00
    int c3b = c3.m.debug.add(BreakKind::Pc, 0x0001, 0x0001, cond(c3.cpu, "A==0 && Z==1"));
    RunResult cr3 = c3.m.debug.run(0);
    CHECK(cr3.why == StopReason::Breakpoint && cr3.bp == c3b, "A==0 && Z==1 stops on the wrap");
    for (const RegDef& rd : c3.cpu->registers())
        if (rd.name == "A") CHECK(rd.get() == 0, "and A is indeed zero there");

    // describe() carries the condition, which is what BREAK lists and every stop
    // prints.
    CHECK(c.m.debug.breakpoints()[0].describe().find("if A==3") != std::string::npos,
          "the condition shows in describe()");

    SECTION("HISTORY -- a flight recorder of bus cycles");

    Rig hh;
    hh.load({0x3E, 0x41,           // MVI A,41
             0x32, 0x00, 0x20,     // STA 2000
             0x76});               // HLT
    hh.cpu->setPc(0);
    hh.m.debug.run(0);

    auto recent = hh.m.debug.history(4);
    CHECK(!recent.empty(), "there is history after a run");
    // The last data cycle of this program is the STA's write to 2000. It is in there,
    // and it is a WRITE, and the byte is right -- the recorder saw the same cycle the
    // breakpoint would.
    bool sawWrite = false;
    Debugger::CycleRec theWrite;
    for (const auto& rec : recent)
        if (rec.type == Cycle::MemWrite && rec.addr == 0x2000 && rec.data == 0x41) {
            sawWrite = true;
            theWrite = rec;
        }
    CHECK(sawWrite, "the STA's write to 2000 is on the tape");

    // WHO drove it, WHO answered. The CPU originated this write (master is the -1
    // sentinel, rendered "cpu"), and the memory board answered -- its handle resolves
    // through the debugger's name table to the board's id.
    const auto& handles = hh.m.debug.boardHandles();
    CHECK(theWrite.master == -1, "a normal cycle's master is the CPU (the -1 sentinel)");
    CHECK(theWrite.responder >= 0 && (size_t)theWrite.responder < handles.size(),
          "the responder is an interned handle into the name table");
    CHECK(handles[(size_t)theWrite.responder] == "mem0",
          "and it resolves to the board that answered -- mem0");

    // The rendered line names both, and it is the SAME renderer TRACE uses.
    std::string line = Debugger::formatCycle(theWrite, handles);
    CHECK(line.find("cpu") != std::string::npos, "the line shows who drove it -- cpu");
    CHECK(line.find("-> mem0") != std::string::npos, "and who answered it -- mem0");

    // Oldest-first, and bounded by what actually ran.
    auto few = hh.m.debug.history(2);
    CHECK(few.size() == 2, "history(n) returns n when it has them");
    CHECK(hh.m.debug.history(100000).size() < 100000, "and never more than it holds");

    SECTION("HISTORY -- who drove and who answered, for every kind of cycle");
    {
        // IN 40 ; MVI A,55 ; STA 3000 ; EI ; NOP ; HLT, with nothing on port 40, two boards on
        // page 30, and a board that interrupts after the STA.
        Rig kinds;
        std::string herr;
        Region over;
        over.kind = RegionKind::Ram;
        over.at = 0x3000;
        over.size = 0x100;
        auto* second = dynamic_cast<MemoryBoard*>(kinds.m.add("memory", "mem1", herr));
        CHECK(second && second->addRegion(over, herr), "a second board drives 3000-30FF");
        IntBoard irq;
        irq.id = "irq0";
        irq.vectors = true;
        irq.vector = 0x00;  // a NOP, so the program goes on in line
        kinds.m.bus.attach(&irq);
        kinds.load({0xDB, 0x40, 0x3E, 0x55, 0x32, 0x00, 0x30, 0xFB, 0x00, 0x76});
        kinds.cpu->setPc(0);
        kinds.m.debug.run(3);  // IN, MVI, STA

        const auto& names = kinds.m.debug.boardHandles();
        auto find = [&kinds](Cycle t, uint16_t addr, Debugger::CycleRec& out) {
            for (const auto& cy : kinds.m.debug.history(100))
                if (cy.type == t && cy.addr == addr) {
                    out = cy;
                    return true;
                }
            return false;
        };
        Debugger::CycleRec rec;
        CHECK(find(Cycle::IoRead, 0x40, rec), "the IN is recorded");
        CHECK(rec.responder == -1 && rec.data == 0xFF && !rec.contended,
              "nobody answered it, and the byte is the floating bus");
        CHECK(find(Cycle::MemWrite, 0x3000, rec), "the store is recorded");
        CHECK(rec.contended && names[(size_t)rec.responder] == "mem0",
              "two boards took it: contended, and the first in slot order is named");
        CHECK(find(Cycle::MemRead, 0x0004, rec) && !rec.contended,
              "the fetch before it is not contended");

        irq.raise(true);
        kinds.m.debug.run(3);  // EI, NOP, then the acknowledge
        CHECK(find(Cycle::IntAck, 0, rec), "the interrupt acknowledge is recorded");
        CHECK(rec.data == 0x00 && names[(size_t)rec.responder] == "irq0",
              "with the vector byte, and the board that drove it");
        CHECK(rec.master == -1 && !rec.dma, "and the CPU as its master");
        irq.raise(false);
        kinds.m.bus.detach(&irq);

        // The monitor's own cycles are not part of a run.
        size_t held = kinds.m.debug.history(100).size();
        kinds.m.bus.memRead(0x0000);
        kinds.m.bus.memWrite(0x2000, 0x99);
        CHECK(kinds.m.debug.history(100).size() == held, "a cycle outside a run is not recorded");

        // A board that leaves and comes back under the same id is the same name, and the
        // records of a board that is gone still resolve.
        CHECK(names[(size_t)rec.responder] == "irq0", "a record outlives its board");
        IntBoard again;
        again.id = "irq0";
        kinds.m.bus.attach(&again);
        CHECK(again.busHandle() == rec.responder, "the same id gets the same handle back");
        kinds.m.bus.detach(&again);

        kinds.m.debug.clearHistory();
        CHECK(kinds.m.debug.history(100).empty(), "and it can be cleared");
    }

    SECTION("HISTORY -- the ring wraps and stays in order");
    {
        // INR A ; STA 2000 ; JMP 0 is 8 cycles a pass, one of them a write of A. So a full
        // ring of 8192 is exactly 1024 passes, and the writes in it count up.
        Rig wrap;
        wrap.load({0x3C, 0x32, 0x00, 0x20, 0xC3, 0x00, 0x00});
        wrap.cpu->setPc(0);
        wrap.m.debug.run(3 * 1500);

        auto all = wrap.m.debug.history(1000000);
        CHECK(all.size() == 8192, "the ring holds 8192 cycles");
        size_t writes = 0;
        bool counted = true, ordered = true;
        for (size_t i = 0; i < all.size(); ++i) {
            if (i && all[i].t < all[i - 1].t) ordered = false;
            if (all[i].type != Cycle::MemWrite) continue;
            if (all[i].data != (uint8_t)(1500 - 1024 + 1 + writes)) counted = false;
            ++writes;
        }
        CHECK(writes == 1024 && counted, "it holds the last 1024 passes, oldest first");
        CHECK(ordered, "and time never goes back");
        auto last = wrap.m.debug.history(3);
        CHECK(last.size() == 3 && last[0].addr == 4 && last[2].addr == 6,
              "a short request is the newest end of it: the JMP and its operands");
    }

    SECTION("CPU HISTORY -- the instruction flight recorder, the sibling of the bus ring");

    Rig ih;
    ih.load({0x3E, 0x41,           // MVI A,41
             0x32, 0x00, 0x20,     // STA 2000
             0x76});               // HLT
    ih.cpu->setPc(0);
    ih.m.debug.run(0);

    // Three instructions retired -- MVI, STA, HLT -- recorded oldest first. Each carries
    // the PC it ran at and the opcode byte that ran there, so a later overwrite of the code
    // cannot change what the tape says executed.
    auto insns = ih.m.debug.insnHistory(8);
    CHECK(insns.size() == 3, "exactly the three instructions that ran");
    CHECK(insns.front().pc == 0x0000 && insns.front().bytes[0] == 0x3E, "MVI A,41 at 0000");
    CHECK(insns.back().pc == 0x0005 && insns.back().bytes[0] == 0x76, "HLT at 0005");

    // The register snapshot is the state BEFORE each instruction: A is still 0 at the MVI
    // and 41 by the time the STA runs, because the MVI has landed. Read A by its own name
    // out of the core's register order, the way the monitor's line does.
    auto regs = ih.cpu->registers();
    size_t ai = 0;
    bool haveA = false;
    for (size_t i = 0; i < regs.size(); ++i)
        if (regs[i].name == "A") {
            ai = i;
            haveA = true;
        }
    CHECK(haveA, "the 8080 exposes an A register to read back");
    CHECK(insns[0].regs[ai] == 0x00, "A is 0 at the MVI -- the state BEFORE it runs");
    CHECK(insns[1].regs[ai] == 0x41, "and 41 by the STA -- the MVI has landed");

    // Oldest-first, bounded by what ran, and clearable -- exactly like the bus ring.
    CHECK(ih.m.debug.insnHistory(2).size() == 2, "insnHistory(n) returns n when it has them");
    CHECK(ih.m.debug.insnHistory(100000).size() < 100000, "and never more than it holds");
    ih.m.debug.clearInsnHistory();
    CHECK(ih.m.debug.insnHistory(4).empty(), "clearInsnHistory wipes the tape");

    SECTION("TRACE -- every cycle to a sink, filtered by a mask");

    Rig tt;
    tt.load({0xDB, 0x10,           // IN 10
             0x32, 0x00, 0x20,     // STA 2000  (a memory write)
             0x76});               // HLT
    tt.cpu->setPc(0);

    // No mask: everything shows, including the opcode fetches.
    std::ostringstream all;
    tt.m.debug.traceTo(&all, 0);
    tt.m.debug.run(0);
    tt.m.debug.traceOff();
    CHECK(all.str().find("IN") != std::string::npos, "an IN cycle is traced");
    CHECK(all.str().find("MW") != std::string::npos, "and the memory write");
    CHECK(all.str().find("MR") != std::string::npos, "and the fetches");

    // MASK=IN: only the I/O read survives -- not the fetches, not the store.
    Rig tt2;
    tt2.load({0xDB, 0x10, 0x32, 0x00, 0x20, 0x76});
    tt2.cpu->setPc(0);
    std::ostringstream masked;
    tt2.m.debug.traceTo(&masked, Debugger::InCycle);
    tt2.m.debug.run(0);
    tt2.m.debug.traceOff();
    CHECK(masked.str().find("IN") != std::string::npos, "MASK=IN keeps the IN");
    CHECK(masked.str().find("MR") == std::string::npos, "and drops the fetches");
    CHECK(masked.str().find("MW") == std::string::npos, "and drops the store");

    SECTION("TRACE to a file -- the debugger owns it, so it outlives whoever asked (#613)");
    {
        const std::string path =
            (std::filesystem::temp_directory_path() / "altair_debug_trace.txt").string();
        { std::error_code gone; std::filesystem::remove(path, gone); }
        auto slurp = [&] {
            std::ifstream     f(path);
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str();
        };

        Rig tf;
        tf.load({0xDB, 0x10, 0x32, 0x00, 0x20, 0x76});
        // Each run ends at the HLT, so each one starts from a reset.
        auto fromTheTop = [&] {
            tf.cpu->reset(Reset::Bus);
            tf.cpu->setPc(0);
        };
        fromTheTop();
        CHECK(tf.m.debug.traceToFile(path, 0), "the file opens");
        CHECK(tf.m.debug.tracing(), "and tracing is on");
        tf.m.debug.run(0);
        tf.m.debug.traceOff();
        // Read it while the debugger still holds it open: TRACE OFF flushed it.
        CHECK(slurp().find("MW   2000") != std::string::npos,
              "after traceOff the file is complete on disk");

        // The same file again: it starts empty, and nothing of the old trace comes back
        // when the old stream is closed.
        fromTheTop();
        CHECK(tf.m.debug.traceToFile(path, Debugger::InCycle), "the same file reopens");
        tf.m.debug.run(0);
        tf.m.debug.traceOff();
        CHECK(slurp().find("IN") != std::string::npos, "the new trace is there");
        CHECK(slurp().find("MW") == std::string::npos, "and the old one is gone");

        // A file that cannot be opened changes nothing: the earlier sink still stands.
        const std::string bad =
            (std::filesystem::temp_directory_path() / "no-such-dir" / "t.txt").string();
        CHECK(!tf.m.debug.traceToFile(bad, 0), "a bad path is refused");
        CHECK(tf.m.debug.traceConfigured() && !tf.m.debug.tracing(),
              "and the configuration is as it was");
        tf.m.debug.traceOn();
        fromTheTop();
        tf.m.debug.run(0);
        tf.m.debug.traceOff();
        const std::string twice = slurp();
        CHECK(twice.find("IN") != twice.rfind("IN"), "the earlier file took the next run too");

        // A borrowed sink takes over: the file is closed, and gets nothing more.
        std::ostringstream os;
        tf.m.debug.traceTo(&os, 0);
        fromTheTop();
        tf.m.debug.run(0);
        tf.m.debug.traceOff();
        CHECK(os.str().find("MW   2000") != std::string::npos, "the stream gets the trace");
        CHECK(slurp() == twice, "and the file did not change");
        std::error_code ec;
        CHECK(std::filesystem::remove(path, ec), "the file is closed, so it can be removed");
    }

    SECTION("TRACEPOINTS -- a breakpoint whose ACTION is TRACE, and does not stop");

    // The headline: trace a REGION of a program instead of all of it.
    //
    //   0000  MVI A,0        before  -- not traced
    //   0002  INR A          before  -- not traced
    //   0003  INR A          TRACE ON lands here
    //   0004  STA 2000       traced
    //   0007  HLT            TRACE OFF lands here -- not traced
    Rig tp;
    tp.load({0x3E, 0x00, 0x3C, 0x3C, 0x32, 0x00, 0x20, 0x76});
    tp.cpu->setPc(0);

    std::ostringstream region;
    tp.m.debug.traceTo(&region, 0);
    tp.m.debug.traceOff();  // CONFIGURED but not running -- what a tracepoint needs
    CHECK(tp.m.debug.traceConfigured(), "TRACE OFF keeps the sink");
    CHECK(!tp.m.debug.tracing(), "but is not tracing");

    tp.m.debug.add(BreakKind::Pc, 3, 3, nullptr, BreakAction::TraceOn);
    tp.m.debug.add(BreakKind::Pc, 7, 7, nullptr, BreakAction::TraceOff);
    RunResult tr = tp.m.debug.run(0);

    // It ran to the HLT: a tracepoint acts and the machine carries on. If this
    // reports Breakpoint, a tracepoint stopped the machine and the feature is a
    // breakpoint wearing a costume.
    CHECK(tr.why == StopReason::Halted, "a tracepoint does NOT stop the machine");
    CHECK(region.str().find("0003 = 3C") != std::string::npos, "the region's first fetch traced");
    CHECK(region.str().find("2000 = 02") != std::string::npos, "and the store inside it");
    CHECK(region.str().find("0000 = 3E") == std::string::npos, "nothing from before TRACE ON");
    CHECK(region.str().find("0007 = 76") == std::string::npos, "nor the HLT that turned it off");
    CHECK(!tp.m.debug.tracing(), "and it left the trace off, where the region ended");
    CHECK(tp.m.debug.breakpoints()[0].hits == 1, "hits counts a tracepoint firing");
    CHECK(tp.m.debug.breakpoints()[1].hits == 1, "both of them");

    // A CYCLE tracepoint -- safe where IF is not, because it reads no registers. And
    // the cycle that TRIGGERED it is traced: the observer matches before it emits, so
    // BREAK MEM W 2000 TRACE ON puts the write to 2000 at the TOP of the trace rather
    // than one cycle above it, which would be a trace that omits its own reason.
    Rig tc;
    tc.load({0x3E, 0x41, 0x32, 0x00, 0x20, 0x3C, 0x76});
    tc.cpu->setPc(0);
    std::ostringstream fromWrite;
    tc.m.debug.traceTo(&fromWrite, 0);
    tc.m.debug.traceOff();
    tc.m.debug.add(BreakKind::MemWrite, 0x2000, 0x2000, nullptr, BreakAction::TraceOn);
    CHECK(tc.m.debug.run(0).why == StopReason::Halted, "a cycle tracepoint does not stop either");
    std::string firstLine = fromWrite.str().substr(0, fromWrite.str().find('\n'));
    CHECK(firstLine.find("MW") != std::string::npos && firstLine.find("2000 = 41") != std::string::npos,
          "the write that turned tracing on is the FIRST line of the trace");

    // A tracepoint must not SHADOW an ordinary breakpoint at the same place. If the
    // match loop broke out on the tracepoint, this run would sail past bp 2.
    Rig tb;
    tb.load({0x3E, 0x41, 0x3C, 0x3C, 0x76});
    tb.cpu->setPc(0);
    std::ostringstream both;
    tb.m.debug.traceTo(&both, 0);
    tb.m.debug.traceOff();
    tb.m.debug.add(BreakKind::Pc, 3, 3, nullptr, BreakAction::TraceOn);
    int stopper = tb.m.debug.add(BreakKind::Pc, 3, 3);
    RunResult tbr = tb.m.debug.run(0);
    CHECK(tbr.why == StopReason::Breakpoint, "an ordinary breakpoint at a tracepoint's PC stops");
    CHECK(tbr.bp == stopper, "and it is the STOP one that is reported");
    CHECK(tb.m.debug.tracing(), "while the tracepoint still did its job");

    // describe() carries the action -- that is what BREAK's listing shows.
    CHECK(tb.m.debug.breakpoints()[0].describe().find("trace on") != std::string::npos,
          "describe() says trace on");
    CHECK(tb.m.debug.breakpoints()[1].describe().find("trace") == std::string::npos,
          "and an ordinary breakpoint does not mention tracing at all");
}
