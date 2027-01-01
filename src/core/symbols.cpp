#include "core/symbols.h"

#include "core/asmsource.h"

#include <algorithm>
#include <cctype>
#include <optional>
#include <set>
#include <utility>

namespace altair {

namespace {

std::string upcase(const std::string& s) {
    std::string u;
    u.reserve(s.size());
    for (char c : s) u += (char)std::toupper((unsigned char)c);
    return u;
}

int hexNib(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

bool isHex4(const std::string& s, size_t at, uint32_t& out) {
    // Exactly four hex digits at [at, at+4). The .PRN address field is four wide.
    if (at + 4 > s.size()) return false;
    uint32_t v = 0;
    for (size_t i = at; i < at + 4; ++i) {
        int d = hexNib(s[i]);
        if (d < 0) return false;
        v = v * 16 + (uint32_t)d;
    }
    out = v;
    return true;
}

// A whole token as a hex number (1..8 digits). The value field of a .SYM record.
bool hexToken(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 8) return false;
    uint32_t v = 0;
    for (char c : s) {
        int d = hexNib(c);
        if (d < 0) return false;
        v = v * 16 + (uint32_t)d;
    }
    out = v;
    return true;
}

bool isBlank(char c) { return c == ' ' || c == '\t'; }

// The payload of a text file, minus the CP/M ^Z padding that fills the last record.
std::span<const uint8_t> untilEof(std::span<const uint8_t> d) {
    for (size_t i = 0; i < d.size(); ++i)
        if (d[i] == 0x1A) return d.subspan(0, i);
    return d;
}

}  // namespace

bool SymbolTable::lookup(const std::string& name, uint32_t& out) const {
    auto it = byName.find(upcase(name));
    if (it == byName.end()) return false;
    out = it->second.value;
    return true;
}

void SymbolTable::clear() {
    byName.clear();
    byAddr.clear();
    loadOrder.clear();
}

std::vector<std::string> SymbolTable::labelsAt(uint32_t addr) const {
    std::vector<std::string> out;
    auto range = byAddr.equal_range(addr & 0xFFFF);
    for (auto it = range.first; it != range.second; ++it) out.push_back(it->second);
    return out;
}

std::string SymbolTable::operandName(uint32_t value) const {
    value &= 0xFFFF;

    // A real label wins -- byAddr is labels only, so a hit here is unambiguous.
    auto range = byAddr.equal_range(value);
    if (range.first != range.second) return range.first->second;

    // No label at this address, but a symbol may still name the value -- an EQU that is
    // really an address (BDOS EQU 5), or a linker global from a flat .SYM. byName is
    // ordered by name, so the choice is deterministic when two symbols share a value.
    for (const auto& [name, s] : byName)
        if ((s.value & 0xFFFF) == value) return name;
    return "";
}

void SymbolTable::put(const std::string& rawName, uint32_t value, bool isAddr, bool isConst,
                      const std::string& source, LoadStats& st) {
    std::string name = upcase(rawName);
    if (name.empty()) return;

    auto it = byName.find(name);
    if (it != byName.end()) {
        st.redefined++;
        if (st.redefinedNames.size() < 8) st.redefinedNames.push_back(name);
        // Drop the old reverse entry so a redefined label does not linger at its old
        // address (equal_range because two names can share a value).
        if (it->second.isAddr) {
            auto range = byAddr.equal_range(it->second.value);
            for (auto r = range.first; r != range.second; ++r)
                if (r->second == name) { byAddr.erase(r); break; }
        }
    } else {
        st.added++;
    }

    byName[name] = Sym{value, isAddr, isConst, source};
    if (isAddr) byAddr.insert({value, name});
}

bool looksLikeSym(std::span<const uint8_t> data) {
    // The first byte that carries content decides. A .SYM opens with its value --
    // `0005 BDOS` -- so a hex digit in column 1. A .PRN opens with a space (column 1 is
    // blank, the address is at column 2) or a form-feed page break.
    for (uint8_t b : data) {
        if (b == '\r' || b == '\n') continue;
        return std::isxdigit(b) != 0;
    }
    return false;  // empty -- neither, and the caller reports zero symbols
}

// One physical line, form-feeds stripped from the front so a page break does not shift
// the columns. Returns false at end of input.
static bool nextLine(std::span<const uint8_t> d, size_t& i, std::string& line) {
    if (i >= d.size()) return false;
    while (i < d.size() && d[i] == 0x0C) ++i;   // ^L page break
    line.clear();
    while (i < d.size() && d[i] != '\n') {
        if (d[i] != '\r') line += (char)d[i];
        ++i;
    }
    if (i < d.size()) ++i;  // consume the '\n'
    return true;
}

namespace {

// True for a MACRO-80 page header: "[title]\tMACRO-80 3.44\tdate\tPAGE\tn". M80 starts every
// listing with one. Only the first non-blank line is read, so a comment cannot look like it.
bool isM80Header(const std::string& line) {
    size_t mark = line.find("\tMACRO-80 ");
    return mark != std::string::npos && line.find("\tPAGE\t", mark) != std::string::npos;
}

// The whitespace-delimited token that starts at or after `from`, minus any trailing ':'
// (M80 writes a public label as `NAME::`).
std::string sourceToken(const std::string& line, size_t& from, bool stripColons = true) {
    while (from < line.size() && isBlank(line[from])) ++from;
    size_t s = from;
    while (from < line.size() && !isBlank(line[from])) ++from;
    std::string tok = line.substr(s, from - s);
    if (stripColons)
        while (!tok.empty() && tok.back() == ':') tok.pop_back();
    return tok;
}

// Record a load in loadOrder. A file that only redefines names counts: its values are the ones
// in use. A file loaded again moves to the end, because CONFIG SAVE replays the list in order.
void remember(const std::string& source, bool replace, const SymbolTable::LoadStats& st,
              SymbolTable& t) {
    if (st.added == 0 && st.redefined == 0 && !replace) return;
    std::erase(t.loadOrder, source);
    t.loadOrder.push_back(source);
}

// One M80 listing line. Machine field to index 31, address at index 2-5, its relocation mark
// at index 6, source from index 32. Returns false only to refuse the file.
bool m80Line(const std::string& line, int lineNo, const std::string& source, SymbolTable& t,
             SymbolTable::LoadStats& st, std::string& err) {
    uint32_t value;
    if (line.size() <= 32 || isBlank(line[32]) || !isHex4(line, 2, value)) return true;

    size_t pos = 32;
    std::string first = sourceToken(line, pos, /*stripColons=*/false);
    size_t second = pos;
    std::string op = upcase(sourceToken(line, second));

    // M80 requires the colon on a label, so a first token without one is a label only when an
    // assignment follows it. `DS 4` in column 1 has an address and is no symbol.
    bool isLabel = first.back() == ':';
    bool isAssign = op == "EQU" || op == "SET" || op == "DEFL" || op == "ASET";
    if (!isLabel && !isAssign) return true;

    // Tested only on a line that defines a name: `ASEG` prints 0000' in an absolute listing.
    char mark = line.size() > 6 ? line[6] : ' ';
    if (mark == '\'' || mark == '"' || mark == '!') {
        err = source + ": line " + std::to_string(lineNo) +
              " has a relocatable address -- link it and load the .SYM, or "
              "assemble to an absolute origin";
        return false;
    }

    while (first.back() == ':') first.pop_back();
    if (!first.empty()) t.put(first, value, /*isAddr=*/!isAssign, /*isConst=*/isAssign, source, st);
    return true;
}

// The source field of one ASM or MAC line, from column 17.
struct AsmStatement {
    std::string label;          // uppercased, no colon; empty when the line has none
    bool        colon = false;
    std::string op;             // uppercased; "?" for text that is not a word; empty for none
};

AsmStatement asmStatement(const std::string& line) {
    AsmStatement s;
    size_t pos = 16;
    auto skipBlanks = [&] { while (pos < line.size() && isBlank(line[pos])) ++pos; };
    auto word = [&] {
        size_t from = pos;
        while (pos < line.size() && (std::isalnum((unsigned char)line[pos]) ||
                                     std::string("$?@._").find(line[pos]) != std::string::npos))
            ++pos;
        return upcase(line.substr(from, pos - from));
    };

    if (line.size() <= 16 || line[16] == ';' || line[16] == '*') return s;
    if (!isBlank(line[16])) {
        std::string first = word();
        s.colon = pos < line.size() && line[pos] == ':';
        if (s.colon) ++pos;
        // ASM takes an instruction in column 1 of the source: `RET` there is not a label.
        static const std::set<std::string> macWords = {"ELSE", "REPT", "IRP", "IRPC", "EXITM", "PAGE"};
        if (!s.colon && (isAsmReserved(first) || macWords.count(first))) {
            s.op = first;
            return s;
        }
        s.label = first;
    }
    skipBlanks();
    if (pos >= line.size() || line[pos] == ';') return s;
    s.op = word();
    if (s.op.empty()) s.op = "?";
    return s;
}

// The labels that an ASM or MAC listing prints with no address (DESIGN.md 10.3.2). A label alone
// on its line has none, and neither has anything in a block that a false IF skips. So a label is
// held until the listing shows two things: its address, and that its block was assembled.
class HeldLabels {
public:
    // A line with no address.
    void plain(const AsmStatement& s) {
        static const std::set<std::string> opens  = {"IF", "MACRO", "REPT", "IRP", "IRPC"};
        static const std::set<std::string> closes = {"ENDIF", "ENDM"};
        const bool open = opens.count(s.op) != 0, close = closes.count(s.op) != 0;
        const bool boundary = open || close || s.op == "ELSE";

        // `X: IF` and a MAC macro call print no address, and X is a label there too. With no colon,
        // a name before another word is a macro call, or the name of an EQU, a SET or a MACRO.
        if (!s.label.empty() && s.op != "MACRO" && (s.colon || s.op.empty() || boundary))
            held_.push_back({s.label, parts_.size() - 1, std::nullopt});

        if (boundary) {
            if (open) ++depth_;
            if (close && depth_ > 0) --depth_;
            parts_.push_back({depth_ == 0, false});
        } else if (!s.op.empty() && s.op != "SET") {   // ASM prints no address on a SET
            parts_.back().statement = true;
        }
    }

