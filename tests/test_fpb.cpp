#include "test.h"

#include "boards/northstar-fpb-math.h"
#include "boards/northstar-fpb.h"
#include "boards/s100-memory.h"
#include "cli/monitor.h"
#include "core/debug.h"
#include "core/machine.h"
#include "core/statefile.h"

#include <initializer_list>
#include <sstream>
#include <string>

using namespace altair;

namespace {

// A value in bus order: the sign/exponent byte, then the fraction, least significant
// pair first. reference/NorthStar FPB-A Manual.md §4.3.
FpbValue V(std::initializer_list<uint8_t> bytes) {
    FpbValue v{};
    int i = 0;
    for (uint8_t b : bytes) v[(size_t)i++] = b;
    return v;
}

bool same(const FpbResult& r, const FpbValue& want, uint8_t flags = 0) {
    return r.value == want && r.flags == flags;
}

constexpr uint8_t P6 = 0x60, P8 = 0x80;  // the PREC nibble for 6 and 8 digits

// A busy DATAIN: the board pulls DI7 low, and nothing drives the other seven lines.
constexpr uint8_t kBusy = 0x7F;

// A machine with RAM from 0000 to just below the FPB's page, a processor and the board.
// No RAM may decode the page of the block, because the decode is per page.
struct Rig {
    Machine m;
    NorthStarFpb* fpb = nullptr;
    std::string err;
    uint16_t at = 0x1000;  // where feed() puts the next operand byte

    explicit Rig(const char* cpu = "8080", uint32_t ramSize = 0xDF00) {
        m.bus.setVerify(true);  // re-derive the decode every cycle: the page is not uniform
        auto* mem = dynamic_cast<MemoryBoard*>(m.add("memory", "mem0", err));
        Region r;
        r.kind = RegionKind::Ram;
        r.at = 0;
        r.size = ramSize;
        mem->addRegion(r, err);
        setProperty(*mem, "fill", "zero", err);
        mem->power();
        m.add(cpu, "cpu0", err);
        m.cpu()->reset(Reset::PowerOn);
        fpb = dynamic_cast<NorthStarFpb*>(m.add("fpb", "fpb0", err));
        fpb->power();
    }

