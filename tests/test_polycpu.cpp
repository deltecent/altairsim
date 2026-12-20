// The PolyMorphic processor board (docs/boards/polymorphic-cpu.md).
//
// Real bus cycles through the decode. The last sections run the real monitor 4.0 from the
// reset at 0000, with the video board for its screen and keyboard.

#include "test.h"

#include "boards/polymorphic-cpu.h"
#include "boards/polymorphic-vti.h"
#include "boards/s100-memory.h"
#include "cli/monitor.h"
#include "core/machine.h"
#include "core/statefile.h"
#include "host/cardimg.h"
#include "host/display_null.h"
#include "host/media.h"
#include "host/stream.h"

#include <cstdint>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace altair;

namespace {

constexpr uint8_t kFetch = StM1 | StMemR | StWo;

constexpr uint8_t kTxRDY = 0x01;
constexpr uint8_t kRxRDY = 0x02;
constexpr uint8_t kSYNDET = 0x40;

// Three lines of any board, so a test can pull a VI line or pin 73 by itself.
class Puller : public Board {
public:
    std::string type() const override { return "puller"; }
    bool        decodes(const BusCycle&) const override { return false; }
    uint8_t     assertsVi() const override { return vi_; }
    bool        assertsInt() const override { return int_; }
    void        vi(uint8_t v) {
        vi_ = v;
        intChanged();
    }
    void pin73(bool v) {
        int_ = v;
        intChanged();
    }
    std::vector<Property> properties() override { return {}; }

private:
    uint8_t vi_  = 0;
    bool    int_ = false;
};

MemoryBoard* addRam(Machine& m, uint32_t at, uint32_t size) {
    std::string err;
    auto*       mem = dynamic_cast<MemoryBoard*>(m.add("memory", "mem0", err));
    Region      ram;
    ram.kind = RegionKind::Ram;
    ram.at   = at;
    ram.size = size;
    mem->addRegion(ram, err);
    return mem;
}

struct Rig {
    Machine       m;
    PolyCpuBoard* p   = nullptr;
    Puller*       pull = nullptr;
    uint64_t      ns  = 0;  // host time, which the line clock follows when flat out

    explicit Rig(const char* base = "0000") {
        std::string err;
        m.bus.setVerify(true);
        m.bus.busClock().setHostNs([this] { return ns; });
        p = dynamic_cast<PolyCpuBoard*>(m.add("polycpu", "cpu0", err));
        setProperty(*p, "base", base, err);
        setProperty(*p, "clock_hz", "1843200", err);
        auto b  = std::make_unique<Puller>();
        pull    = b.get();
        pull->id = "pull0";
        m.adopt(std::move(b));
        m.power();
    }

    uint8_t in(uint8_t port) { return m.bus.ioRead(port); }
    void    out(uint8_t port, uint8_t v) { m.bus.ioWrite(port, v); }
    uint8_t rd(uint16_t a) { return m.bus.memRead(a); }
    void    wr(uint16_t a, uint8_t v) { m.bus.memWrite(a, v); }
    uint8_t ack() { return m.bus.intAck(); }

    bool pin() { return m.cpu()->intLine(m.bus); }  // the 8080's INT pin

    ScriptedStream* line(const char* unit) {
        auto        s = std::make_unique<ScriptedStream>();
        auto*       q = s.get();
        std::string err;
        p->connectStream(unit, std::move(s), err);
        return q;
    }

    void step() {
        StepResult s = m.master()->step(m.bus);
        m.clock.advance(s.tStates + m.bus.takeWaitStates());
    }
    void tick() {  // one cycle of the AC line
        m.clock.advance(1843200 / 60);
    }
    void program(std::initializer_list<uint8_t> code, uint16_t at = 0x0C00) {
        for (uint8_t b : code) wr(at++, b);
    }
};

// The POLY 88: this board with monitor 4.0, and the VTI. With `polex`, it also has Polex in the
// second socket, the two board changes that Polex needs, and 62K of RAM that starts as zeros.
// The ROM in the second socket, with the settings and the RAM that it needs. Boot is Polex with
// Bootmod in the third socket.
enum class Second { None, Polex, Helper, Boot };

struct Poly {
    Machine         m;
    NullDisplay     disp;
    PolyCpuBoard*   p   = nullptr;
    VtiBoard*       vti = nullptr;
    ScriptedStream* kbd = nullptr;

    explicit Poly(Second second = Second::None) {
        std::string err;
        VtiBoard::setDisplay(&disp);
        p = dynamic_cast<PolyCpuBoard*>(m.add("polycpu", "cpu0", err));
        p->loadSubUnit("socket", {{"at", "0000"}, {"mount", "builtin:polymon40"}}, err);
        setProperty(*p, "clock_hz", "1843200", err);
        vti = dynamic_cast<VtiBoard*>(m.add("polyvti", "vti0", err));
        setProperty(*vti, "interrupt", "vi2", err);
        vti->connect("keyboard", "scripted", err);
        kbd = dynamic_cast<ScriptedStream*>(vti->unitStream("keyboard"));
        if (second == Second::Helper) {
            p->loadSubUnit("socket", {{"at", "0400"}, {"mount", "builtin:helprmon"}}, err);
            addRam(m, 0x0000, 0xE000);
        }
        if (second == Second::Polex || second == Second::Boot) {
            p->loadSubUnit("socket", {{"at", "0400"}, {"mount", "builtin:polex311"}}, err);
            if (second == Second::Boot)
                p->loadSubUnit("socket", {{"at", "0800"}, {"mount", "builtin:bootmod"}}, err);
            setProperty(*p, "memory_disable", "true", err);
            setProperty(*p, "phantom", "true", err);
            Board* ram = m.add("memory", "mem0", err);
            setProperty(*ram, "fill", "zero", err);
            ram->loadSubUnit("region", {{"type", "ram"}, {"at", "0000"}, {"size", "62K"}}, err);
        }
        m.power();
    }
    ~Poly() { VtiBoard::setDisplay(nullptr); }