    // A line with an address. `bytes` is how many object bytes it shows.
    void addressed(const AsmStatement& s, uint32_t value, bool isConst, int bytes) {
        parts_.back().assembled = true;
        if (isConst) return;            // an EQU prints its value, not an address
        const bool org = s.op == "ORG"; // prints the NEW address, and a label above it has the old
        place(org ? next_ : std::optional<uint32_t>(value));
        // A line shows five bytes at most, and a longer DB or DW does not say that it is longer.
        next_ = org                      ? std::optional<uint32_t>(value)
              : bytes > 0 && bytes < 5 ? std::optional<uint32_t>((value + (uint32_t)bytes) & 0xFFFF)
                                       : std::nullopt;
    }

    // Enter what the listing proves in `t`, and name the rest in `st`. `loaded` is every name that
    // the same listing already gave.
    void finish(SymbolTable& t, const std::string& source, std::set<std::string> loaded,
                SymbolTable::LoadStats& st) {
        place(next_);
        for (const Held& h : held_)
            if (parts_[h.part].assembled && h.value) {
                t.put(h.name, *h.value, /*isAddr=*/true, /*isConst=*/false, source, st);
                loaded.insert(h.name);
            }
        for (const Held& h : held_) {
            const Part& p = parts_[h.part];
            if (!p.assembled && p.statement) continue;   // skipped: not in the program
            if (loaded.insert(h.name).second) st.unplaced.push_back(h.name);
        }
    }

private:
    // The lines between two of IF, ELSE, ENDIF and their MAC relatives.
    struct Part {
        bool assembled = false;   // outside every block, or one of its lines has an address
        bool statement = false;   // a line that an assembled block would give an address
    };
    struct Held {
        std::string name;
        size_t part = 0;
        std::optional<uint32_t> value;
    };

