#include "test.h"

#include "core/symbols.h"

#include <algorithm>
#include <fstream>
#include <iterator>

#include <cstring>
#include <string>
#include <vector>

using namespace altair;

static std::span<const uint8_t> sv(const std::string& s) {
    return std::span<const uint8_t>((const uint8_t*)s.data(), s.size());
}

// A .PRN line with the verified geometry: col 1 space, cols 2-5 the 4-hex address,
// col 6 space, cols 7-16 the object field (an EQU puts '=' here), col 17+ the source.
static std::string prn(const char* addr4, const char* field, const char* src) {
    std::string f = field;
    f.resize(10, ' ');   // pad the object field to fill columns 7-16
    return std::string(" ") + addr4 + " " + f + src + "\r\n";
}

void test_symbols() {
    SECTION("symbol tables (DESIGN.md 10.3.2)");

    // ---- .PRN: the EQU rule is the whole game ----
    {
        // START is a real label (feeds the reverse map); BDOS and CONOUT are EQUs whose
        // values happen to look like an address and a function number -- name->value ONLY.
        std::string p = prn("0100", "314201", "START:\tLXI\tSP,STACK") +
                        prn("0005", "=", "BDOS\tEQU\t5") +
                        prn("0002", "=", "CONOUT\tEQU\t2") +
                        prn("0117", "C30000", "DONE:\tJMP\t0");
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadPrn(sv(p), "x.PRN", t, true, st, err), "a good listing loads");
        CHECK(st.added == 4, "four symbols");
        uint32_t v = 0;
        CHECK(t.lookup("START", v) && v == 0x0100, "START -> 0100");
        CHECK(t.lookup("BDOS", v) && v == 0x0005, "the EQU BDOS -> 0005");
        CHECK(t.lookup("done", v) && v == 0x0117, "lookup is case-insensitive");

        // The reverse map holds the LABELS and NOT the EQUs -- so 0005 never renders as BDOS.
        CHECK(t.byAddr.count(0x0100) == 1, "the label START is in the reverse map");
        CHECK(t.byAddr.count(0x0117) == 1, "the label DONE is in the reverse map");
        CHECK(t.byAddr.count(0x0005) == 0, "the EQU BDOS is NOT -- 0005 is not a label");
        CHECK(t.byAddr.count(0x0002) == 0, "nor is the function number CONOUT");
        CHECK(t.byName.at("BDOS").isConst, "the listing's '=' marks BDOS as a constant");
        CHECK(!t.byName.at("START").isConst, "a label is not a constant");

        // ---- annotation: labelsAt (headers) vs operandName (referenced values) ----
        // A leading `NAME:` line comes from labels only, so a disassembly heads START
        // and DONE but never prints a phantom `BDOS:` at 0005.
        CHECK(t.labelsAt(0x0100).size() == 1 && t.labelsAt(0x0100)[0] == "START",
              "labelsAt heads the line with a real label");
        CHECK(t.labelsAt(0x0005).empty(), "an EQU value is not a line header");

        // An operand names the value it points at. A real label wins; failing that, an
        // EQU that is really an address (BDOS) still names it -- which is what makes
        // `CALL 0005` read as `CALL BDOS`.
        CHECK(t.operandName(0x0100) == "START", "an operand at a label reads as the label");
        CHECK(t.operandName(0x0005) == "BDOS", "an operand at an EQU-address reads as the EQU");
        CHECK(t.operandName(0x9999).empty(), "an operand with no matching symbol stays a number");
    }

    // ---- operandName prefers a real label to an EQU that shares its value ----
    {
        // START and a stray EQU both equal 0100. The label must win so the address does
        // not read as the constant.
        std::string p = prn("0100", "314201", "START:\tLXI\tSP,STACK") +
                        prn("0100", "=", "PAGE1\tEQU\t100H");
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadPrn(sv(p), "x.PRN", t, true, st, err), "loads");
        CHECK(t.operandName(0x0100) == "START", "a label beats a same-valued EQU");
    }

    // ---- .PRN: both label styles, and the object field that abuts column 16 ----
    {
        // A bare tab-indented label (no colon), and the real case where five object bytes
        // fill columns 7-16 with no gap before the source: `011A 48454C4C4FMSG:`.
        std::string p = prn("F800", "3E03", "monit\tmvi\ta,3") +
                        prn("011A", "48454C4C4F", "MSG:\tDB\t'HELLO'");
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadPrn(sv(p), "x.PRN", t, true, st, err), "loads");
        uint32_t v = 0;
        CHECK(t.lookup("MONIT", v) && v == 0xF800, "the bare label parses");
        CHECK(t.lookup("MSG", v) && v == 0x011A, "so does the label abutting column 16");
    }

    // ---- .PRN: a line with an address but no label yields nothing ----
    {
        std::string p = prn("0122", "", "\tDS\t32") +          // continuation: tab at col 17
                        prn("0100", "", "\tORG\t0100H");        // ORG: no label
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadPrn(sv(p), "x.PRN", t, true, st, err), "loads");
        CHECK(st.added == 0, "no label in column 17 -> no symbol");
    }

    // ---- .PRN: real listings from the assemblers (tests/programs/symbols/README.md) ----
    {
        auto load = [](const char* rel, SymbolTable& t, std::string& err, bool replace = true) {
            std::ifstream f(std::string(ALTAIR_SOURCE_DIR) + "/" + rel, std::ios::binary);
            std::string text((std::istreambuf_iterator<char>(f)), {});
            SymbolTable::LoadStats st;
            CHECK(!text.empty(), "fixture is readable");
            auto* loader = std::string(rel).ends_with(".SYM") ? loadSym : loadPrn;
            return loader(sv(text), rel, t, replace, st, err);
        };
        auto value = [](const SymbolTable& t, const char* n) {
            auto it = t.byName.find(n);
            return it == t.byName.end() ? 0xFFFFFFFFu : (uint32_t)it->second.value;
        };
        auto isLabel = [](const SymbolTable& t, const char* n) {
            auto it = t.byName.find(n);
            return it != t.byName.end() && it->second.isAddr;
        };

        for (bool mac : {false, true}) {
            const char* rel = mac ? "tests/programs/symbols/CASESMAC.PRN"
                                  : "tests/programs/symbols/CASESASM.PRN";
            SymbolTable t;
            std::string err;
            CHECK(load(rel, t, err), "an ASM or MAC listing loads");
            // ASM prints no address on a SET line, so its listing cannot give CNT.
            CHECK(t.byName.size() == (mac ? 8u : 7u), "every ASM or MAC symbol, and no others");
            CHECK(value(t, "START") == 0x100 && isLabel(t, "START"), "a colon label");
            CHECK(value(t, "NOCOL") == 0x108 && isLabel(t, "NOCOL"), "a label with no colon");
            CHECK(value(t, "BDOS") == 5 && !isLabel(t, "BDOS"), "an EQU is a constant");
            if (mac) CHECK(value(t, "CNT") == 1 && !isLabel(t, "CNT"), "a MAC SET is a constant");
        }
        {
            SymbolTable t;
            std::string err;
            CHECK(load("tests/programs/symbols/M80ABS.PRN", t, err), "an M80 listing loads");
            CHECK(t.byName.size() == 11, "every M80 symbol, and no DS, ASEG or table entry");
            CHECK(isLabel(t, "START") && value(t, "START") == 0x100, "an M80 label");
            CHECK(isLabel(t, "PUB"), "an M80 public label loses both colons");
            CHECK(value(t, "BDOS") == 5 && !isLabel(t, "BDOS"), "an M80 EQU is a constant");
            CHECK(value(t, "COUNT") == 2 && !isLabel(t, "COUNT"), "the last SET wins");
            CHECK(value(t, "STEP") == 3 && !isLabel(t, "STEP"), "DEFL is a constant");
            CHECK(value(t, "NAME") == 4 && !isLabel(t, "NAME"), "ASET is a constant");
        }
        {
            SymbolTable t;
            std::string err;
            CHECK(load("roms/VGMON43/source/MON43.PRN", t, err), "a real absolute M80 ROM loads");
            CHECK(!t.byName.empty(), "and has symbols");
        }
        for (const char* rel : {"tests/programs/symbols/M80REL.PRN",
                                "roms/SSM-8080MON/SSMSCP.PRN"}) {
            SymbolTable t;
            std::string err;
            CHECK(!load(rel, t, err), "a relocatable M80 listing FAILS");
            CHECK(err.find(rel) != std::string::npos, "and names the file");
            CHECK(err.find("line ") != std::string::npos, "and the line");
            CHECK(err.find("relocatable") != std::string::npos, "and says why");
        }

        // ---- THE REFUSED LOAD CHANGES NOTHING ----
        // M80REL.PRN has a good `BDOS EQU 5` ABOVE the refused START, so a parse straight into
        // the table leaves that BDOS behind. A .SYM fills no byAddr; M80ABS.PRN has labels.
        auto dump = [](const SymbolTable& t) {
            std::string s;
            for (const auto& [name, sym] : t.byName)
                s += name + "=" + std::to_string(sym.value) + (sym.isAddr ? " label " : " value ") +
                     sym.source + "\n";
            for (const auto& [addr, name] : t.byAddr) s += std::to_string(addr) + ":" + name + "\n";
            for (const std::string& file : t.loadOrder) s += file + "\n";
            return s;
        };
        for (const char* good : {"tests/programs/symbols/ATEST.SYM",
                                 "tests/programs/symbols/M80ABS.PRN"}) {
            for (bool replace : {true, false}) {
                SymbolTable t;
                std::string err;
                CHECK(load(good, t, err) && !t.empty(), "a good symbol file loads");
                const std::string before = dump(t);
                CHECK(!load("tests/programs/symbols/M80REL.PRN", t, err, replace),
                      "a relocatable listing on top of it is refused");
                CHECK(dump(t) == before, replace ? "...and REPLACE did not clear the table"
                                                 : "...and the merge left nothing behind");
            }
        }
    }

    // ---- .PRN: a label with no address on its line (issue #1087) ----
    {
        using Names = std::vector<std::string>;
        auto read = [](const std::string& rel) {
            std::ifstream f(std::string(ALTAIR_SOURCE_DIR) + "/" + rel, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(f)), {});
        };

        // MAC's .SYM has every symbol and its value, so it checks what the loader takes from the
        // lines around a label. The labels in a skipped block are in neither.
        struct Case { const char* prn; const char* sym; Names unplaced; };
        for (const Case& c : {Case{"ALONEASM.PRN", "ALONEMAC.SYM", {"MAYBE1", "MAYBE2", "PASTDB", "PASTDS"}},
                              Case{"ALONEMAC.PRN", "ALONEMAC.SYM", {"MAYBE1", "MAYBE2", "PASTDB", "PASTDS"}},
                              Case{"MACROS.PRN", "MACROS.SYM", {}}}) {
            const std::string dir = "tests/programs/symbols/", who = std::string(c.prn) + ": ";
            SymbolTable t, truth;
            SymbolTable::LoadStats st, st2;
            std::string err;
            CHECK(loadSym(sv(read(dir + c.sym)), c.sym, truth, true, st2, err) && truth.size() >= 5,
                  (who + "MAC's .SYM loads").c_str());
            CHECK(loadPrn(sv(read(dir + c.prn)), c.prn, t, true, st, err), (who + "loads").c_str());
            CHECK(st.unplaced == c.unplaced, (who + "names each label that it cannot settle").c_str());

            for (const auto& [name, sym] : t.byName) {
                uint32_t v = 0;
                if (name == "CNT") continue;   // MAC leaves a SET out of its .SYM
                CHECK(truth.lookup(name, v) && v == sym.value, (who + name + " has MAC's value").c_str());
            }
            for (const auto& [name, sym] : truth.byName) {
                const bool left = std::find(st.unplaced.begin(), st.unplaced.end(), name) != st.unplaced.end();
                CHECK(t.byName.count(name) + (left ? 1 : 0) == 1,
                      (who + name + " is loaded, or named as not loaded").c_str());
            }
            for (const auto& [name, sym] : t.byName)
                CHECK(sym.isAddr != sym.isConst, (who + name + " is a label or a constant").c_str());
        }

        auto load = [](const std::string& text, SymbolTable& t) {
            SymbolTable::LoadStats st;
            std::string err;
            loadPrn(sv(text), "x.PRN", t, true, st, err);
            return st.unplaced;
        };
        auto bare = [](const char* src) { return std::string(16, ' ') + src + "\r\n"; };
        uint32_t v = 0;

        // ORG prints the new address. Four bytes give the old one. Five can be the start of more.
        for (bool five : {false, true}) {
            SymbolTable t;
            Names left = load(prn("0100", five ? "0102030405" : "01020304", "\tDB\t1,2,3,4") +
                              bare("TOP:") + prn("0200", "", "\tORG\t200H"), t);
            CHECK(five ? left == Names{"TOP"} : left.empty() && t.lookup("TOP", v) && v == 0x0104,
                  five ? "after five bytes, the label before an ORG is named"
                       : "after four bytes, the label before an ORG is placed");
        }
        {
            SymbolTable t;
            CHECK(load(read("roms/POLEX311/POLEX311.PRN"), t).empty(), "POLEX311 has no label left over");
            CHECK(t.lookup("RAMEND", v) && v == 0x07FE, "...and its RAMEND is above an ORG");
        }
        {
            // An instruction in column 1 of the source is not a label.
            SymbolTable t;
            CHECK(load(bare("\tIF\t0") + bare("OFF:") + bare("RET") + bare("\tENDIF") +
                       prn("0100", "00", "\tNOP"), t).empty() && t.empty(),
                  "a skipped block loads nothing and reports nothing");
        }
        {
            // A name that the listing gives in another block is not reported.
            SymbolTable t;
            CHECK(load(bare("\tIF\t0") + bare("HERE:") + bare("\tENDIF") + prn("0100", "00", "HERE:\tNOP"), t)
                          .empty() && t.lookup("HERE", v) && v == 0x0100,
                  "a name that is loaded is not also named as not loaded");
        }
        {
            // The listing can end with no END line.
            SymbolTable t;
            CHECK(load(prn("0100", "C9", "\tRET") + bare("TAIL:"), t).empty() && t.lookup("TAIL", v) && v == 0x0101,
                  "a label on the last line goes after the last byte");
        }
    }

    // ---- .PRN: a source apostrophe (column 17+) is NOT mistaken for relocation ----
    {
        std::string p = prn("011A", "48454C4C4F", "MSG:\tDB\t'HELLO'");
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadPrn(sv(p), "x.PRN", t, true, st, err),
              "an apostrophe in the SOURCE field is a string, not a relocation");
    }

    // ---- .PRN: a form-feed page break does not shift the columns ----
    {
        std::string p = std::string("\f") + prn("0100", "314201", "START:\tLXI\tSP,STACK");
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadPrn(sv(p), "x.PRN", t, true, st, err), "loads across a page break");
        uint32_t v = 0;
        CHECK(t.lookup("START", v) && v == 0x0100, "the ^L is stripped, columns hold");
    }

    // ---- .SYM: the exact bytes DR MAC writes (captured in-machine 2026-07-17) ----
    {
        std::string s =
            "0005 BDOS\t0002 CONOUT\t000D CR\t\t0117 DONE\t000A LF\r\n"
            "0106 LOOP\t011A MSG\t0142 STACK\t0100 START\r\n"
            "\x1a\x1a\x1a\x1a";
        CHECK(looksLikeSym(sv(s)), "a .SYM is recognised (hex digit in column 1)");
        SymbolTable t;
        SymbolTable::LoadStats st;
        std::string err;
        CHECK(loadSym(sv(s), "prog.SYM", t, true, st, err), "the .SYM loads");
        CHECK(st.added == 9, "all nine pairs, tabs and double-tabs alike");
        uint32_t v = 0;
        CHECK(t.lookup("START", v) && v == 0x0100, "START -> 0100");
        CHECK(t.lookup("STACK", v) && v == 0x0142, "STACK -> 0142 (past the ^Z padding? no -- before it)");
        CHECK(t.lookup("CONOUT", v) && v == 0x0002, "CONOUT -> 0002");
        // A .SYM cannot tell a label from an EQU, so NOTHING enters the reverse map.
        CHECK(t.byAddr.empty(), "a .SYM feeds name->value only");
    }

    // ---- looksLikeSym tells a .SYM from a .PRN ----
    {
        std::string p = prn("0100", "314201", "START:\tLXI\tSP,STACK");
        CHECK(!looksLikeSym(sv(p)), "a .PRN (space in column 1) is not a .SYM");
        CHECK(!looksLikeSym(sv(std::string("\f 0100 ..."))), "nor is one that opens on a page break");
    }

    // ---- merge is the default; REPLACE and CLEAR ----
    {
        SymbolTable t;
        SymbolTable::LoadStats a;
        std::string err;
        loadPrn(sv(prn("F800", "3E03", "MONIT:\tmvi\ta,3")), "rom.PRN", t, true, a, err);
        CHECK(t.size() == 1 && t.loadOrder.size() == 1, "first file: one symbol, one source");

        // Merge a second file. A collision is COUNTED and the newest wins.
        SymbolTable::LoadStats b;
        std::string p2 = prn("0100", "314201", "START:\tx") + prn("F800", "00", "MONIT:\ty");
        loadPrn(sv(p2), "prog.PRN", t, /*replace=*/false, b, err);
        uint32_t v = 0;
        CHECK(t.size() == 2, "merge added START, kept MONIT");
        CHECK(b.redefined == 1 && b.redefinedNames[0] == "MONIT", "the redefinition is reported");
        CHECK(t.lookup("MONIT", v) && v == 0xF800, "and the newest MONIT wins");
        CHECK(t.loadOrder.size() == 2, "both sources are remembered for CONFIG SAVE");

        // REPLACE clears first.
        SymbolTable::LoadStats c;
        loadPrn(sv(prn("0200", "00", "ONLY:\tz")), "only.PRN", t, /*replace=*/true, c, err);
        CHECK(t.size() == 1 && t.loadOrder.size() == 1, "REPLACE cleared the table and the sources");
        CHECK(!t.lookup("START", v), "the merged symbols are gone");
    }

    // ---- loadOrder names each file once, the newest last, for CONFIG SAVE to replay ----
    {
        using Files = std::vector<std::string>;
        for (auto* loader : {loadPrn, loadSym}) {
            const bool        isSym = loader == loadSym;
            const std::string one   = isSym ? "0100 START\r\n" : prn("0100", "00", "START:\tNOP");
            const std::string two   = isSym ? "0200 START\r\n" : prn("0200", "00", "START:\tNOP");
            const std::string kind  = isSym ? ".SYM: " : ".PRN: ";
            SymbolTable       t;
            std::string       err;
            auto load = [&](const std::string& text, const char* file) {
                SymbolTable::LoadStats st;
                loader(sv(text), file, t, /*replace=*/false, st, err);
            };
            load(one, "one");
            load(two, "two");
            CHECK(t.loadOrder == Files({"one", "two"}),
                  (kind + "a file that only redefines names is remembered").c_str());
            load(one, "one");
            CHECK(t.loadOrder == Files({"two", "one"}),
                  (kind + "a file loaded again is remembered once, as the newest").c_str());
            load("", "empty");
            CHECK(t.loadOrder == Files({"two", "one"}),
                  (kind + "a file with no symbols is not remembered").c_str());
        }
    }
}