    uint8_t peek(uint16_t a) { return m.bus.peek(a); }

    std::string row(int n) {
        std::string s;
        for (int i = 0; i < 64; ++i) {
            const uint8_t c = peek((uint16_t)(0xF800 + n * 64 + i));
            s += (c & 0x80) && c != 0xFF ? (char)(c & 0x7F) : ' ';
        }
        return s;
    }
    bool has(const std::string& text) {
        for (int n = 0; n < 16; ++n)
            if (row(n).find(text) != std::string::npos) return true;
        return false;
    }
    void run(int n) {
        for (int i = 0; i < n; ++i) {
            if ((i & 0xFF) == 0) {
                vti->pump();
                p->pump();
            }
            StepResult s = m.master()->step(m.bus);
            m.clock.advance(s.tStates + m.bus.takeWaitStates());
        }
    }
    template <class F> bool until(F done, int limit) {
        for (int i = 0; i < limit; i += 1000) {
            if (done()) return true;
            run(1000);
        }
        return done();
    }
    // One key at a time: the monitor has a buffer of one character.
    void type(const std::string& s) {
        for (char c : s) {
            kbd->feed(std::string(1, c));
            run(30000);
        }
    }
    void boot() { run(60000); }
    void panel() { type("\x1A"); }
};

// One record of a tape, as the loader at HEAD reads it.
std::string record(const std::string& name, uint16_t number, uint16_t at, uint8_t type,
                   const std::string& data, uint8_t spoil = 0) {
    auto sealed = [](const std::string& s) {
        uint8_t sum = 0;
        for (char c : s) sum = (uint8_t)(sum + (uint8_t)c);
        return s + (char)(uint8_t)(0 - sum);
    };
    std::string h = (name + "        ").substr(0, 8);
    h += (char)(number & 0xFF);
    h += (char)(number >> 8);
    h += (char)data.size();
    h += (char)(at & 0xFF);
    h += (char)(at >> 8);
    h += (char)type;
    std::string body = data.empty() ? "" : sealed(data);
    if (!body.empty()) body.back() = (char)(body.back() + spoil);
    return std::string(16, '\xE6') + '\x01' + sealed(h) + body;
}

} // namespace