    void load(uint16_t addr, std::initializer_list<uint8_t> code) {
        for (uint8_t b : code) m.bus.memWrite(addr++, b);
    }
    // A value in memory as the manual's program keeps it: the exponent byte at `exp`, and
    // the fraction below it, most significant pair at the lowest address.
    void put(uint16_t exp, const FpbValue& v, int n) {
        for (int i = 0; i < n; ++i) m.bus.memWrite((uint16_t)(exp - i), v[(size_t)i]);
    }
    FpbValue get(uint16_t exp, int n) {
        FpbValue v{};
        for (int i = 0; i < n; ++i) v[(size_t)i] = m.bus.memRead((uint16_t)(exp - i));
        return v;
    }
    // One data read of a byte in RAM: a memory read with no M1, as an LDAX makes.
    void feed(uint8_t b, uint8_t status = 0) {
        m.bus.memWrite(at, b);
        m.bus.memRead(at++, status);
    }
    void feed(const FpbValue& v, int n) {
        for (int i = 0; i < n; ++i) feed(v[(size_t)i]);
    }
    uint8_t datain() { return m.bus.memRead(0xDFF1); }
    void restart() { m.bus.memRead(0xDFF2); }
};

// The manual's programs (§3.2, §3.3), assembled byte for byte. MAIN does the power-on
// dummy operation, sets BC, DE and HL, calls FDIV, and writes AA to 02F0 on return.
// FDIV returns with RZ, or jumps to ERROR, which writes EE to 02F0. 8080 code, and the
// same bytes are Z80 code.
constexpr uint16_t kLeft = 0x0203, kRight = 0x0213, kResult = 0x0223, kMark = 0x02F0;

void loadFdiv(Rig& g) {
    g.load(0x0000, {
        0x31, 0x00, 0x80,        // LXI SP,8000H
        0x3A, 0xF2, 0xDF,        // LDA RESTART       ; the power-on dummy operation
        0x3E, 0x20,              // MVI A,2*16
        0x3A, 0x00, 0x00,        // LDA 0
        0x3A, 0x00, 0x00,        // LDA 0
        0x3A, 0x00, 0x00,        // LDA 0
        0x01, 0x03, 0x02,        // LXI B,LEFT
        0x11, 0x13, 0x02,        // LXI D,RIGHT
        0x21, 0x23, 0x02,        // LXI H,RESULT
        0xCD, 0x40, 0x00,        // CALL FDIV
        0x3E, 0xAA,              // MVI A,0AAH
        0x32, 0xF0, 0x02,        // STA MARK
        0x76,                    // HLT
    });
    g.load(0x0030, {             // ERROR:
        0x3E, 0xEE,              // MVI A,0EEH
        0x32, 0xF0, 0x02,        // STA MARK
        0x76,                    // HLT
    });
    g.load(0x0040, {             // FDIV:
        0x3A, 0xF2, 0xDF,        // LDA RSTRT         ;"WAKE UP" FPB
        0x3E, 0x64,              // MVI A,6*16+DIVOP
        0x1A, 0x1B, 0x1A, 0x1B,  // LDAX D / DCX D ...  the right argument
        0x1A, 0x1B, 0x1A,
        0x0A, 0x0B, 0x0A, 0x0B,  // LDAX B / DCX B ...  the left argument
        0x0A, 0x0B, 0x0A,
        0x11, 0xF1, 0xDF,        // LXI D,DATAIN
        0x1A,                    // FDIV1: LDAX D
        0xB7,                    // ORA A
        0xF2, 0x56, 0x00,        // JP FDIV1
        0xE6, 0x0E,              // ANI EBITS
        0x1A, 0x77, 0x2B,        // LDAX D / MOV M,A / DCX H
        0x1A, 0x77, 0x2B,
        0x1A, 0x77, 0x2B,
        0x1A, 0x77,              // LDAX D / MOV M,A
        0xC8,                    // RZ
        0xC3, 0x30, 0x00,        // JMP ERROR
    });
}

// Run the manual's divide on a processor: left / right in 6 digits.
bool runFdiv(const char* cpu, const FpbValue& left, const FpbValue& right, FpbValue& result,
             uint8_t& mark) {
    Rig g(cpu);
    loadFdiv(g);
    g.put(kLeft, left, 4);
    g.put(kRight, right, 4);
    g.m.cpu()->setPc(0);
    RunResult r = g.m.debug.run(0);
    result = g.get(kResult, 4);
    mark = g.m.bus.memRead(kMark);
    return r.why == StopReason::Halted;
}

void busTests() {
    const FpbValue one = V({0x41, 0x00, 0x00, 0x10}), two = V({0x41, 0x00, 0x00, 0x20}),
                   three = V({0x41, 0x00, 0x00, 0x30}), zero = V({0x00, 0x00, 0x00, 0x00});

    SECTION("FPB-A board -- the manual's FDIV program on an 8080 (§3.2, §3.3)");
    {
        FpbValue res;
        uint8_t mark = 0;
        CHECK(runFdiv("8080", one, three, res, mark), "the program runs to its HLT");
        CHECK(res == V({0x40, 0x33, 0x33, 0x33}), "1 / 3 = .333333 lands at HL");
        CHECK(mark == 0xAA, "RZ returned: the status had no error bit");

        CHECK(runFdiv("8080", one, zero, res, mark), "1 / 0 runs to its HLT");
        CHECK(res == zero, "1 / 0 returns zero");
        CHECK(mark == 0xEE, "and the DZ bit sent it to ERROR");
    }

    SECTION("FPB-A board -- the same program on a Z80");
    {
        FpbValue res;
        uint8_t mark = 0;
        CHECK(runFdiv("z80", two, three, res, mark), "the program runs to its HALT");
        CHECK(res == V({0x40, 0x67, 0x66, 0x66}), "2 / 3 = .666667 lands at HL");
        CHECK(mark == 0xAA, "RET Z returned");
    }

    SECTION("FPB-A board -- the block, DATAIN and the status byte (§3.1, §4.2)");
    {
        Rig g;
        CHECK(g.m.bus.memRead(0xDFF0) == 0xFF && g.m.bus.memRead(0xDFF4) == 0xFF &&
                  g.m.bus.memRead(0xDFFC) == 0xFF,
              "the A1 A0 = 00 addresses of the block read FF");
        for (uint16_t a : {0xDFF0, 0xDFF4, 0xDFF8, 0xDFFC, 0xDFF2, 0xDFF6, 0xDFFA, 0xDFFE}) {
            CHECK(g.m.bus.memRead(a) == 0xFF && g.m.bus.lastResponder() == nullptr,
                  "with A0 = 0 the board drives nothing, and the FF is the bus's");
        }
        g.fpb->power();  // the loop read RESTART
        for (uint16_t a : {0xDFF1, 0xDFF5, 0xDFF9, 0xDFFD, 0xDFF3, 0xDFF7, 0xDFFB, 0xDFFF}) {
            g.m.bus.memRead(a);
            CHECK(g.m.bus.lastResponder() == g.fpb, "with A0 = 1 the board answers");
        }
        g.fpb->power();
        CHECK(g.m.bus.memRead(0xDFEF) == 0xFF && g.m.bus.lastResponder() == nullptr,
              "DFEF, below the block, is not decoded");
        CHECK(g.m.bus.memRead(0xE000) == 0xFF && g.m.bus.lastResponder() == nullptr,
              "nor is E000, above it");
        g.m.bus.memWrite(0xDFF1, 0x55);
        CHECK(g.m.bus.lastResponder() == nullptr, "a write is not decoded");

        CHECK(g.datain() == kBusy, "after power, DATAIN is busy");
        g.feed(0x64);
        g.feed(one, 4);
        g.feed(one, 4);
        CHECK(g.fpb->phase() == NorthStarFpb::Phase::Idle,
              "with no RESTART since power, data reads are not taken");

        g.restart();
        CHECK(g.m.bus.memRead(0xDFF2) == 0xFF, "the RESTART read itself reads FF");
        g.feed(P6 | kFpbDiv);
        g.feed(three, 4);
        CHECK(g.datain() == kBusy, "DATAIN is busy while the operands come in");
        g.feed(one, 3);
        CHECK(g.datain() == kBusy, "busy until the last left byte");
        g.feed(one[3]);
        CHECK(g.datain() == 0x80, "then the status: RD, no error");
        CHECK(g.datain() == 0x40 && g.datain() == 0x33 && g.datain() == 0x33 &&
                  g.datain() == 0x33,
              "then the N result bytes, in bus order");
        CHECK(g.datain() == kBusy, "after the result, DATAIN is busy again");
        g.feed(0x99);
        CHECK(g.datain() == kBusy, "and a later data read starts nothing");
    }

    SECTION("FPB-A board -- what is not an operand (§3.1, §5)");
    {
        Rig g;
        g.restart();
        g.feed(P6 | kFpbDiv);
        g.feed(0x99, StM1);         // an opcode fetch
        g.m.bus.setHlda(true);      // a DMA cycle
        g.feed(0x99);
        g.m.bus.setHlda(false);
        g.datain();                 // the board's own block
        g.feed(three, 4);
        g.feed(one, 4);
        CHECK(g.datain() == 0x80, "the operation ran on the bytes it was meant to");
        CHECK(g.datain() == 0x40 && g.datain() == 0x33, "1 / 3: no M1, DMA or DATAIN byte was taken");
    }

    SECTION("FPB-A board -- the error bits in the status byte");
    {
        Rig g;
        const struct {
            uint8_t cmd;
            FpbValue left, right;
            uint8_t status;
            const char* what;
        } cases[] = {
            {P6 | kFpbDiv, one, zero, 0x82, "x / 0: RD and DZ"},
            {P6 | kFpbMul, V({0x7F, 0, 0, 0x50}), V({0x7F, 0, 0, 0x50}), 0x88, "overflow: RD and OF"},
            {P6 | kFpbMul, V({0x01, 0, 0, 0x10}), V({0x01, 0, 0, 0x10}), 0x84, "underflow: RD and UF"},
        };
        for (const auto& c : cases) {
            g.restart();
            g.feed(c.cmd);
            g.feed(c.right, 4);
            g.feed(c.left, 4);
            CHECK(g.datain() == c.status, c.what);
            CHECK(g.datain() == 0x00 && g.datain() == 0x00 && g.datain() == 0x00 &&
                      g.datain() == 0x00,
                  "and the result is zero");
        }
    }

    SECTION("FPB-A board -- RESTART in the middle of an operation starts over");
    {
        Rig g;
        g.restart();
        g.feed(P6 | kFpbAdd);
        g.feed(0x41);
        g.feed(0x00);
        g.restart();
        g.feed(P6 | kFpbDiv);
        g.feed(three, 4);
        g.feed(two, 4);
        CHECK(g.datain() == 0x80, "the second operation completes");
        CHECK(g.datain() == 0x40 && g.datain() == 0x67, "2 / 3, not the add that was cut off");

        g.restart();
        g.feed(P6 | kFpbAdd);
        g.feed(one, 4);
        g.feed(one, 4);
        CHECK(g.datain() == 0x80, "a RESTART with the result not read starts over too");
        CHECK(g.datain() == 0x41 && g.datain() == 0x00 && g.datain() == 0x00 &&
                  g.datain() == 0x20,
              "1 + 1 = 2");
    }

    SECTION("FPB-A board -- a bus reset does not touch it (no RESET* in §5)");
    {
        Rig g;
        g.restart();
        g.feed(P6 | kFpbAdd);
        g.feed(one, 4);
        g.m.reset(Reset::Bus);
        g.feed(one, 4);
        CHECK(g.datain() == 0x80 && g.datain() == 0x41, "the operation goes on across RESET*");
    }

    SECTION("FPB-A board -- moving the base moves the whole block (§2)");
    {
        Rig g("8080", 0x8000);
        CHECK(setProperty(*g.fpb, "base", "9FF0", g.err), "base = 9FF0");
        CHECK(g.m.bus.memRead(0xDFF0) == 0xFF && g.m.bus.lastResponder() == nullptr,
              "DFF0 is not decoded now");
        CHECK(g.m.bus.memRead(0x9FF1) == kBusy && g.m.bus.lastResponder() == g.fpb,
              "9FF1 is");
        g.m.bus.memRead(0x9FF2);
        g.feed(P6 | kFpbDiv);
        g.feed(three, 4);
        g.feed(one, 4);
        g.restart();  // DFF2: nothing there now
        CHECK(g.m.bus.memRead(0x9FF1) == 0x80, "RESTART and DATAIN moved with it");
        CHECK(g.m.bus.memRead(0x9FF1) == 0x40, "and the result comes out at 9FF1");
    }

    SECTION("FPB-A board -- RESTART drives nothing, so RAM can answer that read");
    {
        // RAM through DFFF: the memory board decodes the page of the block too.
        Rig g("8080", 0xE000);
        g.m.bus.memWrite(0xDFF2, 0x5A);
        CHECK(g.m.bus.memRead(0xDFF2) == 0x5A, "the RESTART read gives the RAM byte");
        CHECK(g.m.bus.lastResponder() != nullptr && g.m.bus.lastResponder() != g.fpb,
              "the RAM drove it");
        BusCycle c;
        c.type = Cycle::MemRead;
        c.addr = 0xDFF2;
        CHECK(g.m.bus.respondersTo(c).size() == 1, "one board drives DFF2: no contention");
        CHECK(g.fpb->phase() == NorthStarFpb::Phase::Intake, "and the board restarts");
    }

    SECTION("FPB-A board -- SHOW BUS MAP has one row for the block");
    {
        Rig g;
        Monitor mon(g.m);
        auto ex = [&](const char* cmd) {
            std::ostringstream o;
            mon.exec(cmd, o);
            return o.str();
        };
        const std::string map = ex("SHOW BUS MAP");
        const size_t at = map.find("fpb0");
        CHECK(map.find("DFF0-DFFF  fpb0") != std::string::npos, "the row is the whole block");
        CHECK(at != std::string::npos && map.find("fpb0", at + 1) == std::string::npos,
              "and it is the only row of the board");
        CHECK(ex("WHO DFF1").find("fpb0") != std::string::npos, "WHO DFF1 (DATAIN) says fpb0");
        CHECK(ex("WHO DFF2").find("fpb0") == std::string::npos,
              "WHO DFF2 (RESTART) does not: nothing drives that read");
    }

    SECTION("FPB-A board -- the base property");
    {
        Rig g;
        CHECK(!setProperty(*g.fpb, "base", "DFF3", g.err), "DFF3 is refused");
        CHECK(!setProperty(*g.fpb, "base", "D000", g.err), "D000 is refused");
        CHECK(!setProperty(*g.fpb, "base", "DF00", g.err), "DF00 is refused");
        CHECK(setProperty(*g.fpb, "base", "0FF0", g.err), "0FF0, all four jumpers H");
        CHECK(setProperty(*g.fpb, "base", "FFF0", g.err), "FFF0, all four jumpers G");
    }

    SECTION("FPB-A board -- A1 is RESTART, A0 is DATAIN: A3 and A2 are not decoded");
    {
        Rig g;
        CHECK(setProperty(*g.fpb, "base", "EFF0", g.err), "base = EFF0");
        CHECK(!setProperty(*g.fpb, "decode", "horizon", g.err), "there is no decode property");

        // Each RESTART alias starts an operation; each DATAIN alias gives the next byte.
        const uint16_t restarts[] = {0xEFF2, 0xEFF6, 0xEFFA, 0xEFFE};
        const uint16_t datains[] = {0xEFF1, 0xEFF5, 0xEFF9, 0xEFFD};
        for (uint16_t r : restarts) {
            g.m.bus.memRead(0xEFF0);  // an address of the block that is neither
            g.feed(0x84);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x30}), 5);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x20}), 5);
            g.m.bus.memRead(r);
            CHECK(g.fpb->phase() == NorthStarFpb::Phase::Intake, "a RESTART alias starts");
            // The bytes the NS DOS FPBASIC sends for PRINT 2/3: the command 84 (8 digits,
            // divide), the right operand 3, the left operand 2, then DATAIN.
            g.feed(0x84);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x30}), 5);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x20}), 5);
            CHECK(g.m.bus.memRead(datains[0]) == 0x80, "the status: RD");
            FpbValue res{};
            for (int i = 0; i < 5; ++i) res[(size_t)i] = g.m.bus.memRead(datains[(i + 1) % 4]);
            CHECK(res == V({0x40, 0x67, 0x66, 0x66, 0x66}), "2 / 3 = .66666667 at the aliases");
        }

        // A1 A0 = 00: the board drives nothing, starts nothing, and takes no byte.
        g.m.bus.memRead(0xEFFE);
        g.feed(0x84);
        for (uint16_t a : {0xEFF0, 0xEFF4, 0xEFF8, 0xEFFC}) {
            CHECK(g.m.bus.memRead(a) == 0xFF, "an A1 A0 = 00 address reads FF");
        }
        CHECK(g.fpb->phase() == NorthStarFpb::Phase::Intake, "and starts nothing over");
        g.feed(V({0x41, 0x00, 0x00, 0x00, 0x30}), 5);
        g.feed(V({0x41, 0x00, 0x00, 0x00, 0x20}), 5);
        CHECK(g.m.bus.memRead(0xEFF1) == 0x80, "the 00 reads were not operands: RD");

        // A1 A0 = 11: the read gives the DATAIN response, and the board restarts.
        for (uint16_t a : {0xEFF3, 0xEFF7, 0xEFFB, 0xEFFF}) {
            // With a result ready: the status byte, then a new operation.
            g.m.bus.memRead(0xEFF2);
            g.feed(0x84);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x30}), 5);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x20}), 5);
            CHECK(g.m.bus.memRead(a) == 0x80, "an 11 read gives the status: RD");
            CHECK(g.fpb->phase() == NorthStarFpb::Phase::Intake, "and restarts");
            // While busy: the busy response, then a new operation that runs.
            g.feed(0x84);
            CHECK(g.m.bus.memRead(a) == kBusy, "an 11 read while busy gives RD = 0");
            CHECK(g.fpb->phase() == NorthStarFpb::Phase::Intake, "and restarts again");
            g.feed(0x84);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x30}), 5);
            g.feed(V({0x41, 0x00, 0x00, 0x00, 0x20}), 5);
            CHECK(g.m.bus.memRead(0xEFFD) == 0x80, "the restarted operation runs: RD");
            FpbValue res{};
            for (int i = 0; i < 5; ++i) res[(size_t)i] = g.m.bus.memRead(0xEFFD);
            CHECK(res == V({0x40, 0x67, 0x66, 0x66, 0x66}), "2 / 3 = .66666667 after an 11 read");
        }
    }

    SECTION("FPB-A board -- SNAPSHOT and RESTORE in the middle of an operation");
    {
        Rig a;
        a.restart();
        a.feed(P6 | kFpbDiv);
        a.feed(three, 4);
        a.feed(two, 2);
        StateWriter w;
        a.fpb->serialize(w);

        Rig b;
        StateReader r(w.data());
        b.fpb->deserialize(r);
        CHECK(r.ok() && r.remaining() == 0, "the state reads back whole");
        b.feed(two[2]);
        b.feed(two[3]);
        CHECK(b.datain() == 0x80, "the restored board takes the last two left bytes");
        CHECK(b.datain() == 0x40, "and gives the exponent byte");

        StateWriter w2;
        b.fpb->serialize(w2);
        Rig c;
        StateReader r2(w2.data());
        c.fpb->deserialize(r2);
        CHECK(c.datain() == 0x67 && c.datain() == 0x66 && c.datain() == 0x66 &&
                  c.datain() == kBusy,
              "a snapshot between result bytes goes on from the next one");
    }
}

} // namespace

