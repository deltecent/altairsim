#include "core/asmsource.h"

#include "isa/isa.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>

// What ASM accepts. Each line was tried on ASM.COM 2.0 from the CP/M 2.2 disk:
//
//   - A label is letters and digits and starts with a letter. `?`, `@`, `.` and `_` get an
//     S error. A `$` is legal and ignored, so A$B and AB are one name.
//   - 16 characters count. The rest are dropped, so two longer names can become one.
//   - The names in kReserved get an error as a label. MAC's own words (PAGE, LOW, ...) do not.
//   - The .PRN has no address on a line that holds only a label, and the lines around it do not
//     always prove one. Each label here is on a line that has an address, so that SYMBOLS LOAD
//     reads it back: its instruction, its DB, or a `DS 0` when two labels have one address.
//   - A string can have 64 characters. Lower case, `;`, `!` and `$` are safe in one.
//   - `!` ends a statement everywhere else, a comment included. Never write one in a comment.

namespace altair {
namespace {

const std::set<std::string> kReserved = {
    // registers and operators
    "A", "B", "C", "D", "E", "H", "L", "M", "SP", "PSW",
    "NOT", "AND", "OR", "XOR", "MOD", "SHL", "SHR",
    // directives
    "ORG", "END", "EQU", "SET", "IF", "ENDIF", "DB", "DS", "DW", "MACRO", "ENDM", "TITLE",
    // instructions
    "ACI", "ADC", "ADD", "ADI", "ANA", "ANI", "CALL", "CC", "CM", "CMA", "CMC", "CMP", "CNC",
    "CNZ", "CP", "CPE", "CPI", "CPO", "CZ", "DAA", "DAD", "DCR", "DCX", "DI", "EI", "HLT",
    "IN", "INR", "INX", "JC", "JM", "JMP", "JNC", "JNZ", "JP", "JPE", "JPO", "JZ", "LDA",
    "LDAX", "LHLD", "LXI", "MOV", "MVI", "NOP", "ORA", "ORI", "OUT", "PCHL", "POP", "PUSH",
    "RAL", "RAR", "RC", "RET", "RLC", "RM", "RNC", "RNZ", "RP", "RPE", "RPO", "RRC", "RST",
    "RZ", "SBB", "SBI", "SHLD", "SPHL", "STA", "STAX", "STC", "SUB", "SUI", "XCHG", "XRA",
    "XRI", "XTHL",
};

// Where the processor goes after an instruction. Only the documented opcodes get here.
enum class Flow { Next, Jump, Branch, Call, Restart, Return, Computed, Halt };

Flow flowOf(uint8_t op) {
    switch (op) {
    case 0xC3: return Flow::Jump;
    case 0xCD: return Flow::Call;
    case 0xC9: return Flow::Return;
    case 0xE9: return Flow::Computed;
    case 0x76: return Flow::Halt;
    default: break;
    }
    switch (op & 0xC7) {
    case 0xC2: return Flow::Branch;
    case 0xC4: return Flow::Call;      // a conditional CALL: both ways, like CALL itself
    case 0xC7: return Flow::Restart;
    default: return Flow::Next;        // a conditional RET goes on when it does not return
    }
}

// SHLD, LHLD, STA, LDA: the operand is a memory address, never a count.
bool isDirect(uint8_t op) { return op == 0x22 || op == 0x2A || op == 0x32 || op == 0x3A; }

// ASM reads a token that starts with a letter as a name, so CC00H must be 0CC00H.
std::string number(unsigned v, int digits) {
    char b[16];
    std::snprintf(b, sizeof b, "%0*XH", digits, v);
    return std::isalpha((unsigned char)b[0]) ? std::string("0") + b : b;
}

std::string autoLabel(uint16_t a) {
    char b[8];
    std::snprintf(b, sizeof b, "L%04X", (unsigned)a);
    return b;
}

// The name as ASM compares it, or "" when ASM would refuse it.
std::string asmKey(const std::string& name) {
    std::string key;
    for (char c : name) {
        if (c == '$' && !key.empty()) continue;
        if (!std::isalnum((unsigned char)c)) return "";
        key += (char)std::toupper((unsigned char)c);
    }
    if (key.empty() || key.size() > 16 || std::isdigit((unsigned char)key[0])) return "";
    return isAsmReserved(key) ? "" : key;
}

class Writer {
public:
    Writer(uint16_t lo, std::span<const uint8_t> bytes, const SymbolTable& syms)
        : lo_(lo), end_((uint32_t)lo + (uint32_t)bytes.size()), bytes_(bytes), syms_(syms),
          isa_(*disassemblerFor("8080")) {
        assert(end_ <= 0x10000);
    }

