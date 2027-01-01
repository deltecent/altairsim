#include "test.h"

#include "core/asmsource.h"
#include "isa/isa.h"

#include <string>
#include <vector>

using namespace altair;

namespace {

using Bytes = std::vector<uint8_t>;
using Addrs = std::vector<uint16_t>;
using Ranges = std::vector<std::pair<uint16_t, uint16_t>>;

bool has(const AsmSource& s, const std::string& line) {
    return s.text.find(line + "\r\n") != std::string::npos;
}
bool mentions(const AsmSource& s, const std::string& text) {
    return s.text.find(text) != std::string::npos;
}

enum NameKind { Label, Constant, SymFile };
void name(SymbolTable& t, const char* n, uint32_t v, NameKind k) {
    SymbolTable::LoadStats st;
    t.put(n, v, k == Label, k == Constant, "test", st);
}

// Where a path goes after `op` at 0100, read back from what the trace reached. The target
// 0110 and the next instruction each hold a RET.
std::string reached(uint8_t op) {
    Bytes m(0x20, 0x00);
    m[0] = op;
    uint8_t len = disassemblerFor("8080")->at(0, [&](uint16_t a) { return m[a]; }).len;
    for (size_t i = len; i < m.size(); ++i) m[i] = 0xC9;
    if (len == 3) { m[1] = 0x10; m[2] = 0x01; }
    AsmSource s = writeAsmSource(0x0100, m, {0x0100}, {});
    std::string r;
    size_t extra = s.codeBytes >= len ? s.codeBytes - len : 0;
    bool next = s.data.empty() || s.data[0].first != 0x0100 + len;
    if (!s.undocumented.empty()) return "undocumented";
    if (next && extra) { r = "next"; --extra; }
    if (extra) r += "target";
    if (!s.pchl.empty()) r += "pchl";
    if (!s.hlt.empty()) r += "hlt";
    return r.empty() ? "end" : r;
}

} // namespace

