#include "test.h"

#include "boards/polymorphic-vti-font.h"
#include "boards/polymorphic-vti.h"
#include "boards/s100-memory.h"
#include "core/machine.h"
#include "core/statefile.h"
#include "host/display_null.h"
#include "host/stream.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace altair;

namespace {

// The status byte, from reference/PolyMorphic Systems Video Terminal Interface.md §5. Bit 0
// is the 8212's INT-, so 0 is a key. The board drives no other bit low.
constexpr uint8_t kNoKey = 0xFF;
constexpr uint8_t kKey   = 0xFE;

// A VTI on a NullDisplay, its keyboard on a scripted line through the real resolver path.
// setVerify(true) makes the bus re-derive pin 73 and the VI lines on every instruction and
// stop if the board forgot to announce one.
struct Rig {
    Machine         m;
    NullDisplay     disp;
    VtiBoard*       vti = nullptr;
    ScriptedStream* kbd = nullptr;

    Rig() {
        std::string err;
        m.bus.setVerify(true);
        vti = dynamic_cast<VtiBoard*>(m.add("polyvti", "vti0", err));
        VtiBoard::setDisplay(&disp);
        vti->connect("keyboard", "scripted", err);
        kbd = dynamic_cast<ScriptedStream*>(vti->unitStream("keyboard"));
        m.power();
    }
    // setDisplay is a process-global, and `disp` dies with the rig.
    ~Rig() { VtiBoard::setDisplay(nullptr); }

    void key(const std::string& s) {
        kbd->feed(s);
        vti->pump();  // the keyboard is latched in pump(), never in a bus cycle
    }
    uint8_t status() { return m.bus.ioRead(0xF9); }
    uint8_t data() { return m.bus.ioRead(0xF8); }