    AsmSource run(const std::vector<uint16_t>& entries) {
        trace(entries);
        findCallers();
        layOut();
        collectTargets(entries);
        nameAddresses();
        write();
        return std::move(out_);
    }

private:
    bool inRange(uint32_t a) const { return a >= lo_ && a < end_; }
    uint8_t at(uint32_t a) const { return inRange(a) ? bytes_[a - lo_] : 0; }
    Insn decode(uint32_t a) const {
        return isa_.at((uint16_t)a, [this](uint16_t x) { return at(x); });
    }

    // The address an instruction sends the processor to, when the instruction holds it.
    static uint16_t target(uint8_t op, const Insn& in) {
        return flowOf(op) == Flow::Restart ? (uint16_t)(op & 0x38) : in.operand;
    }

    // starts_ gets the first byte of each instruction that a path from an entry reaches.
    void trace(const std::vector<uint16_t>& entries) {
        std::vector<uint32_t> todo(entries.begin(), entries.end());
        while (!todo.empty()) {
            uint32_t a = todo.back();
            todo.pop_back();
            if (!inRange(a) || starts_.count(a)) continue;
            Insn in = decode(a);
            if (in.undocumented) {
                undocumented_.insert((uint16_t)a);
                continue;
            }
            if (a + in.len > end_) continue;   // the range cuts it: those bytes stay DBs
            starts_[a] = in;

            uint8_t op = at(a);
            Flow f = flowOf(op);
            if (f == Flow::Jump || f == Flow::Branch || f == Flow::Call || f == Flow::Restart)
                todo.push_back(target(op, in));
            if (f == Flow::Call || f == Flow::Restart) calls_[target(op, in)].push_back((uint16_t)a);
            if (f != Flow::Jump && f != Flow::Return && f != Flow::Computed && f != Flow::Halt)
                todo.push_back(a + in.len);
            if (f == Flow::Halt) hlt_.insert((uint16_t)a);
            if (f == Flow::Computed) pchl_[(uint16_t)a];
        }
        out_.hlt.assign(hlt_.begin(), hlt_.end());
        out_.undocumented.assign(undocumented_.begin(), undocumented_.end());
    }

    // For each subroutine, walk its own body (jumps, but not into the calls it makes) and
    // give its callers to each PCHL found there.
    void findCallers() {
        for (const auto& [entry, sites] : calls_) {
            std::set<uint32_t> seen;
            std::vector<uint32_t> todo{entry};
            while (!todo.empty()) {
                uint32_t a = todo.back();
                todo.pop_back();
                auto it = starts_.find(a);
                if (it == starts_.end() || !seen.insert(a).second) continue;
                Flow f = flowOf(at(a));
                if (f == Flow::Computed) pchl_[(uint16_t)a].insert(sites.begin(), sites.end());
                if (f == Flow::Jump || f == Flow::Branch) todo.push_back(it->second.operand);
                if (f != Flow::Jump && f != Flow::Return && f != Flow::Computed && f != Flow::Halt)
                    todo.push_back(a + it->second.len);
            }
        }
        for (const auto& [addr, sites] : pchl_)
            out_.pchl.push_back({addr, std::vector<uint16_t>(sites.begin(), sites.end())});
    }