void test_fpb() {
    SECTION("FPB-A arithmetic -- the command byte sets the operand size (§4.1)");
    CHECK(fpbBytes(0x24) == 2 && fpbBytes(0x64) == 4 && fpbBytes(0x84) == 5 &&
              fpbBytes(0xE4) == 8,
          "N = 1 + P/2 for 2, 6, 8 and 14 digits");
    CHECK(fpbDigits(0x74) == 6 && fpbBytes(0x74) == 4, "an odd PREC uses one digit fewer");

    SECTION("FPB-A arithmetic -- the manual's value examples come back as written (§4.3)");
    {
        const FpbValue zero = V({0x00, 0x00, 0x00, 0x00});
        for (FpbValue x : {V({0x41, 0x00, 0x00, 0x10}), V({0x48, 0x56, 0x34, 0x12}),
                           V({0xB7, 0x54, 0x76, 0x98})}) {
            CHECK(same(fpbOperate(P6 | kFpbAdd, x, zero), x), "x + 0 = x");
            CHECK(same(fpbOperate(P6 | kFpbAdd, zero, x), x), "0 + x = x");
        }
        CHECK(same(fpbOperate(P6 | kFpbMul, V({0xB7, 0x54, 0x76, 0x98}),
                              V({0x41, 0x00, 0x00, 0x10})),
                   V({0xB7, 0x54, 0x76, 0x98})),
              "-.987654E-9 x 1 keeps its sign and digits");
    }

    SECTION("FPB-A arithmetic -- the manual's check-out: 2/3 in 8 digits is .66666667 (§9)");
    CHECK(same(fpbOperate(P8 | kFpbDiv, V({0x41, 0x00, 0x00, 0x00, 0x20}),
                          V({0x41, 0x00, 0x00, 0x00, 0x30})),
               V({0x40, 0x67, 0x66, 0x66, 0x66})),
          "2 / 3 = .66666667: the ninth digit 6 rounds the eighth up");

    SECTION("FPB-A arithmetic -- add and subtract");
    {
        const FpbValue one = V({0x41, 0x00, 0x00, 0x10}), two = V({0x41, 0x00, 0x00, 0x20});
        CHECK(same(fpbOperate(P6 | kFpbAdd, one, one), two), "1 + 1 = 2");
        CHECK(same(fpbOperate(P6 | kFpbSub, one, one), V({0x00})), "1 - 1 = 0, as 00");
        CHECK(same(fpbOperate(P6 | kFpbSub, one, two), V({0xC1, 0x00, 0x00, 0x10})),
              "1 - 2 = -1: the right is larger, so the result takes its sign");
        CHECK(same(fpbOperate(P6 | kFpbSub, two, one), one), "2 - 1 = 1");
        CHECK(same(fpbOperate(P6 | kFpbAdd, V({0x41, 0x00, 0x00, 0x90}), one),
                   V({0x42, 0x00, 0x00, 0x10})),
              "9 + 1 = 10: the overflow digit shifts the sum right");
        CHECK(same(fpbOperate(P6 | kFpbSub, V({0x41, 0x00, 0x00, 0x10}),
                              V({0x40, 0x00, 0x00, 0x99})),
                   V({0x3F, 0x00, 0x00, 0x10})),
              "1 - .99 = .01 = .1E-1: shift left once for each leading zero");
        CHECK(same(fpbOperate(P6 | kFpbAdd, V({0x40, 0x99, 0x99, 0x99}),
                              V({0x3A, 0x00, 0x00, 0x50})),
                   one),
              ".999999 + .5E-6 rounds up and carries out to 1");
        CHECK(same(fpbOperate(P6 | kFpbAdd, one, V({0x3A, 0x00, 0x00, 0x10})), one),
              "1 + .1E-6: the exponents differ by 7 > P, so the larger comes back");
    }

    SECTION("FPB-A arithmetic -- multiply");
    {
        const FpbValue one = V({0x41, 0x00, 0x00, 0x10});
        CHECK(same(fpbOperate(P6 | kFpbMul, one, one), one), "1 x 1 = 1");
        CHECK(same(fpbOperate(P8 | kFpbMul, V({0x41, 0x00, 0x00, 0x00, 0x20}),
                              V({0x41, 0x00, 0x00, 0x00, 0x30})),
                   V({0x41, 0x00, 0x00, 0x00, 0x60})),
              "2 x 3 = 6: the overflow digit is zero, so the product shifts left");
        CHECK(same(fpbOperate(P6 | kFpbMul, V({0x40, 0x00, 0x00, 0x11}),
                              V({0x40, 0x57, 0x34, 0x12})),
                   V({0x3F, 0x03, 0x58, 0x13})),
              ".11 x .123457 = .01358027: a small product keeps its rounding digit");
        CHECK(same(fpbOperate(P6 | kFpbMul, one, V({0x00})), V({0x00})), "1 x 0 = 0");
        CHECK(same(fpbOperate(P6 | kFpbMul, V({0xC1, 0x00, 0x00, 0x20}),
                              V({0xC1, 0x00, 0x00, 0x30})),
                   V({0x41, 0x00, 0x00, 0x60})),
              "-2 x -3 = 6");
    }

    SECTION("FPB-A arithmetic -- divide");
    {
        const FpbValue one = V({0x41, 0x00, 0x00, 0x10}), three = V({0x41, 0x00, 0x00, 0x30});
        CHECK(same(fpbOperate(P6 | kFpbDiv, one, three), V({0x40, 0x33, 0x33, 0x33})),
              "1 / 3 = .333333");
        CHECK(same(fpbOperate(P6 | kFpbDiv, three, one), three),
              "3 / 1 = 3: a units digit, so no shift");
        CHECK(same(fpbOperate(P6 | kFpbDiv, V({0x00}), three), V({0x00})), "0 / 3 = 0");
    }

    SECTION("FPB-A arithmetic -- errors return zero with a flag (§4.2, §7)");
    {
        const FpbValue big = V({0x7F, 0x00, 0x00, 0x50}), tiny = V({0x01, 0x00, 0x00, 0x10});
        CHECK(same(fpbOperate(P6 | kFpbMul, big, big), V({0x00}), kFpbOverflow),
              ".5E63 x .5E63 overflows: zero and OF");
        CHECK(same(fpbOperate(P6 | kFpbAdd, V({0x7F, 0x00, 0x00, 0x90}),
                              V({0x7F, 0x00, 0x00, 0x90})),
                   V({0x00}), kFpbOverflow),
              ".9E63 + .9E63 overflows when the sum shifts right");
        CHECK(same(fpbOperate(P6 | kFpbMul, tiny, tiny), V({0x00}), kFpbUnderflow),
              ".1E-63 x .1E-63 underflows: zero and UF");
        CHECK(same(fpbOperate(P6 | kFpbDiv, big, V({0x00})), V({0x00}), kFpbDivZero),
              "x / 0: zero and DZ");
        CHECK(same(fpbOperate(P6 | kFpbDiv, V({0x00}), V({0x00})), V({0x00}), kFpbDivZero),
              "0 / 0: the right argument is tested first, so DZ");
    }

    SECTION("FPB-A arithmetic -- what the manual does not define");
    CHECK(same(fpbOperate(0x20, V({0x41, 0x10}), V({0x41, 0x10})), V({0x00})),
          "OPER 0, the power-on dummy operation: zero, no flag");
    CHECK(same(fpbOperate(0x65, V({0x41, 0, 0, 0x10}), V({0x41, 0, 0, 0x10})), V({0x00})),
          "OPER 5: zero, no flag");
    CHECK(same(fpbOperate(0x04, V({0x41}), V({0x41})), V({0x00})), "PREC 0: zero, no flag");

    busTests();
}