    bool decodes(Cycle type, uint16_t addr) {
        BusCycle c;
        c.type = type;
        c.addr = addr;
        return vti->decodes(c);
    }
};

// One dot of a cell, as painted: both of the scan lines that show that sweep must agree, or
// this returns -1.
int dotAt(const Surface* s, int col, int row, int x, int sweep) {
    auto         px  = s->pixels();
    const size_t top = (size_t)(row * 15 + sweep) * 2 * 640 + (size_t)(col * 10 + x);
    return px[top] == px[top + 640] ? px[top] : -1;
}

// The cell as 15 strings of 10, '#' bright and '.' dark.
std::vector<std::string> cell(const Surface* s, int col, int row) {
    std::vector<std::string> out;
    for (int sweep = 0; sweep < 15; ++sweep) {
        std::string line;
        for (int x = 0; x < 10; ++x) {
            const int d = dotAt(s, col, row, x, sweep);
            line += d == 1 ? '#' : d == 0 ? '.' : '?';
        }
        out.push_back(line);
    }
    return out;
}

// The six blocks of a graphics cell as "LR/LR/LR", top to bottom. '?' is a block whose 25
// dots do not all agree.
std::string blocks(const Surface* s, int col, int row) {
    const auto  c = cell(s, col, row);
    std::string out;
    for (int by = 0; by < 3; ++by) {
        if (by) out += '/';
        for (int bx = 0; bx < 2; ++bx) {
            char v = c[(size_t)by * 5][(size_t)bx * 5];
            for (int y = 0; y < 5; ++y)
                for (int x = 0; x < 5; ++x)
                    if (c[(size_t)(by * 5 + y)][(size_t)(bx * 5 + x)] != v) v = '?';
            out += v;
        }
    }
    return out;
}

// A property's value as the monitor shows it.
std::string valueOf(VtiBoard& b, const std::string& name) {
    for (const Property& p : b.properties())
        if (p.name == name) return p.get().s();
    return "";
}

// The "Video Typewriter Routine -- long version for non-users of PMS monitor ROM", Video
// Terminal Interface Theory of Operation, 1977, pages 16-20: the opcode column, as printed.
// It is written for a VTI at 8800 whose JMP2 goes to PINT.
//
// At 003E and 0042 a hand has changed the mnemonics to MOV C,A and MOV A,C. The printed
// opcodes are 47 and 78, MOV B,A and MOV A,B. The printed ones are used: OUT itself starts
// by copying A to B, so the key reaches the screen the same way with either.
const std::vector<uint8_t> kStart = {  // 0000
    0x21, 0x00, 0x00, 0x22, 0xFC, 0x1C, 0x7D, 0x32, 0xFE, 0x1C, 0x21, 0x11, 0x00, 0xE5,
    0xC3, 0x65, 0x1D, 0xFB, 0xC3, 0x11, 0x00};
const std::vector<uint8_t> kRst7 = {  // 0038
    0xDB, 0x88, 0xF6, 0x80, 0xF6, 0x80, 0x47, 0xCD, 0x00, 0x1D, 0x78, 0xC9};
const std::vector<uint8_t> kOut = {  // 1D00
    0x2A, 0xFC, 0x1C, 0xEB, 0x21, 0x00, 0x88, 0x19, 0x47, 0x3A, 0xFF, 0x1C, 0x77, 0x78,
    0xFE, 0x88, 0xCA, 0x5C, 0x1D, 0xFE, 0x85, 0xCA, 0x65, 0x1D, 0xFE, 0x92, 0xCA, 0x74, 0x1D,
    0xFE, 0x95, 0xCA, 0x7C, 0x1D, 0xFE, 0x8C, 0xCA, 0x91, 0x1D, 0xFE, 0x84, 0xCA, 0xE8, 0x1D,
    0xFE, 0x98, 0xCA, 0x99, 0x1D,
    // 1D31
    0xFE, 0x89, 0xCA, 0x86, 0x1D, 0xFE, 0x94, 0xCA, 0xB1, 0x1D, 0xFE, 0x86, 0xCA, 0xBC, 0x1D,
    0xFE, 0x8E, 0xCA, 0xC7, 0x1D, 0xFE, 0x93, 0xCA, 0xD2, 0x1D, 0xFE, 0x90, 0xCA, 0xDD, 0x1D,
    0xFE, 0x8A, 0xCA, 0xE8, 0x1D, 0xFE, 0x8D, 0xCA, 0x21, 0x1E, 0xC3, 0x45, 0x1E,
    // 1D5C HOME, FF
    0x21, 0x00, 0x00, 0x22, 0xFC, 0x1C, 0xC3, 0x6F, 0x1E, 0x21, 0x00, 0x88, 0x36, 0x3F, 0x23,
    0x7C, 0xFE, 0x8C, 0xC2, 0x68, 0x1D, 0xC3, 0x5C, 0x1D,
    // 1D74 HT, VT
    0x13, 0xEB, 0x22, 0xFC, 0x1C, 0xC3, 0x6F, 0x1E, 0x21, 0xC0, 0xFF, 0x19, 0x22, 0xFC, 0x1C,
    0xC3, 0x6F, 0x1E,
    // 1D86 SID, BS
    0x3A, 0xFE, 0x1C, 0xF6, 0x01, 0x32, 0xFE, 0x1C, 0xC3, 0x6F, 0x1E, 0x1B, 0xEB, 0x22, 0xFC,
    0x1C, 0xC3, 0x6F, 0x1E,
    // 1D99 RO
    0x3A, 0xFE, 0x1C, 0x1F, 0xD2, 0x91, 0x1D, 0x23, 0x7E, 0x2B, 0x77, 0x23, 0x7D, 0xE6, 0x3F,
    0xC2, 0xA0, 0x1D, 0x2B, 0x36, 0x7F, 0xC3, 0x6F, 0x1E,
    // 1DB1 RID, SALF, RALF, SSC, RSC
    0x3A, 0xFE, 0x1C, 0xE6, 0xFE, 0x32, 0xFE, 0x1C, 0xC3, 0x6F, 0x1E,
    0x3A, 0xFE, 0x1C, 0xF6, 0x40, 0x32, 0xFE, 0x1C, 0xC3, 0x6F, 0x1E,
    0x3A, 0xFE, 0x1C, 0xE6, 0xBF, 0x32, 0xFE, 0x1C, 0xC3, 0x6F, 0x1E,
    0x3A, 0xFE, 0x1C, 0xF6, 0x80, 0x32, 0xFE, 0x1C, 0xC3, 0x6F, 0x1E,
    0x3A, 0xFE, 0x1C, 0xE6, 0x7F, 0x32, 0xFE, 0x1C, 0xC3, 0x6F, 0x1E,
    // 1DE8 LF
    0x21, 0x40, 0x00, 0x19, 0x3A, 0xFE, 0x1C, 0x17, 0xDC, 0xF9, 0x1D, 0x22, 0xFC, 0x1C, 0xC3,
    0x6F, 0x1E,
    // 1DF9 SCRL
    0x7C, 0xFE, 0x04, 0xD8, 0xE5, 0x11, 0x00, 0x88, 0x21, 0x40, 0x88, 0x7E, 0x23, 0xEB, 0x77,
    0x23, 0xEB, 0x7C, 0xFE, 0x8C, 0xC2, 0x04, 0x1E, 0xEB, 0x06, 0x3F, 0x70, 0x23, 0x7D, 0xFE,
    0x00, 0xC2, 0x13, 0x1E, 0xE1, 0x11, 0xC0, 0xFF, 0x19, 0xC9,
    // 1E21 CR
    0x3A, 0xFE, 0x1C, 0x1F, 0xDA, 0x32, 0x1E, 0x36, 0x3F, 0x23, 0x3E, 0x3F, 0xA5, 0xC2, 0x28,
    0x1E, 0x2B, 0x3E, 0xC0, 0xA3, 0x5F, 0x3A, 0xFE, 0x1C, 0x17, 0x17, 0xDA, 0xE8, 0x1D, 0xEB,
    0x22, 0xFC, 0x1C, 0xC3, 0x6F, 0x1E,
    // 1E45 DEF
    0x3A, 0xFE, 0x1C, 0x1F, 0xDC, 0x5C, 0x1E, 0x70, 0x13, 0xEB, 0x3A, 0xFE, 0x1C, 0x17, 0xDC,
    0xF9, 0x1D, 0x22, 0xFC, 0x1C, 0xC3, 0x6F, 0x1E,
    // 1E5C INSR
    0xE5, 0x7E, 0x3A, 0xFF, 0x1C, 0x77, 0x23, 0x4E, 0x77, 0x3E, 0x3F, 0xA5, 0x79, 0xC2, 0x62,
    0x1E, 0x77, 0xE1, 0xC9,
    // 1E6F OUT1
    0x2A, 0xFC, 0x1C, 0x7C, 0xE6, 0x03, 0x67, 0x22, 0xFC, 0x1C, 0x11, 0x00, 0x88, 0x19, 0x7E,
    0x32, 0xFF, 0x1C, 0x36, 0xFF, 0xC9};

// The typewriter on an 8080 with 8K of RAM, its VTI strapped as the listing expects.
struct TypewriterRig : Rig {
    TypewriterRig() {
        std::string err;
        setProperty(*vti, "base", "8800", err);
        setProperty(*vti, "interrupt", "int", err);
        auto* mem = dynamic_cast<MemoryBoard*>(m.add("memory", "mem0", err));
        Region r;
        r.kind = RegionKind::Ram;
        r.at   = 0;
        r.size = 0x2000;
        mem->addRegion(r, err);
        m.add("8080", "cpu0", err);
        m.power();
        load(kStart, 0x0000);
        load(kRst7, 0x0038);
        load(kOut, 0x1D00);
        // "USER MUST DEFINE OWN STACK AREA": LXI SP,1C00 / JMP 0000.
        load({0x31, 0x00, 0x1C, 0xC3, 0x00, 0x00}, 0x0100);
        m.cpu()->setPc(0x0100);
        run(6000);  // the screen clear is five instructions a byte
    }
    void load(const std::vector<uint8_t>& code, uint16_t at) {
        for (uint8_t b : code) m.bus.memWrite(at++, b);
    }
    void run(int steps) {
        for (int i = 0; i < steps; ++i) {
            StepResult s = m.master()->step(m.bus);
            m.clock.advance(s.tStates);
        }
    }
    // One key at a time, as a typist gives them. The longest routine is the scroll.
    void type(const std::string& s) {
        for (char ch : s) {
            key(std::string(1, ch));
            run(12000);
        }
    }
    // The start of a line of the screen. Characters have bit 7 set; '_' is the cursor (FF)
    // and ' ' a blank (3F). Anything else shows as '?'.
    std::string line(int row, int n) {
        std::string out;
        for (int i = 0; i < n; ++i) {
            const uint8_t b = m.bus.memRead((uint16_t)(0x8800 + row * 64 + i));
            out += b == 0xFF ? '_' : b == 0x3F ? ' ' : (b & 0x80) ? (char)(b & 0x7F) : '?';
        }
        return out;
    }
};

} // namespace