    // Two paths can decode the same bytes in two ways. The lower address wins, so a start
    // inside an instruction already written is dropped here and can only be an EQU.
    void layOut() {
        uint32_t next = lo_;
        for (const auto& [a, in] : starts_) {
            if (a < next) continue;
            addData(next, a);
            insns_[a] = in;
            out_.codeBytes += in.len;
            next = a + in.len;
        }
        addData(next, end_);
    }
    void addData(uint32_t from, uint32_t to) {
        if (from < to) out_.data.push_back({(uint16_t)from, (uint16_t)(to - 1)});
    }

    void collectTargets(const std::vector<uint16_t>& entries) {
        targets_.insert(entries.begin(), entries.end());
        for (const auto& [a, in] : insns_) {
            uint8_t op = at(a);
            Flow f = flowOf(op);
            if (f == Flow::Jump || f == Flow::Branch || f == Flow::Call || isDirect(op))
                targets_.insert(in.operand);
            else if (f == Flow::Restart && inRange(target(op, in)))
                targets_.insert(target(op, in));   // RST n is a digit: no name needed outside
        }
    }

    // names_[a] holds every name for an address, the one that operands use first.
    void nameAddresses() {
        // A true label first, then a .SYM name, then a constant. The order in each is byName's.
        std::set<std::string> keys;
        for (int pass = 0; pass < 3; ++pass) {
            for (const auto& [name, s] : syms_.byName) {
                if (pass != (s.isAddr ? 0 : s.isConst ? 2 : 1) || s.value > 0xFFFF) continue;
                uint16_t a = (uint16_t)s.value;
                bool wanted;
                if (inRange(a)) wanted = !s.isConst;   // a constant is not a place in the program
                else wanted = targets_.count(a) && !names_.count(a);
                if (!wanted) continue;

                std::string key = asmKey(name);
                bool looksAuto = key.size() == 5 && key[0] == 'L' &&
                                 std::all_of(key.begin() + 1, key.end(), [](char c) {
                                     return std::isxdigit((unsigned char)c) != 0;
                                 });
                if (key.empty() || (looksAuto && key != autoLabel(a)) || !keys.insert(key).second) {
                    out_.unusedNames.push_back(name);
                    continue;
                }
                // A .SYM file does not tell a label from a constant. A name that nothing
                // refers to is therefore an EQU, which is true of both.
                if (inRange(a) && !s.isAddr && !targets_.count(a)) equs_.push_back({name, a});
                else names_[a].push_back(name);
            }
        }
        for (uint16_t a : targets_)
            if (!names_.count(a)) names_[a].push_back(autoLabel(a));

        // An address that starts no line cannot have a label: outside the range, or inside an
        // instruction.
        for (const auto& [a, names] : names_) {
            if (inRange(a) && !insideInsn(a)) continue;
            for (const auto& n : names) equs_.push_back({n, a});
        }
        std::stable_sort(equs_.begin(), equs_.end(),
                         [](const auto& x, const auto& y) { return x.second < y.second; });
    }
    bool insideInsn(uint32_t a) const {
        auto it = insns_.upper_bound(a);
        if (it == insns_.begin()) return false;
        --it;
        return a > it->first && a < it->first + it->second.len;
    }

    void line(const std::string& s) { out_.text += s + "\r\n"; }