void test_asmsource() {
    SECTION("source from memory (DESIGN.md 10.3.3)");

    // ---- the flow of every opcode, against its own mnemonic ----
    for (int op = 0; op < 256; ++op) {
        Bytes one{(uint8_t)op, 0, 0};
        Insn in = disassemblerFor("8080")->at(0, [&](uint16_t a) { return one[a]; });
        std::string m = in.text.substr(0, in.text.find(' '));
        std::string want = "next";
        if (in.undocumented) want = "undocumented";
        else if (m == "JMP") want = "target";
        else if (m == "RET") want = "end";
        else if (m == "PCHL") want = "pchl";
        else if (m == "HLT") want = "hlt";
        else if (m[0] == 'J' || m == "CALL" || (m[0] == 'C' && in.len == 3)) want = "nexttarget";
        // A RST goes to 0000-0038, outside this range, so only the next instruction shows.
        std::string got = reached((uint8_t)op);
        CHECK(got == want, (in.text + ": the trace went to '" + got + "', not '" + want + "'").c_str());
    }

    // ---- code, a text and a table ----
    {
        // 0100 LXI H,0107 / CALL 0107 / RET / 0107 MOV A,M / STA 0113 / RET
        // 010C 'Hi !' 27 01 FE / 0113 the byte that STA writes
        Bytes m{0x21, 0x07, 0x01, 0xCD, 0x07, 0x01, 0xC9, 0x7E, 0x32, 0x13, 0x01, 0xC9,
                'H', 'i', ' ', '!', '\'', 0x01, 0xFE, 0x00};
        AsmSource s = writeAsmSource(0x0100, m, {0x0100}, {});
        CHECK(s.codeBytes == 12, "twelve bytes are code");
        CHECK(s.data == Ranges({{0x010C, 0x0113}}), "the rest is one run of data");
        CHECK(has(s, "\tORG\t0100H") && has(s, "\tEND"), "it opens with ORG and ends with END");
        CHECK(has(s, "\tLXI\tH,0107H"), "an LXI operand stays a number, though 0107 has a label");
        CHECK(has(s, "L0107:\tMOV\tA,M") && has(s, "\tCALL\tL0107"), "a CALL target gets a label");
        CHECK(has(s, "\tSTA\tL0113") && has(s, "L0113:\tDB\t00H"), "so does an STA address, in the data");
        CHECK(has(s, "\tDB\t'Hi !'"), "four printable characters are a string, the ! included");
        CHECK(has(s, "\tDB\t27H,01H,0FEH"), "a quote is hex, FE gets its leading 0, a label ends the line");
        CHECK(has(s, "; Not reached as code: 010C-0113"), "the file says what the trace did not reach");
        size_t lf = 0, crlf = 0;
        for (size_t i = 0; i < s.text.size(); ++i)
            if (s.text[i] == '\n') { ++lf; if (i && s.text[i - 1] == '\r') ++crlf; }
        CHECK(lf == crlf && lf > 0, "every line ends in CR LF");
    }

    // ---- a PCHL ends the path, and names the CALLs that lead to it ----
    {
        // 0000 CALL 0010 / 0003 CALL 0014 / 0006 CALL 0010 / 0009 RET
        // 0010 INX H / JMP 0014 / 0014 INX H / PCHL / 0016 XRA A / RET, which only an entry reaches
        Bytes m(0x18, 0x00);
        const Bytes a{0xCD, 0x10, 0x00, 0xCD, 0x14, 0x00, 0xCD, 0x10, 0x00, 0xC9};
        const Bytes b{0x23, 0xC3, 0x14, 0x00, 0x23, 0xE9, 0xAF, 0xC9};
        std::copy(a.begin(), a.end(), m.begin());
        std::copy(b.begin(), b.end(), m.begin() + 0x10);
        AsmSource s = writeAsmSource(0, m, {0}, {});
        CHECK(s.pchl.size() == 1 && s.pchl[0].addr == 0x0015, "the PCHL at 0015 is reported");
        CHECK(s.pchl.size() == 1 && s.pchl[0].calls == Addrs({0x0000, 0x0003, 0x0006}),
              "...with all three CALLs, through both entry points");
        CHECK(s.data == Ranges({{0x000A, 0x000F}, {0x0016, 0x0017}}), "the bytes after it are data");
        AsmSource t = writeAsmSource(0, m, {0, 0x16}, {});
        CHECK(t.data == Ranges({{0x000A, 0x000F}}), "...until an entry address reaches them");
        CHECK(has(t, "L0016:\tXRA\tA"), "...and an entry address has a label");
    }

    // ---- two paths through the same bytes ----
    {
        // 0000 JZ 0004 / 0003 LXI B,7F3E / 0006 RET -- and 0004 is MVI A,7F
        Bytes m{0xCA, 0x04, 0x00, 0x01, 0x3E, 0x7F, 0xC9};
        AsmSource s = writeAsmSource(0, m, {0}, {});
        CHECK(s.data.empty() && s.codeBytes == 7, "all seven bytes are code, each counted once");
        CHECK(has(s, "\tLXI\tB,7F3EH") && !mentions(s, "MVI"), "the lower address is the instruction");
        CHECK(has(s, "L0004\tEQU\t0004H") && !mentions(s, "L0004:"), "the label inside it is an EQU");
    }

    // ---- the ends of the range ----
    {
        AsmSource s = writeAsmSource(0x0100, Bytes{0x00, 0xC3, 0x00}, {0x0100}, {});
        CHECK(s.codeBytes == 1 && has(s, "\tDB\t0C3H,00H"), "an instruction cut by the end is a DB");
        s = writeAsmSource(0xFFFD, Bytes{0xC3, 0xFD, 0xFF}, {0xFFFD}, {});
        CHECK(s.codeBytes == 3 && has(s, "\tJMP\tLFFFD"), "a range can end at FFFF");
        s = writeAsmSource(0x0100, Bytes{0xC3, 0x00, 0xCC}, {0x0100}, {});
        CHECK(has(s, "LCC00\tEQU\t0CC00H") && has(s, "\tJMP\tLCC00"), "a target outside is an EQU");
        s = writeAsmSource(0, Bytes{0xCF, 0xC9, 0, 0, 0, 0, 0, 0, 0xC9}, {0}, {});
        CHECK(has(s, "\tRST\t1") && has(s, "L0008:\tRET") && s.data.size() == 1, "a RST is followed");
    }

    // ---- names ----
    {
        // 0100 CALL 0005 / JMP 0107 / 0106 data / 0107 LDA 010B / RET / 010B data
        Bytes m{0xCD, 0x05, 0x00, 0xC3, 0x07, 0x01, 0xFF, 0x3A, 0x0B, 0x01, 0xC9, 0x55};
        SymbolTable t;
        name(t, "START", 0x0100, Label);
        name(t, "BDOS", 0x0005, Constant);
        name(t, "COUNT", 0x0107, Constant);
        name(t, "MAIN", 0x0107, SymFile);
        name(t, "TABLE", 0x0106, SymFile);
        name(t, "MY_VAR", 0x010B, Label);
        AsmSource s = writeAsmSource(0x0100, m, {0x0100}, t);
        CHECK(has(s, "START:\tCALL\tBDOS"), "a listing's label heads its line");
        CHECK(has(s, "BDOS\tEQU\t0005H") && mentions(s, "\tCALL\tBDOS"), "a constant names a target outside");
        CHECK(!mentions(s, "COUNT"), "a constant is never a place in the program");
        CHECK(has(s, "MAIN:\tLDA\tL010B") && has(s, "\tJMP\tMAIN"), "a .SYM name at a target is a label");
        CHECK(has(s, "TABLE\tEQU\t0106H") && !mentions(s, "TABLE:"), "a .SYM name at no target is an EQU");
        CHECK(mentions(s, "\tLDA\tL010B") && !mentions(s, "MY_VAR"), "ASM refuses _, so the label is made");
        CHECK(s.unusedNames == std::vector<std::string>{"MY_VAR"}, "...and the name is reported");
    }
    {
        // Every name here is for 0100, which is a target. Only the legal ones may be used.
        const std::vector<std::string> bad{"JMP", "TITLE", "A", "PSW", "1ST", "L0200", "X@Y",
                                           "SEVENTEENLETTERSX"};
        for (const auto& n : bad) {
            SymbolTable t;
            name(t, n.c_str(), 0x0100, Label);
            AsmSource s = writeAsmSource(0x0100, Bytes{0xC9}, {0x0100}, t);
            CHECK(has(s, "L0100:\tRET") && s.unusedNames.size() == 1, (n + " is not used as a label").c_str());
        }
        SymbolTable t;
        name(t, "SET$DMA", 0x0100, Label);
        name(t, "SETDMA", 0x0101, Label);
        name(t, "L0100", 0x0100, Label);
        AsmSource s = writeAsmSource(0x0100, Bytes{0xC9, 0xC9}, {0x0100}, t);
        // The .PRN has no address on a line that holds only a label, and SYMBOLS LOAD cannot always
        // find it from the lines around the label.
        CHECK(mentions(s, "L0100:\tDS\t0\r\nSET$DMA:\tRET\r\n"),
              "two names can share an address, and neither is alone on its line");
        CHECK(s.unusedNames == std::vector<std::string>{"SETDMA"}, "ASM ignores $, so SETDMA is a repeat");
    }

    // ---- what stops a path is reported ----
    {
        AsmSource s = writeAsmSource(0, Bytes{0xCA, 0x04, 0x00, 0x76, 0xDD, 0x00}, {0}, {});
        CHECK(s.hlt == Addrs({3}) && s.undocumented == Addrs({4}), "a HLT and an undocumented opcode");
        CHECK(has(s, "\tDB\t0DDH,00H"), "an undocumented opcode is a DB");
    }
}