void test_polycpu() {
    SECTION("polycpu: the memory and the ports, at each base");
    for (const char* base : {"0000", "8000", "E000"}) {
        Rig            r(base);
        const uint16_t at   = (uint16_t)std::stoul(base, nullptr, 16);
        const uint8_t  port = (uint8_t)(at >> 8);

        CHECK(r.rd(at) == 0xFF && !r.m.bus.lastUnclaimed(), "an empty socket reads FF, and answers");
        CHECK(r.rd((uint16_t)(at + 0xBFF)) == 0xFF && !r.m.bus.lastUnclaimed(), "to the third one");
        r.wr((uint16_t)(at + 0xC12), 0x5A);
        CHECK(!r.m.bus.lastUnclaimed(), "a write that only the on-board RAM takes is not lost");
        CHECK(r.rd((uint16_t)(at + 0xC12)) == 0x5A, "the RAM is at C00");
        CHECK(r.rd((uint16_t)(at + 0xE12)) == 0x5A, "and again at E00");
        r.wr((uint16_t)(at + 0xFFF), 0xA5);
        CHECK(r.rd((uint16_t)(at + 0xDFF)) == 0xA5, "a write to the copy is the same byte");
        r.wr(at, 0x11);
        CHECK(r.rd(at) == 0xFF && r.m.bus.lastUnclaimed() == false, "a socket takes no write");
        r.wr(at, 0x11);
        CHECK(r.m.bus.lastUnclaimed(), "and that byte is reported lost");
        (void)r.rd((uint16_t)(at + 0x1000));
        CHECK(r.m.bus.lastUnclaimed(), "the next 4K is not this board");

        for (uint8_t i = 4; i < 16; ++i)
            CHECK(r.in((uint8_t)(port + i)) == 0xFF && !r.m.bus.lastUnclaimed(),
                  "a write-only port reads FF");
        CHECK(r.in((uint8_t)(port + 1)) == r.in((uint8_t)(port + 3)), "the status is at 1 and 3");
        (void)r.in((uint8_t)(port + 0x10));
        CHECK(r.m.bus.lastUnclaimed(), "16 ports and no more");
    }

    SECTION("polycpu: a read comes from the board, and a write goes to the bus too");
    {
        Rig  r;
        auto* mem = addRam(r.m, 0, 0x10000);
        r.m.bus.setContentionPolicy(Contention::Warn);
        mem->power();
        r.m.bus.drain();
        r.wr(0x0C40, 0x77);
        r.wr(0x0000, 0x22);
        uint8_t under = 0;
        CHECK(mem->peek(0x0C40, under) && under == 0x77, "the memory under the RAM has the write");
        CHECK(mem->peek(0x0000, under) && under == 0x22, "and the memory under a socket");
        CHECK(r.rd(0x0000) == 0xFF, "which reads as the empty socket");
        CHECK(r.rd(0x0C40) == 0x77, "the RAM reads back");
        CHECK(!r.m.bus.lastContended() && r.m.bus.drain().empty(), "with no contention");

        std::string err;
        setProperty(*mem, "honors_phantom", "all", err);
        setProperty(*r.p, "phantom", "true", err);
        r.wr(0x0C40, 0x99);
        CHECK(mem->peek(0x0C40, under) && under == 0x77, "the pad J wire protects the memory");
        CHECK(r.rd(0x0C40) == 0x99, "and the on-board RAM still takes the byte");
        r.wr(0x1000, 0x33);
        CHECK(r.rd(0x1000) == 0x33, "PHANTOM* is only for the board's own 4K");
    }

    SECTION("polycpu: latch bit D5 removes the memory, with the pad H change only");
    {
        Rig         r;
        std::string err;
        r.wr(0x0C00, 0x42);
        r.out(0x04, 0x20);
        CHECK(r.rd(0x0C00) == 0x42, "as shipped, D5 does nothing");
        r.out(0x04, 0x00);
        setProperty(*r.p, "memory_disable", "true", err);
        r.out(0x04, 0x20);
        (void)r.rd(0x0C00);
        CHECK(r.m.bus.lastUnclaimed(), "with the change, the memory goes away");
        r.wr(0x0C00, 0x43);
        CHECK(r.m.bus.lastUnclaimed(), "for a write too");
        (void)r.in(0x01);
        CHECK(!r.m.bus.lastUnclaimed(), "the ports stay");
        r.out(0x07, 0x00);
        CHECK(r.rd(0x0C00) == 0x42, "and D5 = 0 brings it back, unchanged");
        r.out(0x04, 0x20);
        r.m.reset(Reset::Bus);
        CHECK(r.rd(0x0C00) == 0x42, "a reset clears the latch");
    }

    SECTION("polycpu: the interrupt encoder");
    {
        Rig r;
        CHECK(!r.pin() && r.ack() == 0xFF, "no request: INT is low, and an acknowledge reads RST 7");
        for (int n = 0; n < 8; ++n) {
            r.pull->vi((uint8_t)(1u << n));
            CHECK(r.pin(), "each VI line raises INT");
            CHECK(r.ack() == (uint8_t)(0xC7 | ((7 - n) << 3)), "and VIn gives RST 7-n");
            CHECK(r.p->intWinner() == n, "the winner is that line");
        }
        for (int n = 0; n < 8; ++n) {
            r.pull->vi((uint8_t)((1u << (n + 1)) - 1));
            CHECK(r.ack() == (uint8_t)(0xC7 | ((7 - n) << 3)), "the highest number wins");
        }
        r.pull->vi(0x40);
        CHECK(r.pin(), "a request");
        r.pull->vi(0x00);
        CHECK(!r.pin() && r.ack() == 0xFF, "that goes away before the acknowledge gives RST 7");

        r.pull->pin73(true);
        CHECK(r.m.bus.intPending() && !r.pin(), "pin 73 does not reach the processor");
        r.program({0xFB, 0x00, 0x00, 0x00});
        r.m.cpu()->setPc(0x0C00);
        for (int i = 0; i < 4; ++i) r.step();
        CHECK(r.m.cpu()->pc() == 0x0C04, "so a program with interrupts on is not interrupted by it");
    }

    SECTION("polycpu: the processor takes a vectored interrupt");
    {
        Rig r;
        r.program({0x31, 0x00, 0x0E, 0xFB, 0x00, 0x00, 0x00});
        r.m.cpu()->setPc(0x0C00);
        r.pull->vi(0x04);
        for (int i = 0; i < 4; ++i) r.step();  // LXI SP, EI, NOP, then the acknowledge
        CHECK(r.m.cpu()->pc() == 0x0028, "VI2 goes to 0028");
        CHECK(r.rd(0x0DFE) == 0x05 && r.rd(0x0DFF) == 0x0C, "with the return address on the stack");
    }

    SECTION("polycpu: the line clock");
    {
        Rig r;
        CHECK(r.p->assertsVi() == 0x00, "off at power");
        r.tick();
        CHECK(r.p->assertsVi() == 0x02 && r.ack() == 0xF7, "a line cycle pulls VI1, which is RST 6");
        r.out(0x04, 0x00);
        r.out(0x0C, 0x00);
        (void)r.ack();
        CHECK(r.p->assertsVi() == 0x02, "nothing else clears it");
        r.m.reset(Reset::Bus);
        CHECK(r.p->assertsVi() == 0x02, "a reset does not either");
        r.out(0x0B, 0x00);
        CHECK(r.p->assertsVi() == 0x00 && !r.pin(), "a write to 8-B does");
        r.tick();
        CHECK(r.p->assertsVi() == 0x02, "and the next cycle sets it again");

        std::string err;
        setProperty(*r.p, "clock_interrupt", "vi6", err);
        CHECK(r.p->assertsVi() == 0x40, "pad A goes to any VI line");
        setProperty(*r.p, "clock_interrupt", "none", err);
        CHECK(r.p->assertsVi() == 0x00 && r.m.clock.queued() == 0, "or nowhere, with no timer left");
        setProperty(*r.p, "clock_interrupt", "vi1", err);
        setProperty(*r.p, "line_hz", "50", err);
        r.out(0x08, 0);
        r.m.clock.advance(1843200 * 18 / 1000);  // 18 ms: over 1/60 s, under 1/50 s
        CHECK(r.p->assertsVi() == 0x00, "at 50 Hz, 18 ms is not a cycle");
        r.m.clock.advance(1843200 * 3 / 1000);
        CHECK(r.p->assertsVi() == 0x02, "and 21 ms is");

        // Flat out, a cycle comes every 2 MHz / 60 T-states, the time the disk turns in
        // (issue #1025). Host time does not make one.
        setProperty(*r.p, "clock_hz", "0", err);
        setProperty(*r.p, "line_hz", "60", err);
        r.out(0x08, 0);
        const uint64_t cycle = 2000000 / 60;
        r.m.clock.advance(cycle - 1);
        r.p->pump();
        CHECK(r.p->assertsVi() == 0x00, "flat out, under 1/60 s of 2 MHz T-states is not a cycle");
        r.m.clock.advance(1);
        r.p->pump();
        CHECK(r.p->assertsVi() == 0x02, "and 1/60 s of them is");
        r.out(0x08, 0);
        r.ns += 1000000000;
        r.p->pump();
        CHECK(r.p->assertsVi() == 0x00, "a second of host time alone makes no cycle");
        r.m.clock.advance(cycle);
        CHECK(r.p->assertsVi() == 0x02, "the next 1/60 s of T-states does");
    }

    SECTION("polycpu: the line clock goes on after the board moves to another machine");
    {
        // A machine file is built and powered on a scratch machine, which then goes away.
        Machine       live;
        PolyCpuBoard* p = nullptr;
        {
            auto        built = std::make_unique<Machine>();
            std::string err;
            p = dynamic_cast<PolyCpuBoard*>(built->add("polycpu", "cpu0", err));
            setProperty(*p, "clock_hz", "1843200", err);
            built->power();
            live.replaceWith(*built);
        }
        live.pump();
        live.bus.ioWrite(0x08, 0);
        CHECK(live.clock.queued() > 0, "the deadline is on the live clock");
        live.clock.advance(1843200 / 60 + 1);
        CHECK(p->assertsVi() == 0x02, "and the next line cycle arrives on time");
    }

    SECTION("polycpu: single step, in bus cycles");
    {
        Rig r;
        r.pull->vi(0x80);
        r.out(0x0E, 0x00);
        CHECK(!r.pin() && r.p->intWinner() == -1, "a write to C-F turns the encoder off");
        r.m.bus.memRead(0x0C00, kFetch);
        r.rd(0x0C01);
        r.wr(0x0C02, 0);
        CHECK(!r.pin(), "one opcode fetch, and only a fetch counts");
        r.m.bus.memRead(0x0C00, kFetch);
        CHECK(r.pin(), "the second fetch raises INT");
        CHECK(r.ack() == 0xFF, "and the vector is RST 7, not the one for VI7");
        CHECK(!r.p->stepArmed(), "the acknowledge ends it");
        CHECK(r.pin() && r.ack() == 0xC7, "and the line that waited is next");

        r.out(0x0C, 0x00);
        r.m.bus.memRead(0x0C00, kFetch);
        r.out(0x0C, 0x00);
        r.m.bus.memRead(0x0C00, kFetch);
        CHECK(!r.pin(), "another write starts the count again");
        r.m.reset(Reset::Bus);
        CHECK(!r.p->stepArmed(), "a reset disarms it");
    }

    SECTION("polycpu: single step, in a program");
    {
        Rig r;
        // EI, OUT 0C, RET: the monitor's X command. The RET is the first fetch.
        r.program({0xFB, 0xD3, 0x0C, 0xC9}, 0x0C00);
        r.program({0x3C, 0x04, 0x0C}, 0x0C40);  // INR A, INR B, INR C
        r.program({0x31, 0xF0, 0x0D, 0xC3, 0x00, 0x0C}, 0x0C20);  // LXI SP,0DF0; JMP 0C00
        r.program({0x40, 0x0C}, 0x0DF0);
        r.m.cpu()->setPc(0x0C20);
        for (int i = 0; i < 6; ++i) r.step();
        CHECK(r.m.cpu()->pc() == 0x0C41, "one instruction of the program runs");
        r.step();
        CHECK(r.m.cpu()->pc() == 0x0038, "then RST 7");
    }

    SECTION("polycpu: the serial port and its two devices");
    {
        Rig   r;
        auto* tape = r.line("cassette");
        auto* prn  = r.line("printer");
        r.out(0x04, 0x06);  // 4800 x1, 300 baud x16, cassette
        r.out(0x01, 0xCE);
        r.out(0x01, 0x27);
        r.out(0x00, 'A');
        CHECK(tape->out() == "A" && prn->out().empty(), "D4 = 0 is the cassette");
        r.m.clock.advance(200000);
        r.out(0x04, 0x16);
        r.out(0x02, 'B');
        CHECK(tape->out() == "A" && prn->out() == "B", "D4 = 1 is the printer");

        tape->feed("T");
        prn->feed("P");
        r.p->pump();
        r.m.clock.advance(200000);
        CHECK(r.in(0x00) == 'P', "a character comes from the selected device");
        r.out(0x04, 0x06);
        r.m.clock.advance(1);
        r.in(0x01);
        r.m.clock.advance(200000);
        CHECK((r.in(0x03) & kRxRDY) && r.in(0x02) == 'T', "and the other one keeps its own");
    }

    SECTION("polycpu: the baud rate");
    {
        Rig r;
        r.line("cassette");
        auto charTime = [&](uint8_t code, uint8_t mode) {
            r.m.clock.advance(1000000);
            r.out(0x01, 0x40);
            r.out(0x01, mode);
            r.out(0x01, 0x01);
            r.out(0x04, code);
            const uint64_t t = r.m.clock.now();
            r.out(0x00, 'x');
            while (!(r.in(0x01) & 0x04)) r.m.clock.advance(1);
            return (long)(r.m.clock.now() - t);
        };
        r.out(0x01, 0x4E);
        // 1843200 / 4800 = 384 states for each clock of code 6.
        CHECK(charTime(0x06, 0x4E) == 384L * 16 * 10, "code 6 at a factor of 16 is 300 baud");
        CHECK(charTime(0x06, 0x4D) == 384L * 10, "and at a factor of 1 it is 4800");
        CHECK(charTime(0x0F, 0x4E) == 12L * 16 * 10, "code F is 9600 baud");
        CHECK(charTime(0x02, 0x4D) == 1536L * 10, "code 2 is 1200");
    }

    SECTION("polycpu: rate code 0 stops the 8251's clock");
    {
        Rig   r;
        auto* tape = r.line("cassette");
        r.out(0x01, 0x4E);
        r.out(0x01, 0x05);
        tape->feed("Q");
        r.p->pump();
        r.out(0x00, 'Z');
        r.m.clock.advance(10000000);
        r.p->pump();
        CHECK(tape->out().empty(), "no character goes out");
        CHECK((r.in(0x01) & (kTxRDY | kRxRDY)) == 0, "the buffer stays full, and nothing arrives");
        r.out(0x04, 0x0F);
        CHECK(tape->out() == "Z", "the character goes when the clock starts");
        r.m.clock.advance(100000);
        CHECK((r.in(0x01) & kRxRDY) && r.in(0x00) == 'Q', "and the other one comes in");
    }

    SECTION("polycpu: the 8251 interrupts on VI3");
    {
        Rig   r;
        auto* tape = r.line("cassette");
        r.out(0x04, 0x0F);
        r.out(0x01, 0x4E);
        r.out(0x01, 0x00);
        CHECK(r.p->assertsVi() == 0, "both halves disabled: no request, though TxRDY is set");
        r.out(0x01, 0x01);
        CHECK(r.p->assertsVi() == 0x08 && r.ack() == 0xE7, "TxRDY with TxEN is VI3, RST 4");
        r.out(0x00, 'a');
        r.out(0x00, 'b');
        CHECK(r.p->assertsVi() == 0, "a full buffer drops it");
        for (int i = 0; i < 10000 && !r.p->assertsVi(); ++i) r.m.clock.advance(1);
        CHECK(r.p->assertsVi() == 0x08, "and it comes back with no register access");
        r.out(0x01, 0x04);
        CHECK(r.p->assertsVi() == 0, "RxE alone, and no character");
        tape->feed("c");
        r.p->pump();
        for (int i = 0; i < 10000 && !r.p->assertsVi(); ++i) r.m.clock.advance(1);
        CHECK(r.p->assertsVi() == 0x08, "a received character requests");
        std::string err;
        setProperty(*r.p, "serial_interrupt", "none", err);
        CHECK(r.p->assertsVi() == 0, "jumper K cut: no request");
        setProperty(*r.p, "serial_interrupt", "vi3", err);
        CHECK(r.in(0x00) == 'c' && r.p->assertsVi() == 0, "reading the character clears it");
    }

    SECTION("polycpu: synchronous mode on the 8251");
    {
        // Code F is 9600 x16, so a synchronous bit is 12 states and a character is 96.
        struct Sync : Rig {
            ScriptedStream* tape;
            explicit Sync(std::initializer_list<uint8_t> control) {
                tape = line("cassette");
                out(0x04, 0x0F);
                for (uint8_t b : control) out(0x01, b);
            }
            // Run the line until a character is ready. -1 = the line ran out first.
            int next() {
                p->pump();
                for (int i = 0; i < 3000; ++i) {
                    if (p->assertsVi() && (in(0x01) & kRxRDY)) return in(0x00);
                    m.clock.advance(1);
                }
                return -1;
            }
        };

        Sync r({0x0C, 0xE6, 0x40, 0x96});
        r.tape->feed("x\xE6y\xE6\xE6@AB");
        CHECK(r.next() == 'A', "40 as the second SYNC character is data, and the hunt needs both");
        CHECK(r.next() == 'B', "the characters after them arrive");
        r.out(0x01, 0x16);
        r.tape->feed("\xE6@C");
        CHECK(r.next() == 0xE6 && r.next() == '@' && r.next() == 'C',
              "with no hunt, a SYNC character is data");
        r.out(0x01, 0x96);
        r.tape->feed("D\xE6@E");
        CHECK(r.next() == 'E', "D7 of a command starts the hunt again");

        Sync one({0x4C, 0x16, 0x96});
        one.tape->feed("a\x16" "b");
        CHECK(one.next() == 'b', "D6 of the mode word is one SYNC character");

        Sync seven({0x48, 0x96, 0x96});
        seven.tape->feed("\x16" "c");
        CHECK(seven.next() == 'c', "only the bits of the character are compared");

        Sync ext({0x8C, 0xE6, 0xE6, 0x96});
        ext.tape->feed("\xE6\xE6z");
        CHECK(ext.next() == -1, "external sync: a SYNC character does not end the hunt");

        Sync s({0x0C, 0xE6, 0xE6, 0x96});
        s.tape->feed("\xE6\xE6");
        s.p->pump();
        uint64_t t = s.m.clock.now();
        while (!s.p->assertsVi() && s.m.clock.now() - t < 3000) s.m.clock.advance(1);
        CHECK(s.m.clock.now() - t == 2 * 8 * 12, "a character has no start or stop bit");
        CHECK(s.p->assertsVi() == 0x08, "SYNDET interrupts on VI3");
        const uint8_t st = s.in(0x01);
        CHECK((st & kSYNDET) && !(st & kRxRDY), "it is status bit 6, with no character");
        CHECK(!(s.in(0x01) & kSYNDET) && s.p->assertsVi() == 0, "and the status read clears it");

        Sync a({0x0C, 0xE6, 0xE6, 0x40, 0x4E, 0x84});
        a.tape->feed("q");
        CHECK(a.next() == 'q', "after an internal reset, and D7 does nothing in async mode");
    }

    SECTION("polycpu: reset and power");
    {
        Rig r;
        r.wr(0x0C00, 0x5A);
        r.out(0x04, 0x16);
        r.m.cpu()->setPc(0x1234);
        r.m.reset(Reset::Bus);
        CHECK(r.m.cpu()->pc() == 0x0000, "the processor starts at 0000");
        CHECK(r.p->latch() == 0, "the latch is clear");
        CHECK(r.rd(0x0C00) == 0x5A, "the RAM holds");
        r.wr(0x0C01, 0x5A);
        r.m.power();
        CHECK(!(r.rd(0x0C00) == 0x5A && r.rd(0x0C01) == 0x5A), "power does not keep it");
        Rig moved("E000");
        CHECK(moved.m.cpu()->pc() == 0x0000, "a moved board still starts at 0000");
    }

    SECTION("polycpu: the snapshot");
    {
        Rig         src, dst;
        std::string err;
        src.wr(0x0C40, 0x4D);
        src.tick();
        src.out(0x01, 0x4E);
        src.out(0x01, 0x01);
        src.out(0x00, 'H');  // held: the clock is stopped
        src.out(0x04, 0x10);
        src.out(0x0C, 0);
        src.m.bus.memRead(0x0C00, kFetch);
        StateWriter w;
        src.p->serialize(w);

        auto*       prn = dst.line("printer");
        StateReader rd(w.data());
        dst.p->deserialize(rd);
        dst.p->intChanged();
        CHECK(rd.ok(), "the blob is read in full");
        CHECK(dst.rd(0x0C40) == 0x4D, "the RAM travels");
        CHECK(dst.p->latch() == 0x10, "the latch travels");
        CHECK(dst.p->assertsVi() == 0x02, "the line clock's latch travels");
        CHECK(dst.p->stepArmed() && !dst.pin(), "the single step travels");
        dst.m.bus.memRead(0x0C00, kFetch);
        CHECK(dst.pin(), "with its count");
        dst.out(0x04, 0x1F);
        CHECK(prn->out() == "H", "and so does the character that waits for its clock");

        // Half of a double sync has matched, and the other half comes after the restore.
        Rig   from, to;
        auto* tape = from.line("cassette");
        from.out(0x04, 0x0F);
        for (uint8_t b : {0x0C, 0xE6, 0x7E, 0x96}) from.out(0x01, b);
        tape->feed("\xE6");
        from.p->pump();
        from.m.clock.advance(1000);
        StateWriter half;
        from.p->serialize(half);
        auto*       rest = to.line("cassette");
        StateReader again(half.data());
        to.m.clock.advance(from.m.clock.now() - to.m.clock.now());
        to.p->deserialize(again);
        rest->feed("\x7E");
        to.p->pump();
        to.m.clock.advance(1000);
        CHECK(to.p->assertsVi() == 0x08, "a hunt travels, with the character that matched");
        StateWriter found;
        to.p->serialize(found);
        Rig         last;
        StateReader third(found.data());
        last.p->deserialize(third);
        CHECK(third.ok() && (last.in(0x01) & kSYNDET), "and so does SYNDET");
    }

    SECTION("polycpu: SHOW BUS IRQ and the monitor's writes");
    {
        Rig                r;
        std::ostringstream o;
        Monitor            mon(r.m);
        r.pull->vi(0x04);
        mon.exec("SHOW BUS IRQ", o);
        CHECK(o.str().find("cpu0") != std::string::npos &&
                  o.str().find("watches VI0-VI7") != std::string::npos,
              "it names the board that watches the lines");
        CHECK(o.str().find("88-VI") == std::string::npos, "and does not call it an 88-VI");
        CHECK(o.str().find("RST 5  EF -> 0028") != std::string::npos, "VI2 is RST 5 here");
        o.str("");
        mon.exec("DEPOSIT 0C10 12 34", o);
        CHECK(o.str().find("discarded") == std::string::npos, "a DEPOSIT to the RAM lands");
        CHECK(r.rd(0x0C10) == 0x12 && r.rd(0x0C11) == 0x34, "and it is there");
    }

    SECTION("polycpu: properties and sockets");
    {
        Rig         r;
        std::string err;
        CHECK(!setProperty(*r.p, "base", "4000", err), "base is one of three");
        CHECK(!setProperty(*r.p, "line_hz", "55", err), "50 or 60");
        CHECK(!setProperty(*r.p, "clock_interrupt", "int", err), "the clock cannot reach pin 73");
        CHECK(!setProperty(*r.p, "serial_interrupt", "int", err), "nor can the 8251");
        CHECK(!setProperty(*r.p, "serial_interrupt", "vi4", err), "jumper K is VI3 only");
        err.clear();
        CHECK(!r.p->connect("serial", "null", err) && err.find("cassette") != std::string::npos,
              "a wrong unit is refused, and the units are named");

        using KV = KeyValues;
        CHECK(!r.p->loadSubUnit("socket", KV{{"at", "0C00"}, {"mount", "builtin:polymon40"}}, err),
              "there is no fourth socket");
        CHECK(!r.p->loadSubUnit("socket", KV{{"at", "0200"}, {"mount", "builtin:polymon40"}}, err),
              "a socket is on a 1K line");
        CHECK(r.p->loadSubUnit("socket", KV{{"at", "0000"}, {"mount", "builtin:polymon40"}}, err),
              "the first socket");
        CHECK(!r.p->loadSubUnit("socket", KV{{"at", "0000"}, {"mount", "builtin:polymon40"}}, err),
              "one ROM to a socket");
        CHECK(r.rd(0x0000) == 0x31 && r.rd(0x03FF) == 0xC9, "the ROM reads");
        CHECK(r.rd(0x0400) == 0xFF, "and the next socket is still empty");
        CHECK(r.p->subUnits().size() == 1, "it saves");
        r.p->drainLog();
        setProperty(*r.p, "base", "E000", err);
        CHECK(!r.p->drainLog().empty(), "a base that leaves the ROM behind is reported");
    }

    SECTION("polycpu: monitor 4.0 starts, and waits for a key");
    {
        Poly g;
        g.boot();
        CHECK(g.peek(0xF800) == 0xFF && g.peek(0xF801) == 0x7F && g.peek(0xFBFF) == 0x7F,
              "the screen is clear, with the cursor at home");
        const uint8_t t = g.peek(0x0C00);
        g.run(20000);
        CHECK(g.peek(0x0C00) != t, "the line clock counts at 0C00");
        g.type("B");
        CHECK(g.row(0).substr(0, 2) == "B ", "B is echoed: the keyboard interrupt works");
    }

    SECTION("polycpu: the monitor's front panel, single step and go");
    {
        Poly g;
        g.boot();
        g.panel();
        CHECK(g.row(0).find("PC") != std::string::npos && g.row(1).find("SP") != std::string::npos,
              "Ctrl-Z shows the registers");

        // LXI B,1234; INR A; JMP 0C84 -- at 0C80, entered by hand.
        g.type("LC80\r");
        g.type("01 34 12 3C C3 84 0C ");
        CHECK(g.peek(0x0C80) == 0x01 && g.peek(0x0C83) == 0x3C && g.peek(0x0C86) == 0x0C,
              "a typed program is in memory");
        g.type("SP");
        g.type("JC80\r");
        CHECK(g.row(0).find("0C80") != std::string::npos, "the PC is set");
        g.type("X");
        CHECK(g.row(0).find("0C83") != std::string::npos, "X runs one instruction");
        CHECK(g.has("1234"), "and BC shows what it loaded");
        g.type("X");
        CHECK(g.row(0).find("0C84") != std::string::npos, "and the next X one more");
        g.type("G");
        CHECK(g.m.cpu()->pc() == 0x0C84 || g.m.cpu()->pc() < 0x0400, "G runs the program");
        g.run(5000);
        g.panel();
        CHECK(g.row(0).find("0C84") != std::string::npos, "until Ctrl-Z stops it");
    }

    auto loadTape = [](Poly& g, char kind, const std::string& bytes) {
        auto        s    = std::make_unique<ScriptedStream>();
        auto*       tape = s.get();
        std::string err;
        g.p->connectStream("cassette", std::move(s), err);
        g.boot();
        g.type(std::string(1, kind) + "TEST\r");
        tape->feed(bytes);
        return g.until([&] { return tape->drained(); }, 60000000);
    };
    // MVI A,5A; STA 0CF0; JMP 0C85
    const std::string prog("\x3E\x5A\x32\xF0\x0C\xC3\x85\x0C", 8);

    SECTION("polycpu: the monitor loads a byte-standard tape");
    {
        Poly g;
        CHECK(loadTape(g, 'B',
                       record("TEST", 0, 0x0C80, 0, prog) + record("TEST", 1, 0x0C80, 3, "")),
              "the tape is read to its end");
        g.run(200000);
        CHECK(g.peek(0x0C80) == 0x3E && g.peek(0x0C87) == 0x0C, "the bytes are in RAM");
        CHECK(g.peek(0x0CF0) == 0x5A, "and the auto-execute record starts the program");
        CHECK(!g.has("?"), "with no checksum error");
    }

    SECTION("polycpu: the monitor loads a PolyPhase tape");
    {
        Poly g;
        // Noise comes before the first record, so the load needs the hunt.
        CHECK(loadTape(g, 'P',
                       "\x55\xE6\x31" + record("TEST", 0, 0x0C80, 0, prog) +
                           record("TEST", 1, 0x0C80, 3, "")),
              "the tape is read to its end");
        g.run(200000);
        CHECK(g.peek(0x0C80) == 0x3E && g.peek(0x0C87) == 0x0C, "the bytes are in RAM");
        CHECK(g.peek(0x0CF0) == 0x5A, "and the auto-execute record starts the program");
        CHECK(!g.has("?"), "with no checksum error");
    }

    SECTION("polycpu: a bad checksum on a tape");
    {
        Poly g;
        CHECK(loadTape(g, 'B', record("TEST", 0, 0x0C80, 0, prog, 1)), "the tape is read");
        g.run(200000);
        CHECK(g.has("?"), "the monitor prints ?");
    }

    SECTION("polycpu: Polex starts from the second socket, with the onboard memory off");
    {
        Poly g(Second::Polex);
        CHECK(g.until([&] { return g.row(1)[0] == '>'; }, 2000000), "Polex prints its prompt");
        CHECK(g.row(0).substr(0, 10) == "Polex 3.11", "under its banner");
        CHECK((g.p->latch() & 0x20) != 0, "it turns the onboard memory off");

        // The monitor and the interrupt routines keep their data and stacks in the onboard RAM.
        // PHANTOM* must keep every one of those writes out of the memory board.
        int changed = 0;
        for (int a = 0x0C00; a < 0x1000; ++a) changed += g.peek((uint16_t)a) != 0;
        CHECK(changed == 0, "no write to the onboard RAM reached the memory board");

        g.type("FI 400 40F A5\r");
        CHECK(g.peek(0x03FF) == 0x00 && g.peek(0x0400) == 0xA5 && g.peek(0x040F) == 0xA5 &&
                  g.peek(0x0410) == 0x00,
              "FI fills the RAM at the address of the Polex ROM");
        g.type("du 400 40f\r");
        CHECK(g.has("0400: A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5"), "and DU shows it");
    }

    SECTION("polycpu: Polex uses the printer unit, and goes back to the monitor");
    {
        Poly        g(Second::Polex);
        auto        s    = std::make_unique<ScriptedStream>();
        auto*       line = s.get();
        std::string err;
        g.p->connectStream("printer", std::move(s), err);
        CHECK(g.until([&] { return g.row(1)[0] == '>'; }, 2000000), "Polex prints its prompt");

        g.type("TE\r");
        g.type("HELLO");
        CHECK(g.until([&] { return line->out() == "HELLO"; }, 2000000),
              "TE sends each key, which needs the line clock and the 8251 on VI3");
        line->feed("WORLD");
        CHECK(g.until([&] { return g.has("WORLD"); }, 2000000), "and shows what comes in");
        g.type("\x1B");
        g.type("\r");

        // MVI A,5A; STA 2100; JMP F421, which is the warm start.
        g.type("HL\r");
        line->feed(":082000003E5A320021C321F415\r\n:00000001FF\r\n");
        CHECK(g.until([&] { return line->drained() && g.peek(0x2007) == 0xF4; }, 4000000),
              "HL loads Intel hex");
        g.run(200000);
        g.type("EX 2000\r");
        CHECK(g.peek(0x2100) == 0x5A, "and EX runs it");

        g.type("PO\r");
        g.run(60000);
        CHECK((g.p->latch() & 0x20) == 0, "PO turns the onboard memory on");
        g.panel();
        CHECK(g.row(0).find("PC") != std::string::npos, "and the monitor's front panel works");
    }

    SECTION("polycpu: BO is not a command of Polex");
    {
        Poly g(Second::Polex);
        CHECK(g.until([&] { return g.row(1)[0] == '>'; }, 2000000), "Polex prints its prompt");
        g.type("BO\r");
        CHECK(g.row(2)[0] == '?', "without Bootmod, BO is an error");
    }

    SECTION("polycpu: Bootmod boots a disk from the third socket");
    {
        Poly        g(Second::Boot);
        std::string err;

        // MVI A,5A; STA 2000; JMP 0105. Bootmod loads the sector at 0100 and jumps to it.
        setMediaResolver([](const std::string& path, bool ro, std::string&) {
            std::vector<uint8_t> d(77u * 26u * 128u);
            const uint8_t        code[] = {0x3E, 0x5A, 0x32, 0x00, 0x20, 0xC3, 0x05, 0x01};
            for (size_t i = 0; i < sizeof code; ++i) d[i] = code[i];
            return std::make_unique<MemoryMedia>(path, std::move(d), ro);
        });
        Board* fdc = g.m.add("tarbell", "fdc0", err);
        CHECK(setProperty(*fdc, "bootstrap", "false", err), "the PROM of the Tarbell is off");
        CHECK(setProperty(*fdc, "port", "E8", err), "and its ports are clear of the keyboard");
        CHECK(fdc->mount("drive0", "boot.dsk", false, err), "the disk mounts");
        setMediaResolver(openHostMedia);
        g.m.power();

        CHECK(g.until([&] { return g.row(2)[0] == '>'; }, 2000000), "Polex prints its prompt");
        CHECK(g.row(1).substr(0, 20) == "Disk Boot Module 1.2", "under the banner of Bootmod");
        // The copy leaves out the jump at the start of the ROM, so the first byte is at F003.
        CHECK(g.peek(0xF003) == 0x1A && g.peek(0xF004) == 0x47, "Bootmod copied itself to F003");

        g.type("BO\r");
        CHECK(g.until([&] { return g.peek(0x2000) == 0x5A; }, 8000000),
              "BO finds the Tarbell, loads its boot sector at 0100 and runs it");
        CHECK(g.has("Booting Tarbell..."), "and says which controller it found");
    }

    SECTION("polycpu: the Helper Monitor starts from the second socket");
    {
        Poly g(Second::Helper);
        CHECK(g.until([&] { return g.row(3)[0] == '*'; }, 2000000), "it prints its prompt");
        CHECK(g.row(2).substr(0, 11) == "POLYMON 1.2", "under its banner");

        // A command runs at its last digit, with no Return.
        g.type("K2000200FA5");
        g.run(60000);
        CHECK(g.peek(0x2000) == 0xA5 && g.peek(0x200F) == 0xA5, "K fills memory");
        g.type("D2000200F");
        g.run(200000);
        CHECK(g.has("2000 A5A5 A5A5 A5A5 A5A5 A5A5 A5A5 A5A5 A5A5 ................"),
              "and D shows it");
        g.type("N");
        CHECK(g.until([&] { return g.has("E000 FF 00"); }, 20000000), "N finds the end of RAM");

        g.type("B");
        g.run(60000);
        g.panel();
        CHECK(g.row(0).find("PC") != std::string::npos, "B goes back to the monitor");
    }

    SECTION("polycpu: the Helper Monitor loads Intel hex from the printer unit");
    {
        Poly        g(Second::Helper);
        auto        s    = std::make_unique<ScriptedStream>();
        auto*       line = s.get();
        std::string err;
        g.p->connectStream("printer", std::move(s), err);
        CHECK(g.until([&] { return g.row(3)[0] == '*'; }, 2000000), "it prints its prompt");

        // MVI A,5A; STA 2100; RET
        g.type("H");
        line->feed(":062000003E5A320021C926\r\n:00000001FF\r\n");
        CHECK(g.until([&] { return line->drained() && g.peek(0x2005) == 0xC9; }, 4000000),
              "H loads it, through its own routine for VI3");
        g.run(200000);
        CHECK(!g.has("ERR"), "with no checksum error");
        g.type("G2000");
        CHECK(g.peek(0x2100) == 0x5A, "and G runs it");
    }

    SECTION("polycpu: the Helper Monitor loads a tape image from the printer unit");
    {
        Poly        g(Second::Helper);
        auto        s    = std::make_unique<ScriptedStream>();
        auto*       line = s.get();
        std::string err;
        g.p->connectStream("printer", std::move(s), err);
        CHECK(g.until([&] { return g.row(3)[0] == '*'; }, 2000000), "it prints its prompt");

        g.type("L");
        g.type("P");
        g.type("TEST\r");
        line->feed(record("TEST", 0, 0x0C80, 0, prog) + record("TEST", 1, 0x0C80, 3, ""));
        CHECK(g.until([&] { return line->drained(); }, 60000000), "the tape is read to its end");
        g.run(200000);
        CHECK(g.peek(0x0CF0) == 0x5A, "and the auto-execute record starts the program");
        CHECK(!g.has("?"), "with no checksum error");
    }
}