    void write() {
        char b[96];
        std::snprintf(b, sizeof b, "; %04X-%04X from memory, written by altairsim", (unsigned)lo_,
                      (unsigned)(end_ - 1));
        line(b);
        line("; An LXI operand is always a number here, but it can be an address.");
        line("; Before you change the ORG, look at each LXI.");
        line("\tORG\t" + number(lo_, 4));
        for (const auto& [name, v] : equs_) line(name + "\tEQU\t" + number(v, 4));

        size_t run = 0;   // the next entry in out_.data
        for (uint32_t a = lo_; a < end_;) {
            auto it = insns_.find(a);
            if (it != insns_.end()) {
                line(label(a) + "\t" + instruction(a, it->second));
                a += it->second.len;
                continue;
            }
            uint32_t to = (uint32_t)out_.data[run++].second + 1;
            std::snprintf(b, sizeof b, "; Not reached as code: %04X-%04X", (unsigned)a,
                          (unsigned)(to - 1));
            line(b);
            while (a < to) {
                auto n = names_.upper_bound((uint16_t)a);   // a label must start its line
                uint32_t stop = n == names_.end() ? to : std::min<uint32_t>(to, n->first);
                a = dataLine(a, stop);
            }
        }
        line("\tEND");
    }

    // The label for the line at `a`, or "". Any more names for `a` are written first.
    std::string label(uint32_t a) {
        auto it = names_.find((uint16_t)a);
        if (it == names_.end()) return "";
        const auto& names = it->second;
        for (size_t i = 0; i + 1 < names.size(); ++i) line(names[i] + ":\tDS\t0");
        return names.back() + ":";
    }

    // The decoder's own text, with the operand spelled the way ASM reads it.
    std::string instruction(uint32_t a, const Insn& in) const {
        std::string t = in.text;
        uint8_t op = at(a);
        if (in.len == 2) {
            t.replace(t.size() - 2, 2, number(at(a + 1), 2));
        } else if (in.len == 3) {
            Flow f = flowOf(op);
            bool isAddress = f == Flow::Jump || f == Flow::Branch || f == Flow::Call || isDirect(op);
            t.replace(t.size() - 4, 4,
                      isAddress ? names_.at(in.operand).front() : number(in.operand, 4));
        }
        size_t sp = t.find(' ');
        if (sp != std::string::npos) t[sp] = '\t';
        return t;
    }

    // Printable bytes from `a`, short of `stop`. A quote would have to be doubled, so it is hex.
    uint32_t textRun(uint32_t a, uint32_t stop) const {
        uint32_t n = 0;
        while (a + n < stop && at(a + n) >= 0x20 && at(a + n) < 0x7F && at(a + n) != '\'') ++n;
        return n;
    }

    // One DB: a string when there are four characters or more, else up to eight bytes.
    uint32_t dataLine(uint32_t a, uint32_t stop) {
        constexpr uint32_t kText = 4, kWidest = 40, kBytes = 8;
        std::string s = label(a) + "\tDB\t";
        if (uint32_t n = std::min(textRun(a, stop), kWidest); n >= kText) {
            s += '\'';
            for (uint32_t i = 0; i < n; ++i) s += (char)at(a + i);
            line(s + "'");
            return a + n;
        }
        for (uint32_t i = 0; i < kBytes && a < stop; ++i, ++a) {
            if (i && textRun(a, stop) >= kText) break;
            if (i) s += ',';
            s += number(at(a), 2);
        }
        line(s);
        return a;
    }

    const uint32_t lo_, end_;
    std::span<const uint8_t> bytes_;
    const SymbolTable& syms_;
    const Disassembler& isa_;
    AsmSource out_;

    std::map<uint32_t, Insn> starts_;   // every instruction the trace reached
    std::map<uint32_t, Insn> insns_;    // the ones that are written: no two overlap
    std::map<uint16_t, std::vector<uint16_t>> calls_;   // subroutine -> its CALLs
    std::map<uint16_t, std::set<uint16_t>> pchl_;
    std::set<uint16_t> hlt_, undocumented_, targets_;
    std::map<uint16_t, std::vector<std::string>> names_;
    std::vector<std::pair<std::string, uint16_t>> equs_;
};

} // namespace

bool isAsmReserved(const std::string& word) { return kReserved.count(word) != 0; }

AsmSource writeAsmSource(uint16_t lo, std::span<const uint8_t> bytes,
                         const std::vector<uint16_t>& entries, const SymbolTable& syms) {
    return Writer(lo, bytes, syms).run(entries);
}

} // namespace altair