    void place(std::optional<uint32_t> value) {
        for (; waiting_ < held_.size(); ++waiting_) held_[waiting_].value = value;
    }

    std::vector<Part> parts_{{true, false}};
    std::vector<Held> held_;
    size_t waiting_ = 0;              // the first held label with no address yet
    int depth_ = 0;
    std::optional<uint32_t> next_;    // where the next byte goes, when the listing shows it
};

}  // namespace

bool loadPrn(std::span<const uint8_t> raw, const std::string& source, SymbolTable& t,
             bool replace, SymbolTable::LoadStats& st, std::string& err) {
    // Built off to one side, because m80Line can refuse the file at any line.
    SymbolTable built;
    if (!replace) built = t;

    std::span<const uint8_t> d = untilEof(raw);
    size_t i = 0;
    std::string line;
    int lineNo = 0;
    bool sawText = false, m80 = false;
    HeldLabels held;
    std::set<std::string> loaded;

    while (nextLine(d, i, line)) {
        ++lineNo;

        if (!sawText && line.find_first_not_of(" \t\f") != std::string::npos) {
            sawText = true;
            m80 = isM80Header(line);
        }
        if (m80) {
            if (!m80Line(line, lineNo, source, built, st, err)) return false;
            continue;
        }

        // ASM and MAC. The address lives in columns 2-5 (index 1-4). When they are blank, the
        // line can still hold a label. Other text there is a MAC page header.
        uint32_t value;
        if (!isHex4(line, 1, value)) {
            if (line.size() > 16 && line.find_first_not_of(' ', 1) >= 5)
                held.plain(asmStatement(line));
            continue;
        }

        // Column 7 (index 6) marks a constant: '=' for an EQU, '#' for a MAC SET. Its value
        // may be a BDOS function number as easily as an address, and nothing tells them
        // apart, so it feeds name->value ONLY -- never the reverse map (else 0015 renders
        // as some FWRITE).
        bool isConst = line.size() > 6 && (line[6] == '=' || line[6] == '#');
        int digits = 0;
        while (digits < 10 && 6 + (size_t)digits < line.size() && hexNib(line[6 + (size_t)digits]) >= 0)
            ++digits;
        held.addressed(asmStatement(line), value, isConst, digits / 2);

        // The source field is column 17 (index 16). A label is present only when that
        // column is non-blank; a code/continuation line has whitespace there.
        if (line.size() <= 16 || isBlank(line[16])) continue;

        // The label is the first whitespace-delimited token of the source field, minus a
        // trailing ':'. Handles `START:` (colon) and `monit` (tabs, no colon) alike.
        size_t pos = 16;
        std::string label = sourceToken(line, pos);
        if (label.empty()) continue;

        built.put(label, value, /*isAddr=*/!isConst, isConst, source, st);
        loaded.insert(upcase(label));
    }

    held.finish(built, source, std::move(loaded), st);
    remember(source, replace, st, built);
    t = std::move(built);
    return true;
}

bool loadSym(std::span<const uint8_t> raw, const std::string& source, SymbolTable& t,
             bool replace, SymbolTable::LoadStats& st, std::string& err) {
    (void)err;  // a .SYM has no format error to report -- no relocation mark, no records to fail
    if (replace) t.clear();

    std::span<const uint8_t> d = untilEof(raw);

    // Records are `HHHH NAME`, several per line, separated by one-or-more TABs and by the
    // line breaks. Split on any whitespace run and read pairs: value, name, value, name...
    // A .SYM has no EQU/label distinction, so every symbol is name->value only (isAddr=false).
    std::vector<std::string> tok;
    std::string cur;
    for (uint8_t b : d) {
        if (b == ' ' || b == '\t' || b == '\r' || b == '\n') {
            if (!cur.empty()) { tok.push_back(cur); cur.clear(); }
        } else {
            cur += (char)b;
        }
    }
    if (!cur.empty()) tok.push_back(cur);

    for (size_t k = 0; k + 1 < tok.size(); ) {
        uint32_t value;
        // A value token is hex; if it is not, this is a header/garbage token -- skip one and
        // resync rather than pairing a name with the wrong number.
        if (!hexToken(tok[k], value)) { ++k; continue; }
        t.put(tok[k + 1], value, /*isAddr=*/false, /*isConst=*/false, source, st);
        k += 2;
    }

    remember(source, replace, st, t);
    return true;
}

}  // namespace altair