void test_vti() {
    SECTION("VTI -- 1K of RAM at base, and not a byte more");
    {
        Rig g;
        std::string err;
        CHECK(!g.decodes(Cycle::MemRead, 0xF7FF), "F7FF is below the block");
        CHECK(g.decodes(Cycle::MemRead, 0xF800), "F800 is the first byte");
        CHECK(g.decodes(Cycle::MemWrite, 0xFBFF), "FBFF is the last byte");
        CHECK(!g.decodes(Cycle::MemRead, 0xFC00), "FC00 is above it: the board does not mirror");

        g.m.bus.memWrite(0xF800, 0x41);
        g.m.bus.memWrite(0xFBFF, 0xC2);
        CHECK(g.m.bus.memRead(0xF800) == 0x41, "RAM reads back at the first byte");
        CHECK(g.m.bus.memRead(0xFBFF) == 0xC2, "and at the last, with bit 7 kept");
        CHECK(g.vti->vram(0x3FF) == 0xC2, "the byte is in the video RAM");
    }

    SECTION("VTI -- the same six switches place the RAM and the ports");
    {
        Rig g;
        std::string err;
        bool mem = true, ports = true, outs = true;
        for (uint32_t base = 0; base <= 0xFC00; base += 0x400) {
            char text[8];
            std::snprintf(text, sizeof text, "%X", (unsigned)base);
            CHECK(setProperty(*g.vti, "base", text, err), "every 1K block has a switch setting");
            for (uint32_t a = 0; a <= 0xFFFF; a += 0x100)
                mem = mem && g.decodes(Cycle::MemRead, (uint16_t)a) ==
                                 (a >= base && a < base + 0x400);
            for (uint32_t p = 0; p <= 0xFF; ++p) {
                ports = ports && g.decodes(Cycle::IoRead, (uint16_t)p) ==
                                     (p >= (base >> 8) && p < (base >> 8) + 4);
                outs = outs && !g.decodes(Cycle::IoWrite, (uint16_t)p);
            }
        }
        CHECK(mem, "the RAM is the 1K at base and nothing else, at every setting");
        CHECK(ports, "the ports are the four from its high byte, at every setting");
        CHECK(outs, "and no OUT is decoded: the decode needs sINP");

        // A System 88 has the board at 1800, so its keyboard is at 18.
        CHECK(setProperty(*g.vti, "base", "1800", err), "1800 is a System 88");
        g.key("Q");
        CHECK(g.m.bus.ioRead(0x19) == kKey, "the status port is 19");
        CHECK(g.m.bus.ioRead(0x18) == 'Q', "and the data port is 18");
        CHECK(g.m.bus.ioRead(0x19) == kNoKey, "and that read took the key");
    }

    SECTION("VTI -- a status read keeps the request, a data read clears it");
    {
        Rig g;
        CHECK(g.status() == kNoKey, "no key: bit 0 is 1");
        g.key("A");
        CHECK(g.status() == kKey, "a key: bit 0 is 0, and no other bit is driven low");
        CHECK(g.status() == kKey, "reading status does not clear it");
        CHECK(g.data() == 'A', "IN F8 gives the key");
        CHECK(g.status() == kNoKey, "and that read clears the request");
        CHECK(g.data() == 'A', "the latch keeps its byte");
        CHECK(g.vti->rxBytes() == 1, "the key counts as live traffic");

        g.key("B");
        CHECK(g.m.bus.ioRead(0xFB) == kKey, "bit 1 is not decoded: FB is status again");
        CHECK(g.m.bus.ioRead(0xFA) == 'B', "and FA is data again");
        CHECK(g.status() == kNoKey, "and a read of FA clears the request too");
    }

    SECTION("VTI -- all eight key bits reach the guest, one key at a time");
    {
        Rig g;
        for (int v : {0x00, 0x7F, 0x80, 0xE1, 0xFF}) {
            g.key(std::string(1, (char)v));
            CHECK(g.data() == (uint8_t)v, "the board does not mask or invert a bit");
        }
        g.key("AB");
        g.vti->pump();
        CHECK(g.data() == 'A', "a second key waits on the line until the first is read");
        CHECK(g.status() == kNoKey, "and it is latched in pump(), not in the read");
        g.vti->pump();
        CHECK(g.status() == kKey && g.data() == 'B', "then it arrives, and was not lost");
    }

    SECTION("VTI -- the key pulls the line that JMP2 selects, until the data read");
    {
        Rig g;
        std::string err;
        CHECK(valueOf(*g.vti, "interrupt") == "vi2", "the factory setting is VI2");
        CHECK(g.m.bus.viLines() == 0 && !g.m.bus.intPending(), "no key, no interrupt");
        g.key("A");
        CHECK(g.m.bus.viLines() == 0x04, "a key pulls VI2");
        CHECK(!g.m.bus.intPending(), "and not pin 73");
        g.status();
        CHECK(g.m.bus.viLines() == 0x04, "a status read does not release it");
        g.data();
        CHECK(g.m.bus.viLines() == 0, "the data read does");

        g.key("B");
        for (int n = 0; n < 8; ++n) {
            CHECK(setProperty(*g.vti, "interrupt", "vi" + std::to_string(n), err),
                  "JMP2 has a pad for every VI line");
            CHECK(g.m.bus.viLines() == (1u << n), "and the waiting key pulls that one alone");
            CHECK(!g.m.bus.intPending(), "and never pin 73");
        }
        CHECK(setProperty(*g.vti, "interrupt", "int", err), "and a pad for PINT");
        CHECK(g.m.bus.intPending() && g.m.bus.viLines() == 0, "which is pin 73 and no VI line");
        CHECK(setProperty(*g.vti, "interrupt", "none", err), "and the jumper can be left off");
        CHECK(!g.m.bus.intPending() && g.m.bus.viLines() == 0, "and then nothing is pulled");
        CHECK(g.status() == kKey, "the key still shows in status");
        CHECK(g.data() == 'B', "and can still be read");
    }

    SECTION("VTI -- POC* clears the 8212, RESET* reaches nothing");
    {
        Rig g;
        std::string err;
        setProperty(*g.vti, "fill", "zero", err);
        g.m.power();
        CHECK(g.vti->vram(0) == 0x00, "fill = zero: the RAM powers up zero");
        g.m.bus.memWrite(0xF810, 0x55);
        g.key("A");

        g.m.reset(Reset::Bus);
        CHECK(g.status() == kKey, "RESET* leaves the request set");
        CHECK(g.m.bus.viLines() == 0x04, "and VI2 pulled");
        CHECK(g.m.bus.memRead(0xF810) == 0x55, "and the video RAM alone");

        g.m.reset(Reset::PowerOn);
        CHECK(g.status() == kNoKey, "POC* clears the request");
        CHECK(g.m.bus.viLines() == 0, "and releases VI2");
        CHECK(g.data() == 0x00, "and clears the latch");
        CHECK(g.m.bus.memRead(0xF810) == 0x55, "a RAM chip has no POC* pin");

        g.m.power();
        CHECK(g.m.bus.memRead(0xF810) == 0x00, "power is what loses the RAM");
        CHECK(g.vti->rxBytes() == 0, "and the traffic count restarts");
    }

    SECTION("VTI -- fill and seed");
    {
        Rig a, b;
        std::string err;
        auto same = [&] {
            for (uint16_t i = 0; i < 1024; ++i)
                if (a.vti->vram(i) != b.vti->vram(i)) return false;
            return true;
        };
        bool zero = true;
        for (uint16_t i = 0; i < 1024; ++i) zero = zero && a.vti->vram(i) == 0;
        CHECK(!zero, "the default is random: real RAM is not zeroed");
        CHECK(same(), "the same seed gives the same RAM");
        setProperty(*b.vti, "seed", "2", err);
        b.m.power();
        CHECK(!same(), "another seed gives other RAM");
    }

    SECTION("VTI -- snapshot round trip, and restore repaints");
    {
        Rig src;
        src.m.bus.memWrite(0xF800, 0x15);
        src.m.bus.memWrite(0xFBFF, 0x9A);
        src.key("K");
        StateWriter w;
        src.vti->serialize(w);

        Rig dst;
        dst.vti->pump();
        const uint64_t before = dst.disp.frames();
        StateReader    r(w.data());
        dst.vti->deserialize(r);
        dst.vti->intChanged();  // Machine::restore rebuilds the wires
        CHECK(r.ok(), "the blob is read in full");
        CHECK(dst.m.bus.memRead(0xFBFF) == 0x9A, "the video RAM travelled");
        CHECK(dst.status() == kKey, "the request travelled");
        CHECK(dst.m.bus.viLines() == 0x04, "and so VI2 is pulled again");
        CHECK(dst.vti->rxBytes() == 1, "the traffic count travelled");
        CHECK(dst.data() == 'K', "the latch travelled");
        dst.vti->pump();
        CHECK(dst.disp.frames() == before + 1, "the restored screen owes one frame");
        CHECK(blocks(dst.disp.surface(), 0, 0) == "#./.#/#.", "and it is the restored one");
    }

    SECTION("VTI -- properties refuse what the switches and jumpers cannot do");
    {
        Rig g;
        std::string err;
        CHECK(!setProperty(*g.vti, "base", "F900", err), "base must be a 1K block");
        CHECK(err.find("0x400") != std::string::npos, "and the refusal says so");
        CHECK(!setProperty(*g.vti, "base", "10000", err), "base must be in the 64K");
        CHECK(!setProperty(*g.vti, "interrupt", "vi8", err), "there is no VI8");
        CHECK(!setProperty(*g.vti, "columns", "40", err), "JMP4 gives 64 or 32");
        CHECK(!setProperty(*g.vti, "fill", "maybe", err), "fill is zero or random");
        CHECK(g.decodes(Cycle::MemRead, 0xF800), "and a refused base changes nothing");

        CHECK(valueOf(*g.vti, "width") == "auto", "the window's width is auto");
        CHECK(setProperty(*g.vti, "width", "1280", err), "or a number of pixels");
        CHECK(valueOf(*g.vti, "width") == "1280", "which reads back");

        CHECK(g.vti->connect("keyboard", "scripted", err), "keyboard is the board's one unit");
        CHECK(!g.vti->connect("printer", "scripted", err), "and it has no other");
        CHECK(g.vti->disconnect("keyboard", err), "the line can be taken off");
        g.vti->pump();
        CHECK(g.status() == kNoKey, "and a NullStream brings no key");
    }

    SECTION("VTI -- peek looks without touching");
    {
        Rig g;
        g.m.bus.memWrite(0xF800, 0xC1);
        g.key("p");
        uint8_t o = 0;
        CHECK(g.vti->peek(0xF800, o) && o == 0xC1, "peek reads the first byte");
        CHECK(g.vti->peek(0xFBFF, o), "and the last byte of the 1K");
        CHECK(!g.vti->peek(0xFC00, o), "and declines the byte past it");
        CHECK(!g.vti->peek(0xF7FF, o), "and the byte below it");
        CHECK(g.status() == kKey, "and it clears no request");
    }

    SECTION("VTI -- a guest polling for a key is seen to find the line empty");
    {
        Rig g;
        const uint64_t hungry = g.kbd->hungry();
        const uint64_t polls  = g.vti->emptyPolls();
        for (int i = 0; i < 10; ++i) g.status();
        CHECK(g.kbd->hungry() == hungry + 10, "each status read asks the line");
        CHECK(g.vti->emptyPolls() == polls + 10, "and each counts as the guest waiting");

        g.key("x");
        const uint64_t held = g.kbd->hungry();
        g.status();
        CHECK(g.kbd->hungry() == held, "a guest with a key waiting is not hungry");
        CHECK(g.vti->emptyPolls() == polls + 10, "and is not counted");
        g.data();
        g.data();
        CHECK(g.vti->emptyPolls() == polls + 10, "and a data read is not a poll");
    }

    SECTION("VTI -- the picture is 64 by 16 cells of 10 by 15 dots, sweeps doubled");
    {
        Rig g;
        for (uint16_t i = 0; i < 1024; ++i) g.m.bus.memWrite((uint16_t)(0xF800 + i), 0x3F);
        g.vti->pump();
        const Surface* s = g.disp.surface();
        CHECK(s != nullptr, "a frame was acquired");
        if (s) {
            CHECK(s->width() == 640 && s->height() == 480, "640x480, the shape of a 4:3 tube");
            CHECK(g.disp.palette().size() == 2, "dark and bright");
            int lit = 0;
            for (uint8_t p : s->pixels()) lit += p != 0;
            CHECK(lit == 0, "a screen of 3F is dark: that is how the software clears it");

            g.m.bus.memWrite(0xF800, 0xFF);
            g.m.bus.memWrite(0xF800 + 63, 0x00);
            g.m.bus.memWrite(0xF800 + 64, 0x00);
            g.m.bus.memWrite(0xF800 + 1023, 0x00);
            g.vti->pump();
            s = g.disp.surface();
            CHECK(dotAt(s, 0, 0, 3, 0) == 1, "byte 0 is the top left cell");
            CHECK(blocks(s, 63, 0) == "##/##/##", "byte 63 ends the first line");
            CHECK(blocks(s, 0, 1) == "##/##/##", "byte 64 starts the second");
            CHECK(blocks(s, 63, 15) == "##/##/##", "byte 1023 is the bottom right cell");
            CHECK(blocks(s, 30, 8) == "../../..", "and a cell not written stays dark");
        }
    }

    SECTION("VTI -- a character is three dark dots and then the ROM's seven");
    {
        // Drawn out by hand from the chart, so the table and the painter cannot agree on a
        // mirror image.
        Rig g;
        g.m.bus.memWrite(0xF800, 'F' | 0x80);
        g.m.bus.memWrite(0xF801, 'p' | 0x80);
        g.m.bus.memWrite(0xF802, 0xFF);
        g.vti->pump();
        const Surface* s = g.disp.surface();
        const auto f = cell(s, 0, 0);
        CHECK(f[0] == "...#######", "the F's bar is dots 4 to 10, at sweep 0");
        CHECK(f[8] == "...#......", "and its stem is the fourth dot, down to sweep 8");
        CHECK(f[9] == "..........", "and nothing below that");

        // `p` is one of the 13 shifted symbols: three sweeps lower, with rows R3 to R11.
        const auto p = cell(s, 1, 0);
        CHECK(p[2] == "..........", "a shifted p has nothing in sweeps 0 to 2");
        CHECK(p[3] == "...#.###..", "its first row is at sweep 3");
        CHECK(p[11] == "...#......", "and its tail ends at sweep 11");
        CHECK(p[12] == "..........", "with nothing below");

        // FF, the software's cursor: a solid 7 x 9 block, not the whole cell.
        const auto c = cell(s, 2, 0);
        bool solid = true;
        for (int y = 0; y < 15; ++y)
            solid = solid && c[(size_t)y] == (y < 9 ? "...#######" : "..........");
        CHECK(solid, "FF is a solid block of 7 by 9 dots");
    }

    SECTION("VTI -- every character code paints its own glyph");
    {
        Rig g;
        for (int i = 0; i < 128; ++i)
            g.m.bus.memWrite((uint16_t)(0xF800 + i), (uint8_t)(0x80 | i));
        g.vti->pump();
        bool ok = true;
        for (int i = 0; i < 128; ++i) {
            const auto c = cell(g.disp.surface(), i % 64, i / 64);
            for (int y = 0; y < 15; ++y) {
                const uint8_t bits = vtifont::glyphRow((uint8_t)i, y);
                for (int x = 0; x < 10; ++x) {
                    const bool lit = x >= 3 && ((bits >> (9 - x)) & 1);
                    ok = ok && c[(size_t)y][(size_t)x] == (lit ? '#' : '.');
                }
            }
        }
        CHECK(ok, "all 128, every dot");
    }

    SECTION("VTI -- a graphics code is six blocks, and 0 is bright");
    {
        Rig g;
        const struct { uint8_t code; const char* shows; const char* why; } kCases[] = {
            {0x00, "##/##/##", "00 is a full bright cell, with no gap"},
            {0x3F, "../../..", "3F is dark"},
            {0x7F, "../../..", "7F is dark too: bit 6 has no effect"},
            {0x40, "##/##/##", "and 40 is bright"},
            {0x6A, ".#/#./.#", "6A: top right, middle left, bottom right"},
            {0x1F, "#./../..", "bit 5 is the top left block"},
            {0x2F, "../#./..", "bit 4 is the middle left"},
            {0x37, "../../#.", "bit 3 is the bottom left"},
            {0x3B, ".#/../..", "bit 2 is the top right"},
            {0x3D, "../.#/..", "bit 1 is the middle right"},
            {0x3E, "../../.#", "bit 0 is the bottom right"},
        };
        uint16_t at = 0xF800;
        for (const auto& k : kCases) g.m.bus.memWrite(at++, k.code);
        g.vti->pump();
        int col = 0;
        for (const auto& k : kCases) CHECK(blocks(g.disp.surface(), col++, 0) == k.shows, k.why);
    }

    SECTION("VTI -- columns = 32 darkens the second half of each line");
    {
        Rig g;
        std::string err;
        for (uint16_t i = 0; i < 1024; ++i) g.m.bus.memWrite((uint16_t)(0xF800 + i), 0x00);
        g.vti->pump();
        CHECK(blocks(g.disp.surface(), 32, 0) == "##/##/##", "at 64, column 32 shows");

        const uint64_t before = g.disp.frames();
        CHECK(setProperty(*g.vti, "columns", "32", err), "JMP4 the other way");
        g.vti->pump();
        CHECK(g.disp.frames() == before + 1, "the jumper changes the picture at once");
        const Surface* s = g.disp.surface();
        CHECK(blocks(s, 31, 0) == "##/##/##", "column 31 is the last one that shows");
        CHECK(blocks(s, 32, 0) == "../../..", "column 32 is dark");
        CHECK(blocks(s, 63, 15) == "../../..", "and so is column 63");
        CHECK(blocks(s, 0, 1) == "##/##/##", "a line still takes 64 bytes");

        g.m.bus.memWrite(0xF820, 0xC1);
        g.vti->pump();
        CHECK(g.disp.frames() == before + 1, "a write to a dark column earns no frame");
        CHECK(g.m.bus.memRead(0xF820) == 0xC1, "and it is RAM all the same");
        CHECK(setProperty(*g.vti, "columns", "64", err), "and back");
        g.vti->pump();
        CHECK(blocks(g.disp.surface(), 33, 0) == "##/##/##", "the second half shows again");
    }

    SECTION("VTI -- a frame is painted when a cell changes, and only then");
    {
        Rig g;
        g.vti->pump();
        const uint64_t first = g.disp.frames();
        CHECK(first >= 1, "the first pump paints: a fresh board owes one frame");
        g.vti->pump();
        CHECK(g.disp.frames() == first, "nothing changed, so nothing was painted");

        g.m.bus.memWrite(0xF800, (uint8_t)(g.m.bus.memRead(0xF800) ^ 0x80));
        g.m.bus.memWrite(0xF801, (uint8_t)(g.m.bus.memRead(0xF801) ^ 0x80));
        g.vti->pump();
        CHECK(g.disp.frames() == first + 1, "two writes in one slice earn one frame");
        g.m.bus.memWrite(0xF800, g.m.bus.memRead(0xF800));
        g.vti->pump();
        CHECK(g.disp.frames() == first + 1, "rewriting an identical byte paints nothing");

        g.disp.setFrameLimitHz(1.0);
        g.m.bus.memWrite(0xF800, 0x00);
        g.vti->pump();
        const uint64_t limited = g.disp.frames();
        g.m.bus.memWrite(0xF801, 0x00);
        g.key("b");
        CHECK(g.disp.frames() == limited, "a second frame inside the period is held back");
        CHECK(g.status() == kKey && g.data() == 'b', "but the keyboard does not wait for it");
        g.disp.setFrameLimitHz(0.0);
        g.vti->pump();
        CHECK(g.disp.frames() == limited + 1, "and the deferred change is still owed");
        CHECK(blocks(g.disp.surface(), 1, 0) == "##/##/##", "and paints");

        g.m.reset(Reset::Bus);
        g.vti->pump();
        CHECK(g.disp.frames() == limited + 1, "RESET* does not touch the screen");
        g.m.power();
        g.vti->pump();
        CHECK(g.disp.frames() == limited + 2, "POWER gives new RAM, and that shows");

        VtiBoard::setDisplay(nullptr);
        g.key("c");
        CHECK(g.status() == kKey, "a key latches with no display at all");
    }

    SECTION("VTI -- PolyMorphic's own Video Typewriter Routine, by interrupt");
    {
        CHECK(kStart.size() == 0x15 && kRst7.size() == 0x0C && kOut.size() == 0x184,
              "the three blocks end where the listing does: 0014, 0043 and 1E83");

        TypewriterRig g;
        CHECK(g.line(0, 4) == "_   ", "it clears the screen and puts its cursor at the top left");
        bool clear = true;
        for (uint16_t i = 1; i < 1024; ++i) clear = clear && g.vti->vram(i) == 0x3F;
        CHECK(clear, "with 3F in every other cell");

        g.type("Poly");
        CHECK(g.line(0, 6) == "Poly_ ", "each key interrupts, and goes to the screen");
        CHECK(!g.m.bus.intPending(), "the routine's IN 88 released pin 73");

        g.type("\x0C\x0CX");  // Ctrl-L twice
        CHECK(g.line(0, 6) == "PoX_  ",
              "Ctrl-L moves left, and a key goes over what is there");
        g.type("\x12");  // Ctrl-R
        CHECK(g.line(0, 5) == "PoXy_", "Ctrl-R puts back the character under the cursor");

        g.type("\r\n88");
        CHECK(g.line(0, 5) == "PoXy ", "return and line feed leave the first line");
        CHECK(g.line(1, 3) == "88_", "and go to the second");

        // Ctrl-S sets scroll mode. Fourteen line feeds reach the last line, one more scrolls.
        g.type("\x13" + std::string(14, '\n'));
        CHECK(g.line(0, 4) == "PoXy", "the last line is reached with no scroll");
        CHECK(g.line(15, 3) == "  _", "and the cursor is on it");
        g.type("\n");
        CHECK(g.line(0, 2) == "88", "one more line feed moves the whole screen up");
        CHECK(g.line(15, 3) == "  _", "and the cursor stays on the last line");

        g.type("\x05");  // Ctrl-E
        CHECK(g.line(0, 3) == "_  " && g.line(15, 3) == "   ", "Ctrl-E erases and goes home");

        g.vti->pump();
        const auto c = cell(g.disp.surface(), 0, 0);
        CHECK(c[0] == "...#######", "and the cursor is on the host's picture");
    }
}
