#pragma once
//
// Symbol tables for the debugger (DESIGN.md 10.3.2) -- ONE implementation, three
// front ends: the SYMBOLS command, the TOML `startup` that re-loads a file at boot,
// and the MCP symbols tool. A file on disk is parsed by the same code whichever door
// it comes through, so the three cannot drift. Mirrors core/hex.h on purpose.
//
// A symbol is HOST-SIDE STATE, like a breakpoint -- it survives RESET and POWER and
// belongs to no board, because it is the operator's view OF the address space, not a
// fact IN it (DESIGN.md 10.3.2, and machine.h's "no machine-level board state" rule
// does not reach it for exactly that reason).
//
// TWO FORMATS, and the difference is load-bearing:
//
//   .PRN  an assembler LISTING, in one of two geometries. CP/M ASM and DR MAC put the
//         address in columns 2-5 and the source at column 17, and mark a constant in
//         column 7 ('=' for an EQU, '#' for a MAC SET). Microsoft M80 starts with a
//         MACRO-80 page header, puts the address in columns 3-6 and the source at column
//         33, and marks no constant, so its assignment is read from the source field.
//         A listing can tell a program LABEL from a constant, and only labels feed the
//         reverse (address->name) map.
//   .SYM  the classic CP/M symbol file. A flat, alphabetical list of `HHHH NAME` pairs
//         with NO label/EQU distinction, so it feeds name->value only. DR MAC/RMAC write
//         it (every symbol); Microsoft L80 also writes one, but only with `/N/Y` and only
//         the GLOBALS -- `FOO/N/Y/E` -> FOO.COM + FOO.SYM. (L80's `/M` prints a map to the
//         console instead; that is not a file. Verified against the L80 manual 2026-07-17.)
//         DR LINK writes one with no switches, also only the globals.
//
// A LABEL ALONE ON ITS LINE has no address in an ASM or MAC listing, and a label in a block that
// a false IF skips looks the same. loadPrn takes the address from the lines around it, and only
// when they prove it. LoadStats::unplaced names the labels that they do not settle.
//
// ABSOLUTE ADDRESSES ONLY. A relocatable M80 listing marks its addresses with a
// trailing apostrophe; loadPrn REFUSES a file that defines a name at such an address and
// names the line, because a
// module-relative address referenced as if it were absolute is a silent wrong answer
// (Patrick, 2026-07-17). A .SYM has no such mark and is not checked: MAC's, LINK's and
// L80's are absolute. RMAC writes its .PRN and its .SYM before the link and marks neither,
// and its .PRN lines look the same as an absolute MAC listing, so both are accepted.

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace altair {

struct SymbolTable {
    struct Sym {
        uint32_t value = 0;
        bool isAddr = false;    // a program label (feeds byAddr); false for an EQU
        bool isConst = false;   // a listing SAID it is a constant. Both false: a .SYM name
        std::string source;     // the file it came from -- SHOW SYMBOLS names it
    };

    // Forward: EVERY symbol, keyed by UPPERCASED name. This is what a reference resolves
    // through, so it is case-insensitive the way a register name is (expr.cpp upcases too).
    std::map<std::string, Sym> byName;

    // Reverse: address -> name, LABELS ONLY. A multimap because M80 truncates names to 6
    // significant characters, so two source labels can land on one address and both should
    // show. Read by labelsAt() for a disassembly's leading `NAME:` lines; SHOW SYMBOLS
    // reads byName.
    std::multimap<uint32_t, std::string> byAddr;

    // The files loaded, in load order (deduped). CONFIG SAVE re-emits one SYMBOLS LOAD per
    // entry, so it round-trips the FILENAME, not the parsed table (the builtin: rule).
    std::vector<std::string> loadOrder;

    bool lookup(const std::string& name, uint32_t& out) const;  // case-insensitive
    void clear();
    bool empty() const { return byName.empty(); }
    size_t size() const { return byName.size(); }

    // The program LABELS at an address, for a leading `NAME:` line in a disassembly.
    // byAddr is labels-only by design (an EQU never lands here, so a constant that
    // happens to equal a code address does not print a phantom header), which is
    // exactly what a listing header wants. Empty when nothing is labelled here.
    std::vector<std::string> labelsAt(uint32_t addr) const;

    // The best name for an address an instruction REFERENCES -- the target of a JMP,
    // the pointer in an LXI. A real program label wins outright; failing that, ANY
    // symbol with this value, which is what lets `CALL 0005` read as `CALL BDOS` even
    // though BDOS is an EQU (the reverse-map rule keeps EQUs out of byAddr, so this
    // asks byName directly). Empty when no symbol has this value. This is name-for-a-
    // *referenced*-value, deliberately more permissive than labelsAt's name-for-*here*.
    std::string operandName(uint32_t value) const;

    // Merge one symbol, maintaining byAddr and counting a redefinition. `isAddr` decides
    // whether it also enters the reverse map; `isConst` is for a listing's EQU or SET. Not
    // usually called directly -- loadPrn/loadSym do.
    struct LoadStats;
    void put(const std::string& name, uint32_t value, bool isAddr, bool isConst,
             const std::string& source, LoadStats& st);

    // What a load did, for the one-line operator summary.
    struct LoadStats {
        int added = 0;
        int redefined = 0;
        std::vector<std::string> redefinedNames;   // the first few, for the message
        std::vector<std::string> unplaced;         // labels whose address the listing does not show
    };
};

// True if the first non-empty line has a hex digit at column 1, as in a CP/M .SYM
// (`HHHH NAME`); any other file is taken for a .PRN listing. Backs autodetect when the
// extension does not decide; the SYMBOLS command tries the extension first.
bool looksLikeSym(std::span<const uint8_t> data);

// Merge an assembler LISTING into `t`. `source` is the name SHOW SYMBOLS prints.
// `replace` drops what `t` held; without it the listing merges in. Returns false and
// fills `err` (naming the line) ONLY on a hard format error -- a relocatable address --
// and then `t` is exactly as it was, `replace` or not. A listing this parser does not
// recognise simply yields no symbols (st.added == 0); the caller says so out loud, it
// is not an error.
bool loadPrn(std::span<const uint8_t> text, const std::string& source,
             SymbolTable& t, bool replace, SymbolTable::LoadStats& st, std::string& err);

// Merge a CP/M .SYM into `t`. Same contract; a .SYM has no relocation marker and no
// EQU/label distinction, so every symbol enters byName only.
bool loadSym(std::span<const uint8_t> text, const std::string& source,
             SymbolTable& t, bool replace, SymbolTable::LoadStats& st, std::string& err);

} // namespace altair
