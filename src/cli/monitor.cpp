#include "cli/monitor.h"

#include "cli/commands.h"
#include "cli/lineedit.h"
#include "cli/tape_counter_line.h"

#include "boards/s100-memory.h"
#include "boards/registry.h"
#include "config/toml.h"
#include "core/asmsource.h"
#include "core/crc32.h"
#include "core/debug.h"
#include "core/debuglog.h"
#include "core/hex.h"
#include "core/machines.h"
#include "core/paths.h"
#include "core/roms.h"
#include "core/symbols.h"
#include "core/version.h"
#include "host/console.h"
#include "host/cardimg.h"  // createCardImage -- MOUNT ... CREATE authors a blank card (img + .geo)
#include "host/diskfaults.h"  // FAULT -- the bad sectors of a mounted disk (#966)
#include "host/display.h"
#include "host/endpoint.h"
#include "host/imd.h"    // convertImdToRaw -- MOUNT foo.imd converts to a raw sibling .dsk
#include "host/joystick.h"  // SHOW JOYSTICKS -- the host game controllers
#include "host/media.h"  // writeHostFile -- MOUNT ... CREATE makes an empty file
#include "host/mirror_stream.h" // MirrorStream -- CONNECT prints the name of its sink
#include "host/pty_stream.h"    // PtyStream -- CONNECT prints the name of its link
#include "host/terminal/stream.h"  // [terminal] transforms + the banner's console label
#include "isa/isa.h"
#include "platform/serial.h"  // listSerialPorts -- SHOW SERIAL

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

// SHOW VERSION probes the compiled-in video drivers to say whether this build can open a
// window (see showVersion). SDL3::SDL3 is linked PUBLIC to altair_core when SDL is enabled.
#ifdef ALTAIRSIM_ENABLE_SDL
#include <SDL3/SDL.h>
#endif

namespace altair {

// ---------------------------------------------------------------------------
// Lexing
// ---------------------------------------------------------------------------

// THE IDLE JUDGEMENT (monitor.h). Pure, so it can be tested -- and it needed to be.
//
// It ran nothing (a slice that retired no instructions is a stopped machine, not an idle
// one), it SAID nothing, it RECEIVED nothing, and it kept coming back to an empty line.
//
// `received` is the one that matters and the one that was wrong: a guest taking XMODEM down
// a wire prints nothing for a whole 128-byte block and polls exactly as a prompt does, so
// the ONLY thing that tells the two apart is that one of them IS GETTING BYTES.
bool guestIsWaiting(const SliceWork& w, uint64_t ratio) {
    if (w.steps == 0) return false;   // stopped, not waiting
    if (w.wrote != 0) return false;   // it had something to say
    if (w.received != 0) return false;  // IT IS RECEIVING. Whatever this is, it is not a prompt.
    return w.hungry * ratio >= w.steps;
}

bool unitHoldsDevice(const std::string& state, const std::string& device) {
    const std::string want = "serial:" + device;
    for (size_t at = state.find(want); at != std::string::npos; at = state.find(want, at + 1)) {
        bool startsHalf = at == 0 || state[at - 1] == '|';
        size_t end      = at + want.size();
        bool endsName   = end == state.size() || state[end] == '?' || state[end] == '|';
        if (startsHalf && endsName) return true;
    }
    return false;
}

std::string pacingRow(bool free) {
    if (free) return "free -- emulated seconds pass as fast as the host allows";
    return "paced -- emulated seconds keep step with real ones";
}

// WHAT THE MACHINE'S SERIAL LINES ARE WIRED TO -- what the run loop asks of them
// (runMachine has the reasoning).
namespace {
struct LineWiring {
    bool        anyConsole = false;  // a line holds the host keyboard
    std::string remoteLabel;  // scheme of the first live console-CAPABLE non-console line
};

LineWiring lineWiring(const Machine& m) {
    LineWiring w;
    for (const auto& b : m.boards())
        for (const auto& u : b->units()) {
            if (u.kind != UnitKind::Serial) continue;
            if (endpointIsConsole(u.state)) w.anyConsole = true;
            else if (u.state != "null") {  // socket:/serial:/terminal -- a live wire
                // Only a line the GUEST talks over can be "the console" the banner names.
                // The front panel's graphical bridge is a live socket wire too, yet the
                // guest never does I/O on it -- naming it read "(console on socket)" for
                // a machine whose console was on a terminal window (#295).
                if (u.consoleCapable && w.remoteLabel.empty())
                    w.remoteLabel = u.state.substr(0, u.state.find_first_of(":?"));
            }
        }
    return w;
}
} // namespace

bool mayNap(bool idle, bool stdioConsole, bool tty, bool paced) {
    if (paced) return false;  // the throttle is this run's sleep, and it keeps the time (#606)
    if (stdioConsole && !tty) return false;  // a piped console is a script: never idle
    return idle;
}

bool AchievedHzMeter::sample(CpuCard* card, uint64_t t, clk::time_point now) {
    const double real = std::chrono::duration<double>(now - w_).count();
    if (real < kWindow) return false;
    if (card) card->reportAchievedHz((long long)((double)(t - t_) / real));
    start(t, now);
    return true;
}

void AchievedHzMeter::finish(CpuCard* card, uint64_t t, clk::time_point now) {
    const double real = std::chrono::duration<double>(now - w_).count();
    if (card && real >= kFloor) card->reportAchievedHz((long long)((double)(t - t_) / real));
}

double CrystalPacer::sleepFor(uint64_t t, long long hz, clk::time_point now) {
    if (hz != hz_) {
        start(t, hz, now);
        return 0;
    }
    if (hz <= 0) return 0;
    const double want = (double)(t - t_) / (double)hz;
    const double got  = std::chrono::duration<double>(now - w_).count();
    return want > got ? want - got : 0;
}

// SET MACHINE's table: the settings that belong to the machine as a whole rather than to
// any board in it. Today that is only the name -- what SHOW MACHINE prints, the video
// window's title, and what CONFIG SAVE saves as `[machine] name`. Before this it was set only by the
// loader, so a machine built at the prompt always saved as whatever it was built from
// (`none`, `default`). Property rows rather than a hand-rolled check, so SET, its errors
// and tab completion come out of the same generic path CONSOLE and DISPLAY use.
static std::vector<Property> machineProperties(Machine& m) {
    Property n;
    n.name = "name";
    n.help = "The machine's name -- what SHOW MACHINE prints and CONFIG SAVE saves";
    n.kind = Kind::Str;
    n.get  = [&m] { return Value::ofStr(m.name); };
    n.set  = [&m](const Value& v, std::string& err) {
        if (v.s().empty()) {
            err = "machine: name cannot be empty";
            return false;
        }
        // CONFIG SAVE saves the name raw inside `"..."`, which is how the loader reads a
        // string back -- quotes stripped from the ends, nothing unescaped. A `"` inside it
        // would close the string early, and a `#` after that is read as a comment, so
        // the file would load as a different name or not at all. Refuse it here.
        if (v.s().find('"') != std::string::npos) {
            err = "machine: a name cannot contain a double quote";
            return false;
        }
        m.name = v.s();
        return true;
    };
    return {n};
}

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> t;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
        if (i >= line.size()) break;
        if (line[i] == ';' || line[i] == '#') break;  // comment to end of line
        if (line[i] == '"') {
            std::string s;
            ++i;
            while (i < line.size() && line[i] != '"') s += line[i++];
            if (i < line.size()) ++i;
            t.push_back("\"" + s);  // keep the quote so SEARCH knows it was a string
            continue;
        }
        std::string w;
        while (i < line.size() && !std::isspace((unsigned char)line[i])) {
            // `key="a b"`: a quote right after `=` groups a value with a space in it, so
            // `SET hb0 hostdir="My Project"` is one token. The quotes are dropped -- unlike
            // a leading one, nothing downstream needs the marker. It groups only when the
            // closing quote ends the word; `name="a\"b"` stays as typed, quote and all.
            if (line[i] == '"' && !w.empty() && w.back() == '=') {
                size_t close = line.find('"', i + 1);
                if (close != std::string::npos &&
                    (close + 1 == line.size() ||
                     std::isspace((unsigned char)line[close + 1]))) {
                    w.append(line, i + 1, close - i - 1);
                    i = close + 1;
                    break;
                }
            }
            w += line[i++];
        }
        t.push_back(w);
    }
    return t;
}

// A quoted token keeps its opening `"` so SEARCH can tell a string from a byte list.
// A filename does not want that sentinel -- and a filename is the one place a quote is
// not decoration but the only way to write a path with a space in it, which the period
// artifacts ("4K BASIC Ver 3-1.tap") all have.
static std::string unquote(const std::string& s) {
    return (!s.empty() && s[0] == '"') ? s.substr(1) : s;
}

// The raw remainder of a command line, past the first `skip` whitespace-delimited
// words, with leading and trailing blanks trimmed. Used where an argument is ITSELF a
// command line -- STARTUP ADD -- and has to keep its quotes and interior spacing so the
// tokenizer sees them again on replay; rejoining tokenize()'s output with single spaces
// would lose the spacing inside a quoted path ("CP-M 2.2.dsk"). The words being skipped
// (STARTUP, ADD) are never quoted, so a plain whitespace scan finds their ends.
static std::string restOfLine(const std::string& line, int skip) {
    size_t i = 0;
    for (int n = 0; n < skip; ++n) {
        while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
        while (i < line.size() && !std::isspace((unsigned char)line[i])) ++i;
    }
    while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
    size_t end = line.size();
    while (end > i && std::isspace((unsigned char)line[end - 1])) --end;
    return line.substr(i, end - i);
}

// TYPE's quoted text, taken from the raw command line. tokenize() ends a quoted token at
// the first `"`, which is right for a path (a Windows directory may end in a backslash)
// and wrong for text that has a quote in it: `TYPE "PRINT \"HI\"\r"` stopped at `PRINT \`
// (issue #624). So TYPE reads its own argument. `arg` starts at the opening quote. A
// backslash takes the next character with it, so `\"` does not end the text and `\\`
// does not hide the quote that does. The escapes come back still encoded, for
// decodeTypeEscapes(); what follows the closing quote (a comment) is dropped.
static bool isCtrlKey(char k) { return k == '?' || (k >= '@' && k <= '_') || (k >= 'a' && k <= 'z'); }

static std::string typeQuotedText(const std::string& arg) {
    std::string s;
    for (size_t i = 1; i < arg.size() && arg[i] != '"'; ++i) {
        s += arg[i];
        if (arg[i] != '\\' || i + 1 >= arg.size()) continue;
        s += arg[++i];
        // `\^\` is Ctrl-\: its second backslash is the key, not the start of an escape.
        if (arg[i] == '^' && i + 1 < arg.size() && isCtrlKey(arg[i + 1])) s += arg[++i];
    }
    return s;
}

static int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// The escapes TYPE knows (see its HELP). \^X is the key Ctrl-X and \xHH is the byte HH,
// so a keyboard that has no way to send ^C, ^Z or ESC can still type one. An escape TYPE
// does not know keeps its backslash -- it is typed as written, never dropped.
static std::string decodeTypeEscapes(const std::string& s) {
    std::string keys;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\' || i + 1 >= s.size()) {
            keys += s[i];
            continue;
        }
        const char e = s[i + 1];
        switch (e) {
            case 'r': keys += '\r'; ++i; continue;
            case 'n': keys += '\n'; ++i; continue;
            case 't': keys += '\t'; ++i; continue;
            case '\\': keys += '\\'; ++i; continue;
            case '"': keys += '"'; ++i; continue;
            default: break;
        }
        if (e == 'x' && i + 3 < s.size() && hexDigit(s[i + 2]) >= 0 && hexDigit(s[i + 3]) >= 0) {
            keys += (char)(hexDigit(s[i + 2]) * 16 + hexDigit(s[i + 3]));
            i += 3;
            continue;
        }
        if (e == '^' && i + 2 < s.size()) {
            const char k = s[i + 2];
            if (isCtrlKey(k)) {
                keys += k == '?' ? (char)0x7F : (char)(k & 0x1F);
                i += 2;
                continue;
            }
        }
        keys += '\\';  // an unknown escape: the backslash, then the character on the next pass
    }
    return keys;
}

static std::string upper(std::string s) {
    for (auto& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}
static bool is(const std::string& tok, const char* kw) { return upper(tok) == kw; }

// Point the one global debug sink (SET CONSOLE DEBUG=<sink>). `stderr` and `stdout`
// are reserved words; anything else is a file path opened for APPEND (a transcript,
// not a truncate). A bad path leaves the prior sink in place and returns false.
// `file` is `v` rooted like any other typed path (Monitor::resolveInput), so a `~` at the
// prompt and a relative path in a script both mean what they mean everywhere else.
static bool applyDebugSink(const std::string& v, const std::string& file, std::string& err) {
    if (is(v, "STDERR")) return dbg::setSink(dbg::Sink::Stderr, "", err);
    if (is(v, "STDOUT")) return dbg::setSink(dbg::Sink::Stdout, "", err);
    return dbg::setSink(dbg::Sink::File, file, err);
}

// ---------------------------------------------------------------------------
// NUMBERS. Settled 2026-07-11 by Patrick.
//
//   ON THE WIRE -> HEX or OCTAL.   NEVER ON THE WIRE -> DECIMAL.
//
// The base is a property of the OPERAND, not of the command line. An address, a
// data byte and a port number are things the machine itself sees, they are hex
// in every listing and on every front panel, and they are hex here. A step
// count, a history depth, a dump width and a baud rate are things only the
// operator ever sees -- the 8080 never holds one -- and they are decimal.
//
// This is not two rules fighting. It is one rule, and the alternative was
// forced to break anyway: `SET sio0 baud=9600` cannot mean 38400, so a single
// global base was never actually on the table. Given that, the line is drawn
// where it means something instead of where it fell.
//
// The ONE operator choice (added later): how the WIRE class is spelled -- hex, or
// OCTAL, which is what the MITS manuals and the front panel used (split octal, a
// byte per 000..377 group). `SET CONSOLE base=octal` moves the default parse base
// and the display of the wire class, and NOTHING ELSE: the decimal class does not
// move, because octal-vs-hex was never its question. This is not the global base
// ruled out above -- that was hex-vs-decimal across both classes; this is one
// class, spelled two ways.
//
// `0x`, `$` and a trailing `h` force hex; `0o` and a trailing `q` force octal;
// `%` forces binary; `#` forces decimal. Everywhere, both directions, whatever
// the default, so nothing here is a trap you cannot type your way out of. (`0b`
// is binary too, except under a hex default, where `0B10` is a hex number.)
//
// A `K` or `M` SUFFIX IS ALWAYS BEHIND A DECIMAL NUMBER (Patrick, 2026-07-11).
// `10K` is 10,240 bytes, never 16K -- which is exactly why nobody has ever had to
// think about it. So the suffix carries its own base, and `0x10K` is a
// contradiction: it is REJECTED, not quietly resolved one way or the other.
// ---------------------------------------------------------------------------

// One parser (core/value.cpp). The monitor supplies only the DEFAULT BASE, which
// is the one thing it knows and the parser cannot: what kind of quantity this is.
static bool parseNum(const std::string& in, uint32_t& out, int base, std::string& err) {
    long long v = 0;
    if (!parseNumber(in, v, err, base)) return false;
    if (v < 0) {
        err = "negative: '" + in + "'";
        return false;
    }
    // Past 32 bits the cast below would keep only the low bits -- `EX 100000000` examined
    // 0000, past every 16-bit check a caller makes (issue #998). Refused here, once.
    if (v > 0xFFFFFFFFLL) {
        err = "too large: '" + in + "'";
        return false;
    }
    out = (uint32_t)v;
    return true;
}

// Is the operator reading and writing wire quantities in octal? One question,
// asked here so no call site below has to name the enum.
static bool octalMode() {
    return Console::instance().base() == Console::NumBase::Octal;
}

// The in-memory ScriptedStream the guest reads under --mcp, or null on a machine
// with no such line.
//
// Under --mcp there is no terminal, so the server rebinds the console serial unit to a
// ScriptedStream (mcp/server.cpp): Console::instance() is no longer wired to the guest.
// findStream() goes through whatever decorates the line (mcp/server.cpp, asScripted) to
// reach the same scripted line the send/run tools feed(). One unit holds the console (issue
// #759), and `holds` names it: a unit that the operator put on a `scripted` of its own has a
// scripted line too, and it is not the console.
static ScriptedStream* mcpScriptedConsole(Machine& m, const ConsoleHolds& holds) {
    for (const auto& b : m.boards())
        for (const auto& u : b->units()) {
            if (u.kind != UnitKind::Serial || (holds && !holds(*b, u.name))) continue;
            if (auto* ss = findStream<ScriptedStream>(b->unitStream(u.name))) return ss;
        }
    return nullptr;
}

// ---- WIRE QUANTITIES ON THE WAY OUT. One place per width honors the base. ----
//
// A byte is two hex digits or three octal (000..377); a 16-bit value is four hex
// digits or SPLIT octal -- its two bytes, hi then lo, each 000..377, one space
// between ("022 064"), the way the front-panel address lamps group and every MITS
// listing prints an address. Every address/port/byte the monitor prints goes
// through one of these, so the base is honored in exactly one place per width. In
// hex they reproduce the old %02X/%04X exactly, so hex output does not move.
//
// File-local free functions, not Monitor members: the stop-reason reporter is a
// free function too, and this way it reaches them the same as everyone else.
static int byteWidth() { return octalMode() ? 3 : 2; }  // columns fmtByte() fills

static std::string fmtByte(uint8_t v) {
    char b[8];
    std::snprintf(b, sizeof b, octalMode() ? "%03o" : "%02X", (unsigned)v);
    return b;
}

static std::string fmtWord(uint16_t v) {
    char b[16];
    if (octalMode())
        std::snprintf(b, sizeof b, "%03o %03o", (unsigned)(v >> 8), (unsigned)(v & 0xFF));
    else
        std::snprintf(b, sizeof b, "%04X", (unsigned)v);
    return b;
}

// Greedy word-wrap on spaces, for the last (prose) column of a table. A word longer than
// `width` is emitted whole rather than chopped, so an over-long token overhangs instead of
// being split mid-word. Always returns at least one line (empty input -> one empty line),
// so a caller can print line[0] on the row and lines[1..] as aligned continuations.
static std::vector<std::string> wrapText(const std::string& s, size_t width) {
    std::vector<std::string> lines;
    std::string line;
    std::istringstream words(s);
    std::string w;
    while (words >> w) {
        if (line.empty())
            line = w;
        else if (line.size() + 1 + w.size() <= width)
            line += " " + w;
        else {
            lines.push_back(std::move(line));
            line = w;
        }
    }
    lines.push_back(std::move(line));  // the tail, or "" if the input was blank
    return lines;
}

// What a property will ACCEPT, in plain terminal form -- the same facts the generated
// reference prints via gen-reference.cpp's legal(), so SHOW BOARD and ref/boards.md agree
// on a property's legal values. Empty when the kind imposes no listable set (free Int/Str),
// so the caller prints nothing rather than a bare "values:". Rendered in the property's own
// radix, matching how its default prints.
static std::string legalValues(const Property& p) {
    if (!p.values.empty()) return p.values;   // a hand-written hint (a free-form Str's grammar)
    // A bool reads true | false: the spelling SHOW's value column, `default:`, CONFIG SAVE
    // and the parser's own error all print, and the only one a TOML file allows. The parser
    // also takes on/off and yes/no, but a list of what is legal names the one form.
    if (p.kind == Kind::Bool) return "true | false";
    if (p.kind == Kind::Enum) {
        std::string o;
        for (size_t i = 0; i < p.choices.size(); ++i) {
            if (i) o += " | ";
            o += p.choices[i];
        }
        return o;
    }
    if (p.kind == Kind::Int && p.min != p.max)  // min==max means unbounded (value.h)
        return Value::ofInt(p.min).text(p.radix) + " .. " + Value::ofInt(p.max).text(p.radix);
    return "";
}

// Something the machine sees: an address, a port, a byte. HEX, or OCTAL when the
// operator has set that -- either way the WIRE base, never decimal.
bool Monitor::addr(const std::string& t, uint32_t& out, std::ostream& err) {
    std::string e;
    if (!parseNum(t, out, octalMode() ? 8 : 16, e)) {
        err << e << (octalMode()
                         ? "  (this one is OCTAL -- the machine sees it. 0x forces hex, #123 decimal.)\n"
                         : "  (this one is HEX -- the machine sees it. #123 forces decimal.)\n");
        failed_ = true;
        return false;
    }
    return true;
}

// An address, OR a loaded symbol. The symbol table is consulted FIRST, so a name that
// also spells a hex number (BEEF, FACE) resolves to the symbol -- and the same escapes
// that force a hex literal past a register name force it past a symbol (0BEEF is the
// number, $FACE is the number). Only TRUE-ADDRESS sites call this; a port and a byte
// value stay on addr(), where a symbol has no business (core/symbols.h).
bool Monitor::addrSym(const std::string& t, uint32_t& out, std::ostream& err) {
    if (m_.syms.lookup(t, out)) return true;
    return addr(t, out, err);
}

bool Monitor::addrSym16(const std::string& t, uint32_t& out, std::ostream& err) {
    if (!addrSym(t, out, err)) return false;
    if (out > 0xFFFF) {
        err << "address is 16 bits: 0000-FFFF\n";
        failed_ = true;
        return false;
    }
    return true;
}

// A byte that does not fit is an error, never cut to its low 8 bits: `FILL 0-F 1FF` that
// filled with FF would be a typo the machine quietly acted on.
bool Monitor::byteVal(const std::string& t, uint32_t& out, std::ostream& err) {
    if (!addr(t, out, err)) return false;
    if (out > 0xFF) {
        err << "byte is 8 bits: 00-FF (" << t << ")\n";
        failed_ = true;
        return false;
    }
    return true;
}

// Something only the operator sees: a count, a width, a depth. DECIMAL.
bool Monitor::count(const std::string& t, uint32_t& out, std::ostream& err) {
    std::string e;
    if (!parseNum(t, out, 10, e)) {
        err << e << "  (this one is DECIMAL -- it never reaches the machine. 0x20 forces hex.)\n";
        failed_ = true;
        return false;
    }
    return true;
}

// LO-HI, or LO/LEN (LEN bytes), or a bare address meaning one byte.
bool Monitor::range(const std::string& t, uint32_t& lo, uint32_t& hi, std::ostream& err) {
    size_t d = t.find('-');
    size_t sl = t.find('/');
    if (d != std::string::npos && d > 0) {
        // LO and HI are addresses, so a symbol names either end (DUMP START-END). A symbol
        // never contains '-' (not in the M80 charset), so this split cannot cut one in half.
        if (!addrSym(t.substr(0, d), lo, err) || !addrSym(t.substr(d + 1), hi, err)) return false;
    } else if (sl != std::string::npos) {
        uint32_t len = 0;  // = 0: addr() writes it only on success, which MSVC's flow
                           // analysis can't see (C4701). The path to line below is only
                           // reached when both calls succeeded, so it is always set.
        // LO is an address (a symbol resolves it); LEN is a length and stays on addr().
        if (!addrSym(t.substr(0, sl), lo, err) || !addr(t.substr(sl + 1), len, err)) return false;
        if (len == 0) len = 1;
        // In 64 bits, so a huge LEN cannot wrap back under FFFF before the check below.
        const uint64_t end = (uint64_t)lo + len - 1;
        hi = end > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)end;
    } else {
        if (!addrSym(t, lo, err)) return false;
        hi = lo;
    }
    if (hi < lo) {
        err << "range ends before it starts: " << t << "\n";
        failed_ = true;
        return false;
    }
    // Memory ends at FFFF. A range past it is refused, not wrapped to 0000: every caller
    // casts to 16 bits, so `FILL FFF8/10 AA` used to write 0000-0007 as well (#996).
    if (hi > 0xFFFF) {
        err << "range runs past FFFF: " << t << "\n";
        failed_ = true;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// THE TRAILING INDEX IS OPTIONAL: `ACR` IS acr0.
//
// The `0` in `acr0` is not an index. Nothing parses it; it is a character in a
// string the machine file happened to choose (`id = "acr0"`). It is there to tell
// two cassettes apart -- and when there is only ONE cassette in the machine, it
// tells nothing apart, and typing it is a tax the operator pays for a distinction
// that does not exist.
//
// So: exact match first (case-insensitively -- that is Machine::find()'s job, and
// it is an identity, not a guess). Failing that, a board is a candidate when its id
// is what you typed plus a run of DIGITS. `acr` -> acr0. `dsk` -> dsk0. `ac` -> no
// one, because this is not prefix matching: only the index may be dropped.
//
// AND IT LIVES HERE, IN THE MONITOR, NOT IN Machine::find(). This is a convenience
// for a human standing at the prompt. A machine file must say what it means -- an
// `[[board]] id = "acr"` that silently reached into the base and modified acr0
// would be a config that does something other than what it says -- and neither may
// MCP guess. Same line the project already draws for relative paths: what you TYPE
// and what a FILE says are resolved by different rules, on purpose.
// ---------------------------------------------------------------------------
Board* Monitor::board(const std::string& id, std::ostream& err) {
    if (Board* b = m_.find(id)) return b;

    std::string want = lowerAscii(id);
    std::vector<Board*> hits;
    for (const auto& b : m_.boards()) {
        std::string have = lowerAscii(b->id);
        if (have.size() <= want.size() || have.compare(0, want.size(), want) != 0) continue;
        bool allDigits = true;
        for (size_t i = want.size(); i < have.size(); i++)
            allDigits = allDigits && have[i] >= '0' && have[i] <= '9';
        if (allDigits) hits.push_back(b.get());
    }

    if (hits.size() == 1) return hits[0];

    // TWO CASSETTES IS NOT AN ERROR IN THE MACHINE -- it is an error in the
    // sentence. Say which ones, because the operator's next keystroke is one of them.
    if (hits.size() > 1) {
        err << id << ": ambiguous --";
        for (Board* b : hits) err << " " << b->id;
        err << ". Name the one you mean.\n";
        failed_ = true;
        return nullptr;
    }

    err << "no board '" << id << "'. BOARDS shows what is in the machine.\n";
    failed_ = true;
    return nullptr;
}

// Resolve `id:unit` to a board and a NAMED unit, and check the unit is the kind
// the command can actually act on.
//
// The kind check is the whole reason units are named. `MOUNT dj:tty disk.dsk` is a
// mistake with a cause, and this can say what the cause was; under the old integer
// scheme `MOUNT dj:4` could only fail, because nothing distinguished 4-the-drive
// from 4-the-serial-port.
bool Monitor::subunit(const std::string& spec, Board*& b, UnitDef& u, UnitUse use,
                      std::ostream& err) {
    size_t c = spec.find(':');

    // ---- A LONE UNIT NEEDS NO NAMING: `MOUNT acr x.tap` is acr0:tape. ----
    //
    // The 88-ACR has exactly one thing you can put a tape in, and it is called
    // `tape`. Naming it adds no information -- and the ONLY reason units are named
    // is to carry information (core/board.h: "a unit is a NAME, not an index").
    //
    // Filtered BY THE KIND THE VERB CAN ACT ON, which is what `use` already is. So a
    // 2SIO is unambiguous to nobody (`a` and `b` are both serial) but an 88-SIO is
    // (one `tty`), and a memory card with one ROM socket is unambiguous to MOUNT
    // even though it is a card with a lot else going on.
    //
    // SET IS NOT AFFECTED, and that is deliberate: it decides board-property vs
    // unit-property by the colon BEFORE it gets here (`SET acr0 x=y` is the board's
    // property and must never quietly become the tape's), so it only ever reaches
    // this function with a colon already in hand.
    if (c == std::string::npos) {
        b = board(spec, err);
        if (!b) return false;

        std::vector<UnitDef> fit;
        for (const auto& x : b->units()) {
            bool ok = use == UnitUse::Any ||
                      (use == UnitUse::Mount && isMountable(x.kind)) ||
                      (use == UnitUse::Connect && x.kind == UnitKind::Serial);
            if (ok) fit.push_back(x);
        }

        if (fit.size() == 1) {
            u = fit[0];
            return true;
        }

        const char* verb = use == UnitUse::Connect ? "connect to" : "mount into";
        if (fit.empty()) {
            err << b->id << " (" << b->type() << ") has nothing you can " << verb << ".";
            auto all = b->units();
            if (!all.empty()) {
                err << " Its units are:";
                for (const auto& x : all) err << " " << x.name << " (" << unitKindName(x.kind) << ")";
            }
            err << "\n";
        } else {
            err << b->id << " has " << fit.size() << " units you could " << verb << ":";
            for (const auto& x : fit) err << " " << x.name;
            err << ". Name one -- " << b->id << ":" << fit[0].name << "\n";
        }
        failed_ = true;
        return false;
    }

    b = board(spec.substr(0, c), err);
    if (!b) return false;

    std::string name = spec.substr(c + 1);
    if (!b->findUnit(name, u)) {
        auto all = b->units();
        err << b->id << " has no unit '" << name << "'.";
        if (all.empty()) {
            err << " This board has no units at all.\n";
        } else {
            err << " It has:";
            for (const auto& x : all) err << " " << x.name;
            err << "\n";
        }
        failed_ = true;
        return false;
    }

    if (use == UnitUse::Mount && !isMountable(u.kind)) {
        err << b->id << ":" << u.name << " is a " << unitKindName(u.kind)
            << " unit -- there is nothing to mount into it. Use CONNECT.\n";
        failed_ = true;
        return false;
    }
    if (use == UnitUse::Connect && u.kind != UnitKind::Serial) {
        err << b->id << ":" << u.name << " is a " << unitKindName(u.kind)
            << " unit, not a serial port. Use MOUNT.\n";
        failed_ = true;
        return false;
    }
    // UnitUse::Any asks nothing. `SET acr0:tape mode=record` is a property of a
    // recorder, and what KIND the unit is has no bearing on whether it has settings.
    return true;
}

// ---------------------------------------------------------------------------
// A VERB A CARD BROUGHT WITH IT (DESIGN.md 5.4).
//
// REACHED ONLY WHEN THE BUILT-IN TABLE HAS ALREADY SAID NO. That ordering is the
// whole safety property: the static menu is resolved first, in its own priority
// order, by code that has never heard of boards -- so plugging in a card cannot
// shorten, shadow or destabilize a single built-in abbreviation. `RE` is RESET in
// every machine ever booted, and `REW` reaches the cassette only because nothing
// built-in begins with those three letters.
//
// The price of that ordering is that a card can declare a verb no one can reach.
// We do not pay it here -- BOARDS ADD refuses such a card, where the message can
// still be about the CARD instead of about a word the user typed.
// ---------------------------------------------------------------------------
// Deduped by NAME and returned BY VALUE -- see the header for the crash that taught
// me the difference.
std::vector<std::pair<std::string, CommandDef>> Monitor::boardVerbs() const {
    std::vector<std::pair<std::string, CommandDef>> v;
    for (const auto& b : m_.boards())
        for (const CommandDef& d : b->commands()) {
            bool seen = false;
            for (auto& x : v) seen = seen || std::string(x.second.name) == d.name;
            if (!seen) v.emplace_back(b->type(), d);
        }
    return v;
}

// ---------------------------------------------------------------------------
// Tab completion (DESIGN.md 10.4). A pure read over the same reflection SET uses --
// see the header. The word under the cursor is the run of non-space bytes ending there;
// the tokens before it decide what its candidates are. Nothing here reports or mutates.
// ---------------------------------------------------------------------------
Completions Monitor::complete(const std::string& line) {
    Completions comp;

    // The fragment under the cursor: back up to the last space (or the line start).
    size_t wordStart = line.size();
    while (wordStart > 0 && !std::isspace((unsigned char)line[wordStart - 1])) --wordStart;
    std::string frag = line.substr(wordStart);
    comp.replaceFrom = wordStart;

    std::vector<std::string> toks = tokenize(line);
    bool atNewWord = line.empty() || std::isspace((unsigned char)line.back());
    size_t wordIdx = atNewWord ? toks.size() : (toks.empty() ? 0 : toks.size() - 1);

    const std::string U = upper(frag);
    auto keep = [&](const std::string& cand) {
        if (upper(cand).compare(0, U.size(), U) == 0) comp.matches.push_back(cand);
    };

    // ---- word 0: a command name (built-ins, then the verbs cards bring) ----
    if (wordIdx == 0) {
        for (const CommandDef& c : commands()) keep(c.name);
        for (const auto& bv : boardVerbs())    keep(bv.second.name);
        std::sort(comp.matches.begin(), comp.matches.end());
        comp.matches.erase(std::unique(comp.matches.begin(), comp.matches.end()),
                           comp.matches.end());
        comp.suffix = " ";
        return comp;
    }

    // Past word 0 is command-specific. Resolve the verb the way the dispatcher does --
    // a built-in (prefixes and all), or one a board brought (boardVerbs). An unknown
    // word matches nothing, so Tab stays inert there.
    std::string verbFrag = toks.empty() ? "" : upper(toks[0]);
    const CommandDef* cmd = toks.empty() ? nullptr : resolveCommand(toks[0]);
    std::string name = cmd ? cmd->name : "";
    bool boardVerb = false;
    if (!cmd)
        for (const auto& v : boardVerbs())
            if (std::string(v.second.name).compare(0, verbFrag.size(), verbFrag) == 0) {
                boardVerb = true;
                break;
            }

    // board() reports errors and trips failed_, which completion must never do. This is
    // its prefix scan with the reporting removed -- a unique hit or nothing.
    auto resolveQuiet = [&](const std::string& id) -> Board* {
        if (Board* b = m_.find(id)) return b;
        std::string want = lowerAscii(id);
        Board* hit = nullptr;
        int n = 0;
        for (const auto& b : m_.boards()) {
            std::string have = lowerAscii(b->id);
            if (have.size() <= want.size() || have.compare(0, want.size(), want) != 0) continue;
            bool allDigits = true;
            for (size_t i = want.size(); i < have.size(); i++)
                allDigits = allDigits && have[i] >= '0' && have[i] <= '9';
            if (allDigits) { hit = b.get(); ++n; }
        }
        return n == 1 ? hit : nullptr;
    };

    // A board-id / id:unit fragment -- the shape every target-taking command reads
    // (SET, MOUNT, CONNECT, a board verb...). With no colon it offers board ids (and,
    // for SET, the pseudo-targets); past a colon it offers that board's unit NAMES,
    // filtered to the kind the verb can act on, exactly as subunit() filters them.
    auto completeTarget = [&](const std::string& f, UnitUse use, bool wantPseudo,
                              bool bareIdComplete) {
        auto fits = [&](UnitKind k) {
            return use == UnitUse::Any || (use == UnitUse::Mount && isMountable(k)) ||
                   (use == UnitUse::Connect && k == UnitKind::Serial);
        };
        size_t c = f.find(':');
        if (c == std::string::npos) {
            for (const auto& b : m_.boards()) keep(b->id);
            if (wantPseudo)
                for (const char* kw : {"CONSOLE", "DISPLAY", "TERMINAL", "MACHINE", "REG", "BUS"})
                    keep(kw);
            // What comes after the board-id half depends on the board. For a target that
            // names a UNIT (MOUNT, CONNECT, a board verb), a bare id is finished only when
            // the board has exactly one unit of the right kind -- the lone-unit rule
            // subunit() applies. With more than one a `:unit` must follow, so end the
            // unique match on `:` and let a second Tab complete the unit; with one (or, for
            // SET, where a bare id targets the board itself) end on a space.
            comp.suffix = " ";
            if (!bareIdComplete && comp.matches.size() == 1) {
                if (Board* b = m_.find(comp.matches[0])) {
                    int n = 0;
                    for (const auto& u : b->units())
                        if (fits(u.kind)) ++n;
                    if (n > 1) comp.suffix = ":";
                }
            }
            return;
        }
        Board* b = resolveQuiet(f.substr(0, c));
        if (!b) return;  // an unresolved id has no units to offer
        const std::string unitFrag = upper(f.substr(c + 1));
        comp.replaceFrom = wordStart + c + 1;
        for (const auto& u : b->units()) {
            if (fits(u.kind) && upper(u.name).compare(0, unitFrag.size(), unitFrag) == 0)
                comp.matches.push_back(u.name);
        }
        comp.suffix = " ";
    };

    // A property KEY (suffix '=' so the value types straight on), or -- past '=' -- that
    // property's legal enum values. A board's own props and a unit's props both flow
    // through here, so the two SET targets stay one copy of the grammar.
    auto completeProps = [&](const std::vector<Property>& props) {
        size_t eq = frag.find('=');
        if (eq == std::string::npos) {  // the KEY
            for (const Property& p : props) keep(p.name);
            comp.suffix = "=";
            return;
        }
        // the VALUE -- only the run after `=` is replaced, and only enum props offer one.
        const std::string Ukey = upper(frag.substr(0, eq));
        const std::string Uval = upper(frag.substr(eq + 1));
        comp.replaceFrom = wordStart + eq + 1;
        for (const Property& p : props) {
            bool match = Ukey == upper(p.name);
            for (const std::string& a : p.aliases) match = match || Ukey == upper(a);
            if (!match) continue;
            for (const std::string& ch : p.choices)
                if (upper(ch).compare(0, Uval.size(), Uval) == 0) comp.matches.push_back(ch);
            break;
        }
        comp.suffix = " ";
    };

    // ---- SET: the target (word 1), then a property key/value (word 2) ----
    if (name == "SET") {
        if (wordIdx == 1) {
            completeTarget(frag, UnitUse::Any, /*wantPseudo=*/true, /*bareIdComplete=*/true);
            // Debug channels are SET targets too. A board channel already appears as
            // its board id; a library channel (`6850`, `socket`) is no board, so it
            // is only offered here. Dedup keeps the board-id/channel overlap to one.
            if (frag.find(':') == std::string::npos) {
                for (dbg::Channel* c : dbg::channels()) keep(c->name());
                std::sort(comp.matches.begin(), comp.matches.end());
                comp.matches.erase(std::unique(comp.matches.begin(), comp.matches.end()),
                                   comp.matches.end());
            }
            return comp;
        }
        if (wordIdx == 2) {
            const std::string& target = toks[1];
            const size_t eq = frag.find('=');
            const bool consoleTarget = is(target, "CONSOLE");
            // A channel target is a board's (by id) or a library's -- never a unit's,
            // so a colon rules it out.
            dbg::Channel* dc = (!consoleTarget && target.find(':') == std::string::npos)
                                   ? dbg::find(target)
                                   : nullptr;

            // VALUE side of a facility key. These are NOT Property rows, so they are
            // completed here and we return before the Property path runs.
            if (eq != std::string::npos) {
                const std::string Ukey = upper(frag.substr(0, eq));
                if (consoleTarget && Ukey == "DEBUG") {  // the global sink
                    comp.replaceFrom = wordStart + eq + 1;
                    const std::string Uval = upper(frag.substr(eq + 1));
                    for (const char* s : {"stderr", "stdout"})
                        if (upper(s).compare(0, Uval.size(), Uval) == 0) comp.matches.push_back(s);
                    comp.suffix = " ";
                    return comp;
                }
                if (dc && (Ukey == "DEBUG" || Ukey == "NODEBUG")) {  // the channel's flags
                    // The value is a comma-separated flag list; complete only the run
                    // after the last comma, so `DEBUG=sector,se<Tab>` offers seek.
                    const std::string val = frag.substr(eq + 1);
                    const size_t comma = val.rfind(',');
                    const size_t runAt = comma == std::string::npos ? 0 : comma + 1;
                    const std::string Uval = upper(val.substr(runAt));
                    comp.replaceFrom = wordStart + eq + 1 + runAt;
                    std::vector<std::string> opts = dc->flags();
                    opts.push_back("all");
                    opts.push_back("none");
                    for (const std::string& o : opts)
                        if (upper(o).compare(0, Uval.size(), Uval) == 0) comp.matches.push_back(o);
                    comp.suffix = " ";
                    return comp;
                }
            }

            std::vector<Property> props;
            if (consoleTarget) {
                props = Console::instance().properties();
            } else if (is(target, "DISPLAY")) {
                props = Display::properties();
            } else if (is(target, "TERMINAL")) {
                props = TerminalStream::properties();
            } else if (is(target, "MACHINE")) {
                props = machineProperties(m_);
            } else {
                size_t c = target.find(':');
                if (c == std::string::npos) {
                    if (Board* b = resolveQuiet(target)) props = b->properties();
                } else if (Board* b = resolveQuiet(target.substr(0, c))) {
                    // A unit target: its properties are the unit's, not the board's
                    // (DESIGN.md 7.2) -- resolved the way the SET executor resolves it.
                    UnitDef u;
                    if (b->findUnit(target.substr(c + 1), u)) props = b->unitProperties(u.name);
                }
            }
            completeProps(props);

            // The facility's KEYS ride alongside the Property keys (they are not Property
            // rows): DEBUG on the console is the sink; DEBUG/NODEBUG on a channel are its
            // flags. Only on the key side -- the value side returned above.
            if (eq == std::string::npos) {
                if (consoleTarget) keep("DEBUG");
                if (dc) {
                    keep("DEBUG");
                    keep("NODEBUG");
                }
            }
            return comp;
        }
        return comp;
    }

    // ---- the other target-taking commands: word 1 is a board id or id:unit ----
    if (wordIdx == 1) {
        if (name == "MOUNT" || name == "UNMOUNT" || name == "FAULT") {
            completeTarget(frag, UnitUse::Mount, /*wantPseudo=*/false, /*bareIdComplete=*/false);
        } else if (name == "CONNECT" || name == "DISCONNECT") {
            completeTarget(frag, UnitUse::Connect, /*wantPseudo=*/false, /*bareIdComplete=*/false);
        } else if (name == "SHOW") {
            // SHOW <id> inspects a board, but its argument is just as often a keyword
            // (SHOW BUS, SHOW MOUNTS, ...). Offer both: the board ids and the canonical
            // sub-command words the SHOW handler dispatches on. Past a colon it is
            // SHOW <id>:<unit>, so offer that board's unit names.
            if (frag.find(':') != std::string::npos) {
                completeTarget(frag, UnitUse::Any, /*wantPseudo=*/false, /*bareIdComplete=*/true);
                return comp;
            }
            for (const auto& b : m_.boards()) keep(b->id);
            for (const char* kw : {"BOARD", "BOARDS", "BUS", "CLOCK", "CONSOLE", "DEBUG", "DISPLAY",
                                   "JOYSTICKS", "MACHINE", "MACHINES", "MOUNTS", "PATHS",
                                   "ROMS", "SERIAL", "SYMBOLS", "TERMINAL", "VERSION"})
                keep(kw);
            comp.suffix = " ";
        } else if (name == "NOBREAK") {
            // NOBREAK takes a bare board id -- no unit, so no colon step.
            for (const auto& b : m_.boards()) keep(b->id);
            comp.suffix = " ";
        } else if (name == "BOARDS") {
            for (const char* kw : {"LIST", "ADD", "REMOVE"}) keep(kw);
            comp.suffix = " ";
        } else if (boardVerb) {
            // A verb a card brought (REWIND, ...). The verb cannot say which unit kind
            // it acts on, so offer them all -- boardCommand() checks the kind itself.
            completeTarget(frag, UnitUse::Any, /*wantPseudo=*/false, /*bareIdComplete=*/false);
        }
        return comp;
    }

    // ---- BOARDS ADD <type> (word 2) -- the registry's type names, like SHOW BOARDS ----
    // The selector is resolved by prefix, same as the dispatcher, so `BOARDS A <TAB>`
    // and `BOARDS REM <TAB>` complete the same as the spelled-out words.
    std::string boardsSel = (name == "BOARDS" && toks.size() > 1)
                          ? resolveKeyword(toks[1], {"LIST", "ADD", "REMOVE", "TYPES", "TYPE"})
                          : "";
    if (name == "BOARDS" && wordIdx == 2 && boardsSel == "ADD") {
        for (const BoardType& t : boardTypes()) keep(t.name);
        comp.suffix = " ";
        return comp;
    }

    // ---- BOARDS REMOVE <id> (word 2) ----
    if (name == "BOARDS" && wordIdx == 2 && boardsSel == "REMOVE") {
        for (const auto& b : m_.boards()) keep(b->id);
        comp.suffix = " ";
        return comp;
    }

    return comp;
}

bool Monitor::boardCommand(const std::vector<std::string>& a, std::ostream& out) {
    std::string w = upper(a[0]);

    // Which verbs start with what was typed? Two 88-ACRs both declare REWIND: that is
    // ONE verb on two cards, not an ambiguity -- boardVerbs() has already folded them
    // together. What WOULD be ambiguous is two DIFFERENT verb names sharing a prefix.
    std::vector<CommandDef> hits;
    for (auto& v : boardVerbs())
        if (std::string(v.second.name).compare(0, w.size(), w) == 0) hits.push_back(v.second);

    if (hits.empty()) return false;  // nobody answers to it -- and that is the truth
    if (hits.size() > 1) {
        out << upper(a[0]) << ": ambiguous --";
        for (const CommandDef& h : hits) out << " " << h.name;
        out << "\n";
        failed_ = true;
        return true;
    }

    const CommandDef* def = &hits[0];

    // WHICH CARD? The verb cannot say. Two cassettes both answer to REWIND, and the
    // tape that gets rewound is the one you name -- so a board verb's first argument
    // is `<id>` or `<id>:<unit>`, read exactly as MOUNT and CONNECT read it. The
    // convention is enforced here, once, so no board has to reimplement it.
    if (a.size() < 2) {
        out << "usage: " << def->usage << "\n";
        failed_ = true;
        return true;
    }
    std::string spec = a[1];
    std::string id   = spec.substr(0, spec.find(':'));

    Board* b = board(id, out);
    if (!b) return true;  // board() has already said so

    // The card exists -- but is it one of the cards that brought this verb? `REWIND
    // mem0:tape` is a mistake with a cause, and the cause is worth saying.
    bool declared = false;
    for (const CommandDef& d : b->commands()) declared = declared || std::string(d.name) == def->name;
    if (!declared) {
        out << b->id << " (" << b->type() << ") has no " << def->name
            << ". That verb is here because some OTHER board in the machine brought it.\n";
        failed_ = true;
        return true;
    }

    // EXTRACT is the one board verb with a path, and a typed `~` in it is ours to expand.
    std::vector<std::string> args = a;
    if (args.size() > 2 && is(def->name, "EXTRACT")) {
        args[2] = unquote(args[2]);
        if (fileDepth_ == 0) args[2] = expandUser(args[2]);
    }

    std::string err;
    if (!b->runCommand(def->name, args, out, err)) {
        out << b->id << ": " << err << "\n";
        failed_ = true;
    }
    return true;
}

void Monitor::flush(std::ostream& out) {
    for (const auto& s : m_.bus.drain()) out << s << "\n";
    m_.bus.clearLog();
    for (const auto& s : m_.drainBoardLog()) out << s << "\n";
}

// ---------------------------------------------------------------------------
// SHOW
// ---------------------------------------------------------------------------

// EVERY SHOW TABLE SIZES ITS COLUMNS FROM WHAT IS IN THEM (#920). A fixed `%-16s` lets a
// longer entry push the next column along, and then the next column's text reads as part
// of this one: `hostdir_root  /Users/... (read-only)` looked like a fact about the folder.
// A column is as wide as its widest entry, never narrower than the width it always had,
// so a table of short entries prints exactly as before.
static std::string padRight(const std::string& s, size_t w) {
    return s.size() < w ? s + std::string(w - s.size(), ' ') : s;
}

// THE LINE UNDER A HEADER: one run of dashes per column, one space between runs, so the
// header reads apart from the rows below it. The last column holds free text of any
// length; its run stops at kRuleCap so one long entry does not draw a long line.
constexpr size_t kRuleCap = 32;
static std::string headerRule(std::initializer_list<size_t> widths) {
    std::string r = "  ";
    for (size_t w : widths) {
        if (r.size() > 2) r += ' ';
        r += std::string(w, '-');
    }
    return r + "\n";
}

// WHAT A PROTECTED MEDIUM IS CALLED. A floppy and a cassette can each be WRITE-PROTECTED --
// on a diskette by the notch in its jacket, on a cassette by knocking out its tab -- and
// that is the physical thing, and the word the 88-DCDD manual uses. A ROM has no such
// mechanism; it is read-only because of what it IS, and calling it write-protected would
// promise a switch that does not exist.
static const char* protectedWord(UnitKind k) {
    return k == UnitKind::Rom ? "read-only" : "write-protected";
}

// The protection, in words, for a unit that has something in it.
//
// FORCED IS THE ONE WORTH THE INK. Write-protected when the operator asked for it is them
// being told what they asked for; write-protected when they did NOT is the difference
// between what was typed and what happened, and CP/M will spend an afternoon bouncing
// every write off it. The board says so once at MOUNT via drainLog(); this is the same
// fact, still here an hour later when that message has scrolled away.
static std::string roNote(const UnitDef& u) {
    if (!u.readOnly || u.state == "(empty)") return "";
    std::string s = std::string("  (") + protectedWord(u.kind);
    if (u.readOnlyForced) s += " -- THE HOST WON'T LET US WRITE IT; you did not ask for this";
    return s + ")";
}

// The table REGION ADD fills. The command passes this name to loadSubUnit(), and the
// heading below reads it, so the label cannot say a table's keys work in one place only
// when the monitor takes them too (#921).
static constexpr const char* kRegionTable = "region";

// The heading of a sub-unit table's keys, with where those keys can be used: always a
// machine file, and REGION ADD as well for the table it fills.
static std::string subUnitHeading(const std::string& table) {
    std::string h = "  [[board." + table + "]]  (in a machine file";
    if (table == kRegionTable) h += ", or REGION ADD";
    return h + ")";
}

void Monitor::showBoard(Board* b, std::ostream& out) {
    char buf[256];
    out << b->id << "  (" << b->type() << ")" << (b->enabled() ? "" : "  [DISABLED]") << "\n";

    if (auto* mem = dynamic_cast<MemoryBoard*>(b)) {
        const auto& rs = mem->regions();
        if (rs.empty()) {
            out << "  regions: (none -- this board is unpopulated and decodes nothing)\n";
        } else {
            out << "  regions:\n";
            for (size_t i = 0; i < rs.size(); ++i) {
                // The line ends in a mount path of any length, so it is not formatted
                // into the buffer (#905).
                std::snprintf(buf, sizeof buf, "    %zu  ", i);
                out << buf << rs[i].describe() << "\n";
            }
        }
    }

    // The units, by the board's own names -- this is the list you type at MOUNT and
    // CONNECT, so it has to come from the same place they read (Board::units()).
    auto us = b->units();
    if (!us.empty()) {
        size_t wName = 7, wKind = 7;
        for (const auto& u : us) {
            wName = std::max(wName, u.name.size());
            wKind = std::max(wKind, std::strlen(unitKindName(u.kind)));
        }
        size_t wHolds = 5;  // "holds"
        for (const auto& u : us)
            wHolds = std::max(wHolds, std::min(kRuleCap, u.state.size() + roNote(u).size()));
        out << "\n  " << padRight("unit", wName + 1) << padRight("kind", wKind + 1) << "holds\n";
        out << headerRule({wName, wKind, wHolds});
        for (const auto& u : us)
            out << "  " << padRight(u.name, wName) << " " << padRight(unitKindName(u.kind), wKind)
                << " " << u.state << roNote(u) << "\n";
    }

    showProps(b->properties(), out);

    // Live, non-settable facts the schema can't carry (Board::statusLines) -- e.g. which
    // host controller each D+7A console resolves to right now. Below the property table so
    // the settable values come first, then the running reality.
    auto sl = b->statusLines();
    if (!sl.empty()) {
        out << "\n";
        for (const auto& l : sl) out << "  " << l << "\n";
    }

    // A UNIT's properties are the unit's, not the board's (DESIGN.md 7.2). The
    // two 6850s on a 2SIO have independent baud rates and independent transforms
    // because they are two independent chips, and printing them in one flat list
    // would be printing the PCB instead of the parts on it.
    for (const auto& u : us) {
        auto up = b->unitProperties(u.name);
        if (up.empty()) continue;
        out << "\n  " << b->id << ":" << u.name << "\n";
        showProps(up, out);
    }

    // ...AND WHERE TO FIND THE KEYS OF ITS SUB-UNIT TABLES. The keys belong to the board
    // TYPE -- they have no value column, because they describe a drive or a region that
    // does not exist yet -- so their table, and where each key can be used, is SHOW BOARD
    // <type> UNITS's. This view points there instead of printing a second copy (#921).
    // What is on the board ALREADY is above, in `units`.
    for (const auto& t : b->subUnitTables()) {
        if (b->subUnitProperties(t).empty()) continue;
        out << "\n  [[board." << t << "]] keys: SHOW BOARD " << b->type() << " UNITS\n";
    }
}

// ONE UNIT: what it holds, its properties and -- for a serial line -- the bytes
// altairsim holds on it in each direction (#934). `rx waiting` is what came from the host
// and the guest has not read yet; `tx waiting` is what the guest wrote and the host has
// not taken yet. A host program that writes to a socket: unit polls this until rx waiting
// is 0 to know the guest has read it all. Bytes still in the host kernel's buffers are
// not counted: altairsim cannot see them (host/stream.h).
void Monitor::showUnit(Board* b, const UnitDef& u, std::ostream& out) {
    out << b->id << ":" << u.name << "  (" << unitKindName(u.kind) << ")\n";
    out << "  holds       " << u.state << roNote(u) << "\n";
    if (u.kind == UnitKind::Serial) {
        const ByteStream* s = b->unitStream(u.name);
        out << "  rx waiting  " << (s ? s->rxPending() : 0) << "\n";
        out << "  tx waiting  " << (s ? s->txPending() : 0) << "\n";
    }
    showProps(b->unitProperties(u.name), out);
}

void Monitor::showProps(const std::vector<Property>& ps, std::ostream& out) {
    if (ps.empty()) return;
    struct Row {
        std::string name, value, legal;
    };
    std::vector<Row> rows;
    for (const auto& p : ps) {
        std::string legal;
        if (p.kind == Kind::Enum) {
            for (const auto& c : p.choices) legal += (legal.empty() ? "" : "|") + c;
        } else if (p.kind == Kind::Int && !(p.min == 0 && p.max == 0)) {
            // RADIX-AWARE, because `at` is an address that you write as F800 -- and here
            // the reason is sharper, because the VALUE is in the next column along. Printed decimal,
            // this row read `port  0xFC  0..252`: two bases side by side in one line, and
            // typing the number the column showed was then refused by an error in a THIRD
            // spelling (`port must be 0x0..0xFC`). Value::text() is what the value column
            // and the error message both use, so all three now agree.
            legal = Value::ofInt(p.min).text(p.radix) + ".." + Value::ofInt(p.max).text(p.radix);
        } else if (p.kind == Kind::Bool) {
            legal = "true|false";
        }
        // A free-form Str with a hand-written grammar (the ACR's `stop`) has no computable
        // set, so it carries its own hint -- otherwise this column is blank and the reader
        // has no idea `end` or a mm:ss is even accepted.
        if (legal.empty() && !p.values.empty()) legal = p.values;
        // No setter -> it is a PIN, not a jumper. Say so in the column that tells you
        // what you may type, because that is the question being asked there.
        //
        // SHOW-ONLY, NOT READ-ONLY (#920): beside the hostbridge's `readonly` jumper,
        // "read-only" read as a fact about a folder. The value is one SHOW prints and SET
        // cannot change -- the guest, the far end of a line or another property moves it.
        if (!p.set) legal = "(show-only)";
        // There is no "runtime?" column any more (Patrick, 2026-07-12). EVERY
        // property can be set, always: you can only type at the prompt when the
        // machine is stopped, and a real card being worked on sits on an EXTENDER
        // with its jumpers moved live anyway. A column that always said "yes" was
        // just a column, and the gate behind it never once fired.
        rows.push_back({p.name, p.get().text(p.radix), legal});
    }

    // THE VALUE COLUMN HAS A CAP. A host path can be any length, and sizing the column to
    // it would push the legal column far right on every row of the table. A value longer
    // than the cap keeps its whole text, and its legal text goes on the next line, under
    // the legal column, where it cannot be read as part of the value.
    constexpr size_t kValueCap = 32;
    size_t wName = 16, wValue = 16;
    for (const auto& r : rows) {
        wName = std::max(wName, r.name.size());
        if (r.value.size() <= kValueCap) wValue = std::max(wValue, r.value.size());
    }
    size_t wLegal = 5;  // "legal"
    for (const auto& r : rows) wLegal = std::max(wLegal, std::min(kRuleCap, r.legal.size()));
    out << "\n  " << padRight("property", wName) << " " << padRight("value", wValue)
        << " legal\n"
        << headerRule({wName, wValue, wLegal});
    for (const auto& r : rows) {
        out << "  " << padRight(r.name, wName) << " ";
        if (r.value.size() > wValue && r.legal.empty())
            out << r.value;
        else if (r.value.size() > wValue)
            out << r.value << "\n" << std::string(2 + wName + 1 + wValue + 1, ' ') << r.legal;
        else
            out << padRight(r.value, wValue) << " " << r.legal;
        out << "\n";
    }
}

// ---------------------------------------------------------------------------
// BOARDS -- the backplane.
//
// The old listing printed `mem:0000-DFFF,FF00-FFFF` and stopped there, which is
// the one question it cannot answer: WHICH of those is the ROM, and WHICH ROM is
// it? Both facts were already in the MapEntry (`what` and `note`) and were being
// thrown away. So each decoded range gets its own line -- a card carries several,
// and squashing them into one comma list was what hid the difference.
// ---------------------------------------------------------------------------

// "56K", or "512 bytes" -- because a 256-byte region is not "0K", and integer
// division reporting a real region as nothing costs somebody an afternoon.
static std::string sizeText(uint32_t n) {
    char b[32];
    if (n >= 1024 && n % 1024 == 0)
        std::snprintf(b, sizeof b, "%uK", (unsigned)(n / 1024));
    else
        std::snprintf(b, sizeof b, "%u bytes", (unsigned)n);
    return b;
}

// The chip in the socket, by the name a person would say: `roms/dbl.hex` and
// `builtin:dbl` are both "dbl.hex" / "dbl". The full path is in SHOW <id>.
static std::string chipName(const std::string& note, std::string& extra) {
    std::string s = note;
    size_t gap = s.find("  ");  // the board separates its own trailing notes by two spaces
    if (gap != std::string::npos) {
        extra = s.substr(gap + 2);
        s = s.substr(0, gap);
    }
    if (s.rfind("builtin:", 0) == 0) s = s.substr(8);
    size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    return s;
}

// ---------------------------------------------------------------------------
// SHOW MOUNTS -- every mountable unit in the machine, on one screen.
//
// This is a question NO `SHOW <id>` can answer, because it spans boards: "what is in
// this machine, and where did it come from." BOARDS gets close -- it marks a drive
// `(empty)` -- but it will not tell you WHICH disk is in drive0, and that is the half
// people actually want.
//
// EMPTY UNITS ARE LISTED. "Which drives are free?" is asked as often as "what is in
// drive0", and a table that silently omitted three of four drives would be one you had
// to learn not to trust.
//
// It reads Board::units() -- the same source showBoard() reads and the same source
// MOUNT itself resolves names against, so this table cannot drift from either.
// ---------------------------------------------------------------------------
void Monitor::showMounts(std::ostream& out) {
    struct Row { std::string unit, kind, holds; };
    std::vector<Row> rows;
    size_t wUnit = 4, wKind = 4;

    for (const auto& b : m_.boards()) {
        for (const auto& u : b->units()) {
            if (!isMountable(u.kind)) continue;  // a serial port is CONNECTed, not mounted
            Row r;
            r.unit  = b->id + ":" + u.name;
            r.kind  = unitKindName(u.kind);
            r.holds = u.state + roNote(u);
            // A drive with bad sectors says so, so the operator does not wonder why it fails.
            if (const DiskFaults* f = b->faults(u.name); f && !f->empty())
                r.holds += "  (" + std::to_string(f->list().size()) +
                           (f->list().size() == 1 ? " fault" : " faults") + ")";
            wUnit   = std::max(wUnit, r.unit.size());
            wKind   = std::max(wKind, r.kind.size());
            rows.push_back(std::move(r));
        }
    }

    // A machine with nothing to mount is a real machine -- machines/altmon.toml is one --
    // so this is a fact about it, not a failure to find anything.
    if (rows.empty()) {
        out << "  (no mountable units -- this machine has no disk, tape or ROM sockets)\n";
        return;
    }

    char buf[512];
    std::snprintf(buf, sizeof buf, "  %-*s  %-*s  %s", (int)wUnit, "UNIT", (int)wKind, "KIND",
                  "HOLDS");
    out << buf << "\n";
    for (const auto& r : rows) {
        // `holds` is a path of any length, so it goes on after the buffer (#905).
        std::snprintf(buf, sizeof buf, "  %-*s  %-*s  ", (int)wUnit, r.unit.c_str(),
                      (int)wKind, r.kind.c_str());
        out << buf << r.holds << "\n";
    }
    out << "\n  Paths are AS WRITTEN.  SHOW PATHS says what they are relative to.\n";
}

// ---------------------------------------------------------------------------
// FAULT's table (#966): one row per fault, with HITS and LEFT. `only` null = every drive.
// ---------------------------------------------------------------------------
void Monitor::showFaults(std::ostream& out, Board* only, const std::string& unit) {
    struct Row { std::string unit, spec, hits, left; };
    std::vector<Row> rows;
    size_t wUnit = 4, wSpec = 5;
    for (const auto& b : m_.boards()) {
        if (only && b.get() != only) continue;
        for (const auto& u : b->units()) {
            if (only && u.name != unit) continue;
            const DiskFaults* f = b->faults(u.name);
            if (!f) continue;
            for (const DiskFault& e : f->list()) {
                Row r;
                r.unit = b->id + ":" + u.name;
                r.spec = e.spec();
                r.hits = std::to_string(e.hits);
                r.left = e.hard() ? "-" : std::to_string(e.left);
                wUnit  = std::max(wUnit, r.unit.size());
                wSpec  = std::max(wSpec, r.spec.size());
                rows.push_back(std::move(r));
            }
        }
    }
    if (rows.empty()) {
        out << (only ? "  " + only->id + ":" + unit + ": no faults\n" : std::string("  (no faults)\n"));
        return;
    }
    char buf[512];
    std::snprintf(buf, sizeof buf, "  %-*s  %-*s  %5s  %5s", (int)wUnit, "UNIT", (int)wSpec, "FAULT",
                  "HITS", "LEFT");
    out << buf << "\n";
    for (const auto& r : rows) {
        std::snprintf(buf, sizeof buf, "  %-*s  %-*s  %5s  %5s", (int)wUnit, r.unit.c_str(), (int)wSpec,
                      r.spec.c_str(), r.hits.c_str(), r.left.c_str());
        out << buf << "\n";
    }
}

// ---------------------------------------------------------------------------
// SHOW PATHS -- the directory paths resolve against, and the one fence that is separate.
//
// THERE IS ONE BASE: the machine's directory. What a machine file mounts, and what you
// type -- MOUNT, LOAD, SAVE, DO, -s -- resolve against the same folder, the one the
// machine was loaded from. It used to be two (typed paths went to the shell's cwd), which
// is how the SAME disk could show under two different names; that split, and the question
// "what IS the base directory" that Patrick asked twice, is what this command was born to
// answer. A built-in has no directory of its own, so its base is the directory you
// launched from. hostdir is the lone exception: the guest's sandbox, a fence, not a base.
// ---------------------------------------------------------------------------
void Monitor::showPaths(std::ostream& out) {
    char buf[512];
    // One column for the label so the values line up under a single left edge.
    auto row = [&](const std::string& label, const std::string& value) {
        std::snprintf(buf, sizeof buf, "  %-17s  ", label.c_str());
        out << buf << value << "\n";
    };
    const char* pad = "                     ";  // under the value column, for the prose

    std::error_code ec;
    auto cwd = std::filesystem::current_path(ec);

    // BUILT-IN vs FILE is `fromFile`, NEVER `m_.dir.empty()`: a machine file named in the
    // cwd (`altairsim foo.toml` from foo.toml's folder) has an empty dirname, and reading
    // that as "built in" made this command lie in exactly the folder every example README
    // tells you to `cd` into (empty dirname != no file, the issue-#25 shape). A built-in,
    // OR a file named with no directory, resolves to the cwd -- the only anchor it has.
    std::string base;
    if (m_.fromFile && !m_.dir.empty()) {
        std::error_code e2;
        auto abs = std::filesystem::absolute(m_.dir, e2);
        base = e2 ? m_.dir : abs.lexically_normal().string();
    } else {
        base = ec ? std::string(".") : cwd.string();
    }

    row("base directory", base);
    out << pad << "What a machine file mounts, and the MOUNT / LOAD / SAVE /\n"
        << pad << "DO you type, resolve against this. A path inside a DO or\n"
        << pad << "-s file is relative to that file.\n";
    if (m_.fromFile)
        out << pad << "It is the directory the machine was loaded from.\n";
    else
        out << pad << "This machine is built in, so it is the directory you\n"
            << pad << "launched from.\n";

    // hostdir is the hostbridge's own property, so it is printed only if the card is in
    // the backplane. A machine with no host bridge has no sandbox to describe -- which is
    // not a missing value, it is the truth about that machine.
    for (const auto& b : m_.boards()) {
        for (const auto& p : b->properties()) {
            // The RESOLVED root, not the written one. "Which directory is the guest
            // actually fenced into" is the only version of this question worth asking,
            // and `hostdir` reads back what someone typed -- which is `xfer` on both
            // sides of the bug that made this column necessary.
            if (p.name != "hostdir_root") continue;
            out << "\n";
            row(b->id + " sandbox", p.get().s());
            out << pad << "THE GUEST'S SANDBOX, and the only real fence here:\n"
                << pad << "R.COM/W.COM cannot leave it. It is not a base for\n"
                << pad << "anything you type. Set with `hostdir`.\n";
        }
    }
}

// ---------------------------------------------------------------------------
// SHOW VERSION -- which build this is, and which commit it came from.
//
// THE VERSION NUMBER ALONE IS NOT AN ANSWER. It changes at a release and stands still
// between them, so every CI artifact, every local build and every binary handed to
// somebody to try reads `0.1.0` -- and a report against one of those cannot be traced
// to the source that produced it. The commit can be, and the build is the only thing
// that knows it (core/version.h, and the version block in CMakeLists.txt).
//
// THE TREE STATE IS PART OF THE ANSWER, because a modified tree makes the commit a
// half-truth: the sha is real and the binary is not what is at it. That is the normal
// state of a hand-built binary, so it is worth a line rather than a footnote.
//
// This is a SHOW subcommand and not its own verb, because "tell me about X" already
// has a verb and a second one would only be a second thing to remember.
// ---------------------------------------------------------------------------
void Monitor::showVersion(std::ostream& out) {
    char buf[512];
    auto row = [&](const char* label, const std::string& value) {
        std::snprintf(buf, sizeof buf, "  %-9s  %s", label, value.c_str());
        out << buf << "\n";
    };

    row("altairsim", versionNumber());

    // WHETHER THIS BUILD CAN OPEN A WINDOW, and it is here because NOTHING ELSE SAYS.
    // Through v0.2.0 every released binary was headless and no output distinguished one:
    // --version, --help, -l, SHOW DISPLAY and this command were byte-identical either way,
    // so the only way to tell was nm/otool/dumpbin on the file. That is a toolchain the
    // machine holding the package may not have -- Git Bash on Windows has no `nm` at all --
    // which is why the answer belongs in the binary rather than in a probe of it.
    //
    // It is a row here rather than a line on --version because 4.2 step 5 checks --version
    // for a BARE "AltairSim X.Y.Z" and a second line there invites a false STOP.
#ifdef ALTAIRSIM_ENABLE_SDL
    {
        // "SDL3 was compiled in" is NOT the same question as "a window can open", and on
        // Linux they come apart: an SDL3 built with no X11/Wayland headers present configures
        // happily with ONLY its dummy driver, and then find_package succeeds, ldd names no
        // SDL, and a bare "SDL3" row here would lie -- the v0.2.0 headless failure reached by
        // another road. So enumerate the drivers SDL actually built. SDL_GetVideoDriver(i)
        // reads the static bootstrap table WITHOUT initialising video, so it is safe to call
        // from a SHOW VERSION that starts nothing (unlike SDL_GetCurrentVideoDriver()).
        // Match a KNOWN windowing driver by name rather than excluding the non-windowing
        // ones: a denylist of {dummy, offscreen} looked complete on macOS (cocoa/offscreen/
        // dummy) but Linux also enumerates a non-windowing "evdev" video driver, which a
        // denylist counts as a real backend and packaging then wrongly accepts. This is the
        // same positive allowlist tools/build-sdl3-static.sh applies to the .a's bootstrap
        // symbols; the two must agree on what "can open a window" means.
        static const char* const kWindowing[] = {
            "x11", "wayland", "cocoa", "kmsdrm", "windows", "uikit", "android"};
        std::string list;
        bool windowing = false;
        int n = SDL_GetNumVideoDrivers();
        for (int i = 0; i < n; ++i) {
            const char* d = SDL_GetVideoDriver(i);
            if (!d) continue;
            if (!list.empty()) list += ", ";
            list += d;
            std::string dn(d);
            for (const char* w : kWindowing)
                if (dn == w) windowing = true;
        }
        if (windowing)
            row("video", "SDL3 -- windowed (" + list + ")");
        else
            row("video", "SDL3 -- NO WINDOW BACKEND (dummy only; " + list + ")");
    }
#else
    row("video", "none -- headless (null display)");
#endif

    // "unknown" is a real answer here, not a failure to look. There is no .git in a
    // release tarball, so there is nothing to describe -- and printing the version
    // number again in this slot would be a guess wearing provenance's clothes.
    if (std::string(versionCommit()) == "unknown") {
        row("commit", "unknown -- built from a tree with no git in it");
        return;
    }

    row("commit", versionCommit());
    if (versionDirty())
        row("tree", "MODIFIED when built -- this binary is not that commit");
    else
        row("tree", "clean");
}

// ---------------------------------------------------------------------------
// SHOW CLOCK -- emulated time, which the machine has always known and never told
// anyone (issue #492). Clock::now() is T-states since POWER; nothing before this
// printed it, so the only way to answer "how long has the guest been running, in
// its own seconds" was to count instructions and assume a rate.
//
// SECONDS COME FROM THE CRYSTAL, NEVER FROM THE HOST. now()/hz() is the guest's
// own experience of time -- the same division a 9600-baud line does to turn a
// character time into T-states -- so it stays true under replay and under a
// snapshot. Reading steady_clock here would produce a number that looked similar
// and meant something else.
//
// hz() is a DIVISOR and is never 0 (clock.h); free() is the pacing POLICY. So
// emulated seconds are well defined even flat out -- they simply pass faster
// than real ones, which is the distinction this command has to make plain.
// ---------------------------------------------------------------------------
void Monitor::showClock(std::ostream& out) {
    const uint64_t  t  = m_.clock.now();
    const long long hz = m_.clock.hz();

    char buf[256];
    auto row = [&](const char* label, const std::string& value) {
        std::snprintf(buf, sizeof buf, "  %-9s  %s", label, value.c_str());
        out << buf << "\n";
    };

    out << "clock  (emulated time -- T-states since POWER, and what they are worth)\n\n";

    std::snprintf(buf, sizeof buf, "%.6f s   (%llu T-states)", (double)t / (double)hz,
                  (unsigned long long)t);
    row("elapsed", buf);

    std::snprintf(buf, sizeof buf, "%lld Hz   SET cpu0 clock_hz=N", hz);
    row("crystal", buf);

    row("pacing", pacingRow(m_.clock.free()));

    out << "\n  Elapsed is the GUEST's time, counted from the crystal above: the same\n"
           "  division a 9600-baud line does to turn a character into T-states. It is\n"
           "  not how long you have been sitting here, and running flat out is exactly\n"
           "  when the two differ most.\n";
}

// A tiny glob: '*' matches any run, '?' any one character. Both operands are already
// uppercased by the caller, so the match is case-insensitive like every name lookup.
static bool globMatch(const std::string& pat, const std::string& s) {
    size_t p = 0, t = 0, star = std::string::npos, mark = 0;
    while (t < s.size()) {
        if (p < pat.size() && (pat[p] == '?' || pat[p] == s[t])) { ++p; ++t; }
        else if (p < pat.size() && pat[p] == '*') { star = p++; mark = t; }
        else if (star != std::string::npos) { p = star + 1; t = ++mark; }
        else return false;
    }
    while (p < pat.size() && pat[p] == '*') ++p;
    return p == pat.size();
}

void Monitor::showSymbols(const std::vector<std::string>& a, std::ostream& out) {
    const SymbolTable& t = m_.syms;
    if (t.empty()) {
        out << "no symbols loaded -- SYMBOLS LOAD <file.PRN|file.SYM>\n";
        return;
    }

    // An optional filter: a bare name, or a glob (`SIO*`). A name with no wildcard is just
    // a one-symbol glob, so the two paths are one.
    std::string pat = a.size() > 2 ? upper(a[2]) : "";

    // The name and source columns are as wide as the symbols this listing shows (#920).
    size_t wName = 14, wSource = 14;
    for (const auto& [name, s] : t.byName) {
        if (!pat.empty() && !globMatch(pat, name)) continue;
        wName   = std::max(wName, name.size());
        wSource = std::max(wSource, s.source.size());
    }
    int shown = 0;
    for (const auto& [name, s] : t.byName) {
        if (!pat.empty() && !globMatch(pat, name)) continue;
        // An EQU is flagged so a constant is not mistaken for a program address -- it is the
        // one thing SHOW cannot recover from the value alone (core/symbols.h, the EQU rule).
        out << padRight(name, wName) << " " << fmtWord((uint16_t)s.value) << "  "
            << padRight(s.source, wSource) << " " << (s.isAddr ? "" : "=") << "\n";
        ++shown;
    }
    if (pat.empty())
        out << shown << " symbol(s), across " << t.loadOrder.size() << " file(s)\n";
    else if (shown == 0)
        out << "no symbol matches '" << a[2] << "'\n";
}

// One cell of the board table, wrapped to `width` so the table fits a terminal. It breaks
// ONLY between list items -- after ", " (the comma stays) or at a two-space field gap (the
// gap goes) -- so a unit name, an address range or a chip name is never split. A piece
// longer than `width` by itself gets a line of its own, whole: the table never cuts text.
// Each continuation line starts with `indent` spaces.
static std::vector<std::string> wrapCell(const std::string& s, size_t width, size_t indent) {
    struct Piece {
        std::string text;
        std::string join;  // the spaces before it in `s`, kept when it shares the line
    };
    std::vector<Piece> pieces;
    std::string join;
    size_t start = 0;
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (s[i] == ',' && s[i + 1] == ' ') {
            pieces.push_back({s.substr(start, i + 1 - start), join});
            join = " ";
            start = i + 2;
            ++i;
        } else if (s[i] == ' ' && s[i + 1] == ' ') {
            size_t j = i;
            while (j < s.size() && s[j] == ' ') ++j;  // the whole gap, padding included
            pieces.push_back({s.substr(start, i - start), join});
            join = s.substr(i, j - i);
            start = j;
            i = j - 1;
        }
    }
    pieces.push_back({s.substr(start), join});

    std::vector<std::string> lines;
    std::string line;
    for (const auto& p : pieces) {
        if (line.empty()) {
            line = p.text;
        } else if (line.size() + p.join.size() + p.text.size() <= width) {
            line += p.join + p.text;
        } else {
            lines.push_back(line);
            line = std::string(indent, ' ') + p.text;
        }
    }
    lines.push_back(line);
    return lines;
}

void Monitor::showBoards(std::ostream& out, const Machine& m) {
    char buf[256];
    constexpr size_t kWrap = 32;  // the widest UNITS or MEMORY line, where it can break

    struct Row {
        std::string id, type, io;
        std::vector<std::string> units;  // wrapped lines; each unit kind starts a new one
        std::vector<std::string> mem;    // wrapped lines; each DECODED range starts a new one
        bool disabled = false;
    };
    std::vector<Row> rows;
    bool anyConsole = false;

    for (const auto& b : m.boards()) {
        Row r;
        r.id = b->id;
        r.type = b->type();
        r.disabled = !b->enabled();

        for (const auto& e : b->ioMap()) {
            std::snprintf(buf, sizeof buf, "%s%s", r.io.empty() ? "" : ",", fmtByte(e.lo).c_str());
            r.io += buf;
        }

        for (const auto& e : b->memMap()) {
            std::string detail, extra;
            if (e.what == "rom") {
                detail = chipName(e.note, extra);
                if (!extra.empty()) detail += "  " + extra;
            } else {
                detail = sizeText(e.hi - e.lo + 1);
                if (!e.note.empty()) detail += "  " + e.note;  // "bank 3 of 8"
            }
            std::snprintf(buf, sizeof buf, "%s-%s  %-3s", fmtWord(e.lo).c_str(),
                          fmtWord(e.hi).c_str(), e.what.c_str());
            // A wrapped detail sits under the column after "XXXX-XXXX  ".
            for (auto& l : wrapCell(std::string(buf) + "  " + detail, kWrap, 11))
                r.mem.push_back(std::move(l));
        }

        // Units, grouped by kind and IN THE BOARD'S OWN ORDER: "2 serial: a*, b".
        // The count is what Patrick asked for; the designations are what you have
        // to type at MOUNT and CONNECT, so both are here or neither is useful.
        std::vector<std::pair<UnitKind, std::vector<std::string>>> byKind;
        for (const auto& u : b->units()) {
            std::string name = u.name;
            if (isMountable(u.kind) && u.state == "(empty)") name += "(empty)";
            if (u.kind == UnitKind::Serial && endpointIsConsole(u.state)) {
                name += "*";
                anyConsole = true;
            }
            auto it = std::find_if(byKind.begin(), byKind.end(),
                                   [&](const auto& g) { return g.first == u.kind; });
            if (it == byKind.end())
                byKind.push_back({u.kind, {name}});
            else
                it->second.push_back(name);
        }
        for (const auto& [kind, names] : byKind) {
            std::string list;
            for (const auto& n : names) list += (list.empty() ? "" : ", ") + n;
            for (auto& l : wrapCell(std::to_string(names.size()) + " " + unitKindName(kind) +
                                        ": " + list,
                                    kWrap, 2))
                r.units.push_back(std::move(l));
        }

        rows.push_back(std::move(r));
    }

    // Widths from the DATA, so nothing is ever truncated and nothing is padded to
    // a width that a longer id would have blown out anyway.
    // Widths from the wrapped lines. Built as strings, not into a fixed buffer, so a row
    // with a piece that cannot wrap is still printed whole.
    size_t wId = 2, wType = 4, wIo = 3, wUn = 5, wMem = 6;
    for (const auto& r : rows) {
        wId = std::max(wId, r.id.size());
        wType = std::max(wType, r.type.size());
        wIo = std::max(wIo, r.io.empty() ? 1 : r.io.size());
        for (const auto& ur : r.units) wUn = std::max(wUn, ur.size());
        for (const auto& mr : r.mem) wMem = std::max(wMem, mr.size());
    }

    auto line = [&](const std::string& id, const std::string& type, const std::string& io,
                    const std::string& un, const std::string& mem) {
        std::string l = "  " + padRight(id, wId) + "  " + padRight(type, wType) + "  " + padRight(io, wIo) +
                        "  " + padRight(un, wUn) + "  " + mem;
        while (!l.empty() && l.back() == ' ') l.pop_back();
        return l;
    };

    out << line("ID", "TYPE", "I/O", "UNITS", "MEMORY") << "\n";
    out << "  " + std::string(wId, '-') + "  " + std::string(wType, '-') + "  " +
               std::string(wIo, '-') + "  " + std::string(wUn, '-') + "  " +
               std::string(wMem, '-')
        << "\n";

    for (const auto& r : rows) {
        const size_t n = std::max<size_t>({1, r.units.size(), r.mem.size()});
        for (size_t i = 0; i < n; ++i) {
            // The first line names the board and says "-" for an empty column; a
            // continuation line is blank wherever that column has run out.
            const std::string un =
                i < r.units.size() ? r.units[i] : (i == 0 ? std::string("-") : std::string());
            const std::string mem =
                i < r.mem.size() ? r.mem[i] : (i == 0 ? std::string("-") : std::string());
            if (i == 0) {
                out << line(r.id, r.type, r.io.empty() ? "-" : r.io, un, mem);
                if (r.disabled) out << "   [DISABLED]";
            } else {
                out << line("", "", "", un, mem);
            }
            out << "\n";
        }
    }

    if (anyConsole) out << "\n  * holds the console\n";
}

static void reportStop(const RunResult& r, const Debugger& dbg, std::ostream& out,
                       bool intsOff, const std::string& until = std::string(),
                       uint32_t timeoutSec = 0);

// ---------------------------------------------------------------------------
// CONSOLE mode -- the guest owns the keyboard.
//
// THE ONE THING THAT MATTERS HERE IS THAT YOU CAN GET OUT. Once the guest has
// the keyboard it has ALL of it, and every period monitor, BASIC and CP/M prompt
// sits in a tight loop reading the console -- so the guest would happily swallow
// any key we tried to use as an escape. ATTN is intercepted by the Console
// itself, below the filter and below the board, and the guest is never offered
// the byte. See src/host/console.cpp.
//
// The loop also THROTTLES to the CPU card's actual clock (DESIGN.md 8). Two
// reasons, and the second is the real one:
//
//   1. It stops a guest's idle poll loop from pinning a host core at 100%.
//   2. IT MAKES THE MACHINE RUN AT THE SPEED IT ACTUALLY RAN AT. We emulate ~40
//      MHz worth of 8080; unthrottled, a 2 MHz machine would do everything
//      twenty times too fast and every timing-dependent thing on the screen --
//      a cursor, a banner, a Teletype's pace -- would be a lie.
// ---------------------------------------------------------------------------
// ^C -- SigintGuard is defined in core/debug.h (shared with the --mcp server,
// which installs it around the whole of runMcp for the same "no ISIG, no ATTN"
// reason: its stdin is the JSON-RPC channel, not a keyboard). See there for why.
// ---------------------------------------------------------------------------

namespace {
// The two opcodes NEXT steps OVER instead of into: a subroutine call leaves a
// return address to stop at, so NEXT runs to it. These are 8080 encodings and the
// Z80 shares them, so the test holds for the core that is coming. Everything else
// (a JMP, a PCHL, an ordinary instruction) has no return to wait for and is a plain
// single step -- so it is NOT listed here. The return address is the instruction's
// own length past PC, which the disassembler gives us; NEXT never hard-codes +3/+1.
bool isCall(uint8_t op) {
    switch (op) {
    case 0xCD:                                  // CALL
    case 0xDD: case 0xED: case 0xFD:            // undocumented CALL aliases
    case 0xC4: case 0xCC:                        // CNZ, CZ
    case 0xD4: case 0xDC:                        // CNC, CC
    case 0xE4: case 0xEC:                        // CPO, CPE
    case 0xF4: case 0xFC:                        // CP,  CM
        return true;
    default:
        return false;
    }
}
bool isRst(uint8_t op) { return (op & 0xC7) == 0xC7; }  // RST 0..7 (C7..FF), 1 byte
} // namespace

// ---------------------------------------------------------------------------
// RUN. The switch on the front panel, and the ONLY way to start the machine
// (Patrick, 2026-07-12 -- this absorbed GO, which was the same loop with the
// terminal left alone).
//
// THERE IS ONE BRANCH IN HERE AND IT IS NOT A MODE. Whether your keystrokes
// reach the guest is not a question for the operator: it is a fact about the
// backplane. If a unit is connected to the console, the guest has the keyboard
// and the machine runs at the CPU card's crystal, because that is what the
// hardware does. If nothing is, there is no keyboard to hand over, so it just
// runs -- and ^C is still yours, because no guest is competing for it.
//
// Both paths stop on a breakpoint, on a HLT nothing can wake, and on ^C, and
// both report through the same reportStop. That is why GO had nothing left to be.
// ---------------------------------------------------------------------------
// The window, injected by the composition root (monitor.h). Borrowed, and null on
// every build and every test that has no window.
static Display* g_display = nullptr;

void Monitor::setDisplay(Display* d) { g_display = d; }
Display* Monitor::display() { return g_display; }

// The host game-controller service, injected by the composition root -- the SAME object
// the D+7A reads (main.cpp wires both). Borrowed; null in a headless build/test. SHOW
// JOYSTICKS asks it what controllers the host sees.
static Joystick* g_joystick = nullptr;

void Monitor::setJoystick(Joystick* j) { g_joystick = j; }

void Monitor::runMachine(std::ostream& out, bool stepOver, const RunLimits& lim) {
    CpuCore* cpu = needCpu(out);
    if (!cpu) return;

    // Re-arm the unclaimed-port de-dup for this run, so an absent port that was
    // reported on the last run is reported again on this one (DESIGN.md 4.6.1).
    // Without this a guest polling an absent UART would warn once, ever.
    m_.bus.resetUnclaimedWarnings();

    // anyConsole: is a line wired to the INTERACTIVE console -- the host keyboard? That is
    // what decides whether keystrokes reach the guest and whether ^E means anything. It
    // does NOT decide the throttle: the crystal does, alone (below; #6, #731).
    const LineWiring   wires       = lineWiring(m_);
    const bool         anyConsole  = wires.anyConsole;
    const std::string& remoteLabel = wires.remoteLabel;

    Console& con = Console::instance();
    char     buf[96];

    using clk = std::chrono::steady_clock;
    CrystalPacer pacer;  // the throttle's baseline; a new rate starts a new one (#918)
    pacer.start(m_.clock.now(), m_.clock.free() ? 0 : m_.clock.hz(), clk::now());
    const bool      tty    = con.isTty();
    const char      attn   = (char)('A' + con.attn() - 1);

    // THE ACHIEVED CRYSTAL, measured here and published to the CPU card for SHOW
    // (AchievedHzMeter, monitor.h). Its own baseline, SEPARATE from the throttle's, and
    // deliberately NOT re-based by the idle nap: the throttle wants to forget the idle time
    // ("it never happened"), but the achieved rate wants to REMEMBER it.
    CpuCard* const  card = m_.cpuCard();  // never null: needCpu() passed above
    AchievedHzMeter meter;
    meter.start(m_.clock.now(), clk::now());

    // ATTN IS THE STOP KEY, CONSOLE OR NO CONSOLE -- ^C IS NOT (Patrick,
    // 2026-07-12). Ctrl-C belongs to the guest: CP/M reads it, and a stop key the
    // guest also wants is a stop key that either breaks the guest or gets eaten by
    // it. ATTN is a key on the FRONT PANEL. It is the same key whatever is in the
    // backplane, so there is one thing to know and it is always true.
    //
    // The host owns the keyboard (host/console.h), so watching for ATTN is just
    // polling the buffer every slice -- it does not matter whether a board is
    // reading, or whether one exists. Raw mode is what makes it instant, so we take
    // the terminal even with no console connected.
    //
    // UNDER A PIPE WITH NO CONSOLE WE MUST NOT TOUCH STDIN: it is the monitor's own
    // script there, not a keyboard, and draining it would eat the next command.
    const bool watchKeys = anyConsole || tty;
    const bool takeTty   = watchKeys;

    // TAKE THE TERMINAL BEFORE WE SAY ANYTHING, NOT AFTER. The banner just below is the
    // first thing a typed-ahead keystroke can race, and it used to be printed while the
    // line editor's raw mode had already been restored to COOKED, ECHO ON. That left a
    // window -- open until enterRaw() ran a few statements later -- in which the tty
    // DRIVER echoed whatever was typed at the just-started guest. It is invisible to a
    // human (nobody types in a microsecond) but it is exactly what made
    // acceptance-2sio-echo's negative control flaky: the interrupt jumper was out and the
    // guest was genuinely deaf, but the terminal echoed `HELLO 2SIO` back and the test
    // matched its own echo (~1-in-20 under load; the board itself never lifts pin 73 --
    // proven in tests/test_sio2.cpp and over --mcp). enterRaw() turns local echo off, so
    // from here nothing can come back that the guest did not itself transmit.
    //
    // The cost is one character: raw mode also turns OPOST off, so a lone '\n' no longer
    // carries a return, and the banner has to bring its own. `con.raw()` is false under a
    // pipe (there is no terminal to have made raw), so piped output keeps its plain '\n'.
    if (takeTty) con.enterRaw();
    const char* nl = con.raw() ? "\r\n" : "\n";

    // NEXT (stepOver) runs the callee silently: the operator asked to step over one
    // instruction, not to start the machine, so the "running from ..." banner would
    // be noise on every step. The raw-mode/pump/pace paths below are unchanged, so
    // the callee is still live and interruptible -- only the announcement is gone.
    if (!stepOver) {
        if (anyConsole) {
            out << "[console -- ^" << attn << " returns to the monitor]" << nl;
        } else {
            // Not an error, and it must not read like one: a machine with nothing
            // connected to a terminal is a machine that runs perfectly well. It is how
            // you run a ROM that talks to a disk, or a CPU test that talks to nobody.
            //
            // But a console on a `terminal:` window or a `socket:` is still a console --
            // it just is not the STDIO one, so anyConsole stays false. Saying "(no
            // console connected)" there is a lie the reporter of issue #244 hit head-on.
            // Name the live line instead; keep "(no console connected)" for the truly
            // bare backplane (the ROM-talking-to-a-disk case above).
            //
            // Gate on remoteLabel, NOT on any live wire: the front panel's graphical
            // bridge is a live remote wire that the guest never talks over, so
            // it is not console-capable and leaves remoteLabel empty. A machine whose only
            // live serial connector is that bridge therefore reads "(no console connected)"
            // -- correct -- instead of naming the panel's socket as a console (#295).
            std::string stop = tty ? std::string("^") + attn + " stops it." : "^C stops it.";
            if (!remoteLabel.empty()) {
                std::snprintf(buf, sizeof buf, "running from %s.  %s  (console on %s)",
                              fmtWord(cpu->pc()).c_str(), stop.c_str(), remoteLabel.c_str());
            } else {
                std::snprintf(buf, sizeof buf, "running from %s.  %s  (no console connected)",
                              fmtWord(cpu->pc()).c_str(), stop.c_str());
            }
            out << buf << nl;
        }
        out.flush();
    }

    // ^C still stops a PIPED run, because there raw mode never happened and the
    // signal is all there is. On a terminal ISIG is off and this never fires --
    // which is the point: the guest gets that byte.
    //
    // A ^C from before this RUN must not stop it, so the flag is cleared ONCE, here,
    // before the guard can set it -- and NOT by every slice below (see there).
    Debugger::clearStopRequest();
    SigintGuard guard;

    // Whose screen this is. Pushed at the start of every run rather than wired once,
    // because CONFIG LOAD replaces the machine -- and it can do that with the window
    // still open, showing the machine that has just been thrown away (host/display.h).
    // Null headless, and a no-op on a machine that never opens a window.
    if (g_display) {
        g_display->setTitle(m_.name);
        g_display->setRunning(true);  // clears any "simulator stopped" from the last stop
    }

    // Tell the boards the machine is now RUNNING -- unconditional, unlike the display
    // above: the front panel exists (and its WAIT lamp watches this) whether or not a
    // window is open. This clears WAIT for the duration of the run; the stop path below
    // restores it. Distinct from Machine::running, which is a per-slice debugger flag.
    m_.setRunning(true);

    RunResult r;
    // THE WHOLE RUN'S WORK, for the tally. `r` holds only the last slice, and the tally
    // printed r.steps until #1041 -- so a run of 262,145 instructions said 147.
    uint64_t totalSteps   = 0;
    uint64_t totalTStates = 0;
    uint64_t lastWritten = con.written();
    uint64_t lastStarved = con.starved();
    int      quiet       = 0;

    // A LIVE TAPE COUNTER, painted a few times a second while a deck loads in wall time.
    // `counter` is the little state machine that decides what to do with our \r-status
    // line each window (tape_counter_line.h); `seenWritten` remembers how much the guest
    // had written to the console at the previous paint, so we can tell a free terminal
    // from one the guest is using. See the paint site in the sample block.
    TapeCounterLine counter;
    uint64_t        seenWritten = con.written();

    // WHEN THE GUEST LAST DID ANYTHING BUT WAIT. Default-constructed means "it is doing
    // something" -- and it has to persist in doing nothing before we believe it (see the
    // nap, at the bottom of the loop).
    clk::time_point idleSince{};

    // RUN ... UNTIL and TIMEOUT (#1041). The watch starts now, so only text printed by
    // THIS run can match; `waitSlices` counts the slices the guest has spent waiting for a
    // key since the text appeared. The deadline is wall-clock, as an operator counts it.
    const bool until = !lim.until.empty();
    if (until) con.armMatch(lim.until);
    const clk::time_point deadline =
        clk::now() + std::chrono::seconds(lim.timeoutSec);
    int waitSlices = 0;

    // #933: PUMP BEFORE THE FIRST SLICE. A listening line answers its caller only in
    // pump(), and nothing pumps at the prompt. Without this, a caller who dialed before
    // RUN lost what the guest printed in its first slice.
    m_.pump();

    for (;;) {
        // A ^C THAT LANDED BETWEEN SLICES -- in the throttle's sleep, the pump, the
        // keyboard poll -- is caught here. Each slice used to clear the flag on entry,
        // which erased exactly those: a paced RUN (clock_hz set, a live wire) lost 54 of
        // 100 ^Cs on Windows and 92 of 100 on macOS, and a flat-out one 7 in 1000.
        if (Debugger::stopRequested()) {
            r.why = StopReason::StopRequested;
            break;
        }

        // What the guest did with its slice: did it SAY anything, did it RECEIVE
        // anything, and how often did it read a line's status and find no byte there.
        // Those three are the whole of the idle judgement at the bottom of the loop.
        // Every count is the WHOLE backplane's, not the console's (#948): a guest waiting on
        // port B, or with its console on a socket, waits as one at the host terminal does.
        const uint64_t              wasWritten  = con.written();
        const uint64_t              wasReceived = m_.rxBytes();
        const Machine::LineActivity wasLines    = m_.lineActivity();

        // A slice, then a look around. Short enough that ATTN feels instant and a
        // keystroke is picked up promptly; long enough that the per-slice overhead
        // is noise.
        //
        // KEEP A PENDING STOP REQUEST (the `false`): one can also land between the check at
        // the top of this loop and here, and clearing it on entry would erase it unseen.
        // It was cleared once already, at the start of this RUN.
        r = m_.debug.run(2000, false);
        totalSteps   += r.steps;
        totalTStates += r.tStates;

        // Every board with a line on it gets its slice of wall time, console or no
        // console: a 2SIO wired to a socket is still moving bytes when nobody is
        // sitting at the terminal.
        m_.pump();

        // The video window's own keyboard and close box, once a slice, for the same
        // reason the console is polled below -- and NOT from inside a board's pump(),
        // where it used to be. Drained there it rode on frame production, so a key
        // typed into the window waited for the cursor to blink (host/display.h). Null
        // when there is no window at all: headless, a test, a piped script.
        if (g_display) g_display->pollEvents();

        // The keyboard, once, for everybody: keys land in the host's buffer and ATTN
        // is taken out of the stream before the guest is ever offered it. One line,
        // and it is the same line whether a 2SIO is reading or the backplane is empty.
        if (watchKeys) con.poll();
        if (con.takeAttn()) {
            r.why = StopReason::Attn;
            break;
        }

        // The close box on the video window, asked once a slice for the same reason
        // ATTN is: it is the operator talking, and this is the only place that can
        // act on it. pollEvents() above is what drained the window's event queue, so
        // the click is already known by the time we ask.
        if (g_display && g_display->takeQuitRequest()) {
            r.why = StopReason::WindowClosed;
            break;
        }

        if (r.why != StopReason::Steps) break;  // breakpoint, HLT, ^C

        // ---- Knowing when to stop, WITH NOBODY THERE TO TELL US ----
        //
        // A terminal never ends. A PIPE does, and a scripted run that did not
        // notice would run the guest's input poll loop until the heat death of the
        // universe -- which is exactly what the first version of this did.
        //
        // So: once input has genuinely ENDED (not merely gone quiet -- see
        // Console::pollByte), give the guest a few more slices to finish saying
        // whatever it was saying, and leave when it falls silent. That way the
        // last command in a script still gets its answer printed.
        //
        // BUT SILENT IS NOT THE SAME AS FINISHED, and the first version of this got
        // that wrong. It left as soon as the guest stopped PRINTING -- and a cassette
        // bootstrap prints nothing at all for the whole of a 4,439-byte tape. Under
        // `-s`, loading 4K BASIC died three slices in, at PC=0003, before the loader
        // had read its second byte. The machine was not finished; it was BUSY.
        //
        // The guest is finished when it has stopped talking AND started BEGGING: gone
        // to the keyboard, found the pipe empty and ended, and come back for more. A
        // guest that is reading a tape never asks, so it is never cut off, however
        // long it takes and however little it says.
        //
        // NOT UNDER UNTIL. The operator asked for the run to go on until the guest prints a
        // text and waits, and a job started from a piped script is exactly where that is
        // asked (#1041). TIMEOUT is the limit there.
        if (anyConsole && !tty && con.eof() && !until) {
            uint64_t w = con.written();
            uint64_t s = con.starved();
            bool     spoke  = (w != lastWritten);
            bool     begged = (s != lastStarved);
            quiet       = (begged && !spoke) ? quiet + 1 : 0;
            lastWritten = w;
            lastStarved = s;
            if (quiet >= 3) {
                r.why = StopReason::InputEnded;
                break;
            }
        }

        // ---- IS THE GUEST WORKING, OR IS IT WAITING FOR YOU? ----
        //
        // Every prompt ever written -- CP/M's `A0>`, BASIC's `OK`, a monitor's `.` --
        // spends its life in a two-instruction spin on a UART status bit. There is
        // nothing to compute and nothing to print; the machine is waiting for a human,
        // and a human takes a hundred million T-states to find the H key. Running that
        // spin flat out pinned a host core at 100% for no work at all.
        //
        // So: if the guest SAID NOTHING this slice, and came to the keyboard and found
        // it empty at least once every kIdleRatio instructions, it is doing nothing but
        // waiting -- stand down for a moment. It is the same sleep the throttle does and
        // for the same reason: THE HOST is idle, not the machine. Emulated time is
        // untouched, no board behaves differently, and the guest cannot tell (clock.h).
        //
        // THE RATIO IS THE DISCRIMINATION, and it is not close. A CP/M CONIN loop is
        // three instructions -- it polls ~600 times in a 2,000-instruction slice, twenty
        // times over the bar. A program that computes and checks for an abort key every
        // few hundred instructions polls a handful of times and is never taken for idle,
        // and one that has anything to SAY is excluded before we even count. If something
        // does trip it falsely it still turns 2,000 instructions every nap -- around
        // 500 kHz, a quarter of a real Altair -- and `SET cpu0 idle=off` ends the
        // argument.
        //
        // A TRANSFER LOOKS EXACTLY LIKE A PROMPT, AND THAT IS THE TRAP (Patrick,
        // 2026-07-13). A guest receiving XMODEM down the console line at 76,800 bps is
        // waiting for a byte every 130 us; in the gap it polls an empty keyboard exactly
        // as CONIN does, and it prints nothing for the whole 128-byte block. By the two
        // signals above it IS a prompt -- and an early draft of this loop napped straight
        // through a transfer, 4 ms at a time, which would have dragged 7.7 kB/s down to
        // 250 B/s. It was not a theory; it was measured, at 4.3% of a core where flat out
        // should have been.
        //
        // The difference between the two machines is not how they poll. It is that ONE OF
        // THEM IS RECEIVING BYTES. So a byte crossing into the guest is what resets the
        // clock -- consumed(), host/console.h -- and no transfer can nap, however quiet
        // and however hungry it looks, because bytes keep arriving.
        //
        // AND THE NAP IS STILL EARNED ON TOP OF THAT. Idleness must PERSIST for the
        // warmup before it is believed: the gap between two bytes of a transfer is
        // sub-millisecond, the gap before a human finds a key is for ever, and 20 ms
        // tells them apart with orders of magnitude to spare. It costs a prompt nothing
        // anyone can perceive and a transfer nothing at all. Any byte, any output, any
        // real work resets it.
        //
        // Measured on 8 MB CP/M at `A0>`: 100% of a core before this, ~3.5% after.
        //
        // A PACED RUN NEVER NAPS (#606, mayNap in monitor.h). The nap is for a machine
        // that runs flat out. With a crystal set, the throttle below already sleeps for
        // most of every slice, and it is the sleep that keeps the time. The nap used to
        // be taken in place of it: a 2 MHz slice is about 8 ms of guest time and it got
        // 4 ms, so a guest at a prompt ran 1.3 times its crystal, and one that counted a
        // timeout while it polled the console counted it short.
        static constexpr uint64_t kIdleRatio  = 32;  // an empty poll every 32 instructions
        static constexpr auto     kIdleWarmup = std::chrono::milliseconds(20);
        static constexpr auto     kIdleNap    = std::chrono::milliseconds(4);

        const Machine::LineActivity lines = m_.lineActivity();
        const SliceWork work{r.steps,
                             (con.written() - wasWritten) + (lines.txBytes - wasLines.txBytes),
                             m_.rxBytes() - wasReceived, lines.emptyPolls - wasLines.emptyPolls};

        // UNTIL: THE TEXT, AND THEN A WAIT FOR A KEY (#1041). The text alone is not enough.
        // CP/M's CCP prints `A>` before each line of a SUBMIT job too, but it reads that
        // line from $$$.SUB, not from the keyboard, so it never waits there. The wait is the
        // judgement the nap uses, held for two slices as the MCP `run` holds it. It does not
        // ask mayNap(): a paced run, or one with `idle=off`, still waits at its prompt.
        if (until) {
            waitSlices = (con.matched() && guestIsWaiting(work, kIdleRatio)) ? waitSlices + 1 : 0;
            if (waitSlices >= 2) {
                r.why = StopReason::Matched;
                break;
            }
        }
        if (lim.timeoutSec && clk::now() >= deadline) {
            r.why = StopReason::Timeout;
            break;
        }

        // Does the throttle pace this run? The reasoning is at the throttle, below.
        const bool pace = !m_.clock.free();

        const bool idling = mayNap(m_.clock.idle(), anyConsole, tty, pace) &&
                            guestIsWaiting(work, kIdleRatio);

        if (!idling) {
            idleSince = clk::time_point{};  // it did something. The clock starts over.
        } else if (idleSince == clk::time_point{}) {
            idleSince = clk::now();         // the first quiet slice. Now we watch.
        } else if (clk::now() - idleSince >= kIdleWarmup) {
            ++idleNaps_;
            std::this_thread::sleep_for(kIdleNap);
            continue;
        }

        // Throttle to the crystal on the CPU card -- but ONLY if the card HAS one.
        //
        // FLAT OUT IS THE DEFAULT (Patrick, 2026-07-13). `clock_hz = 0` -- which is
        // what a machine gets unless it asks otherwise -- means the run loop never
        // sleeps, and a 3,200-byte cassette that a real Altair took 110 seconds to
        // read comes off the tape in about a second. Ask for `clock_hz = 2000000`
        // and you get the 110 seconds back, exactly, because you asked.
        //
        // The tape is still period-correct either way: the ACR still spends 66,666
        // T-states on every 300-baud byte (clock.h). We are not speeding up the
        // TAPE, we are declining to sit and wait for it.
        //
        // A CRYSTAL IS ALWAYS KEPT (#731). The card has one or it has not, and that is
        // the whole rule: a terminal, a pipe, `-x`, `-s` and `--mcp` all run the machine
        // at the same speed. A script that must be fast leaves `clock_hz` at 0.
        //
        // It used to be kept only for an observer -- a console on a terminal, then a
        // socket or serial line (#6: a machine whose only line was a real UART ran flat
        // out and its transfers outran the wire), then a speaker that played (#726: a
        // 60-second song from a script took one second). Each was a report of a run that
        // was at full speed when the operator had set a crystal, and a video window was
        // the next. The same machine file kept time from a terminal and not from a
        // script, and nothing in the file said so.
        //
        // The guest can change the crystal during this run (SIMCLK, #918), so the pacer
        // is asked with the rate as it is NOW, and starts a new baseline when it moved.
        if (const double s = pacer.sleepFor(m_.clock.now(), pace ? m_.clock.hz() : 0, clk::now());
            s > 0) {
            std::this_thread::sleep_for(std::chrono::duration<double>(s));
        }

        // Sample the achieved crystal once the window has enough real time behind it
        // for the divide to mean something, then start the next window. Unconditional
        // -- paced or flat out, idle or busy, this is just "how many T-states per real
        // second is this machine turning right now."
        if (meter.sample(card, m_.clock.now(), clk::now())) {

            // THE LIVE TAPE COUNTER. A board that is loading a cassette in wall time hands
            // back a one-line label here (Board::activityLabel); the run loop paints it and
            // knows nothing about tapes. Only on a real terminal, and only when the guest is
            // NOT itself writing to it -- on a Sol the guest paints its video window and on a
            // bare-Altair load nothing is printed, so the line is free exactly where a load
            // is slow enough to watch. A machine whose guest owns stdout keeps its output;
            // the counter yields and SHOW still reports the position on demand.
            if (tty) {
                std::string label;
                for (const auto& b : m_.boards()) {
                    label = b->activityLabel();
                    if (!label.empty()) break;
                }
                const bool consoleQuiet = (con.written() == seenWritten);
                switch (counter.update(label, consoleQuiet)) {
                    case TapeCounterLine::Act::Paint:
                        out << '\r' << counter.label << "\x1b[K" << std::flush;
                        break;
                    case TapeCounterLine::Act::WipeClean:
                        out << "\r\x1b[K" << std::flush;
                        break;
                    case TapeCounterLine::Act::Abandon:  // the guest owns the line now
                    case TapeCounterLine::Act::None:
                        break;
                }
                seenWritten = con.written();
            }
        }
    }

    // A live counter still on the terminal when the run stops (ATTN mid-load) must not be
    // left for the prompt to print on top of.
    if (counter.shown) out << "\r\x1b[K" << std::flush;

    // The tail: capture the final partial window so SHOW reflects what the machine was
    // doing when you stopped it -- and so a run shorter than one window (a CPU test, a
    // GO to a HLT) still leaves a reading instead of a stale zero. Below the floor the
    // divide is noise, so leave the last good sample standing.
    meter.finish(card, m_.clock.now(), clk::now());

    if (until) con.disarmMatch();
    if (r.why == StopReason::Timeout) failed_ = true;  // a script must see the job did not end

    if (takeTty) con.leaveRaw();

    // The terminal is the operator's again, so make sure the operator can actually
    // type into it. If a video window took the keyboard -- which it does the moment
    // you click it, because it IS a keyboard -- the prompt below would otherwise be
    // printed somewhere the next keystroke will not go (host/display.h). Costs nothing
    // and does nothing on a machine with no window, and on every host but macOS.
    if (g_display) {
        g_display->yieldFocus();
        g_display->setRunning(false);  // the guest is stopped; say so on the frozen frame
    }

    // A real Altair STOPs inside the next instruction's M1 fetch, so its panel sits with
    // M1|MEMR|WO lit, ADDRESS on PC and DATA on the opcode about to run. We halt one bus
    // cycle earlier -- cleanly between instructions -- so the lamps still hold the last
    // executed cycle and M1 is dark. Re-drive that pending fetch here as a real read, so
    // the bus stays the emitter and snoop() latches it like any other cycle (the same path
    // EXAMINE relies on). Skip a halted 8080 or 8085: it is not fetching, and its buses
    // float -- that is HLTA below, with every ADDRESS and DATA lamp lit. A halted Z80 keeps
    // running NOP fetches, so it gets the re-driven M1 like any stop. No-ops on a machine
    // with no fp board.
    const bool halted = cpu && cpu->halted();
    const bool floats = halted && cpu->haltFloatsBus();
    if (cpu && !floats) m_.bus.memRead(cpu->pc(), StM1 | StMemR | StWo);

    // The machine has stopped -- WAIT lights again, and HLTA if the processor is halted:
    // stopped on a final HLT, or by ATTN while it waited on one for an interrupt.
    // Unconditional (the panel has no window), and followed by a pump() so the WAIT-on
    // frame ships immediately rather than waiting for the next discrete command to push it.
    m_.setRunning(false);
    m_.setHalted(halted, floats);
    m_.pump();

    if (anyConsole) out << "\n";  // the guest was mid-line; do not print on top of it

    // EVERY STOP SAYS WHY, and there is now exactly one path that says it. This
    // used to guess -- `StopRequested && anyConsole` meant "probably ATTN" -- and a
    // guess is what you write when the reason was never carried. Now it is: ATTN,
    // a script's input running out, and a real ^C are three different words.
    //
    // Under NEXT, a clean step-over completion (StepTarget) is the expected outcome
    // and stays silent -- the NEXT handler shows the registers itself. But a REAL
    // stop reached mid-callee is exactly the surprise the operator needs told: a
    // user breakpoint fired, the callee halted, or ATTN/^C took it back. Say those.
    if (!stepOver || r.why != StopReason::StepTarget)
        reportStop(r, m_.debug, out, intsOff(), lim.untilShown, lim.timeoutSec);

    // The tally is about WORK DONE, and none of taking the keyboard back, closing
    // the window, or running out of script is a fault worth counting instructions
    // over. NEXT is a single logical step, so it never prints a tally either.
    if (!stepOver && r.why != StopReason::Attn && r.why != StopReason::InputEnded &&
        r.why != StopReason::WindowClosed) {
        std::snprintf(buf, sizeof buf, "%llu instructions, %llu T-states.",
                      (unsigned long long)totalSteps, (unsigned long long)totalTStates);
        out << buf << "\n";
    }
}

// The console is the host's terminal, and this is everything about it: what it
// is, what it is set to, and WHO HOLDS IT -- which is the question you actually
// have, and which lives on the units, not on the console.
// The host's video window, and what the operator has said about it. A settings object
// like `console`, not a board: a board draws a picture, and everything here is about
// the WINDOW that picture ends up in (host/display.h).
//
// Answers in a build with no video at all, and says so. The setting is still real
// there -- a machine file that asks for it still loads, and still means it on a host
// that can show it -- and reporting "no video service" beats reporting nothing and
// leaving the reader to wonder whether the property took.
// THE TEST IS THE MACRO, NOT THE POINTER. This asked `!g_display` until 2026-07-20, which
// reads like the discriminator and is not one: main.cpp calls setDisplay() UNCONDITIONALLY,
// handing a headless build a NullDisplay -- a perfectly non-null pointer. So the message
// never fired in any shipping binary, and the one place that claimed to say "this build has
// no video" said nothing, on the builds where it was the only thing that would have.
// A null pointer still means something (an embedder that never called setDisplay, as the
// unit tests do), so it keeps its own answer rather than being folded into the other.
void Monitor::showDisplay(std::ostream& out) {
    out << "display  (the windows altairsim opens";
#ifndef ALTAIRSIM_ENABLE_SDL
    out << " -- no video service in this build";
#else
    if (!g_display) out << " -- no video service wired up";
#endif
    out << ")\n";
    showProps(Display::properties(), out);
}

// SHOW TERMINAL -- the transform chain the built-in terminal window applies (issue #244).
// A settings object like the console's, but it belongs to the `terminal:` endpoint rather
// than a serial line, so a socket or a real UART stays 8-bit clean (host/terminal/stream.h).
void Monitor::showTerminal(std::ostream& out) {
    out << "terminal  (transforms for a `connect = \"terminal\"` window)\n";
    showProps(TerminalStream::properties(), out);
}

// SHOW JOYSTICKS -- the host game controllers a board can read. It answers the question
// SHOW <id> can only half-answer: not "which strap did I set" but "is a controller actually
// there". The last lines name the boards that read a stick (host/joystick_strap.h). SDL-gated exactly like SHOW DISPLAY: a build with no SDL3 has
// no controller service at all and says so.
void Monitor::showJoysticks(std::ostream& out) {
    out << "joysticks  (host game controllers a board can read";
#ifndef ALTAIRSIM_ENABLE_SDL
    out << " -- none in this build)\n";
    out << "\n  This binary was built without SDL3, so no USB game controllers are visible.\n"
           "  A board that reads joysticks still runs. Each joystick reads centered, with\n"
           "  no buttons pressed.\n";
    return;
#else
    out << ")\n";
    if (!g_joystick) {
        out << "\n  (no joystick service wired up)\n";
        return;
    }
    g_joystick->poll();  // main thread, stopped prompt -- refresh the cache before we read it

    int n = g_joystick->count();
    if (n == 0) {
        out << "\n  (no game controllers detected -- plug one in, or use the keyboard)\n";
    } else {
        char buf[256];
        out << "\n  index  name\n";
        for (int i = 0; i < n; ++i) {
            std::string nm = g_joystick->name(i);
            std::snprintf(buf, sizeof buf, "  %-5d  %s", i, nm.empty() ? "(unnamed)" : nm.c_str());
            out << buf << "\n";
        }
    }

    // The keyboard-as-a-stick is always an option (a joystick strapped `keyboard`, or `auto`
    // falling back). `present` means SDL has a keyboard at all, not that a window holds
    // focus -- keys only move the stick while a video window is focused (host/joystick.h).
    out << "\n  keyboard  " << (g_joystick->keyboardStick().present
                                    ? "usable as a stick (arrows + space/Z/X/C) when a video "
                                      "window has focus"
                                    : "unavailable")
        << "\n";
    out << "\n  The d7a and edacvs boards read these. SHOW <id> gives the live mapping, and\n"
           "  SET <id> joystick1=auto|keyboard|<index> chooses.\n";
#endif
}

// SHOW SERIAL -- the host's serial ports, the far end a `serial:` endpoint can name. Before
// it, the only way to see this list was to give CONNECT a wrong name and read the error. Each
// port says which unit holds it, so a second CONNECT to a busy port is visible before it fails.
void Monitor::showSerial(std::ostream& out) {
    out << "serial  (host serial ports for CONNECT <id>:<u> serial:<device>)\n";
    std::vector<std::string> ports = platform::listSerialPorts();
    if (ports.empty()) {
        out << "\n  (no serial ports found)\n";
    } else {
        struct Row { std::string device, users; };
        std::vector<Row> rows;
        size_t wDev = 6;  // "DEVICE"
        for (const auto& p : ports) {
            Row r{p, ""};
            for (const auto& b : m_.boards())
                for (const auto& u : b->units()) {
                    if (u.kind != UnitKind::Serial || !unitHoldsDevice(u.state, p)) continue;
                    if (!r.users.empty()) r.users += " ";
                    r.users += b->id + ":" + u.name;
                }
            wDev = std::max(wDev, p.size());
            rows.push_back(std::move(r));
        }
        char buf[512];
        std::snprintf(buf, sizeof buf, "\n  %-*s  %s", (int)wDev, "DEVICE", "IN USE BY");
        out << buf << "\n";
        for (const auto& r : rows) {
            std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wDev, r.device.c_str(),
                          r.users.c_str());
            std::string line = buf;
            line.erase(line.find_last_not_of(' ') + 1);  // a free port ends at its name
            out << line << "\n";
        }
    }
    // The list is a scan for names that look like a port (platform/serial.h), not every
    // device the host has -- so an empty list is not "this host has no port".
    out << "\n  Only names that look like a serial port are listed. Another device path\n"
           "  still opens with serial:<path>.\n";
}

bool Monitor::setConsoleKey(const std::string& k, const std::string& v,
                            std::ostream& out) {
    std::string err;
    // DEBUG on the console is the one global diagnostic SINK, not a console
    // property -- it lives on the dbg facility (per-channel flags are set on
    // the channel: SET <board> DEBUG=...).
    if (is(k, "DEBUG")) {
        if (!applyDebugSink(v, resolveInput(v), err)) {
            out << err << "\n";
            failed_ = true;
            return false;
        }
        out << "debug: sink=" << dbg::sinkName() << "\n";
        return true;
    }
    // LOG names a file, so it is rooted like every other typed path (issue #1095). The
    // property itself opens what it is given: a path from a [console] table is rooted by the
    // loader, and a restore of the setting (config/toml.cpp) gives back a rooted one.
    const bool        file = is(k, "LOG") && !v.empty() && v != "off";
    const std::string val  = file ? resolveInput(v) : v;
    if (!setPropertyIn(Console::instance().properties(), "console", k, val, err)) {
        out << err << (file && fileDepth_ > 0 ? tildeNote(v) : "") << "\n";
        failed_ = true;
        return false;
    }
    out << "console: " << k << "=" << storedText(Console::instance().properties(), k, v) << "\n";
    return true;
}

bool wiredToConsole(Board& b, const std::string& unit) {
    for (const auto& u : b.units())
        if (u.name == unit) return u.kind == UnitKind::Serial && endpointIsConsole(u.state);
    return false;
}

std::vector<std::string> takeConsole(Machine& m, const Board* keep, const std::string& keepUnit,
                                     const ConsoleHolds& holds) {
    // Gathered first: a disconnect re-wires a unit, and no unit list is walked while it changes.
    std::vector<std::pair<Board*, std::string>> holders;
    for (const auto& b : m.boards())
        for (const auto& u : b->units()) {
            if (u.kind != UnitKind::Serial) continue;
            if (b.get() == keep && u.name == keepUnit) continue;
            if (holds(*b, u.name)) holders.emplace_back(b.get(), u.name);
        }
    std::vector<std::string> taken;
    for (const auto& [b, unit] : holders) {
        std::string err;
        b->disconnect(unit, err);
        taken.push_back("console taken from " + b->id + ":" + unit);
    }
    return taken;
}

std::string unitWiredBy(Board& b, const std::string& unit, const std::string& key) {
    const auto      props = unit.empty() ? b.properties() : b.unitProperties(unit);
    const Property* p     = findProperty(props, key);
    if (!p || p->name != "connect") return "";
    if (!unit.empty()) return unit;
    for (const auto& u : b.units())
        if (u.kind == UnitKind::Serial) return u.name;
    return "";
}

// EXACTLY ONE UNIT MAY HOLD THE CONSOLE (DESIGN.md 7.2, 9). Two boards reading one keyboard
// would each get half the characters -- which is not hypothetical, it is what happens the
// first time a machine has two 2SIOs and you forget. So taking it says who you took it from.
//
// A tap is still the console (`console|FILE`, issue #1098). CALL THIS AFTER THE UNIT IS WIRED:
// a tap can fail to open, and a command that fails must leave the console with the unit that
// holds it. No guest runs between the two.
void Monitor::takeConsoleFor(Board& b, const std::string& unit, const ScriptedStream* had,
                             std::ostream& out) {
    if (!wiredToConsole(b, unit)) return;
    const auto taken = consoleTaker_
                           ? consoleTaker_(&b, unit, had)
                           : takeConsole(m_, &b, unit, consoleHolds_ ? consoleHolds_ : wiredToConsole);
    for (const auto& t : taken) out << t << "\n";
}

void Monitor::showConsole(std::ostream& out) {
    Console& con = Console::instance();
    out << "console  (the host keyboard and screen" << (con.isTty() ? "" : " -- not a tty")
        << ")\n";
    showProps(con.properties(), out);

    // A unit holds the console when it is wired to it -- or, under --mcp, when its line is
    // the session's console line (setConsoleHolds), which the unit shows as `scripted`.
    const ConsoleHolds& holds = consoleHolds_ ? consoleHolds_ : ConsoleHolds(wiredToConsole);
    std::string holder;
    for (const auto& b : m_.boards())
        for (const auto& u : b->units()) {
            if (u.kind != UnitKind::Serial || !holds(*b, u.name)) continue;
            if (!holder.empty()) holder += ", ";
            holder += b->id + ":" + u.name + (endpointIsConsole(u.state) ? "" : " (--mcp)");
        }
    out << "\n  held by  " << (holder.empty() ? "(nobody -- CONNECT <id>:<unit> console)" : holder)
        << "\n";
    out << "\n  The transforms (UPPER, STRIP7OUT, CRLF, BSDEL...) are the CONSOLE's, and\n"
           "  nothing else's: SET CONSOLE UPPER=ON. A board's line is 8-bit clean whatever\n"
           "  is plugged into it -- a filter there would corrupt XMODEM, silently.\n"
           "  What a board has instead is line coding: SHOW sio0 (baud, data_bits...).\n";
}

// ---------------------------------------------------------------------------
// SHOW DEBUG -- the runtime diagnostic facility (core/debuglog.h): the one global
// sink, and every registered channel with its flags. A flag that is ON is printed
// in UPPER CASE, so the state reads at a glance and greps cleanly.
//
// A channel is a board (named by its id) or an internal library (the 6850, the
// socket layer). The sink and the enabled flags are the operator's session, not
// machine config: they do NOT round-trip through CONFIG SAVE.
// ---------------------------------------------------------------------------
void Monitor::showDebug(std::ostream& out) {
    out << "debug  (runtime diagnostics -- the sink and flags do not survive CONFIG SAVE)\n";
    out << "\n  sink  " << dbg::sinkName()
        << "   -- SET CONSOLE DEBUG=stderr|stdout|<file>\n";

    auto chans = dbg::channels();
    if (chans.empty()) {
        out << "\n  (no channels registered)\n";
        return;
    }

    size_t w = 7;  // "CHANNEL"
    for (dbg::Channel* c : chans) w = std::max(w, c->name().size());

    out << "\n  " << padRight("CHANNEL", w) << "  FLAGS  (an enabled flag is UPPER-CASE)\n";
    out << "  " << std::string(w, '-') << "  " << std::string(38, '-') << "\n";
    for (dbg::Channel* c : chans) {
        out << "  " << padRight(c->name(), w) << "  ";
        const auto& fl = c->flags();
        if (fl.empty()) out << "(none)";
        for (size_t i = 0; i < fl.size(); ++i) {
            if (i) out << ' ';
            out << (c->on((unsigned)i) ? upper(fl[i]) : fl[i]);
        }
        out << "\n";
    }
    out << "\n  SET <channel> DEBUG=<flag>[,<flag>]  enables;  NODEBUG=<flag> disables;\n"
           "  DEBUG=all / DEBUG=none turn every flag on / off.\n";
}

// ---------------------------------------------------------------------------
// SHOW BUS IRQ -- the only part of the backplane you cannot otherwise see.
//
// Memory and I/O decoding are visible: a wrong one collides, or reads FF, and either
// way something happens. The interrupt wiring is different. It is EIGHT WIRES AND A
// PIN, none of them addressable, and the two ways of getting it wrong both fail in
// total silence:
//
//   * A `vi*` strap with no 88-VI in the machine. Nothing watches the VI lines, so the
//     card pulls its wire and the wire goes nowhere. THIS TREE SHIPPED THAT FOR MONTHS:
//     a vi3 strap parsed, validated, saved, and drove nothing.
//   * An `int` strap WITH an 88-VI present. The manual forbids it outright, and the
//     failure is a wrong vector rather than an error.
//
// Neither shows up in SHOW BUS, SHOW <id>, or BOARDS. So this view reports the wiring
// AND, like SHOW BUS CONTENTION, tells you when your machine is wrong.
//
// IT IS READ-ONLY, and that is load-bearing: it reads the LATCHED wires (intWire(),
// viWire(), Bus::viLines()) and asks the priority encoder intWinner(), all of which are
// pure. A SHOW command that perturbed the machine it was describing would be a debugger
// that lies.
namespace {

// A strap: where it is soldered, and what to call the thing that has it.
struct Strap {
    std::string who;  // "sio0:a", "vi0.rtc_interrupt", "dsk0"
    IrqJumper   where = IrqJumper::None;
};

// EVERY strap in the machine, found generically. No board-type list, no dynamic_cast:
// a strap is any property flagged irqJumper (Property::irqJumper), and every one of
// them is born in irqJumperProperty(). A board added next year appears here for free.
//
// Both levels, because both are real: the 88-SIO has two straps on the BOARD (its input
// and output devices, at independent priorities) while the 2SIO has one per UNIT.
std::vector<Strap> strapsOf(Board* b) {
    std::vector<Strap> out;
    auto take = [&](const Property& p, const std::string& owner) {
        if (!p.irqJumper) return;
        // A card with one strap just calls it `interrupt`; naming it again would be
        // noise. A card with two has to say which.
        std::string who = owner + (p.name == "interrupt" ? "" : "." + p.name);
        out.push_back({who, irqJumperFromText(p.get().s())});
    };
    for (const auto& p : b->properties()) take(p, b->id);
    for (const auto& u : b->units())
        for (const auto& p : b->unitProperties(u.name)) take(p, b->id + ":" + u.name);
    return out;
}

// Read one of a board's live-state properties by name. Optional by design: a future
// priority encoder that does not publish these simply gets a shorter header line,
// rather than the monitor having to know what an 88-VI is.
bool propBool(Board* b, const char* name) {
    for (const auto& p : b->properties())
        if (p.name == name) return p.get().b();
    return false;
}
long long propInt(Board* b, const char* name) {
    for (const auto& p : b->properties())
        if (p.name == name) return p.get().i();
    return 0;
}

} // namespace

void Monitor::showBusIrq(std::ostream& out, bool table) {
    char buf[256];

    std::vector<Strap> straps;
    std::vector<Board*> watchers;  // an 88-VI. Nothing else says yes.
    std::vector<std::string> pin73;
    for (const auto& b : m_.boards()) {
        for (auto& s : strapsOf(b.get()))
            if (s.where != IrqJumper::None) straps.push_back(std::move(s));
        if (b->enabled() && b->watchesVi()) watchers.push_back(b.get());
        if (b->intWire()) pin73.push_back(b->id);  // the LATCHED wire, disabled-aware
    }

    // Who wins. The encoder decides; we only ask. -1 = nothing would be acknowledged.
    int win = -1;
    Board* encoder = nullptr;
    for (Board* w : watchers) {
        int v = w->intWinner();
        if (v >= 0) {
            win     = v;
            encoder = w;
            break;
        }
    }

    out << "INTERRUPTS\n";

    // The second column holds a state (`INTE on`) or an 88-VI board's id, so it is as wide
    // as the longest id (#920). The third column is free text and starts after it.
    size_t wState = 16;
    for (Board* w : watchers) wState = std::max(wState, w->id.size());
    auto head = [&](const char* label, const std::string& state, const std::string& text) {
        out << "  " << padRight(label, 6) << "  " << padRight(state, wState) << " " << text
            << "\n";
    };

    // INTE. A backplane with no CPU is legal (milestone 1a ran one) and still has
    // wiring worth printing, so this is the one thing that may be absent.
    if (CpuCore* c = m_.cpu()) {
        if (c->interruptsEnabled())
            head("CPU", "INTE on", "an acknowledged interrupt will be taken");
        else
            head("CPU", "INTE off", "interrupts are DISABLED; nothing will be acknowledged");
    } else {
        head("CPU", "(none)", "this backplane has no processor");
    }

    if (pin73.empty()) {
        head("pINT", "idle", "pin 73");
    } else {
        std::string ids;
        for (const auto& i : pin73) ids += " " + i;
        head("pINT", "ASSERTED", "pin 73, pulled by" + ids);
    }

    for (Board* w : watchers) {
        bool is88vi = false;
        for (const auto& p : w->properties()) is88vi = is88vi || p.name == "vi_enabled";
        if (!is88vi) {
            head("VI", w->id, "watches VI0-VI7");
            continue;
        }
        bool on = propBool(w, "vi_enabled");
        std::string text = on ? "enabled" : "DISABLED (POC leaves it so until the guest enables it)";
        if (on) {
            std::snprintf(buf, sizeof buf, ", current level %lld%s", propInt(w, "current_level"),
                          propBool(w, "level_live") ? " (live)" : " (compare off)");
            text += buf;
        }
        head("88-VI", w->id, text);
    }
    if (watchers.empty()) {
        head("88-VI", "(none)", "nothing watches VI0-VI7; an acknowledged interrupt");
        out << std::string(2 + 6 + 2 + wState + 1, ' ')
            << "floats to FF, which the 8080 executes as RST 7\n";
    }

    // ---- the eight wires ----
    //
    // Gathered first, so the VECTOR and STRAPPED columns can be as wide as their widest
    // entry: an octal vector is wider than a hex one, and two boards strapped to one line
    // print both ids (#920).
    struct Wire {
        std::string vector, who;
        bool        pulling;
    };
    uint8_t lines = m_.bus.viLines();
    Wire    wires[8];
    size_t  wVector = 17, wWho = 20;
    for (int i = 0; i < 8; ++i) {
        Wire& wr = wires[i];
        for (const auto& s : straps)
            if (s.where == (IrqJumper)((int)IrqJumper::Vi0 + i))
                wr.who += (wr.who.empty() ? "" : ",") + s.who;
        if (wr.who.empty()) wr.who = "--";
        wr.pulling = (lines >> i) & 1;
        const int rst = watchers.empty() ? i : watchers.front()->viRst(i);
        wr.vector  = "RST " + std::to_string(rst) + "  " + fmtByte(rstOpcode(rst)) + " -> " +
                    fmtWord((uint16_t)(rst * 8));
        wVector = std::max(wVector, wr.vector.size());
        wWho    = std::max(wWho, wr.who.size());
    }
    if (table)
        out << "\n  LINE  " << padRight("VECTOR", wVector) << "  " << padRight("STRAPPED", wWho)
            << " NOW\n"
            << "  ----  " << std::string(wVector, '-') << "  " << std::string(wWho, '-') << " "
            << std::string(7, '-') << "\n";  // 7: "PULLING", the widest state

    for (int i = 0; i < 8; ++i) {
        const std::string& who     = wires[i].who;
        const bool         pulling = wires[i].pulling;

        // A summary prints only the lines that exist; the table prints the backplane.
        if (!table && who == "--" && !pulling) continue;

        const char* now = "--";
        std::string tail;
        if (pulling) {
            if (win == i) {
                now = "WINS";
                std::snprintf(buf, sizeof buf, "  <-- %s will jam %s",
                              encoder ? encoder->id.c_str() : "?",
                              fmtByte(rstOpcode(encoder ? encoder->viRst(i) : i)).c_str());
                tail = buf;
            } else if (win >= 0) {
                now = "pending";  // a higher-priority line is winning right now
            } else if (watchers.empty()) {
                now  = "PULLING";
                tail = "  <-- and nothing is listening";
            } else {
                // The lowest line asking IS this one (winner() takes the lowest set
                // bit), yet nothing wins -- so the current-level compare refused it.
                now = "MASKED";
            }
        }

        out << "  " << padRight("VI" + std::to_string(i), 4) << "  "
            << padRight(wires[i].vector, wVector) << "  " << padRight(who, wWho) << " " << now
            << tail << "\n";
    }

    // ---- and now the part that earns the command its keep ----
    const bool pin73Used = !m_.cpu() || m_.cpu()->pin73();
    std::vector<std::string> warn;
    for (const auto& s : straps) {
        if (s.where >= IrqJumper::Vi0 && watchers.empty()) {
            std::snprintf(buf, sizeof buf,
                          "%s is strapped to VI%d, but no board in this machine watches the VI\n"
                          "  lines. This interrupt goes nowhere.",
                          s.who.c_str(), (int)s.where - (int)IrqJumper::Vi0);
            warn.push_back(buf);
        }
        if (s.where == IrqJumper::Int && !pin73Used) {
            warn.push_back(s.who + " is strapped to pINT, but the processor board does not connect\n"
                                   "  pin 73. This interrupt goes nowhere.");
        } else if (s.where == IrqJumper::Int && !watchers.empty()) {
            std::snprintf(buf, sizeof buf,
                          "%s is strapped to pINT while an 88-VI (%s) is present. The 88-VI\n"
                          "  manual forbids this: \"A system designed to use the 88-VI may not have\n"
                          "  any I/O board strapped for single level interrupt.\"",
                          s.who.c_str(), watchers.front()->id.c_str());
            warn.push_back(buf);
        }
    }
    if (pin73Used && !pin73.empty() && m_.cpu() && !m_.cpu()->interruptsEnabled())
        warn.push_back("pin 73 is asserted but the CPU has interrupts disabled (DI). Nothing\n"
                       "  will be acknowledged until the guest runs EI.");

    if (!warn.empty()) {
        out << "\nWARNINGS\n";
        for (const auto& w : warn) out << "  " << w << "\n";
    }
}

void Monitor::showBus(const std::vector<std::string>& a, std::ostream& out) {
    char buf[200];
    std::string what = a.size() > 2 ? upper(a[2]) : "";

    // One address column for MEMORY and I/O both, so the board ids line up under each
    // other. It is as wide as a full memory range in the current base (octal is wider).
    const int aw = (int)(2 * fmtWord(0).size() + 1);

    if (what == "MAP" || what.empty()) {
        out << "MEMORY\n";
        struct Row {
            uint32_t lo, hi;
            std::string id, what, note;
        };
        std::vector<Row> rows;
        // memMap() says how a board is BUILT, and SHOW MACHINE prints it as it is. This
        // map is the bus NOW, so each range is cut to the addresses the board answers at
        // this moment -- the question WHO asks. A PROM the guest has switched out gives no
        // row, and RAM under a shadow that takes reads and writes gives only its live part.
        auto answers = [&](const Board* b, uint32_t addr) {
            for (Cycle t : {Cycle::MemRead, Cycle::MemWrite}) {
                BusCycle c;
                c.type = t;
                c.addr = (uint16_t)addr;
                for (auto* r : m_.bus.respondersTo(c))
                    if (r == b) return true;
            }
            return false;
        };
        for (const auto& b : m_.boards())
            for (const auto& e : b->memMap()) {
                const uint32_t hi = std::min<uint32_t>(e.hi, 0xFFFF);
                if (e.whole) {
                    for (uint32_t addr = e.lo; addr <= hi; ++addr)
                        if (answers(b.get(), addr)) {
                            rows.push_back({e.lo, hi, b->id, e.what, e.note});
                            break;
                        }
                    continue;
                }
                int64_t start = -1;
                for (uint32_t addr = e.lo; addr <= hi; ++addr) {
                    bool live = answers(b.get(), addr);
                    if (live && start < 0) start = addr;
                    if (start >= 0 && (!live || addr == hi)) {
                        rows.push_back({(uint32_t)start, live ? addr : addr - 1, b->id, e.what,
                                        e.note});
                        start = -1;
                    }
                }
            }
        std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) {
            return x.lo < y.lo || (x.lo == y.lo && x.id < y.id);
        });
        if (rows.empty()) out << "  (nothing -- every address floats to FF)\n";
        // The id column is as wide as the longest board id here (#920): BOARDS ADD takes
        // an id of any length.
        size_t wId = 8;
        for (const auto& r : rows) wId = std::max(wId, r.id.size());
        for (const auto& r : rows) {
            std::string span = fmtWord((uint16_t)r.lo) + "-" + fmtWord((uint16_t)r.hi);
            std::string line = "  " + padRight(span, (size_t)aw) + "  " + padRight(r.id, wId) +
                               " " + padRight(r.what, 4) + " " + r.note;
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out << line << "\n";
        }
        // A hole is not an error. It is an empty socket, and it reads FF.
        std::vector<char> covered(256, 0);
        for (const auto& r : rows)
            for (uint32_t p = r.lo >> 8; p <= (r.hi >> 8) && p < 256; ++p) covered[p] = 1;
        std::string holes;
        int run = -1;
        for (int i = 0; i <= 256; ++i) {
            bool c = (i < 256) && covered[i];
            if (!c && run < 0 && i < 256) run = i;
            if ((c || i == 256) && run >= 0) {
                std::snprintf(buf, sizeof buf, "%s%s-%s", holes.empty() ? "" : ",",
                              fmtWord((uint16_t)(run << 8)).c_str(),
                              fmtWord((uint16_t)((i << 8) - 1)).c_str());
                holes += buf;
                run = -1;
            }
        }
        if (!holes.empty()) out << "  unmapped: " << holes << "  (floats to FF)\n";
        if (what == "MAP") return;
    }

    if (what == "IO" || what.empty()) {
        out << "I/O\n";
        bool   any = false;
        size_t wId = 8;  // as wide as the longest id that decodes a port (#920)
        for (const auto& b : m_.boards())
            if (!b->ioMap().empty()) wId = std::max(wId, b->id.size());
        for (const auto& b : m_.boards())
            for (const auto& e : b->ioMap()) {
                // Direction is what the bus actually decodes, not the board's prose:
                // probe both sides for THIS board and give each its own column. A
                // board may answer IN without OUT (a sense/status port) or OUT
                // without IN (a write-only strobe) -- a merged column hid that.
                auto answers = [&](Cycle t) {
                    BusCycle c;
                    c.type = t;
                    c.addr = (uint16_t)e.lo;
                    for (auto* r : m_.bus.respondersTo(c))
                        if (r == b.get()) return true;
                    return false;
                };
                std::string ports = fmtByte((uint8_t)e.lo);
                if (e.hi != e.lo) ports += "-" + fmtByte((uint8_t)e.hi);
                out << "  " << padRight(ports, (size_t)aw) << "  " << padRight(b->id, wId) << " "
                    << padRight(answers(Cycle::IoRead) ? "IN" : "--", 3) << " "
                    << padRight(answers(Cycle::IoWrite) ? "OUT" : "--", 3) << "    " << e.note
                    << "\n";
                any = true;
            }
        if (!any) out << "  (no board decodes any port)\n";
        if (what == "IO") return;
    }

    if (what == "IRQ" || what.empty()) {
        // Bare SHOW BUS gets the summary -- the wires that exist and anything wrong
        // with them. The full eight-row backplane is SHOW BUS IRQ's.
        showBusIrq(out, /*table=*/what == "IRQ");
        if (what == "IRQ") return;
    }

    if (what == "CONTENTION") {
        // Walk every address and ask who ACTUALLY drives. A phantom overlay is
        // not contention -- the shadowed board returns false from decodes(), so
        // it never appears here. That distinction falls out of the model; it is
        // not a special case (DESIGN.md 4.6).
        int found = 0;
        for (uint32_t A = 0; A <= 0xFFFF; ++A) {
            for (Cycle t : {Cycle::MemRead, Cycle::MemWrite}) {
                BusCycle c;
                c.type = t;
                c.addr = (uint16_t)A;
                auto who = m_.bus.respondersTo(c);
                if (who.size() > 1) {
                    std::string ids;
                    for (auto* b : who) ids += " " + b->id;
                    std::snprintf(buf, sizeof buf, "  %s %-5s driven by%s", fmtWord((uint16_t)A).c_str(),
                                  t == Cycle::MemRead ? "read" : "write", ids.c_str());
                    out << buf << "\n";
                    ++found;
                }
            }
            if (found > 32) {
                out << "  ... (more)\n";
                break;
            }
        }
        // Both directions: a board may answer IN without OUT, or OUT without IN (#1013).
        for (uint32_t P = 0; P <= 0xFF; ++P) {
            for (Cycle t : {Cycle::IoRead, Cycle::IoWrite}) {
                BusCycle c;
                c.type = t;
                c.addr = (uint16_t)P;
                auto who = m_.bus.respondersTo(c);
                if (who.size() > 1) {
                    std::string ids;
                    for (auto* b : who) ids += " " + b->id;
                    std::snprintf(buf, sizeof buf, "  port %s %-3s driven by%s",
                                  fmtByte((uint8_t)P).c_str(), t == Cycle::IoRead ? "IN" : "OUT",
                                  ids.c_str());
                    out << buf << "\n";
                    ++found;
                }
            }
        }
        if (!found) out << "  none.\n";
        return;
    }

    if (!what.empty() && what != "MAP" && what != "IO" && what != "IRQ") {
        out << "SHOW BUS [MAP|IO|IRQ|CONTENTION]\n";
        failed_ = true;
    }
}

void Monitor::showRoms(std::ostream& out) {
    char buf[512];
    struct Row {
        std::string name, file, size, crc, span, desc;
    };
    std::vector<Row> rows;
    for (const auto& r : builtinRoms()) {
        Image img;
        std::string err;
        Row row{r.name, r.file, "", "--------", "(failed to decode)",
                (r.desc && *r.desc) ? r.desc : ""};
        if (decodeRom(r, 0, img, err) && !img.empty()) {
            auto flat = img.flat();
            std::snprintf(buf, sizeof buf, "%s-%s", fmtWord(img.lo()).c_str(), fmtWord(img.hi()).c_str());
            row.span = buf;
            std::snprintf(buf, sizeof buf, "%08X", crc32(flat));
            row.crc = buf;
        }
        row.size = std::to_string(img.size());
        rows.push_back(std::move(row));
    }
    // Each column is as wide as its longest entry (never narrower than its header), so a
    // long name, a big size or an octal address span cannot push the columns after it.
    Row head{"name", "file", "size", "CRC32", "decodes", "description"};
    size_t wn = head.name.size(), wf = head.file.size(), ws = head.size.size(),
           wc = head.crc.size(), wd = head.span.size();
    for (const auto& r : rows) {
        wn = std::max(wn, r.name.size());
        wf = std::max(wf, r.file.size());
        ws = std::max(ws, r.size.size());
        wc = std::max(wc, r.crc.size());
        wd = std::max(wd, r.span.size());
    }
    // Header and rows share this, so the header can never drift from them. The description
    // is last, so a long one never disturbs the columns before it.
    auto line = [&](const Row& r) {
        std::snprintf(buf, sizeof buf, "%-*s %-*s %*s  %-*s  %-*s  %s", (int)wn, r.name.c_str(),
                      (int)wf, r.file.c_str(), (int)ws, r.size.c_str(), (int)wc, r.crc.c_str(),
                      (int)wd, r.span.c_str(), r.desc.c_str());
        out << buf << "\n";
    };
    line(head);
    for (const auto& r : rows) line(r);
    if (builtinRoms().empty()) out << "(none compiled in)\n";
    // WHERE IT CAME FROM is the DESCRIPTION column, which names the author, and the CRC32,
    // which identifies the image exactly. The line used to send the reader to docs/roms.md
    // -- a file in the source tree that is not in the release package, so for anyone holding
    // a package it was a pointer to nothing. Say where it is, and say it is not in here.
    out << "\nUse as: mount = \"builtin:<name>\".  The description names who wrote each one,\n"
           "and the CRC32 says exactly which image this is; full provenance is in the\n"
           "project's source tree, not in the package.\n";
}

// ---------------------------------------------------------------------------
// The CPU, as the monitor sees it.
//
// NOTHING BELOW KNOWS WHAT AN 8080 IS. It asks the machine for the active core,
// the core for its registers and its instruction set, and the registry for a
// disassembler by name. The day an 8085 or a Z80 card lands, REGS, SET REG, STEP,
// GO, BREAK and DISASM all work against it with no change here -- which is the
// entire payoff of making registers reflection (DESIGN.md 3.0.3).
// ---------------------------------------------------------------------------

CpuCore* Monitor::needCpu(std::ostream& err) {
    CpuCore* c = m_.cpu();
    if (!c) {
        // Not an internal error -- a fact about the machine. An empty backplane is
        // a machine you can build, and it is the one milestone 1a ran.
        err << "no CPU in this machine.  BOARDS ADD 8080 cpu0\n";
        failed_ = true;
    }
    return c;
}

bool Monitor::refuseHalted(CpuCore* cpu, std::ostream& out, bool finalOnly) {
    if (!cpu || !cpu->halted()) return false;
    if (finalOnly && !m_.debug.haltIsFinal()) return false;
    out << Debugger::haltedRefusal(fmtWord(cpu->pc())) << "\n";
    failed_ = true;
    return true;
}

// RESET ENDS THE HALT (#770): HLTA goes out, and the lamps stop reading a floating bus.
// No fetch is re-driven at the new PC: a board that counts the reads after a reset (a
// jump-start PROM, say) would see one the processor never made.
void Monitor::panelAfterReset() {
    m_.setHalted(false, false);
    m_.pump();
}

bool Monitor::intsOff() {
    CpuCore* c = m_.cpu();
    return c && !c->interruptsEnabled();
}

// PEEK, never read: a disassembly must not consume a byte from a UART that happens
// to live in the range you asked about (DESIGN.md 10.2). The status line goes
// through here too -- and IT would be the one to eat the console's own input.
Insn Monitor::insnAt(uint32_t at, const Disassembler& d) {
    auto peek = [this](uint16_t a) { return m_.bus.peek(a); };
    return d.at((uint16_t)at, peek, octalMode() ? 8 : 16);
}

// Substitute a symbol for a 16-bit operand address: `CALL 0005` -> `CALL BDOS`. The
// decoder tells us the operand's VALUE (in.operand, when in.operandBits == 16) -- a
// JMP/CALL/LXI immediate or a JR target, the one operand a name can stand for -- so
// we look the symbol up by value and splice it in for the rendered number. Rendering
// the number the same way the decoder did (fmtWord) and finding THAT is what makes
// this work whether the operand reads `0005` (hex) or `000 005` (split octal). No
// symbols loaded, no word operand, or no match: the text is returned untouched, so a
// symbol-less machine disassembles exactly as before.
std::string Monitor::annotateOperands(const Insn& in) const {
    if (m_.syms.empty() || in.operandBits != 16) return in.text;
    std::string name = m_.syms.operandName(in.operand);
    if (name.empty()) return in.text;
    std::string rendered = fmtWord(in.operand);
    size_t p = in.text.rfind(rendered);  // the operand is the trailing token
    if (p == std::string::npos) return in.text;
    return in.text.substr(0, p) + name + in.text.substr(p + rendered.size());
}

uint8_t Monitor::disasmLine(uint32_t at, const Disassembler& d, std::ostream& out) {
    auto peek = [this](uint16_t a) { return m_.bus.peek(a); };
    Insn in = insnAt(at, d);

    // A program label at this address heads its own line, the way an assembler listing
    // prints it -- so a jump destination reads as a name in the body AND announces
    // itself where it lands. Labels only (labelsAt), never an EQU: a constant that
    // happens to equal a code address must not print a phantom header.
    for (const std::string& label : m_.syms.labelsAt(at)) out << label << ":\n";

    std::string bytes;
    for (int i = 0; i < in.len; ++i) {
        bytes += fmtByte(peek((uint16_t)(at + (uint32_t)i)));
        bytes += ' ';
    }

    // Pad the byte column to the widest instruction (three bytes), each byte being
    // its digits plus a trailing space -- so the mnemonics line up in octal (four
    // columns a byte) as they always did in hex (three).
    int w = 3 * (byteWidth() + 1);
    char buf[96];
    std::snprintf(buf, sizeof buf, "%s  %-*s %s", fmtWord((uint16_t)at).c_str(), w, bytes.c_str(),
                  annotateOperands(in).c_str());
    out << buf << "\n";
    return in.len;
}

// ONE LINE, DDT/SID style -- because three lines is what you read when you wanted
// to glance:
//
//     C0Z1M0E1I0 A=3F BC=0000 DE=00FF HL=8000 SP=0100 IE=1 PC=0102  MOV A,B
//
// Still generic over registers(). The core said which registers are lamps, what to
// call them, and in what order (RegShow, cpu.h); this code has never heard of an
// accumulator, and a Z80 or a 6502 gets its own line here on the day it lands.
//
// No address and no hex bytes on the instruction -- PC= just told you the address,
// and the bytes are what DISASM is for.
std::string Monitor::regLine(const std::vector<RegDef>& regs,
                             const std::function<uint32_t(size_t)>& valueAt,
                             const std::string& insn) {
    // A core may split its status across more than one line (RegDef::line) when it
    // has more registers than a terminal width holds -- the Z80 does. Each line keeps
    // the same DDT/SID format: its own flags first, then its fields. The instruction
    // is appended after whichever line carries PC (pcLine), so a core is free to put
    // PC anywhere and still read "... PC=xxxx  <insn>" -- it need not be the last line.
    struct Line { std::string flags, fields; };
    std::vector<Line> lines;
    auto lineFor = [&lines](int idx) -> Line& {
        if (idx < 0) idx = 0;
        while ((int)lines.size() <= idx) lines.push_back({});
        return lines[(size_t)idx];
    };
    int pcLine = 0;
    char buf[32];
    for (size_t i = 0; i < regs.size(); ++i) {
        const RegDef& r = regs[i];
        if (r.name == "PC") pcLine = r.line < 0 ? 0 : r.line;
        Line& L = lineFor(r.line);
        switch (r.show) {
        case RegShow::Off:
            break;
        case RegShow::Flag:
            std::snprintf(buf, sizeof buf, "%s%u", r.shown().c_str(), valueAt(i) ? 1u : 0u);
            L.flags += buf;
            break;
        case RegShow::Field:
            // A register narrower than a nibble has no hex digit to print; say the
            // number. That is IE, and anything like it a later core brings.
            if (r.bits < 4)
                std::snprintf(buf, sizeof buf, "%s%c%u ", r.shown().c_str(), r.sep, valueAt(i));
            else if (octalMode()) {
                // A wire register in split octal -- a byte in three digits, a word in
                // two byte-groups. Hex keeps the exact %0*X below, so it does not move.
                std::string val = r.bits <= 8 ? fmtByte((uint8_t)valueAt(i))
                                              : fmtWord((uint16_t)valueAt(i));
                std::snprintf(buf, sizeof buf, "%s%c%s ", r.shown().c_str(), r.sep, val.c_str());
            } else
                std::snprintf(buf, sizeof buf, "%s%c%0*X ", r.shown().c_str(), r.sep, r.bits / 4,
                              valueAt(i));
            L.fields += buf;
            break;
        }
    }

    std::string s;
    for (size_t li = 0; li < lines.size(); ++li) {
        std::string part = lines[li].flags;
        if (!lines[li].flags.empty() && !lines[li].fields.empty()) part += " ";
        part += lines[li].fields;
        // The PC line keeps its trailing space, which is the gap before the appended
        // instruction -- exactly as the single-line case always did. Every other line
        // has served its purpose; drop the trailing pad.
        if ((int)li == pcLine && !insn.empty())
            part += " " + insn;
        else
            while (!part.empty() && part.back() == ' ') part.pop_back();
        if (li) s += "\n";
        s += part;
    }
    return s;
}

void Monitor::showRegs(std::ostream& out) {
    CpuCore* c = m_.cpu();
    if (!c) return;

    std::string insn;
    if (const Disassembler* d = disassemblerFor(c->isa()))
        insn = annotateOperands(insnAt(c->pc(), *d));

    auto regs = c->registers();
    out << regLine(regs, [&regs](size_t i) { return regs[i].get(); }, insn) << "\n";
}

// The recorded twin of showRegs: the same DDT line, rebuilt from an InsnRec. The
// register line pairs the active core's register LAYOUT with the record's stored
// VALUES (index for index -- exact for the usual single-core machine). The mnemonic
// is disassembled from the bytes that ACTUALLY ran at that PC, handed to the decoder
// through a peek over the record, so overwritten code still reads as what executed.
std::string Monitor::renderInsn(const Debugger::InsnRec& rec) {
    CpuCore* c = m_.cpu();
    if (!c) return "";

    std::string insn;
    if (const Disassembler* d = disassemblerFor(c->isa())) {
        auto peek = [&rec](uint16_t a) -> uint8_t {
            uint16_t off = (uint16_t)(a - rec.pc);
            return off < rec.nbytes ? rec.bytes[off] : (uint8_t)0;
        };
        insn = annotateOperands(d->at(rec.pc, peek, octalMode() ? 8 : 16));
    }

    auto regs = c->registers();
    return regLine(
        regs, [&rec](size_t i) { return i < rec.regs.size() ? rec.regs[i] : 0u; }, insn);
}

// What stopped it, said out loud. A run that just... comes back, with no reason
// given, is a debugger you cannot trust.
static void reportStop(const RunResult& r, const Debugger& dbg, std::ostream& out,
                       bool intsOff, const std::string& until, uint32_t timeoutSec) {
    char buf[120];
    switch (r.why) {
    case StopReason::Breakpoint: {
        std::string what = "?";
        for (const Breakpoint& b : dbg.breakpoints())
            if (b.id == r.bp) what = b.describe();
        std::snprintf(buf, sizeof buf, "breakpoint %d (%s) -- stopped at %s", r.bp,
                      what.c_str(), fmtWord(r.pc).c_str());
        out << buf << "\n";
        break;
    }
    case StopReason::Halted:
        // Two reasons nothing can end it, and they read differently: after DI the
        // processor takes no interrupt at all; with interrupts on, no board will raise one.
        std::snprintf(buf, sizeof buf,
                      intsOff ? "HLT at %s with interrupts disabled. RESET ends the halt."
                              : "HLT at %s, and nothing can interrupt it -- no board is pulling "
                                "pINT. RESET ends the halt.",
                      fmtWord(r.pc).c_str());
        out << buf << "\n";
        break;
    case StopReason::Attn:
        // ATTN IS NOT A FAULT. You asked for the keyboard back, and the machine is
        // exactly where you left it -- so say that, and say how to go on.
        std::snprintf(buf, sizeof buf, "STOP -- the machine is still at %s. RUN resumes.",
                      fmtWord(r.pc).c_str());
        out << buf << "\n";
        break;
    case StopReason::InputEnded:
        std::snprintf(buf, sizeof buf,
                      "input ended -- the machine is still at %s. RUN resumes.", fmtWord(r.pc).c_str());
        out << buf << "\n";
        break;
    case StopReason::StopRequested:
        out << "^C -- stopped at the instruction boundary. The machine is intact.\n";
        break;
    case StopReason::WindowClosed:
        // CLOSING THE WINDOW IS NOT QUITTING. It stops the guest and gives you the
        // prompt -- the machine is untouched and the window is still there, so say
        // both, and say how to go on and how to actually leave.
        std::snprintf(buf, sizeof buf,
                      "window closed -- the machine is still at %s. RUN resumes; QUIT exits.",
                      fmtWord(r.pc).c_str());
        out << buf << "\n";
        break;
    case StopReason::NoCpu:
        out << "no CPU in this machine.  BOARDS ADD 8080 cpu0\n";
        break;
    case StopReason::StepTarget:
        // NEXT stepped over the CALL/RST and landed on the return address. There is
        // nothing to announce -- the NEXT handler shows the registers, exactly as a
        // single STEP would. runMachine also filters this out before calling here,
        // so this case only ever fires if some other path reports a StepTarget stop.
        break;
    case StopReason::Steps:
        break;
    case StopReason::Unclaimed:
        // SET BUS UNCLAIMED=HALT caught the guest reaching a port no board decodes --
        // the hang this diagnostic exists to find (DESIGN.md 4.6.1). The warning line
        // with the exact PC is in the bus log, flushed right after this.
        std::snprintf(buf, sizeof buf,
                      "stopped: %s port 0x%02X, which no board decodes -- see the warning "
                      "below. RUN resumes.",
                      r.write ? "OUT to" : "IN from", r.port);
        out << buf << "\n";
        break;
    case StopReason::TapeStop: {
        // BREAK TAPE STOP fired: a cassette deck reached its auto-stop mark, so the load
        // has landed and the head is parked. Name the breakpoint the same way the ordinary
        // Breakpoint case does -- describe() renders "tape stop" from the one table.
        std::string what = "tape stop";
        for (const Breakpoint& b : dbg.breakpoints())
            if (b.id == r.bp) what = b.describe();
        std::snprintf(buf, sizeof buf, "breakpoint %d (%s) -- tape auto-stop, stopped at %s",
                      r.bp, what.c_str(), fmtWord(r.pc).c_str());
        out << buf << "\n";
        break;
    }
    case StopReason::Matched:
        // RUN ... UNTIL (#1041). The text is shown as the operator wrote it, escapes and
        // all, so the line names the one they can find in their own file.
        out << "UNTIL \"" << until << "\" matched -- the guest waits for a key at "
            << fmtWord(r.pc) << ".\n";
        break;
    case StopReason::Timeout:
        out << "timeout after " << timeoutSec << " s";
        if (!until.empty()) out << " -- UNTIL \"" << until << "\" did not match";
        out << ". The machine is still at " << fmtWord(r.pc) << ". RUN resumes.\n";
        break;
    }
}

// ---------------------------------------------------------------------------
// exec
// ---------------------------------------------------------------------------

bool Monitor::exec(const std::string& line, std::ostream& out) {
    // A leading `!` is the shell escape: everything after it is handed to the host shell
    // VERBATIM, spaces and all. It is caught HERE, ahead of tokenize(), because tokenize
    // would split the line on spaces and treat a `#` or `;` as a comment -- and none of
    // that is the monitor's business to do to a shell command. The terminal is already in
    // the operator's own cooked mode at this point (the line editor's raw mode is scoped
    // to its read() and long since given back, src/cli/lineedit.cpp), so an interactive
    // program like `vi` inherits a normal terminal with nothing for us to set up or undo.
    if (size_t bang = line.find_first_not_of(" \t");
        bang != std::string::npos && line[bang] == '!') {
        std::string sh = line.substr(bang + 1);
        if (sh.find_first_not_of(" \t") == std::string::npos) {
            out << "  !<command>  -- run <command> in your host shell"
                   "   e.g. !ls, !vi HELLO.PRN\n";
            return true;
        }
        // Under --mcp, stdout is the JSON-RPC channel. The child inherits it, so whatever
        // it prints lands between the server's messages and breaks the client (issue #915).
        // The caller is a program, not a person at a shell, so `!` is refused there.
        if (mcpMode_) {
            out << "! -- the host shell is not available under --mcp.\n";
            failed_ = true;
            return true;
        }
        if (std::system(nullptr) == 0) {  // no command processor to hand it to
            out << "! -- no host shell is available.\n";
            failed_ = true;
            return true;
        }
        out.flush();
        std::cout.flush();  // our text lands before the child's, not tangled with it
        int rc = std::system(sh.c_str());
        (void)rc;  // the child's own exit status is the user's business, not ours
        return true;
    }

    auto a = tokenize(line);
    if (a.empty()) return true;

    // TYPED-AT-THE-PROMPT commands resolve their file paths against the MACHINE's own
    // directory (inputBase, at fileDepth_ == 0), so `MOUNT scratch.dsk` finds the disk
    // beside the machine you loaded -- the same folder its own `mount =` names. A board
    // opens a mount through its config dir (b->resolvePath), so stamp every board with
    // that base now, before the command runs. While a FILE is running (fileDepth_ > 0)
    // runLines has already stamped each board with the file's directory; leave it be.
    if (fileDepth_ == 0)
        for (const auto& b : m_.boards()) b->setConfigDir(m_.dir);

    // `.` REPEATS THE LAST COMMAND. Caught here -- after tokenize, before
    // resolveCommand (which would call it unknown) -- so a single keystroke walks
    // forward through the continuing verbs: bare DISASM/DUMP resume their cursor and
    // STEP steps again, so `.` `.` `.` keeps going. It runs quietly, with no echo of
    // the line it repeats. A `.` is never recorded as lastLine_, so pressing it again
    // re-runs the ORIGINAL command, not the previous `.` -- and cannot loop.
    if (a[0] == ".") {
        if (lastLine_.empty()) {
            out << ".  -- nothing to repeat yet.\n";
            return true;  // benign, even in a script: not a failure
        }
        return exec(lastLine_, out);
    }
    lastLine_ = line;  // a real command -- remember it for the next `.`

    // Every command word goes through prefix resolution (cli/commands.cpp), so
    // `D`, `DU`, `DUM` and `DUMP` are the same command and nothing below this line
    // knows that abbreviation exists. From here on `cmd` is a full command name.
    std::string cmd;
    const CommandDef* c = nullptr;  // the resolved command; carries its own usage line
    if (a[0] == "?") {
        cmd = "HELP";
    } else {
        c = resolveCommand(a[0]);
        if (!c) {
            // THE STATIC MENU HAS SAID NO -- so now, and only now, ask the cards.
            // A verb like REWIND exists exactly while the card that brings it is in
            // a slot, which is why it cannot live in the table above.
            if (boardCommand(a, out)) return true;

            out << upper(a[0]) << ": unknown command. HELP lists them.\n";
            failed_ = true;
            return true;
        }
        if (!c->built) {
            // It RESOLVES but is not here yet, and says so. That is the whole
            // reason it is in the table: `S` means STEP from today, and will not
            // silently stop meaning SHOW the day the CPU lands.
            out << c->name << ": not implemented yet -- waiting on " << c->waiting << ".\n";
            failed_ = true;
            return true;
        }
        cmd = c->name;
    }
    char buf[256];

    auto need = [&](size_t n, const char* usage) {
        if (a.size() < n) {
            out << "usage: " << usage << "\n";
            failed_ = true;
            return false;
        }
        return true;
    };

    // --- ROM: pull the qualifier out of anywhere in the line (DESIGN.md 10.2)
    //
    // "This write may program a ROM." It is the PROM burner, and it is a WRITE-side
    // qualifier only -- LOAD, DEPOSIT, FILL, MOVE. Nothing on the read side takes it,
    // because a ROM decodes reads perfectly well and always did: EXAMINE, DUMP, SAVE,
    // SEARCH and COMPARE see a ROM through the bus without being asked twice.
    //
    // THIS USED TO BE `RAW <id>`, and it used to name a board and address that board's
    // store by a LOCAL OFFSET (Patrick, 2026-07-17: board-local offsets are out as too
    // confusing -- every address refers to the one 64K address space). Two
    // things fell out of that. The board id went, because through the bus you never
    // name a board -- the address picks it -- so naming one carried no information the
    // address did not already carry. And the read side went, because it existed only to
    // reach a store the bus could not see: a bank that is not selected, or a phantomed
    // board. Both of those are PROPERTIES (SET mem0 bank=3, SET mem0 phantom=...), and
    // selecting the thing you want to look at is what the guest has to do too.
    //
    // What is left is the one thing a bus cycle genuinely cannot do (§4.2): put a byte
    // into a ROM. You pull the chip and put it in a programmer; that is not a bus
    // operation, and this word is that programmer.
    bool romOverride = false;
    for (size_t i = 1; i < a.size(); ++i) {
        if (is(a[i], "ROM")) {
            romOverride = true;
            a.erase(a.begin() + i);
            break;
        }
    }
    auto rd = [&](uint32_t x) -> uint8_t { return m_.bus.memRead((uint16_t)x); };

    // The burner itself is Machine::burn -- MCP programs ROM through the same call, and
    // two copies of "which chip is this?" would be two copies that drift.
    auto burn = [&](uint32_t A, uint8_t v, std::string& why) -> bool {
        return m_.burn((uint16_t)A, v, why);
    };

    if (cmd == "QUIT") {
        quit_ = true;
        return false;
    }

    if (cmd == "DISPLAY") {
        // Close every video window, NOW -- the way to clear the screen of a window from a
        // front end that is not going away, such as an --mcp server, whose process outlives
        // the work for the whole of its client's session. Nothing about the guest changes.
        // The windows stay shut, even if their boards draw, until the next run: RUN here, or
        // run, start or step under --mcp (host/display.h, closeUntilRun).
        if (!need(2, "DISPLAY CLOSE")) return true;
        if (!is(a[1], "CLOSE")) {
            out << "DISPLAY " << upper(a[1]) << ": DISPLAY CLOSE is the only form. "
                << "Picture settings are SET DISPLAY.\n";
            failed_ = true;
            return true;
        }
        const bool any = g_display && g_display->hasWindow();
        if (g_display) g_display->closeUntilRun();
        out << (any ? "video windows closed until the next run.\n" : "no video window is open.\n");
        return true;
    }

    // ---------------- HELP ----------------
    //
    // BOTH FORMS ARE GENERATED FROM THE COMMAND TABLE. A hand-written help text is
    // a second list of commands, and a second list of commands is a list that is
    // wrong. The abbreviation is DERIVED (commands.cpp), never stored, so it is
    // right by construction and stays right when the table is reordered.
    //
    // Bare HELP lists the NAMES AND NOTHING ELSE. When you type HELP you are almost
    // always hunting for a name you half-remember, and a wall of usage lines is the
    // worst possible shape for that -- it does not fit on a screen, so the thing you
    // were looking for scrolls off the top. The whole set fits in a few lines now.
    // `HELP <cmd>` is where the usage and the examples live.
    if (cmd == "HELP") {
        if (a.size() >= 2) {
            const CommandDef* h = (a[1] == "?") ? resolveCommand("HELP") : resolveCommand(a[1]);

            // The cards, in the same order the resolver asks them: built-ins first,
            // always. `HELP REW` has to reach the cassette, or a verb you can type is
            // a verb you cannot look up.
            //
            // `found` OUTLIVES the pointer into it. See boardVerbs().
            bool                    fromBoard = false;
            std::vector<CommandDef> found;
            if (!h) {
                std::string w = upper(a[1]);
                for (auto& v : boardVerbs())
                    if (found.empty() && std::string(v.second.name).compare(0, w.size(), w) == 0)
                        found.push_back(v.second);
                if (!found.empty()) {
                    h         = &found[0];
                    fromBoard = true;
                }
            }
            if (!h) {
                out << upper(a[1]) << ": no such command. HELP lists them.\n";
                failed_ = true;
                return true;
            }

            // A FORM WITH A TOPIC OF ITS OWN gets the whole topic, not a narrow:
            // `HELP SET CONSOLE` is the console's full help (commands.h, HelpTopic).
            if (!fromBoard && a.size() >= 3)
                if (const HelpTopic* t = findHelpTopic(h->name, a[2])) {
                    std::string d = expandHelp(t->detail, endpointHelp(), keyListHelp(MemoryBoard::regionKeys()));
                    out << "\n  " << t->usage << "\n\n  ";
                    for (char ch : d) {
                        out << ch;
                        if (ch == '\n') out << "  ";
                    }
                    out << "\n\n";
                    return true;
                }

            // EXTRA WORDS NARROW THE ANSWER. `HELP SHOW BOARD` asked about one
            // sub-level, not the whole of SHOW -- so keep only the detail lines that
            // begin with the words you typed. We do NOT keep a second list to do this:
            // the detail block is already one line per sub-command (commands.cpp), each
            // starting `NAME <sub> ...`, so filtering it IS reading the one authoritative
            // source. A command whose detail is prose matches nothing and falls back to
            // the whole block -- the same text you get today, never an error.
            std::string detail   = h->detail ? h->detail : "";
            bool        narrowed = false;
            if (h->detail && a.size() > 2 && !fromBoard) {
                std::string       kept;
                std::string       block = h->detail;
                for (size_t start = 0; start <= block.size();) {
                    size_t      nl   = block.find('\n', start);
                    std::string ln   = block.substr(
                        start, nl == std::string::npos ? std::string::npos : nl - start);
                    start = (nl == std::string::npos) ? block.size() + 1 : nl + 1;

                    std::vector<std::string> words = tokenize(ln);
                    // A real sub-command line leads with the command's own name.
                    bool match = !words.empty() && upper(words[0]) == upper(h->name);
                    for (size_t k = 2; match && k < a.size(); ++k) {
                        std::string typed = upper(a[k]);
                        match = (k - 1 < words.size()) &&
                                upper(words[k - 1]).compare(0, typed.size(), typed) == 0;
                    }
                    if (match) {
                        if (!kept.empty()) kept += "\n";
                        kept += ln;
                    }
                }
                if (!kept.empty()) {
                    detail   = kept;
                    narrowed = true;
                }
            }

            out << "\n  " << (fromBoard ? boardAbbreviation(*h) : abbreviation(*h)) << "\n";
            // The synopsis lists every sibling, so it only helps at the top level; once
            // you have narrowed to a sub-level the kept detail line IS the grammar.
            if (!narrowed) out << "  " << h->usage << "\n";
            if (!h->built)
                out << "\n  NOT IMPLEMENTED YET -- waiting on " << h->waiting << ".\n"
                    << "  It resolves today so that its abbreviation cannot change under\n"
                    << "  your fingers once it lands.\n";
            if (!detail.empty()) {
                out << "\n";
                // Indent every line of the detail block by two, including the examples.
                std::string d = detail;

                // `{endpoints}` is the ONE thing a help string may not spell out for
                // itself. CommandDef::detail is a `const char*` literal -- it cannot
                // call endpointHelp() -- so CONNECT's help used to carry a hand-copied
                // list, and it rotted: it still said "socket: and serial: are coming"
                // long after resolveEndpoint() implemented both. A literal that
                // DUPLICATES a list someone else owns is a second schema, and it drifts.
                // So the literal names the token and the printer asks the owner.
                // {topic:...} is the same idea for a shortcut: CONSOLE prints SET
                // CONSOLE's text instead of keeping a copy of it (commands.h).
                d = expandHelp(d, endpointHelp(), keyListHelp(MemoryBoard::regionKeys()));

                out << "  ";
                for (char ch : d) {
                    out << ch;
                    if (ch == '\n') out << "  ";
                }
                out << "\n";
            }
            out << "\n";
            return true;
        }

        // The list. Names only, ALPHABETICAL, reading left to right across the row.
        // The table itself is in priority order (commands.cpp), and printing it in
        // that order made the list unusable for its one job: you come here hunting a
        // name you half-remember, and hunting means scanning, and scanning needs the
        // alphabet. Priority order is a fact about the RESOLVER, not about the reader.
        // Sorting a copy of the pointers leaves the table -- and every abbreviation
        // derived from it -- untouched.
        std::vector<const CommandDef*> sorted;
        for (const CommandDef& cd : commands()) sorted.push_back(&cd);
        std::sort(sorted.begin(), sorted.end(),
                  [](const CommandDef* x, const CommandDef* y) {
                      return std::string(x->name) < std::string(y->name);
                  });

        out << "\n";
        int  col       = 0;
        bool anyUnbuilt = false;
        for (const CommandDef* cd : sorted) {
            std::string shown = abbreviation(*cd);
            if (!cd->built) {
                shown += "*";
                anyUnbuilt = true;
            }
            std::snprintf(buf, sizeof buf, "  %-16s", shown.c_str());
            out << buf;
            if (++col == 4) {
                out << "\n";
                col = 0;
            }
        }
        if (col) out << "\n";
        out << "\n  Type the part before the [brackets].";
        // The `*` legend only earns its line when something is actually starred --
        // and nothing is today. It reappears by itself the day a command is reserved
        // built=false again.
        if (anyUnbuilt) out << "  * = not built yet; it will say so.";
        out << "\n  HELP <command> for the usage and examples -- e.g. HELP DUMP.\n"
               "  . repeats your last command -- e.g. DI to disassemble, then . . . to keep going.\n"
               "  !<command> runs a command in your host shell -- e.g. !vi HELLO.PRN.\n\n"
               "  Numbers: on the wire is HEX (addresses, ports, bytes) -- or OCTAL\n"
               "  under SET CONSOLE base=octal; never on the wire is DECIMAL (counts,\n"
               "  widths, sizes). 0x/$/h force hex, 0o/q force octal, # forces decimal,\n"
               "  and a K/M suffix is always decimal.\n";

        // ---- AND THE VERBS THE CARDS BROUGHT WITH THEM ----
        //
        // Listed SEPARATELY, and never folded into the table above, because they are
        // not the same kind of thing: these exist only while the card that brings
        // them is in a slot. Pull the 88-ACR and REWIND is gone -- correctly, because
        // there is then nothing in the machine that can rewind.
        auto verbs = boardVerbs();
        if (!verbs.empty()) {
            out << "\n  From the boards in the machine right now:\n\n";
            for (auto& v : verbs) {
                std::snprintf(buf, sizeof buf, "  %-16s %s", boardAbbreviation(v.second).c_str(),
                              v.second.usage);
                out << buf << "  (" << v.first << ")\n";
            }
            out << "\n";
        }
        return true;
    }

    // ---------------- BOARD ----------------
    if (cmd == "BOARDS") {
        // A bare BOARDS is the list. It is the question people actually ask, and
        // making them type the word LIST to ask it is a toll booth. A given word
        // resolves by prefix -- `BOARDS REM` reaches REMOVE -- the way every command
        // word abbreviates; an unrecognised one stays as typed and hits the usage line.
        std::string sub = (a.size() < 2) ? "LIST"
                        : resolveKeyword(a[1], {"LIST", "ADD", "REMOVE", "TYPES", "TYPE"});
        if (sub.empty()) sub = upper(a[1]);

        if (sub == "TYPES" || sub == "TYPE") {
            // The catalog of board TYPES moved to SHOW, next to SHOW MACHINES: both answer
            // "what can I build?", so they belong together. A bare BOARDS is the backplane
            // you have; the things you could add are one SHOW away.
            out << "the board types moved to SHOW BOARDS (and SHOW BOARD <type> for one).\n";
            return true;
        }
        if (sub == "LIST") {
            if (m_.boards().empty()) {
                out << "(empty backplane)\n";
                return true;
            }
            showBoards(out, m_);
            return true;
        }
        if (sub == "ADD") {
            if (!need(4, "BOARDS ADD <type> <id> [key=value ...]")) return true;
            std::string err;
            Board* b = m_.add(a[2], a[3], err);
            if (!b) {
                out << err << "\n";
                failed_ = true;
                return true;
            }
            // A path in its settings starts from the same folder as in a SET. exec() and
            // runLines() stamped the boards that were there before this one.
            b->setConfigDir(inputBase());
            // A board is added whole or not at all. One bad word -- a key the board
            // does not have, a value it refuses, or a word that is not key=value --
            // takes the board out again, so no half-set board is left on the bus.
            for (size_t i = 4; i < a.size(); ++i) {
                size_t eq = a[i].find('=');
                std::string e2;
                if (eq == std::string::npos || eq == 0) {
                    e2 = a[i] + ": not a key=value property";
                } else {
                    std::string k = a[i].substr(0, eq), v = a[i].substr(eq + 1);
                    if (fileDepth_ == 0) v = expandTyped(b->properties(), k, v);
                    if (setProperty(*b, k, v, e2)) continue;
                }
                std::string id = b->id, e3;
                m_.remove(id, e3);
                out << e2 << "\n" << id << ": not added\n";
                failed_ = true;
                return true;
            }
            // `connect=console` among them takes the console, as CONNECT does (issue #1100).
            for (const auto& u : b->units()) takeConsoleFor(*b, u.name, nullptr, out);
            out << b->id << ": " << b->type() << " added\n";
            return true;
        }
        if (sub == "REMOVE") {
            if (!need(3, "BOARDS REMOVE <id>")) return true;
            // Through board(), like every other command that names a card -- so
            // `BOARDS REMOVE ACR` reaches the same acr0 that `SHOW ACR` does, and an
            // ambiguous name is refused BEFORE anything is pulled out of the
            // backplane. Then remove by the id the CARD has, not the one that was
            // typed: it is the card we found, not the string.
            Board* b = board(a[2], out);
            if (!b) return true;
            std::string id = b->id;
            std::string err;
            if (!m_.remove(id, err)) {
                out << err << "\n";
                failed_ = true;
            } else {
                out << id << ": removed\n";
            }
            return true;
        }
        out << "BOARDS [LIST]|ADD <type> <id> [k=v...]|REMOVE <id>\n";
        failed_ = true;
        return true;
    }

    // ---------------- REGION ----------------
    // Populating a card interactively. Note this goes through the SAME generic
    // loadSubUnit() door the TOML loader uses -- so the monitor learns nothing about
    // what a region is, and `REGION ADD mem0 typ=ram` is refused here in the same words,
    // off the same declaration, as it would be in a machine file. A board that grows a
    // different sub-unit table next year needs no change here.
    if (cmd == "REGION") {
        if (!need(3, "REGION ADD <id> type=ram|rom at=<addr> [<key>=<value>...]")) return true;
        if (!is(a[1], "ADD")) {
            out << "REGION ADD <id> type=ram|rom at=<addr> [<key>=<value>...]\n";
            failed_ = true;
            return true;
        }
        Board* b = board(a[2], out);
        if (!b) return true;
        KeyValues kv;
        for (size_t i = 3; i < a.size(); ++i) {
            size_t eq = a[i].find('=');
            if (eq == std::string::npos) {
                out << "expected key=value, got '" << a[i] << "'\n";
                failed_ = true;
                return true;
            }
            // No rewriting on the way through. `at` is hex and `size` is decimal
            // because of what they ARE, and the board's parser knows that -- the
            // CLI used to prepend "0x" to `at` here, which meant two places had an
            // opinion about the base and only one of them was ever right.
            std::string k = a[i].substr(0, eq), v = a[i].substr(eq + 1);
            if (fileDepth_ == 0) v = expandTyped(b->subUnitProperties(kRegionTable), k, v);
            kv.push_back({std::move(k), std::move(v)});
        }
        std::string err;
        if (!b->loadSubUnit(kRegionTable, kv, err)) {
            out << b->id << ": " << err << "\n";
            failed_ = true;
            return true;
        }
        if (auto* mem = dynamic_cast<MemoryBoard*>(b)) {
            size_t u = mem->regions().size() - 1;
            out << b->id << ":" << u << ": " << mem->regions()[u].describe() << "\n";
        }
        return true;
    }

    // ---------------- SHOW / SET ----------------
    if (cmd == "SHOW") {
        if (!need(2, "SHOW <id>[:<unit>] | SHOW BOARDS | SHOW BOARD <type> | SHOW MACHINES"
                     " | SHOW MACHINE [<name>] | SHOW BUS [MAP|IO|IRQ|CONTENTION] | SHOW ROMS"
                     " | SHOW MOUNTS | SHOW PATHS | SHOW DEBUG | SHOW JOYSTICKS | SHOW SERIAL"
                     " | SHOW CLOCK | SHOW VERSION"))
            return true;
        // The selector resolves by prefix -- `SHOW MOU` reaches MOUNTS, `SHOW VER` VERSION --
        // built-ins first, exactly the ordering the top-level dispatcher keeps (a keyword
        // wins over a board id at the same letters, which is the documented safety property).
        // A word that prefixes no keyword stays as typed and falls through to `board()` below,
        // so `SHOW acr0` and `SHOW d7a0` still inspect a board.
        std::string sub = resolveKeyword(a[1],
            {"BUS", "ROMS", "MOUNTS", "MOUNT", "PATHS", "PATH", "PWD", "CONSOLE", "DEBUG",
             "VERSION", "BUILD", "DISPLAY", "VIDEO", "WINDOW", "TERMINAL", "JOYSTICKS",
             "JOYSTICK", "JOY", "SERIAL", "SYMBOLS", "SYMBOL", "SYM", "BOARDS", "BOARD", "MACHINES",
             "MACHINE", "CLOCK", "TIME"});
        if (sub.empty()) sub = upper(a[1]);
        // Reject trailing junk uniformly: a subcommand that has consumed all the arguments
        // it understands must report the first leftover token, not silently drop it -- a
        // silent drop makes `SHOW cpu regs` look like it answered the question it was asked.
        // Each leaf states its own ceiling; the plain board id (the fallthrough) takes none.
        auto tooMany = [&](size_t max) {
            if (a.size() > max) {
                out << "SHOW: unexpected '" << a[max] << "'\n";
                failed_ = true;
                return true;
            }
            return false;
        };
        if (sub == "BUS") {
            if (tooMany(3)) return true;
            showBus(a, out);
            return true;
        }
        if (sub == "ROMS") {
            if (tooMany(2)) return true;
            showRoms(out);
            return true;
        }
        // MOUNT and MOUNTS both, because the operator is coming here from the MOUNT verb
        // and making them find the S is a toll booth (the same reason BOARDS needs no LIST).
        if (sub == "MOUNTS" || sub == "MOUNT") {
            if (tooMany(2)) return true;
            showMounts(out);
            return true;
        }
        if (sub == "PATHS" || sub == "PATH" || sub == "PWD") {
            if (tooMany(2)) return true;
            showPaths(out);
            return true;
        }
        if (sub == "CONSOLE") {
            if (tooMany(2)) return true;
            showConsole(out);
            return true;
        }
        if (sub == "DEBUG") {
            if (tooMany(2)) return true;
            showDebug(out);
            return true;
        }
        // TIME as well as CLOCK: the question is asked both ways ("what time is it in
        // there", "how fast is the clock"), and this one command answers both.
        if (sub == "CLOCK" || sub == "TIME") {
            if (tooMany(2)) return true;
            showClock(out);
            return true;
        }
        // BUILD as well as VERSION: half the time the question being asked is "which
        // build is this", and the operator should not have to guess our noun.
        if (sub == "VERSION" || sub == "BUILD") {
            if (tooMany(2)) return true;
            showVersion(out);
            return true;
        }
        if (sub == "DISPLAY" || sub == "VIDEO" || sub == "WINDOW") {
            if (tooMany(2)) return true;
            showDisplay(out);
            return true;
        }
        if (sub == "TERMINAL") {
            if (tooMany(2)) return true;
            showTerminal(out);
            return true;
        }
        if (sub == "JOYSTICKS" || sub == "JOYSTICK" || sub == "JOY") {
            if (tooMany(2)) return true;
            showJoysticks(out);
            return true;
        }
        if (sub == "SERIAL") {
            if (tooMany(2)) return true;
            showSerial(out);
            return true;
        }
        if (sub == "SYMBOLS" || sub == "SYMBOL" || sub == "SYM") {
            if (tooMany(3)) return true;
            showSymbols(a, out);
            return true;
        }
        if (sub == "BOARDS" || sub == "BOARD") {
            if (tooMany(4)) return true;
            // The board catalog -- what you can ADD. Plural BOARDS is the whole list, one
            // aligned row per type with its one-line summary; singular BOARD <type> drills
            // into one: its full description, then its properties. Either
            // spelling works with or without a name -- the presence of the name decides.
            // This lives beside SHOW MACHINES: both answer "what can I build?".
            const auto types = boardTypes();
            const int width = 78;  // the monitor's working screen; wider text is a nuisance

            if (a.size() >= 3) {
                const std::string want = lowerAscii(a[2]);
                const BoardType* t = nullptr;
                for (const auto& e : types)
                    if (lowerAscii(e.name) == want) { t = &e; break; }
                if (!t) {
                    out << "no board type '" << a[2] << "'. SHOW BOARDS lists them.\n";
                    return true;
                }

                // An optional trailing UNITS (u) narrows the view to just the unit and
                // sub-unit tables -- the answer to "what can I SET on acr0:tape" without
                // the board's own properties or its description in the way.
                bool unitsOnly = false;
                if (a.size() >= 4) {
                    // Any prefix of UNITS matches -- u, un, uni, unit, units -- the way
                    // every other command word abbreviates (first match wins).
                    const std::string opt = lowerAscii(a[3]);
                    if (std::string("units").starts_with(opt))
                        unitsOnly = true;
                    else {
                        out << "SHOW BOARD <type> [units]\n";
                        return true;
                    }
                }

                if (!unitsOnly) {
                    const size_t descCol = 2 + t->name.size() + 2;
                    auto desc = wrapText(t->description, width - descCol);
                    std::snprintf(buf, sizeof buf, "  %s  %s", t->name.c_str(), desc[0].c_str());
                    out << buf << "\n";
                    for (size_t i = 1; i < desc.size(); ++i)
                        out << std::string(descCol, ' ') << desc[i] << "\n";
                }

                auto b = makeBoard(t->name);

                // One PROPERTY / HELP / values table, self-sizing its name column. The
                // board's own properties and each unit's print through the same renderer,
                // so the catalog view of a not-yet-added board matches SHOW <id> of a live
                // one -- help text and all.
                // `header` prints the PROPERTY/HELP heading and its rule; the UNITS view
                // suppresses it after the first unit so the tables read as one list. A
                // non-zero `fixedWProp` forces the name column width, so a single header can
                // align over units whose own longest name would size the column differently.
                auto renderProps = [&](const std::vector<Property>& props, bool header,
                                       size_t fixedWProp) {
                    size_t wProp = fixedWProp;
                    if (wProp == 0) {
                        wProp = 8;  // "PROPERTY"
                        for (const auto& p : props) wProp = std::max(wProp, p.name.size());
                    }
                    const size_t helpCol = 2 + wProp + 2;

                    out << "\n";
                    if (header) {
                        std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wProp, "PROPERTY",
                                      "HELP");
                        out << buf << "\n";
                        out << "  " << std::string(wProp, '-') << "  "
                            << std::string(width - helpCol, '-') << "\n";
                    }
                    for (const auto& p : props) {
                        auto help = wrapText(p.help, width - helpCol);
                        std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wProp, p.name.c_str(),
                                      help[0].c_str());
                        out << buf << "\n";
                        for (size_t i = 1; i < help.size(); ++i)
                            out << std::string(helpCol, ' ') << help[i] << "\n";
                        // The legal values, aligned under the help, for properties that list
                        // them (enum choices, on|off, a bounded range). Wrapped like the help
                        // so a long choice set does not overrun the terminal.
                        auto legal = legalValues(p);
                        if (!legal.empty())
                            for (const auto& ln : wrapText("values: " + legal, width - helpCol))
                                out << std::string(helpCol, ' ') << ln << "\n";
                        // The value the property has when a machine file leaves it out. This
                        // board is a fresh instance, so get() IS the default. Read-only state
                        // and sub-unit schema rows (no accessor) have none, as in the reference.
                        if (p.get && p.set) {
                            std::string def = p.get().text(p.radix);
                            if (def.empty()) def = "(empty)";
                            for (const auto& ln : wrapText("default: " + def, width - helpCol))
                                out << std::string(helpCol, ' ') << ln << "\n";
                        }
                    }
                };

                const auto props = b->properties();

                // Collect the units (and sub-unit table schemas) that carry properties --
                // a unit's properties are the unit's, not the board's (DESIGN.md 7.2). Both
                // views speak about them: the full view names them in a footer, the UNITS
                // view prints each one's table. Each entry keeps its heading and its props.
                struct UnitEntry {
                    std::string           heading;  // the "unit '...'  (kind)" line
                    std::string           label;    // the bare name, for the footer list
                    std::vector<Property> props;
                };
                std::vector<UnitEntry> unitEntries;
                for (const auto& u : b->units()) {
                    auto up = b->unitProperties(u.name);
                    if (up.empty()) continue;
                    // Name the unit's kind and, after it, the verb that fills it --
                    // "(serial, CONNECT)" -- so the reader knows a serial unit takes
                    // CONNECT, not MOUNT. A Cpu core takes neither, so it shows only
                    // its kind.
                    const std::string verb = unitKindVerb(u.kind);
                    std::string       heading = "  Unit '" + u.name + "'  ("
                                        + unitKindName(u.kind);
                    if (!verb.empty()) heading += ", " + verb;
                    heading += ")";
                    unitEntries.push_back({heading, u.name, std::move(up)});
                }
                // ...and the sub-unit table schemas (a drive you may declare in a machine
                // file): the same hidden schema, shown the same way SHOW <id> shows it.
                for (const auto& tbl : b->subUnitTables()) {
                    auto sp = b->subUnitProperties(tbl);
                    if (sp.empty()) continue;
                    unitEntries.push_back({subUnitHeading(tbl),
                                           tbl, std::move(sp)});
                }

                if (unitsOnly) {
                    if (unitEntries.empty()) {
                        out << "  board '" << t->name << "' has no unit properties.\n";
                        return true;
                    }
                    // Two blank lines between units set each "Unit 'tape2'  (tape)" break
                    // off from the table above, so it does not get lost. The first heading
                    // needs only the single blank the others already carry -- no extra at
                    // the top. The PROPERTY/HELP header prints once, over the first unit;
                    // one column width, sized across every unit, keeps the rest aligned.
                    size_t wProp = 8;  // "PROPERTY"
                    for (const auto& e : unitEntries)
                        for (const auto& p : e.props) wProp = std::max(wProp, p.name.size());
                    bool first = true;
                    for (const auto& e : unitEntries) {
                        out << (first ? "\n" : "\n\n") << e.heading << "\n";
                        renderProps(e.props, first, wProp);
                        first = false;
                    }
                    return true;
                }

                // The full view: the board's own properties, then -- if it has units -- a
                // footer naming them and pointing at the UNITS view for their settings,
                // rather than stacking every unit table under the board's.
                if (!props.empty()) renderProps(props, true, 0);
                if (unitEntries.empty()) {
                    if (props.empty()) out << "\n  (no properties)\n";
                    return true;
                }
                out << "\n  This board has units: ";
                for (size_t i = 0; i < unitEntries.size(); ++i)
                    out << (i ? ", " : "") << unitEntries[i].label;
                out << "\n  SHOW BOARD " << t->name << " UNITS for their properties.\n";
                return true;
            }

            // The catalog, alphabetical -- registry order is build order, which no reader
            // can search. Name column sized to the data, then the one-line summary -- the
            // full description is SHOW BOARD <type>'s, so the list stays one screen.
            auto sorted = types;
            std::sort(sorted.begin(), sorted.end(),
                      [](const BoardType& x, const BoardType& y) { return x.name < y.name; });
            size_t wName = 4;  // "TYPE"
            for (const auto& t : sorted) wName = std::max(wName, t.name.size());
            const size_t descCol = 2 + wName + 2;

            std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wName, "TYPE", "DESCRIPTION");
            out << buf << "\n";
            out << "  " << std::string(wName, '-') << "  "
                << std::string(width - descCol, '-') << "\n";
            for (const auto& t : sorted) {
                std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wName, t.name.c_str(),
                              t.summary.c_str());
                out << buf << "\n";
            }
            out << "\n  SHOW BOARD <type> for a board's properties"
                   " (add UNITS for just the units)\n";
            return true;
        }
        if (sub == "MACHINES") {
            if (tooMany(2)) return true;
            // The catalog of built-in machines -- the same list `--list` prints from the
            // shell, now reachable from the prompt: name + one-line blurb, wrapped.
            const auto machines = builtinMachines();
            const int width = 78;
            size_t wName = 4;  // "NAME"
            for (const auto& b : machines) wName = std::max(wName, std::string(b.name).size());
            const size_t blurbCol = 2 + wName + 2;

            std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wName, "NAME", "DESCRIPTION");
            out << buf << "\n";
            out << "  " << std::string(wName, '-') << "  "
                << std::string(width - blurbCol, '-') << "\n";
            for (const auto& b : machines) {
                auto blurb = wrapText(b.blurb, width - blurbCol);
                std::snprintf(buf, sizeof buf, "  %-*s  %s", (int)wName, b.name,
                              blurb[0].c_str());
                out << buf << "\n";
                for (size_t i = 1; i < blurb.size(); ++i)
                    out << std::string(blurbCol, ' ') << blurb[i] << "\n";
            }
            out << "\n  SHOW MACHINE <name> for what is in one\n";
            return true;
        }
        if (sub == "MACHINE") {
            if (tooMany(3)) return true;
            if (a.size() >= 3) {
                // A built-in, loaded into a SCRATCH machine so the live one is untouched --
                // exactly what `altairsim -x 'SHOW MACHINE' <name>` does, minus the swap.
                const std::string want = lowerAscii(a[2]);
                const BuiltinMachine* bm = nullptr;
                for (const auto& b : builtinMachines())
                    if (lowerAscii(b.name) == want) { bm = &b; break; }
                if (!bm) {
                    out << "no built-in machine '" << a[2] << "'. SHOW MACHINES lists them.\n";
                    return true;
                }
                // The load also sets the host settings, which no scratch machine holds, and
                // SHOW is a read.
                const HostSettings host = saveHostSettings();
                Machine tmp;
                std::string err;
                const bool loaded = loadMachine(*bm, tmp, err);
                restoreHostSettings(host);
                if (!loaded) {
                    out << err << "\n";
                    return true;
                }
                out << "name      " << bm->name << "\n";
                for (const auto& ln : wrapText(bm->blurb, 78 - 10))
                    out << "          " << ln << "\n";
                out << "startup   " << (tmp.startup.empty() ? "(none)" : "") << "\n";
                for (const auto& s : tmp.startup) out << "            " << s << "\n";
                out << "\n";
                showBoards(out, tmp);
                return true;
            }
            // The live machine, in exactly the shape `SHOW MACHINE <name>` prints a
            // built-in -- minus the blurb, which a running machine has no equivalent of.
            // The board table carries the CPU and its ISA in the UNITS column, and the
            // clock and sense switches remain the CPU and front-panel boards' properties
            // (DESIGN.md 3, 8): `SHOW cpu0` and `SHOW fp0` are where those live.
            out << "name      " << m_.name << "\n";
            out << "startup   " << (m_.startup.empty() ? "(none)" : "") << "\n";
            for (const auto& s : m_.startup) out << "            " << s << "\n";
            out << "\n";
            showBoards(out, m_);
            return true;
        }
        if (tooMany(2)) return true;
        if (a[1].find(':') != std::string::npos) {
            Board* b;
            UnitDef u;
            if (subunit(a[1], b, u, UnitUse::Any, out)) showUnit(b, u, out);
            return true;
        }
        Board* b = board(a[1], out);
        if (b) showBoard(b, out);
        return true;
    }

    if (cmd == "SET") {
        if (!need(3, "SET <id>[:<unit>]|CONSOLE|DISPLAY|TERMINAL|MACHINE|REG|BUS <key>=<value>")) return true;
        // The target-KIND selector resolves by prefix -- `SET CON base=octal` reaches
        // CONSOLE -- built-ins first. An empty result is not one of these keywords: a[1]
        // is then a channel, unit or board id, and the paths below use the RAW a[1] to
        // look it up, so `SET acr0 ...` and `SET 6850 debug=...` are untouched.
        std::string setSel =
            resolveKeyword(a[1], {"BUS", "REG", "CONSOLE", "DISPLAY", "TERMINAL", "MACHINE"});
        // Reject trailing junk, the same contract SHOW keeps: once the target and its
        // key=value are parsed, a leftover token is an error, not a silent drop. The
        // ceiling is 3 for the `key=value` form and 4 for the spaced `key value` form,
        // applied at each parse arm below.
        auto tooMany = [&](size_t max) {
            if (a.size() > max) {
                out << "SET: unexpected '" << a[max] << "'\n";
                failed_ = true;
                return true;
            }
            return false;
        };
        if (setSel == "BUS") {
            if (tooMany(3)) return true;
            size_t eq = a[2].find('=');
            std::string v = eq == std::string::npos ? "" : upper(a[2].substr(eq + 1));
            if (upper(a[2]).rfind("CONTENTION", 0) == 0) {
                m_.bus.setContentionPolicy(v == "SILENT"  ? Contention::Silent
                                           : v == "ERROR" ? Contention::Error
                                                          : Contention::Warn);
                out << "bus: contention=" << v << "\n";
                return true;
            }
            if (upper(a[2]).rfind("UNCLAIMED", 0) == 0) {
                // The floating-bus diagnostic (DESIGN.md 4.6.1). HALT stops the guest
                // at the offending cycle; WARN just logs it; SILENT is the default.
                Unclaimed p = v == "SILENT" ? Unclaimed::Silent
                              : v == "HALT" ? Unclaimed::Halt
                                            : Unclaimed::Warn;
                m_.bus.setUnclaimedPolicy(p);
                out << "bus: unclaimed="
                    << (p == Unclaimed::Silent ? "SILENT" : p == Unclaimed::Halt ? "HALT" : "WARN")
                    << "\n";
                return true;
            }
            out << "SET BUS CONTENTION=WARN|ERROR|SILENT | UNCLAIMED=WARN|HALT|SILENT\n";
            failed_ = true;
            return true;
        }

        // SET REG A=3F -- and the flags are registers too, so SET REG CY=1 works
        // and nothing here had to be told what a flag is.
        //
        // A register value IS on the wire, so it is HEX (DESIGN.md 10.0.1). `SET
        // REG A=10` is sixteen, exactly as `EX 10` is address sixteen.
        if (setSel == "REG") {
            CpuCore* cpu = needCpu(out);
            if (!cpu) return true;
            std::string k, v;
            size_t eq = a[2].find('=');
            if (eq != std::string::npos) {
                k = a[2].substr(0, eq);
                v = a[2].substr(eq + 1);
                if (tooMany(3)) return true;
            } else if (a.size() >= 4) {
                k = a[2];
                v = unquote(a[3]);
                if (tooMany(4)) return true;
            } else {
                out << "usage: SET REG <r>=<v>\n";
                failed_ = true;
                return true;
            }
            for (const RegDef& r : cpu->registers()) {
                if (upper(r.name) != upper(k)) continue;
                uint32_t val;
                if (!addr(v, val, out)) return true;
                uint32_t max = r.bits >= 32 ? 0xFFFFFFFFu : (1u << r.bits) - 1;
                if (val > max) {
                    char e[96];
                    std::snprintf(e, sizeof e,
                                  octalMode() ? "%s is %d bits -- %o does not fit."
                                              : "%s is %d bits -- %X does not fit.",
                                  r.name.c_str(), r.bits, val);
                    out << e << "\n";
                    failed_ = true;
                    return true;
                }
                r.set(val);
                showRegs(out);
                return true;
            }
            // Name them HERE. The status line shows a DDT layout, not a catalogue --
            // the halves and the packed flag byte are settable but not on it, so
            // "REGS lists them" would have been a lie the moment we compacted it.
            std::string names;
            for (const RegDef& r : cpu->registers()) {
                if (!names.empty()) names += " ";
                names += r.name;
            }
            out << upper(k) << ": no such register. This CPU has: " << names << "\n";
            failed_ = true;
            return true;
        }

        // key=value, or `key value` -- worked out before we know WHAT we are
        // setting, because the grammar is the same for a board, a unit and the
        // console, and there is no reason for three copies of it.
        std::string k, v;
        {
            size_t eq = a[2].find('=');
            if (eq != std::string::npos) {
                k = a[2].substr(0, eq);
                v = a[2].substr(eq + 1);
                if (tooMany(3)) return true;
            } else if (a.size() >= 4) {
                k = a[2];
                v = unquote(a[3]);
                if (tooMany(4)) return true;
            } else {
                out << "usage: SET <id>[:<unit>] <key>=<value>  |  SET CONSOLE <key>=<value>"
                       "  |  SET DISPLAY <key>=<value>  |  SET MACHINE name=<name>\n";
                failed_ = true;
                return true;
            }
        }

        if (setSel == "CONSOLE") {
            setConsoleKey(k, v, out);
            return true;
        }

        // The window the picture lands in, settable the same way and for the same
        // reason: it is the host's, not a board's (host/display.h).
        if (setSel == "DISPLAY") {
            std::string err;
            if (!setPropertyIn(Display::properties(), "display", k, v, err)) {
                out << err << "\n";
                failed_ = true;
            } else {
                out << "display: " << k << "=" << storedText(Display::properties(), k, v) << "\n";
            }
            return true;
        }

        // The machine itself -- its name, which is what CONFIG SAVE saves. Neither a
        // board nor the host's, so it gets its own target.
        if (setSel == "MACHINE") {
            std::string err;
            if (!setPropertyIn(machineProperties(m_), "machine", k, v, err)) {
                out << err << "\n";
                failed_ = true;
            } else {
                out << "machine: " << k << "=" << storedText(machineProperties(m_), k, v) << "\n";
            }
            return true;
        }

        // The built-in terminal's transform chain -- the `[terminal]` section. Like
        // the console's, but it lives on the `terminal:` endpoint, not the line, so a
        // real serial line stays 8-bit clean (host/terminal/stream.h).
        if (setSel == "TERMINAL") {
            std::string err;
            if (!TerminalStream::set(k, v, err)) {
                out << err << "\n";
                failed_ = true;
            } else {
                out << "terminal: " << k << "=" << v << "\n";
            }
            return true;
        }

        // SET <channel> DEBUG=/NODEBUG=<flags> -- a diagnostic channel is NOT a board
        // property: a channel can be a library (`6850`, `socket`) that is no board at
        // all, and even a board's channel is the facility's, not the board's schema.
        // So it is handled here, ahead of the board path, for any registered channel.
        // (`SET CONSOLE DEBUG=` is the sink and was handled above; a unit target has no
        // channel, hence the no-colon guard.)
        if ((is(k, "DEBUG") || is(k, "NODEBUG")) && a[1].find(':') == std::string::npos) {
            if (dbg::Channel* chan = dbg::find(a[1])) {
                const bool on = is(k, "DEBUG");
                std::string err;
                if (!(on ? chan->enable(v, err) : chan->disable(v, err))) {
                    out << err << "\n";
                    failed_ = true;
                } else {
                    out << chan->name() << ": " << (on ? "debug" : "nodebug") << "=" << v << "\n";
                }
                return true;
            }
            // Not a channel -- fall through so the board path reports "no such board".
        }

        // SET <id>:<unit> <k>=<v> -- a unit is a real thing with real settings.
        if (a[1].find(':') != std::string::npos) {
            Board* b;
            UnitDef u;
            if (!subunit(a[1], b, u, UnitUse::Any, out)) return true;
            std::string err;
            if (fileDepth_ == 0) v = expandTyped(b->unitProperties(u.name), k, v);
            // `connect=console` takes the console, as CONNECT does (issue #1100).
            const std::string wired = unitWiredBy(*b, u.name, k);
            const ScriptedStream* had =
                wired.empty() ? nullptr : findStream<ScriptedStream>(b->unitStream(wired));
            if (!setUnitProperty(*b, u.name, k, v, err)) {
                out << err << "\n";
                failed_ = true;
            } else {
                if (!wired.empty()) takeConsoleFor(*b, wired, had, out);
                out << b->id << ":" << u.name << ": " << k << "=" << storedText(b->unitProperties(u.name), k, v) << "\n";
            }
            return true;
        }

        Board* b = board(a[1], out);
        if (!b) return true;
        std::string err;
        if (fileDepth_ == 0) v = expandTyped(b->properties(), k, v);
        // A board with one line can have `connect` as its own setting (lpc, c700, fdcplus).
        const std::string wired = unitWiredBy(*b, "", k);
        const ScriptedStream* had =
            wired.empty() ? nullptr : findStream<ScriptedStream>(b->unitStream(wired));
        if (!setProperty(*b, k, v, err)) {
            out << err << "\n";
            failed_ = true;
        } else {
            if (!wired.empty()) takeConsoleFor(*b, wired, had, out);
            out << b->id << ": " << k << "=" << storedText(b->properties(), k, v) << "\n";
        }
        return true;
    }

    // ---------------- CONNECT / DISCONNECT ----------------
    //
    // GENERIC, not per-board (DESIGN.md 7.7). The monitor resolves the endpoint
    // string; the board is handed a ByteStream and never learns what a socket is.
    // A serial card written next year gets both of these for free.
    if (cmd == "CONNECT") {
        std::string usage = "CONNECT <id>:<unit> <endpoint>   -- " + endpointHelp();
        if (!need(3, usage.c_str())) return true;
        Board* b;
        UnitDef u;
        if (!subunit(a[1], b, u, UnitUse::Connect, out)) return true;
        if (u.kind != UnitKind::Serial) {
            out << b->id << ":" << u.name << " is a " << unitKindName(u.kind)
                << " unit -- there is nothing to connect to it. Use MOUNT.\n";
            failed_ = true;
            return true;
        }

        // THE ENDPOINT IS ONE WORD (issue #952). A path or a printer queue with a space in it
        // is written in quotes, as for MOUNT, and the tokenizer keeps the opening `"` as a
        // marker -- strip it, or no endpoint matches. A second word is refused: before, the
        // rest of the line was dropped, and `out:my dir/log.txt` wrote a file named `my`.
        std::string ep = unquote(a[2]);
        if (a.size() > 3) {
            out << "CONNECT: unexpected '" << a[3]
                << "'. An endpoint with a space in it goes in quotes: CONNECT " << a[1]
                << " \"out:my dir/log.txt\"\n";
            failed_ = true;
            return true;
        }

        if (fileDepth_ == 0) ep = rebaseEndpointPaths(ep, expandUser);  // a typed `~`

        const ScriptedStream* had = findStream<ScriptedStream>(b->unitStream(u.name));
        std::string           err;
        if (!b->connect(u.name, ep, err)) {
            out << err << "\n";
            failed_ = true;
        } else {
            takeConsoleFor(*b, u.name, had, out);
            out << b->id << ":" << u.name << ": connected to " << canonicalEndpoint(ep) << "\n";
            // A pseudo-terminal mirror's name is chosen at connect, and the operator
            // needs it now, not after the next RUN. Peel to the mirror, as above.
            for (ByteStream* s = b->unitStream(u.name); s; s = s->inner()) {
                if (auto* mir = dynamic_cast<MirrorStream*>(s)) {
                    if (std::string note = mir->takeNote(); !note.empty())
                        out << "mirror: " << note << "\n";
                } else if (auto* pt = dynamic_cast<PtyStream*>(s)) {
                    // The line itself on a pseudo-terminal (`pty`): the same need.
                    if (std::string note = pt->takeNote(); !note.empty())
                        out << "pty: " << note << "\n";
                }
            }
        }
        return true;
    }

    if (cmd == "DISCONNECT") {
        if (!need(2, "DISCONNECT <id>:<unit>")) return true;
        Board* b;
        UnitDef u;
        if (!subunit(a[1], b, u, UnitUse::Connect, out)) return true;
        std::string err;
        if (!b->disconnect(u.name, err)) {
            out << err << "\n";
            failed_ = true;
        } else {
            // Not an error state, and it must not look like one: an unconnected
            // 6850 sits there with TDRE set forever and software that writes to it
            // works fine and talks to nobody.
            out << b->id << ":" << u.name << ": disconnected (the line now goes nowhere)\n";
        }
        return true;
    }

    // ---------------- CONSOLE ----------------
    //
    // CONSOLE CONFIGURES THE CONSOLE. IT DOES NOT RUN THE MACHINE (Patrick,
    // 2026-07-12). It used to do both, and that was wrong twice over: a command
    // that starts the CPU because you asked to look at a setting is a trap, and
    // "start the machine" already has a name -- the switch on the panel says RUN.
    if (cmd == "CONSOLE") {
        if (a.size() < 2) {
            showConsole(out);
            return true;
        }
        for (size_t i = 1; i < a.size(); ++i) {
            size_t eq = a[i].find('=');
            if (eq == std::string::npos) {
                // The one mistake worth catching BY NAME: `CONSOLE F800` is what this
                // command did until today, and somebody's startup script still says
                // it. Silently rejecting it as a bad key would send them hunting.
                bool looksLikeAddress =
                    !a[i].empty() && a[i].find_first_not_of("0123456789abcdefABCDEF") ==
                                         std::string::npos;
                if (looksLikeAddress)
                    out << "CONSOLE configures the console; it does not start the machine.\n"
                           "   RUN "
                        << a[i] << "\n";
                else
                    out << "usage: CONSOLE [<key>=<value>...]   (CONSOLE alone shows it)\n";
                failed_ = true;
                return true;
            }
            if (!setConsoleKey(a[i].substr(0, eq), a[i].substr(eq + 1), out)) return true;
        }
        return true;
    }

    // ---------------- WHO ----------------
    if (cmd == "WHO") {
        if (!need(2, "WHO <addr> | WHO IO <port>")) return true;
        BusCycle cyc;
        if (is(a[1], "IO")) {
            if (!need(3, "WHO IO <port>")) return true;
            uint32_t p;
            if (!addr(a[2], p, out)) return true;
            if (p > 0xFF) {  // as IN: a port that does not fit is refused, never cut
                out << "port is one byte: 00-FF\n";
                failed_ = true;
                return true;
            }
            // A port has two sides: IN and OUT decode independently, and a board may
            // claim one without the other (a status port that only reads, a strobe
            // that only writes). Probe both so WHO tells the whole truth.
            for (Cycle t : {Cycle::IoRead, Cycle::IoWrite}) {
                cyc = BusCycle{};
                cyc.type = t;
                cyc.addr = (uint16_t)(p & 0xFF);
                auto who = m_.bus.respondersTo(cyc);
                std::snprintf(buf, sizeof buf, "port %s %s", fmtByte((uint8_t)(p & 0xFF)).c_str(),
                              t == Cycle::IoRead ? "IN: " : "OUT:");
                out << buf;
                if (who.empty())
                    out << (t == Cycle::IoRead ? " nobody (an IN here reads FF)"
                                               : " nobody (an OUT here goes nowhere)");
                for (auto* b : who) out << " " << b->id;
                out << "\n";
            }
            return true;
        }
        uint32_t A;
        if (!addrSym16(a[1], A, out)) return true;

        for (Cycle t : {Cycle::MemRead, Cycle::MemWrite}) {
            cyc = BusCycle{};
            cyc.type = t;
            cyc.addr = (uint16_t)A;
            bool ph = false;
            for (const auto& b : m_.boards())
                if (b->enabled() && b->assertsPhantom(cyc)) ph = true;
            auto who = m_.bus.respondersTo(cyc);

            std::snprintf(buf, sizeof buf, "%s %-5s ", fmtWord((uint16_t)A).c_str(),
                          t == Cycle::MemRead ? "read" : "write");
            out << buf;
            if (who.empty()) {
                out << "nobody -- floats to FF"
                    << (t == Cycle::MemWrite ? " (a write here is simply gone)" : "");
            } else {
                for (auto* b : who) out << b->id << " ";
                if (who.size() > 1) out << " *** CONTENTION: both drive ***";
            }
            if (ph) out << "  [PHANTOM* asserted]";
            out << "\n";
        }
        return true;
    }

    // ---------------- MOUNT ----------------
    if (cmd == "MOUNT") {
        if (!need(3,
                  "MOUNT <id>:<unit> <file> [WP] [CREATE] [extract[=<base>]] [key=value ...]"))
            return true;
        Board* b;
        UnitDef u;
        if (!subunit(a[1], b, u, UnitUse::Mount, out)) return true;

        // WP IS THE WRITE-PROTECT, and until now it was documented in HELP and
        // silently thrown away here (`readOnly = false`, hardcoded). That is fine
        // for a ROM, which cannot be written anyway -- and it is a disk you are
        // about to let CP/M loose on.
        //
        // BOTH SPELLINGS, and neither is a legacy alias to be regretted: WP is a property
        // of the MEDIUM, which is what this does to a floppy or a tape; RO is what the
        // file becomes, which is what it does to a ROM socket. They are one flag because
        // the card can only do one thing about them, and an operator who reaches for the
        // other word is not making a mistake worth an error message.
        //
        // Anything else in the slot IS a typo, and a typo that we accepted would mount
        // the disk READ/WRITE while the operator believed they had protected it. Refuse.
        bool                                             readOnly    = false;
        bool                                             extract     = false;
        bool                                             create      = false;
        std::string                                      extractBase;  // "" -> beside the WAV
        std::vector<std::pair<std::string, std::string>> opts;  // key=value, applied post-mount
        std::vector<std::pair<std::string, std::string>> cardOpts;  // format/sector_size/volume
        for (size_t i = 3; i < a.size(); ++i) {
            if (is(a[i], "WP") || is(a[i], "RO")) {
                readOnly = true;
                continue;
            }
            // CREATE makes the file first if it is not there, then mounts it -- so a fresh
            // hard-sector disk (mount empty, then FORMAT) or a blank cassette starts entirely
            // inside the simulator. It only ensures the file EXISTS; the board mounts it as
            // normal. Without CREATE a missing file is still a "no such file" (a typo is a typo).
            if (is(a[i], "CREATE")) {
                create = true;
                continue;
            }
            // EXTRACT is not a property -- it writes files after the mount (below), so it is
            // handled here rather than routed to setUnitProperty. `extract` uses the default
            // name; `extract=<base>` names the files.
            if (is(a[i], "EXTRACT")) {
                extract = true;
                continue;
            }
            // ANY key=value is collected here and split below: a mount key (`media`) goes in
            // with the disk, a unit property (`counter=off`, `stop=2:05`) is set once it is
            // in. Neither needs per-key code here. WP/RO stay bare flags -- the read-only fence
            // is the board's own argument to mount(), not a property.
            size_t eq = a[i].find('=');
            if (eq != std::string::npos && eq > 0) {
                std::string key = a[i].substr(0, eq), val = a[i].substr(eq + 1);
                if (upper(key) == "EXTRACT") {
                    extract     = true;
                    extractBase = fileDepth_ == 0 ? expandUser(val) : val;
                    continue;
                }
                // NOTE (card authoring): with CREATE, format=/sector_size=/sectors= make the
                // target a blank, UNFORMATTED card image (an empty `.img` plus its `.geo`
                // sidecar) -- the guest FORMATs it. CREATE cannot make a bootable card (that
                // needs real system tracks from an image). See createCardImage (host/cardimg.cpp).
                // The card-authoring keys (format/sector_size/sectors) shape a card at CREATE;
                // they are NOT unit properties, so they go to their own list rather than being
                // applied post-mount. hasCardSpecKeys mirrors this.
                std::string uk = upper(key);
                if (uk == "FORMAT" || uk == "SECTOR_SIZE" || uk == "SECTORS") {
                    cardOpts.emplace_back(std::move(key), std::move(val));
                    continue;
                }
                opts.emplace_back(std::move(key), std::move(val));
                continue;
            }
            out << "MOUNT: '" << a[i] << "': options are WP (RO), CREATE, extract[=<base>], or "
                << "key=value (e.g. media=8ds, counter=off, stop=2:05). usage: MOUNT <id>:<unit> <file> "
                << "[WP] [CREATE] [extract[=<base>]] [key=value ...]\n";
            failed_ = true;
            return true;
        }

        // THE OPTIONS ARE CHECKED NOW, BEFORE ANY FILE IS MADE OR MOUNTED (#777). A key that
        // shapes the disk (`media`) goes in WITH it: a blank has no size to probe, so set
        // after the mount it came too late, and the disk went in without it. A unit property
        // (`counter=off`) is set once the disk is in. A typo is refused here, not reported
        // under a disk that was mounted anyway.
        KeyValues pre, post;
        {
            std::string serr;
            if (!splitMountOptions(*b, u.name, opts, pre, post, serr)) {
                out << serr << "\n";
                failed_ = true;
                return true;
            }
        }

        // WHAT WE MOUNT. Normally the file as typed; for an ImageDisk (`.IMD`) it is the raw
        // sibling `.DSK` the block below writes, so everything downstream -- mount(), the
        // narration, CONFIG SAVE -- sees a plain raw image and never the container.
        std::string mountPath = unquote(a[2]);
        // A `~` you TYPE is the shell's to expand; a `~` in a startup/DO line is left
        // literal, as everywhere else (resolveInput). The board resolves the rest against
        // its config dir, which exec() has just stamped to the machine's directory.
        if (fileDepth_ == 0) mountPath = expandUser(mountPath);

        // ---- IMD -> raw sibling .DSK -----------------------------------------------------
        //
        // An ImageDisk is a CONTAINER (a per-track sector map, compression, per-sector types)
        // that DiskImage deliberately does not read (host/disk.h). So it is converted to raw
        // HERE, above the image: slurp the `.IMD`, convert, write `foo.dsk` beside it, and
        // mount THAT. The target board `b` is already resolved (subunit, above), so the
        // converter asks IT which head order a double-sided disk needs (host/imd.h) -- the
        // controller is the authority, not a guess.
        {
            std::string up = upper(mountPath);
            if (up.size() >= 4 && up.compare(up.size() - 4, 4, ".IMD") == 0) {
                std::string sibling = mountPath.substr(0, mountPath.size() - 4) + ".dsk";
                std::string imdPath = b->resolvePath(mountPath);
                std::string dskPath = b->resolvePath(sibling);

                // Never clobber a `.dsk` already there -- the same ethic as CREATE. If they
                // want it rebuilt they remove it first; if they want the existing one they
                // mount it directly.
                std::error_code ec;
                if (std::filesystem::exists(dskPath, ec)) {
                    out << b->id << ": " << resolveInput(sibling)
                        << " already exists; remove it or MOUNT it directly\n";
                    failed_ = true;
                    return true;
                }

                std::string ierr;
                auto media = openMedia(imdPath, /*readOnly=*/true, ierr);
                if (!media) {
                    out << b->id << ": " << ierr << b->pathNote(mountPath) << "\n";
                    failed_ = true;
                    return true;
                }
                std::vector<uint8_t> imd((size_t)media->size());
                if (!imd.empty() && !media->readAt(0, imd.data(), imd.size())) {
                    out << b->id << ": " << resolveInput(mountPath) << ": read error\n";
                    failed_ = true;
                    return true;
                }

                ImdInfo              info;
                std::vector<uint8_t> rawimg;
                if (!convertImdToRaw(imd, rawimg, info, ierr,
                                     [&](uint64_t bytes) { return b->disksInterleaved(bytes); })) {
                    out << b->id << ": " << resolveInput(mountPath) << ": " << ierr
                        << "\n";
                    failed_ = true;
                    return true;
                }
                if (!writeHostFile(dskPath, rawimg, ierr)) {
                    out << b->id << ": " << ierr << "\n";
                    failed_ = true;
                    return true;
                }

                // Narrate how the raw file was built, before the mount line: what it came from,
                // the IMD's own description, the emitted geometry, and the total. This is the
                // "how the .dsk was created" report -- the operator can sanity-check it against
                // the disk they expect.
                out << b->id << ": converted " << resolveInput(mountPath) << " -> "
                    << resolveInput(sibling) << "\n";
                if (!info.description.empty())
                    out << b->id << ":   IMD: " << info.description << "\n";
                for (const auto& tl : info.tracks)
                    out << b->id << ":   " << tl << "\n";
                out << b->id << ":   " << info.rawBytes << " bytes";
                if (info.heads > 1)
                    out << (info.interleaved ? ", heads interleaved" : ", heads sequential");
                out << "\n";

                mountPath = sibling;  // mount and record the raw .dsk from here on
            }
        }

        // CREATE, before the mount: make a zero-length file at the SAME place the board will
        // open it (resolvePath -- identity for a typed path, config-relative inside a machine
        // file), so mount() then finds it. Never clobber a file that is already there.
        // A CARD is an image file plus a `.geo` sidecar, not a lone file: any card key
        // (format=/sector_size=/sectors=) means CREATE should author a card -- an empty image
        // and its `.geo` sidecar -- rather than a single empty file. The NAME does not mean it:
        // a floppy can be `.img` too (#1007). A card board given a CREATE with no card key
        // refuses the empty file and names `format=`. The card keys only apply at CREATE.
        const bool cardImg = !cardOpts.empty();
        if (!cardOpts.empty() && !create) {
            out << b->id << ": format=/sector_size=/sectors= author a card and need CREATE: "
                << "MOUNT " << a[1] << " " << a[2] << " CREATE format=...\n";
            failed_ = true;
            return true;
        }

        bool created     = false;  // we made a blank FILE this call (remove it if mount fails)
        bool createdCard = false;  // we made a CARD this call (img + .geo; remove both on fail)
        if (create) {
            std::string     rp = b->resolvePath(mountPath);
            std::error_code ec;
            if (!std::filesystem::exists(rp, ec)) {
                if (cardImg) {
                    CardSpec    spec;
                    std::string serr;
                    if (!parseCardSpec(cardOpts, spec, serr)) {
                        out << b->id << ": " << serr << "\n";
                        failed_ = true;
                        return true;
                    }
                    if (!createCardImage(rp, spec, serr)) {
                        out << b->id << ": " << serr << "\n";
                        failed_ = true;
                        return true;
                    }
                    createdCard = true;
                } else {
                    std::string cerr;
                    if (!writeHostFile(rp, {}, cerr)) {
                        out << b->id << ": " << cerr << "\n";
                        failed_ = true;
                        return true;
                    }
                    created = true;
                }
            }
        }

        std::string err;
        if (!b->mountWith(u.name, mountPath, readOnly, pre, err)) {
            // A CREATE whose mount is then refused must NOT leave its zero-byte file behind:
            // the operator asked to mount a disk, not to litter one. Unlink exactly the file
            // WE made this call (`created`), never one that was already on disk. It also keeps
            // a retry honest -- without it the second attempt measures the empty file the first
            // left and fails identically, so the refusal describes a turd of our own making
            // rather than the real problem. (Same shape as the SHOW PATHS empty-vs-absent bug:
            // a file we made and a file the operator already had are different answers.)
            if (created) {
                std::error_code rmec;
                std::filesystem::remove(b->resolvePath(mountPath), rmec);
            } else if (createdCard) {
                // The whole card we just authored -- the image AND its `.geo` sidecar -- comes
                // back out, not just one file, so a retry starts from bare ground.
                std::error_code    rmec;
                std::filesystem::path img = b->resolvePath(mountPath);
                std::filesystem::remove(img, rmec);
                img.replace_extension(kGeoExt);
                std::filesystem::remove(img, rmec);
            }
            out << b->id << ": " << err << "\n";
            // A MISSING file is the one mount failure the operator can fix from here: add
            // CREATE and we make a blank one and mount it (a hard-sector disk then FORMATs,
            // a cassette records onto it). Only say so when the file is actually absent and
            // they did not already ask -- a geometry or permission error is a different
            // problem and CREATE would not touch it.
            if (!create) {
                std::error_code ec;
                // tokenize() keeps a quoted path's opening `"` and drops the closing one;
                // put it back so the suggestion pastes as it stands (#574).
                const bool quoted = !a[2].empty() && a[2][0] == '"';
                if (!std::filesystem::exists(b->resolvePath(mountPath), ec))
                    out << b->id << ": to make a blank one, add CREATE: MOUNT " << a[1] << " "
                        << a[2] << (quoted ? "\"" : "") << " CREATE\n";
            }
            failed_ = true;
        } else {
            if (created)
                out << b->id << ":" << u.name << ": created "
                    << resolveInput(mountPath) << " (empty)\n";
            else if (createdCard)
                out << b->id << ":" << u.name << ": created card "
                    << resolveInput(mountPath) << " (blank, unformatted)\n";
            // The unit properties among the options are set now the tape is in -- so
            // `counter=off`/`stop=2:05` at MOUNT and SET later are the one mechanism.
            for (const auto& kv : post) {
                std::string perr;
                if (!setUnitProperty(*b, u.name, kv.first, kv.second, perr)) {
                    out << b->id << ":" << u.name << ": " << perr << "\n";
                    failed_ = true;
                }
            }
            // SAY WHERE THE DISK ACTUALLY IS, not what the file called it. The board
            // stores the name as written -- SHOW and CONFIG SAVE need that -- but the
            // narration is a report of what just HAPPENED, and what happened is that we
            // opened a particular file. A `startup` line that says PS2-MON.TAP printing
            // `mounted PS2-MON.TAP` beside a LOAD printing the full path would have the
            // reader wondering which of the two directories they were actually in.
            //
            // The rule, everywhere: NARRATION SAYS WHERE. CONFIGURATION SAYS WHAT YOU WROTE.
            out << b->id << ":" << u.name << ": mounted "
                << resolveInput(mountPath)
                << (readOnly ? std::string(" (") + protectedWord(u.kind) + ")" : "") << "\n";

            // ...and, if asked, split the just-mounted WAV into per-program .TAP files. This
            // runs the board's own EXTRACT verb, so the mount option and the verb are one
            // code path; the board narrates each file it wrote to `out`.
            if (extract) {
                std::vector<std::string> ea{"EXTRACT", b->id + ":" + u.name};
                if (!extractBase.empty()) ea.push_back(extractBase);
                std::string eerr;
                if (!b->runCommand("EXTRACT", ea, out, eerr)) {
                    out << b->id << ":" << u.name << ": " << eerr << "\n";
                    failed_ = true;
                }
            }
        }
        // ...AND SAY WHAT THE BOARD SAID, HERE, WHERE IT HAPPENED.
        //
        // Without this the board's own warnings -- "mounted READ-ONLY, the host will not
        // let us write it" (mits-hardsector.cpp), and pathNote()'s "this re-based against
        // the machine file" -- sat in the log until some LATER command flushed, and then
        // printed under that one. The forced-RO warning is the exact thing media.h swears
        // is never silent, and it was arriving three commands late, attached to an EXAMINE.
        flush(out);
        return true;
    }
    // ---------------- FAULT: bad sectors on a mounted disk (#966) ----------------
    if (cmd == "FAULT") {
        const char* usage =
            "FAULT [<id>:<unit> [LIST | ADD <t>/<h>/<s> <kind> [count=N] | CLEAR <t>/<h>/<s> [<kind>] | "
            "CLEAR ALL]]";
        if (a.size() == 1) {
            showFaults(out, nullptr, "");
            return true;
        }
        Board*  b;
        UnitDef u;
        if (!subunit(a[1], b, u, UnitUse::Mount, out)) {
            failed_ = true;
            return true;
        }
        const std::string at = b->id + ":" + u.name;
        if (!b->takesFaults(u.name)) {
            out << at << ": the " << b->type() << " board does not take faults on its "
                << unitKindName(u.kind) << "\n";
            failed_ = true;
            return true;
        }
        DiskFaults* f = b->faults(u.name);
        if (!f) {
            out << at << ": no disk is mounted -- a fault is on a disk\n";
            failed_ = true;
            return true;
        }
        if (a.size() == 2 || (a.size() == 3 && is(a[2], "LIST"))) {
            showFaults(out, b, u.name);
            return true;
        }
        std::string spec;
        for (size_t i = 3; i < a.size(); ++i) spec += (spec.empty() ? "" : " ") + a[i];
        std::string err;
        if (is(a[2], "ADD") && a.size() >= 4) {
            if (!f->add(spec, err)) {
                out << at << ": " << err << "\n";
                failed_ = true;
                return true;
            }
            DiskFault parsed;
            DiskFaults::parse(spec, parsed, err);
            out << at << ": fault " << parsed.spec() << "\n";
            return true;
        }
        if (is(a[2], "CLEAR") && a.size() == 4 && is(a[3], "ALL")) {
            f->clearAll();
            out << at << ": no faults\n";
            return true;
        }
        if (is(a[2], "CLEAR") && a.size() >= 4) {
            if (!f->clear(spec, err)) {
                out << at << ": " << err << "\n";
                failed_ = true;
                return true;
            }
            out << at << ": cleared " << spec << "\n";
            return true;
        }
        out << "usage: " << usage << "\n";
        failed_ = true;
        return true;
    }

    if (cmd == "UNMOUNT") {
        if (!need(2, "UNMOUNT <id>:<unit>")) return true;
        Board* b;
        UnitDef u;
        if (!subunit(a[1], b, u, UnitUse::Mount, out)) return true;
        std::string err;
        if (!b->unmount(u.name, err)) {
            // Many boards' errors already name `<id>:<unit>`; don't name the board twice.
            if (err.rfind(b->id + ":", 0) != 0) out << b->id << ": ";
            out << err << "\n";
            failed_ = true;
        } else {
            // Only a ROM socket has pages to float; a drive or a recorder is just empty (#577).
            const char* now = u.kind == UnitKind::Rom
                                  ? "the socket is now EMPTY -- those pages float to FF"
                              : u.kind == UnitKind::Tape ? "the recorder is now empty"
                                                         : "the drive is now empty";
            out << b->id << ":" << u.name << ": unmounted (" << now << ")\n";
        }
        flush(out);  // ...and a sync-on-eject that complained must say so HERE. See MOUNT.
        return true;
    }

    // ---------------- MEMORY ----------------
    if (cmd == "DUMP") {
        // Bare DUMP walks forward: the next 256 bytes from wherever the last one
        // stopped. Type `D` again and you get the next page, which is how you read
        // memory in practice -- you almost never know the address of the thing you
        // are looking for, only that it is somewhere after the thing you just saw.
        // A range resets the mark, so `D 100` then `D` continues from 0101.
        // A BARE START ADDRESS DUMPS TO THE END OF ITS PAGE. `D 100` is not a request
        // to see one byte -- nobody has ever wanted that -- it is "show me what is at
        // 0100", and the answer is a page. `D 0001` runs 0001-00FF: it STOPS ON A PAGE
        // BOUNDARY rather than counting out 256 bytes from wherever you happened to
        // start, so the last line is a full one and the next bare DUMP opens cleanly
        // on 0100. Dumps stay page-aligned forever, and the rows line up as well as
        // the columns.
        //
        // A real range (`100-10F`, `100/20`) means exactly what it says. Only the
        // single-address form expands -- `range()` is shared with FILL, MOVE, SEARCH
        // and SAVE, where a bare address quietly meaning a page would be a footgun.
        uint32_t lo, hi;
        if (a.size() < 2) {
            lo = dumpNext_;  // already on a page boundary, so this is a full page
            hi = lo | 0xFF;
        } else if (a[1].find('-') == std::string::npos && a[1].find('/') == std::string::npos) {
            if (!addrSym16(a[1], lo, out)) return true;
            hi = lo | 0xFF;
        } else if (!range(a[1], lo, hi, out)) {
            return true;
        }
        dumpNext_ = (hi + 1) & 0xFFFF;  // wraps to 0000 off the top, like the CPU

        // WIDTH is bytes-per-line. It is a COUNT -- it never reaches the machine --
        // so it is DECIMAL: `WIDTH=8` is eight, and `WIDTH=10` is ten, not sixteen.
        uint32_t w = 16;
        for (size_t i = 2; i < a.size(); ++i) {
            std::string k = upper(a[i]);
            if (k.compare(0, 6, "WIDTH=") != 0) {
                out << "DUMP: don't know '" << a[i] << "'. " << c->usage << "\n";
                failed_ = true;
                return true;
            }
            if (!count(a[i].substr(6), w, out)) return true;
            if (w < 1 || w > 64) {
                out << "WIDTH is 1..64 (decimal)\n";
                failed_ = true;
                return true;
            }
        }

        // LINES ARE ALIGNED TO THE WIDTH, NOT TO THE START ADDRESS. `D 0001` opens on
        // the 0000 line with the 0000 column left BLANK, so 0001 sits under the "01"
        // heading where it belongs. A dump you have to count across to read is a dump
        // that will be misread -- and the whole reason to print a hex address on every
        // line is so the column position tells you the low nibble without counting.
        uint32_t base = lo - (lo % w);
        for (uint32_t A = base; A <= hi; A += w) {
            std::string hexs, asc;
            for (uint32_t k = 0; k < w; ++k) {
                uint32_t E = A + k;
                if (E < lo || E > hi) {
                    // outside the range: hold the column (byte + its space), show nothing
                    hexs += std::string(byteWidth() + 1, ' ');
                    asc += ' ';
                } else {
                    uint8_t v = rd(E);
                    hexs += fmtByte(v);
                    hexs += ' ';
                    asc += (v >= 0x20 && v < 0x7F) ? (char)v : '.';
                }
                // The traditional mid-line gutter. It is OUTSIDE the branch above:
                // a blank column still has to push it, or a padded line's gutter
                // lands in the wrong place and the alignment we just bought is lost.
                if (w == 16 && k == 7) hexs += ' ';
            }
            std::snprintf(buf, sizeof buf, "%s  %s %s", fmtWord((uint16_t)A).c_str(), hexs.c_str(),
                          asc.c_str());
            out << buf << "\n";
        }
        flush(out);
        return true;
    }

    // ---------------- EXAMINE ----------------
    //
    // The other front-panel switch. DUMP answers "what is around here"; EXAMINE
    // answers "what is AT here", which is a different question and deserves its own
    // verb -- paging 256 bytes to read one is how you lose the byte in the noise.
    //
    // Bare EXAMINE is the panel's EXAMINE NEXT: it steps one byte. `EX 100` then
    // `EX`, `EX`, `EX` walks memory a byte at a time, exactly as the switch does.
    //
    // EXAMINE also LOADS THE PC. On the panel that is not a side effect, it is what
    // the switch is for: EXAMINE jams the address switches into the program counter
    // and then reads the byte the CPU is now pointing at. `EX F800` followed by RUN
    // is how you start a ROM, and it is why CONSOLE <addr> above is EXAMINE + RUN.
    // So `EX FF00` then STEP executes at FF00, and EXAMINE NEXT drags the PC along
    // with it -- the panel's counter is the only cursor it has.
    if (cmd == "EXAMINE") {
        // EXAMINE *IS* THE CPU (Patrick, 2026-07-12). The panel has no address
        // latch of its own: it stops the processor, jams the switches into the
        // PROGRAM COUNTER, and the CPU drives the address lines and MEMR. So
        //
        //   - EXAMINE with no CPU card is not a thing that can happen. Nothing is
        //     driving the bus. It is an error, not a degraded mode. (Look at a
        //     CPU-less machine's memory with DUMP, which runs no cycle and needs
        //     no processor to drive one.)
        //   - THE PC IS THE CURSOR. Not a copy of it -- the thing itself. Two
        //     counters, one writing to the other, is a split brain: EXAMINE NEXT
        //     would step a private latch while the PC sat somewhere else, and then
        //     quietly drag the PC BACKWARDS to it.
        //
        // There is no longer an exception. `EXAMINE RAW <id>` used to reach behind the
        // bus with no CPU and its own cursor; reading behind the bus is gone (a ROM
        // answers reads like anything else -- §10.2), and with it the second cursor.
        CpuCore* pcOwner = needCpu(out);
        if (!pcOwner) return true;
        // The panel loads the PC by giving the processor a JMP to fetch. A halted
        // processor fetches nothing, so EXAMINE does nothing until RESET (#770).
        if (refuseHalted(pcOwner, out, /*finalOnly=*/false)) return true;

        uint32_t A;
        bool addressed = a.size() >= 2;
        if (!addressed) {
            // EXAMINE NEXT: the panel steps the counter and shows what is there.
            A = (uint32_t)((pcOwner->pc() + 1) & 0xFFFF);
        } else if (!addrSym16(a[1], A, out)) {
            return true;
        }
        pcOwner->setPc((uint16_t)A);

        uint8_t v = rd(A);
        std::snprintf(buf, sizeof buf, "%s  %s  %c  %c%c%c%c%c%c%c%c", fmtWord((uint16_t)A).c_str(),
                      fmtByte(v).c_str(),
                      (v >= 0x20 && v < 0x7F) ? (char)v : '.', (v & 0x80) ? '1' : '0',
                      (v & 0x40) ? '1' : '0', (v & 0x20) ? '1' : '0', (v & 0x10) ? '1' : '0',
                      (v & 0x08) ? '1' : '0', (v & 0x04) ? '1' : '0', (v & 0x02) ? '1' : '0',
                      (v & 0x01) ? '1' : '0');
        out << buf;
        // Looking at ONE byte is exactly when you need to know whether it is a byte
        // at all. FF from a chip and FF from an empty slot read the same.
        if (m_.bus.lastUnclaimed()) out << "   (nobody drives this -- the bus floated it)";
        out << "\n";
        // `EX <addr>` positions the PC on purpose -- it is how you say "run here next".
        // So show what the CPU now points at: the register line and the disassembled
        // instruction at the new PC, exactly what the following STEP will execute.
        // Bare EXAMINE (EXAMINE NEXT) is a byte-at-a-time memory walk and stays quiet.
        if (addressed) {
            disasmNext_ = A;  // a following bare DISASM continues from here, as after STEP/RUN
            showRegs(out);
        }
        flush(out);
        // EXAMINE ran a real bus cycle (the CPU drove the PC onto the address lines
        // and MEMR'd the byte), which snoop() latched onto the panel's lamps. Push it:
        // the RUN loop is the only *other* pump() site, so without this the graphical
        // front panel would sit frozen after a discrete command.
        m_.pump();
        return true;
    }

    if (cmd == "DEPOSIT") {
        // THE PANEL'S DEPOSIT SWITCHES (#772). Three forms:
        //
        //   DEPOSIT <byte>                 writes at the PC; the PC stays put
        //   DEPOSIT NEXT <byte...>         steps the PC, then writes there, per byte
        //   DEPOSIT <addr> <byte...>       EXAMINE <addr>, DEPOSIT, then DEPOSIT NEXT for
        //                                  each byte after the first
        //
        // So the PC ends on the last byte written, as it does on the panel. One value is a
        // byte at the PC; two or more are an address and its bytes. A byte is range-checked,
        // so `DEPOSIT 100` (an address with its byte forgotten) is an error, not a 00.
        //
        // The panel deposits through the processor -- the PC is its address -- so there is
        // no DEPOSIT without a CPU (EDIT, FILL and LOAD write memory on a machine with none),
        // and none on a halted processor, which drives nothing until RESET (#770).
        if (!need(2, "DEPOSIT <byte> | DEPOSIT NEXT <byte...> | DEPOSIT <addr> <byte...>"))
            return true;
        CpuCore* cpu = needCpu(out);
        if (!cpu) return true;
        if (refuseHalted(cpu, out, /*finalOnly=*/false)) return true;

        const bool next = is(a[1], "NEXT");
        if (next && a.size() < 3) {
            out << "usage: DEPOSIT NEXT <byte...>\n";
            failed_ = true;
            return true;
        }
        // The first byte's address, and the first argument that is a byte.
        uint32_t A;
        size_t first;
        if (next) {
            A     = (uint32_t)((cpu->pc() + 1) & 0xFFFF);
            first = 2;
        } else if (a.size() == 2) {
            A     = cpu->pc();
            first = 1;
        } else {
            if (!addrSym16(a[1], A, out)) return true;
            first = 2;
        }
        // Every byte is checked before any is written, so a typo writes nothing.
        std::vector<uint8_t> bytes;
        for (size_t i = first; i < a.size(); ++i) {
            uint32_t v;
            if (!byteVal(a[i], v, out)) return true;
            bytes.push_back((uint8_t)v);
        }
        if (A + bytes.size() - 1 > 0xFFFF) {
            out << "the bytes run past FFFF\n";
            failed_ = true;
            return true;
        }
        for (uint8_t v : bytes) {
            if (romOverride) {
                std::string why;
                if (!burn(A, (uint8_t)v, why)) {
                    std::snprintf(buf, sizeof buf, "%s: %s", fmtWord((uint16_t)A).c_str(), why.c_str());
                    out << buf << "\n";
                    failed_ = true;
                    return true;
                }
            } else {
                m_.bus.memWrite((uint16_t)A, (uint8_t)v);
                // Silence here would be a bug that costs you an hour. If nobody
                // latched the byte, SAY SO.
                if (m_.bus.lastUnclaimed()) {
                    BusCycle cyc;
                    cyc.type = Cycle::MemRead;
                    cyc.addr = (uint16_t)A;
                    auto rdr = m_.bus.respondersTo(cyc);
                    std::snprintf(buf, sizeof buf, "%s: no board decodes writes here", fmtWord((uint16_t)A).c_str());
                    out << buf;
                    if (!rdr.empty())
                        out << " (" << rdr.front()->id << " answers reads -- it is ROM)";
                    out << ". byte discarded.\n";
                }
            }
            ++A;
        }
        // The PC is the panel's address: it ends on the last byte written. A bare
        // DEPOSIT wrote at the PC and leaves it there.
        if (a.size() > 2) {
            cpu->setPc((uint16_t)(A - 1));
            disasmNext_ = cpu->pc();
        }
        flush(out);
        // Push the last write's bus cycle to the panel (see EXAMINE). The burn/ROM
        // path drives no bus cycle, so its pump is a diff-gated no-op -- harmless.
        m_.pump();
        return true;
    }

    if (cmd == "EDIT") {
        // INTERACTIVE DEPOSIT (DESIGN.md 10). Show the address and the byte there, take
        // a new one, drop to the next. It writes through the REAL bus exactly like
        // DEPOSIT -- and burns a ROM the same way -- so it needs no CPU and, unlike
        // EXAMINE, does NOT move the PC: it is not the front panel. Its cursor is a
        // local that is gone the moment you type '.'.
        if (!need(2, "EDIT <addr> [ROM]")) return true;
        uint32_t A;
        if (!addrSym16(a[1], A, out)) return true;
        // No keyboard to take the new bytes from -- an MCP `command`, a `startup` list,
        // any exec() that is not inside a REPL. Loop on nothing and it would spin, so say
        // so: DEPOSIT is the non-interactive way to write memory.
        if (!in_ || !ed_) {
            out << "EDIT needs an interactive or piped session -- use DEPOSIT here.\n";
            return true;
        }
        // If this machine has a CPU we can assemble for, the operator may type a
        // mnemonic where a byte would go and have the encoding land in place. Null
        // when there is no CPU (m_.isa() == "") or the ISA has no assembler yet
        // (Z80): EDIT stays byte-only, exactly as before.
        const Assembler* asm_ = assemblerFor(m_.isa());
        // Write one byte through the SAME path DEPOSIT uses -- burn a ROM when
        // romOverride, else the bus, reporting a discarded byte the same way.
        // Returns false only on a FATAL ROM-burn failure so the caller stops; a
        // discarded RAM byte is reported but not fatal. Assembling an instruction
        // reuses this per byte, so a multi-byte encoding lands like N deposits.
        auto deposit1 = [&](uint32_t at, uint8_t byte) -> bool {
            if (romOverride) {
                std::string why;
                if (!burn(at, byte, why)) {
                    std::snprintf(buf, sizeof buf, "%s: %s", fmtWord((uint16_t)at).c_str(), why.c_str());
                    out << buf << "\n";
                    failed_ = true;
                    return false;  // a ROM you cannot burn will not burn on the next byte either
                }
            } else {
                m_.bus.memWrite((uint16_t)at, byte);
                // Same silence-is-a-bug rule DEPOSIT keeps: if nobody latched the
                // byte, SAY SO rather than let it vanish into a gap in the map.
                if (m_.bus.lastUnclaimed()) {
                    BusCycle bc;
                    bc.type = Cycle::MemRead;
                    bc.addr = (uint16_t)at;
                    auto rdr = m_.bus.respondersTo(bc);
                    std::snprintf(buf, sizeof buf, "%s: no board decodes writes here", fmtWord((uint16_t)at).c_str());
                    out << buf;
                    if (!rdr.empty())
                        out << " (" << rdr.front()->id << " answers reads -- it is ROM)";
                    out << ". byte discarded.\n";
                }
            }
            return true;
        };
        for (;;) {
            uint8_t v = rd(A);
            std::snprintf(buf, sizeof buf, "%s %s ", fmtWord((uint16_t)A).c_str(), fmtByte(v).c_str());
            std::string resp;
            if (!ed_->read(buf, resp, *in_)) break;  // EOF / Ctrl-D -- done
            size_t b0 = resp.find_first_not_of(" \t");
            std::string tok;
            if (b0 != std::string::npos) tok = resp.substr(b0, resp.find_last_not_of(" \t") - b0 + 1);
            if (tok == ".") break;                                   // done
            if (tok.empty()) { A = (A + 1) & 0xFFFF; continue; }     // leave it, next byte

            // BYTE FIRST: try the whole line as a plain byte exactly as before, so
            // every input that used to deposit a byte still does -- a bare CC is the
            // byte 0xCC, not CALL-carry (which always carries an address, so it has a
            // space and fails this and reaches the assembler below).
            uint32_t nv;
            std::string e;
            if (parseNum(tok, nv, octalMode() ? 8 : 16, e) && nv <= 0xFF) {
                if (!deposit1(A, (uint8_t)nv)) break;
                A = (A + 1) & 0xFFFF;
                continue;
            }

            // Not a byte. With no assembler for this ISA, that is the old bad-byte
            // error, unchanged. With one, hand it the line and let the encoding fall
            // out -- `IN 10` writes DB 10 and the prompt drops two bytes.
            if (!asm_) {
                out << (octalMode() ? "?  a byte is 000-377, or '.' to stop\n"
                                    : "?  a byte is 00-FF, or '.' to stop\n");  // stay put, re-prompt
                continue;
            }
            AsmResult r = asm_->assemble((uint16_t)A, tok, octalMode() ? 8 : 16);
            if (!r.error.empty()) {
                out << "?  " << r.error << ", or '.' to stop\n";  // stay put, re-prompt
                continue;
            }
            bool fatal = false;
            for (uint8_t byte : r.bytes) {
                if (!deposit1(A, byte)) { fatal = true; break; }
                A = (A + 1) & 0xFFFF;
            }
            if (fatal) break;
        }
        out << ".\n";
        flush(out);
        return true;
    }

    // ---------------- IN / OUT ----------------
    //
    // These run a REAL bus cycle -- the same ioRead/ioWrite the CPU will run once
    // it exists. So they have REAL SIDE EFFECTS: an IN from a UART's data port
    // consumes the byte, and the guest will never see it. That is not a wart to be
    // papered over, it is the whole point. This is a monitor, and poking a live
    // port is the oldest way there is to find out whether a card is alive. If you
    // want to look without touching, that is what SHOW and WHO are for.
    if (cmd == "IN") {
        if (!need(2, "IN <port>")) return true;
        uint32_t p;
        if (!addr(a[1], p, out)) return true;  // a port is on the wire: hex
        if (p > 0xFF) {
            out << "port is one byte: 00-FF\n";
            failed_ = true;
            return true;
        }
        uint8_t v = m_.bus.ioRead((uint8_t)p);
        std::snprintf(buf, sizeof buf, "port %s -> %s", fmtByte((uint8_t)p).c_str(), fmtByte(v).c_str());
        out << buf;
        // The distinction the bus exists to make. FF from a board and FF from an
        // empty slot are the same byte and completely different faults.
        if (m_.bus.lastUnclaimed()) out << "   (nobody answered -- the bus floated it)";
        out << "\n";
        flush(out);
        return true;
    }

    if (cmd == "OUT") {
        if (!need(3, "OUT <port> <byte>")) return true;
        uint32_t p, v;
        if (!addr(a[1], p, out) || !byteVal(a[2], v, out)) return true;
        if (p > 0xFF) {
            out << "port is one byte: 00-FF\n";
            failed_ = true;
            return true;
        }
        m_.bus.ioWrite((uint8_t)p, (uint8_t)v);
        std::snprintf(buf, sizeof buf, "port %s <- %s", fmtByte((uint8_t)p).c_str(),
                      fmtByte((uint8_t)(v & 0xFF)).c_str());
        out << buf;
        if (m_.bus.lastUnclaimed()) out << "   (nobody decodes this port -- the byte is gone)";
        out << "\n";
        flush(out);
        return true;
    }

    if (cmd == "FILL") {
        if (!need(3, "FILL <range> <byte> [ROM]")) return true;
        uint32_t lo, hi, v;
        if (!range(a[1], lo, hi, out) || !byteVal(a[2], v, out)) return true;
        for (uint32_t A = lo; A <= hi; ++A) {
            if (romOverride) {
                std::string why;
                if (!burn(A, (uint8_t)v, why)) {
                    std::snprintf(buf, sizeof buf, "%s: %s", fmtWord((uint16_t)A).c_str(), why.c_str());
                    out << buf << "\n";
                    failed_ = true;
                    return true;
                }
            } else {
                m_.bus.memWrite((uint16_t)A, (uint8_t)v);
            }
        }
        std::snprintf(buf, sizeof buf, "filled %s-%s with %s", fmtWord((uint16_t)lo).c_str(),
                      fmtWord((uint16_t)hi).c_str(), fmtByte(v).c_str());
        out << buf << "\n";
        flush(out);
        return true;
    }

    if (cmd == "SEARCH") {
        if (!need(3, "SEARCH <range> <bytes...>|\"string\"")) return true;
        uint32_t lo, hi;
        if (!range(a[1], lo, hi, out)) return true;
        std::vector<uint8_t> pat;
        for (size_t i = 2; i < a.size(); ++i) {
            if (a[i][0] == '"') {
                for (size_t k = 1; k < a[i].size(); ++k) pat.push_back((uint8_t)a[i][k]);
            } else {
                uint32_t v;
                if (!byteVal(a[i], v, out)) return true;
                pat.push_back((uint8_t)v);
            }
        }
        // An empty pattern matches everywhere -- and one past the range, since the loop
        // bound below subtracts 1 from its size. `SEARCH 0-FF ""` is a mistake: say so.
        if (pat.empty()) {
            out << "SEARCH: the pattern is empty\n";
            failed_ = true;
            return true;
        }
        int hits = 0;
        for (uint32_t A = lo; A + pat.size() - 1 <= hi; ++A) {
            bool ok = true;
            for (size_t k = 0; k < pat.size(); ++k)
                if (rd(A + k) != pat[k]) {
                    ok = false;
                    break;
                }
            if (ok) {
                std::snprintf(buf, sizeof buf, "%s", fmtWord((uint16_t)A).c_str());
                out << buf << "\n";
                ++hits;
            }
        }
        out << hits << " match(es)\n";
        return true;
    }

    if (cmd == "COMPARE") {
        if (!need(3, "COMPARE <range> <addr>")) return true;
        uint32_t lo, hi, dst;
        if (!range(a[1], lo, hi, out) || !addrSym16(a[2], dst, out)) return true;
        // DEPOSIT's rule: a block that would run past FFFF is refused, not wrapped to 0000.
        if (dst + (hi - lo) > 0xFFFF) {
            out << "the destination runs past FFFF\n";
            failed_ = true;
            return true;
        }
        // Print the first 32 mismatches, but count them all: the total is the real one.
        int diff = 0;
        for (uint32_t A = lo; A <= hi; ++A) {
            uint8_t x = rd(A), y = rd(dst + (A - lo));
            if (x == y) continue;
            if (++diff > 32) continue;
            std::snprintf(buf, sizeof buf, "%s %s != %s %s", fmtWord((uint16_t)A).c_str(),
                          fmtByte(x).c_str(), fmtWord((uint16_t)(dst + (A - lo))).c_str(),
                          fmtByte(y).c_str());
            out << buf << "\n";
        }
        if (diff > 32) out << "... (more)\n";
        out << diff << " difference(s)\n";
        return true;
    }

    if (cmd == "MOVE") {
        if (!need(3, "MOVE <range> <dest>")) return true;
        uint32_t lo, hi, dst;
        if (!range(a[1], lo, hi, out) || !addrSym16(a[2], dst, out)) return true;
        // DEPOSIT's rule: a block that would run past FFFF is refused, not wrapped to 0000.
        if (dst + (hi - lo) > 0xFFFF) {
            out << "the destination runs past FFFF\n";
            failed_ = true;
            return true;
        }
        std::vector<uint8_t> tmp;
        for (uint32_t A = lo; A <= hi; ++A) tmp.push_back(rd(A));
        for (size_t k = 0; k < tmp.size(); ++k) {
            if (romOverride) {
                std::string why;
                if (!burn(dst + (uint32_t)k, tmp[k], why)) {
                    std::snprintf(buf, sizeof buf, "%s: %s", fmtWord((uint16_t)(dst + k)).c_str(), why.c_str());
                    out << buf << "\n";
                    failed_ = true;
                    return true;
                }
            } else {
                m_.bus.memWrite((uint16_t)(dst + k), tmp[k]);
            }
        }
        out << tmp.size() << " bytes moved\n";
        flush(out);
        return true;
    }

    if (cmd == "LOAD") {
        if (!need(2, "LOAD <file> [AT <addr>] [FORMAT=BIN|HEX|SREC] [ROM]")) return true;
        a[1] = unquote(a[1]);  // and every message below now names the file, not the quote

        // LOAD is MOUNT's other half, and it keeps MOUNT's bargain: LOAD "LDRPS2.HEX",
        // whether it is a `startup` line in a machine file or something you type at the
        // prompt, means the bootstrap lying beside that machine's directory (resolveInput,
        // core/paths.h) -- the same folder its disks come from.
        a[1] = resolveInput(a[1]);
        uint32_t at = 0;
        bool haveAt = false;
        for (size_t i = 2; i + 1 < a.size(); ++i)
            if (is(a[i], "AT")) {
                if (!addrSym16(a[i + 1], at, out)) return true;
                haveAt = true;
            }

        // FORMAT=BIN|HEX. The file's CONTENTS decide by default and that is nearly
        // always right -- Intel HEX announces itself with a colon and hex digits, which
        // is a thing a flat binary essentially never opens with. FORMAT= is the override
        // for when it IS wrong, and it always wins.
        //
        // This was advertised in the help for a long time and parsed NOWHERE: you could
        // type FORMAT=HEX and it was dropped on the floor without a word. The command
        // reference promised it, so the reference was a lie -- fixed by making the code
        // tell the truth rather than by quietly deleting the promise.
        int forced = -1;  // -1 autodetect, 0 BIN, 1 HEX, 2 SREC
        for (size_t i = 2; i < a.size(); ++i) {
            if (upper(a[i]).rfind("FORMAT=", 0) != 0) continue;
            std::string want = upper(a[i]).substr(7);
            if (want == "HEX") forced = 1;
            else if (want == "BIN") forced = 0;
            else if (want == "SREC") forced = 2;
            else {
                out << "FORMAT=" << want << "? It is BIN, HEX or SREC.\n";
                failed_ = true;
                return true;
            }
        }

        std::ifstream f(a[1], std::ios::binary);
        if (!f) {
            out << "cannot open '" << a[1] << "'\n";
            failed_ = true;
            return true;
        }
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)),
                                  std::istreambuf_iterator<char>());
        Image img;
        std::string err;
        if (forced == 1 || (forced < 0 && looksLikeHex(data))) {
            if (!loadHex(data, img, err)) {
                out << a[1] << ": " << err << "\n";  // names the record. loudly.
                failed_ = true;
                return true;
            }
            // AT on a file that carries its own addresses moves the image so its FIRST
            // DATA RECORD lands there -- so AT means what it means for a flat binary
            // too: PUT IT HERE (Patrick, 2026-07-17). It used to ADD `at` to every
            // embedded address, which made one word mean "shift by" for HEX and "put at"
            // for BIN, and the difference only showed on a file that did not start at
            // zero. The arithmetic (anchor, and the modulo-64K wrap) is hex.h's.
            if (haveAt) relocateTo(img, at);
        } else if (forced == 2 || (forced < 0 && looksLikeSrec(data))) {
            // A Motorola S-record file carries its own addresses just like Intel HEX,
            // so it relocates the same way. Reached by autodetect or FORMAT=SREC.
            if (!loadSrec(data, img, err)) {
                out << a[1] << ": " << err << "\n";  // names the record. loudly.
                failed_ = true;
                return true;
            }
            if (haveAt) relocateTo(img, at);
        } else {
            if (!haveAt) {
                out << a[1] << " is a flat binary and carries no addresses -- it needs AT <addr>\n";
                failed_ = true;
                return true;
            }
            // A flat binary goes byte for byte from AT. If its last byte would land past
            // FFFF, refuse it: wrapping the rest to 0000 would overwrite low memory.
            if (!data.empty() && at + (uint64_t)data.size() - 1 > 0xFFFF) {
                out << a[1] << " runs past FFFF\n";
                failed_ = true;
                return true;
            }
            loadBin(data, at, img);
        }

        size_t gone = 0;
        std::string why;
        for (const auto& [A, v] : img.bytes) {
            if (romOverride) {
                // THE PROM BURNER. Behind the bus, into whichever chip answers here.
                if (!burn(A, v, why)) {
                    std::snprintf(buf, sizeof buf, "%s: %s", fmtWord((uint16_t)A).c_str(), why.c_str());
                    out << buf << "\n";
                    failed_ = true;
                    return true;
                }
            } else {
                m_.bus.memWrite((uint16_t)A, v);
                if (m_.bus.lastUnclaimed()) ++gone;
            }
        }
        // PAGES is the count CP/M's SAVE wants: 256-byte pages spanning the image,
        // low page through high page inclusive. For a .COM loaded at 0100 that is
        // exactly the SAVE argument -- 0100-07FF is `SAVE 7`.
        unsigned pages = img.empty() ? 0 : ((img.hi() >> 8) - (img.lo() >> 8) + 1);
        std::snprintf(buf, sizeof buf, "loaded %zu bytes (%u page%s) from %s (%s-%s)%s", img.size(),
                      pages, pages == 1 ? "" : "s",
                      a[1].c_str(), fmtWord(img.lo()).c_str(), fmtWord(img.hi()).c_str(),
                      romOverride ? " (ROM override)" : "");
        out << buf << "\n";
        if (gone) {
            // Loading through the bus is a bus write, so ROM does not take it -- exactly
            // as a real machine would not. Say so; do not quietly half-load.
            std::snprintf(buf, sizeof buf,
                          "  WARNING: %zu byte(s) landed nowhere (ROM, or unmapped). "
                          "To program a ROM: LOAD %s ROM",
                          gone, a[1].c_str());
            out << buf << "\n";
        }
        if (img.hasStart) {
            std::snprintf(buf, sizeof buf, "  start address %s (the PC is not set)", fmtWord(img.start).c_str());
            out << buf << "\n";
        }
        flush(out);
        return true;
    }

    if (cmd == "SAVE") {
        if (!need(3, "SAVE <file> <range> [FORMAT=BIN|HEX|OCTAL|PRN|ASM] [ENTRY=<addr>,...] [CPU=8080]"))
            return true;
        a[1] = unquote(a[1]);
        a[1] = resolveInput(a[1]);  // ...the same rule as LOAD, in reverse
        uint32_t lo, hi;
        if (!range(a[2], lo, hi, out)) return true;
        Image img;
        for (uint32_t A = lo; A <= hi; ++A) img.bytes[A] = rd(A);

        // THE NAME DECIDES, AND FORMAT= OVERRIDES IT -- SAVE goes by the filename unless
        // told otherwise (Patrick, 2026-07-17).
        //
        // Which is the other half of LOAD's rule, and deliberately not the same
        // mechanism: LOAD can read the file and see what it IS, and SAVE cannot -- the
        // file does not exist yet. So SAVE has only the name to go on, and a name is a
        // guess. FORMAT= is how you say it outright when the guess would be wrong.
        //
        // OCTAL is a THIRD, WRITE-ONLY format: an octal listing for reading, eyeballing
        // against a MITS manual, or pasting somewhere -- LOAD does not read it back
        // (there is no octal load path, deliberately). BIN and HEX round-trip; OCTAL
        // does not, and the confirmation says so by naming the format it wrote.
        //
        // PRN is a FOURTH, likewise write-only: the DISASM listing -- address, object
        // bytes, mnemonic and any labels you have SYMBOLS-loaded -- written to a file
        // instead of the screen, for reading and marking up when reverse-engineering
        // code (issue #176). It is a listing, not source: it does not re-assemble, and
        // like OCTAL there is no load path back.
        //
        // ASM is source that does re-assemble (issue #1083, DESIGN.md 10.3.3): code is
        // traced from the ENTRY= addresses, and the rest is DB.
        enum class Fmt { Bin, Hex, Oct, Prn, Asm } fmt = Fmt::Bin;
        std::string uname = upper(a[1]);
        auto endsWith = [&](std::string ext) {
            return uname.size() > ext.size() && uname.rfind(ext) == uname.size() - ext.size();
        };
        if (endsWith(".HEX")) fmt = Fmt::Hex;
        else if (endsWith(".OCT")) fmt = Fmt::Oct;
        else if (endsWith(".PRN") || endsWith(".LST")) fmt = Fmt::Prn;
        else if (endsWith(".ASM")) fmt = Fmt::Asm;
        std::string asmOnly;  // the first ENTRY= or CPU= word: only ASM has a use for one
        std::string cpuWant;
        std::vector<uint16_t> entries;
        for (size_t i = 3; i < a.size(); ++i) {
            const std::string word = upper(a[i]);
            if (word.rfind("ENTRY=", 0) == 0) {
                if (asmOnly.empty()) asmOnly = "ENTRY=";
                std::string list = a[i].substr(6);
                for (size_t from = 0; from <= list.size();) {
                    size_t comma = std::min(list.find(',', from), list.size());
                    uint32_t e = 0;
                    if (comma == from) {
                        out << "ENTRY= has an address missing. Write the list with no spaces: "
                               "ENTRY=100,180\n";
                        failed_ = true;
                        return true;
                    }
                    if (!addrSym16(list.substr(from, comma - from), e, out)) return true;
                    if (e < lo || e > hi) {
                        out << "ENTRY " << fmtWord((uint16_t)e) << " is not in "
                            << fmtWord((uint16_t)lo) << "-" << fmtWord((uint16_t)hi) << ".\n";
                        failed_ = true;
                        return true;
                    }
                    entries.push_back((uint16_t)e);
                    from = comma + 1;
                }
                continue;
            }
            if (word.rfind("CPU=", 0) == 0) {
                if (asmOnly.empty()) asmOnly = "CPU=";
                cpuWant = a[i].substr(4);
                if (cpuWant != "8080") {
                    out << "CPU=" << cpuWant << "? SAVE writes source for the 8080 only: CPU=8080.\n";
                    failed_ = true;
                    return true;
                }
                continue;
            }
            // An ignored word would write the wrong file and say nothing: `ENTRY 115`
            // would trace from the wrong place.
            if (word.rfind("FORMAT=", 0) != 0) {
                out << "SAVE does not know '" << a[i]
                    << "'. After the range it takes FORMAT=, ENTRY= and CPU=, with no spaces in them.\n";
                failed_ = true;
                return true;
            }
            std::string want = word.substr(7);
            if (want == "HEX") fmt = Fmt::Hex;
            else if (want == "BIN") fmt = Fmt::Bin;
            else if (want == "OCTAL" || want == "OCT") fmt = Fmt::Oct;
            else if (want == "PRN" || want == "LST" || want == "LISTING") fmt = Fmt::Prn;
            else if (want == "ASM") fmt = Fmt::Asm;
            else {
                out << "FORMAT=" << want << "? It is BIN, HEX, OCTAL, PRN or ASM.\n";
                failed_ = true;
                return true;
            }
        }
        if (!asmOnly.empty() && fmt != Fmt::Asm) {
            out << asmOnly << " is for source. Use a name that ends in .ASM, or add FORMAT=ASM.\n";
            failed_ = true;
            return true;
        }

        // PRN needs to decode, so it needs an instruction set -- resolved the same way
        // DISASM resolves it (the active core's ISA). No CPU, no decoder, no listing:
        // say so before we truncate a file we cannot fill.
        const Disassembler* prnDis = nullptr;
        if (fmt == Fmt::Prn) {
            std::string want = m_.isa();
            if (!want.empty()) prnDis = disassemblerFor(want);
            if (!prnDis) {
                out << "no CPU in this machine, so I cannot disassemble a .PRN listing.\n"
                       "Use HEX or OCTAL for a data view, or add a CPU.\n";
                failed_ = true;
                return true;
            }
        }

        // ASM.COM knows the 8080 and nothing else. A Z80 or an 8085 can run 8080 code, so
        // the operator can say that this is 8080 code; the machine cannot know it.
        AsmSource source;
        if (fmt == Fmt::Asm) {
            const std::string isa = m_.isa();
            if (cpuWant.empty() && isa != "8080") {
                out << (isa.empty() ? "no CPU in this machine" : "the CPU in this machine is a " + upper(isa))
                    << ", and SAVE writes source for the 8080 only.\n"
                       "If this is 8080 code, add CPU=8080.\n";
                failed_ = true;
                return true;
            }
            if (entries.empty()) entries.push_back((uint16_t)lo);
            source = writeAsmSource((uint16_t)lo, img.flat(), entries, m_.syms);
        }

        std::ofstream f(a[1], std::ios::binary);
        if (!f) {
            out << "cannot write '" << a[1] << "'\n";
            failed_ = true;
            return true;
        }
        const char* fmtName = "bin";
        if (fmt == Fmt::Hex) {
            f << saveHex(img);
            fmtName = "hex";
        } else if (fmt == Fmt::Oct) {
            // Always octal, whatever base the console prints in: a .OCT file is an
            // octal artifact, not a view of one session. Split-octal addresses (hi
            // byte, lo byte -- the front-panel convention), octal bytes 000-377, eight
            // to a line so a line that starts on an /8 boundary opens on a round octal
            // address. The header range is fixed hex so the file is reproducible.
            char ob[48];
            std::snprintf(ob, sizeof ob, "; altairsim octal image  %04X-%04X\n",
                          (unsigned)lo, (unsigned)hi);
            f << ob;
            for (uint32_t A = lo; A <= hi;) {
                std::snprintf(ob, sizeof ob, "%03o %03o ", (unsigned)((A >> 8) & 0xFF),
                              (unsigned)(A & 0xFF));
                f << ob;
                for (int k = 0; k < 8 && A <= hi; ++k, ++A) {
                    std::snprintf(ob, sizeof ob, " %03o", (unsigned)rd(A));
                    f << ob;
                }
                f << "\n";
            }
            fmtName = "octal";
        } else if (fmt == Fmt::Prn) {
            // The DISASM listing, to a file instead of the screen. disasmLine writes
            // exactly what DISASM prints -- address, object bytes, mnemonic, and any
            // SYMBOLS labels heading their own line -- and follows the console base,
            // so a session in octal writes an octal listing. We disassemble forward
            // from lo, one instruction at a time, until we reach hi; the last
            // instruction may read a byte or two past hi (its own operand), exactly
            // as DISASM does on screen.
            char hb[48];
            std::snprintf(hb, sizeof hb, "; altairsim disassembly  %04X-%04X\n",
                          (unsigned)lo, (unsigned)hi);
            f << hb;
            for (uint32_t at = lo; at <= hi;) {
                at += disasmLine(at, *prnDis, f);
                if (at > 0xFFFF) break;  // ran off the top of memory; do not wrap silently
            }
            fmtName = "listing";
        } else if (fmt == Fmt::Asm) {
            f << source.text;
            fmtName = "asm";
        } else {
            for (auto v : img.flat()) f.put((char)v);
        }
        std::snprintf(buf, sizeof buf, "saved %s-%s to %s (%s)", fmtWord((uint16_t)lo).c_str(),
                      fmtWord((uint16_t)hi).c_str(), a[1].c_str(), fmtName);
        out << buf << "\n";
        if (fmt != Fmt::Asm) return true;

        // What the trace could not settle. A DB range is a table or an entry address that
        // nobody gave, and only the operator can tell which, so every one is printed.
        auto say = [&](const std::string& text) {
            const char* indent = "  ";
            for (const auto& l : wrapText(text, 74)) {
                out << indent << l << "\n";
                indent = "    ";
            }
        };
        auto list = [&](const std::vector<uint16_t>& at) {
            std::string s;
            for (uint16_t v : at) s += " " + fmtWord(v);
            return s;
        };
        std::string code = std::to_string(source.codeBytes) + " of " +
                           std::to_string(hi - lo + 1) + " bytes are code.";
        if (!source.data.empty()) code += " DB:";
        for (const auto& [from, to] : source.data)
            code += " " + fmtWord(from) + (from == to ? "" : "-" + fmtWord(to));
        say(code);
        for (const auto& p : source.pchl)
            say("PCHL at " + fmtWord(p.addr) + " was not followed." +
                (p.calls.empty() ? "" : " Called from:" + list(p.calls)));
        if (!source.hlt.empty()) say("The trace stopped at HLT:" + list(source.hlt));
        if (!source.undocumented.empty())
            say("The trace stopped at an undocumented opcode:" + list(source.undocumented));
        if (!source.unusedNames.empty()) {
            std::string names = "Names not used, because ASM refuses them or they are in use:";
            for (const auto& n : source.unusedNames) names += " " + n;
            say(names);
        }
        return true;
    }

    // ---------------- THE CPU ----------------

    if (cmd == "REGS") {
        if (!needCpu(out)) return true;
        showRegs(out);
        return true;
    }

    // DISASM. It needs an instruction set, NOT a CPU -- which is why it worked in
    // milestone 1a against the DBL PROM with an empty backplane, and why the 8080
    // decode tables were exercised long before anything executed them.
    //
    // You do not normally name the CPU, and must not have to: the active core says
    // which instruction set it speaks and DISASM asks it (DESIGN.md 3.0.2).
    if (cmd == "DISASM") {
        std::string want;
        for (size_t i = 1; i < a.size(); ++i) {
            if (upper(a[i]).rfind("CPU=", 0) == 0) {
                want = a[i].substr(4);
                a.erase(a.begin() + (long)i);
                break;
            }
        }
        if (want.empty()) want = m_.isa();
        if (want.empty()) {
            out << "no CPU in this machine, so I do not know how to decode these bytes.\n"
                   "Say which: DISASM " << (a.size() > 1 ? a[1] : "<addr>") << " CPU=8080\n";
            failed_ = true;
            return true;
        }
        const Disassembler* d = disassemblerFor(want);
        if (!d) {
            out << "no instruction set '" << want << "'. Known:";
            for (const auto& s : instructionSets()) out << " " << s;
            out << "\n";
            failed_ = true;
            return true;
        }

        uint32_t lo = disasmNext_, hi = 0;
        uint32_t n = 16;  // a screenful, and a count -- so it is DECIMAL
        bool haveRange = false;
        if (a.size() >= 2) {
            if (a[1].find('-') != std::string::npos || a[1].find('/') != std::string::npos) {
                if (!range(a[1], lo, hi, out)) return true;
                haveRange = true;
            } else if (!addrSym16(a[1], lo, out)) {
                return true;
            }
        }
        if (a.size() >= 3 && !haveRange && !count(a[2], n, out)) return true;

        uint32_t at = lo;
        for (uint32_t i = 0; haveRange ? at <= hi : i < n; ++i) {
            at += disasmLine(at, *d, out);
            if (at > 0xFFFF) break;  // ran off the top of memory; do not wrap silently
        }
        disasmNext_ = at & 0xFFFF;
        return true;
    }

    // STEP -- one instruction, with real bus cycles, through the real decode.
    if (cmd == "STEP") {
        CpuCore* cpu = needCpu(out);
        if (!cpu) return true;
        // A HLT that nothing can end: a step would execute nothing and count idle
        // T-states. A HLT waiting on an interrupt still steps -- time passes, and the
        // interrupt that ends it is clocked by those T-states.
        if (refuseHalted(cpu, out, /*finalOnly=*/true)) return true;

        uint32_t n = 1;
        if (a.size() >= 2 && !count(a[1], n, out)) return true;  // a count: DECIMAL

        SigintGuard guard;

        // Printing every instruction is what STEP is FOR -- watching them go by is
        // the point. Past a screenful or two that stops being a trace and starts
        // being a flood, so we run quietly and report. The cutoff is arbitrary; the
        // behaviour is not, and it is stated rather than discovered.
        const uint32_t kEcho = 32;
        bool echo = n <= kEcho;

        RunResult total;
        for (uint32_t i = 0; i < n; ++i) {
            // One line per instruction, printed AFTER it runs: the machine as it now
            // stands, with the instruction the PC has reached next. This is the same
            // register-and-mnemonic line HISTORY records. STEP used to print a line
            // BEFORE each instruction and one more after the last, so a single `S`
            // showed two lines -- and every step repeated the previous PC, reading as
            // if two instructions had run. `S 3` now shows three lines, not four.
            RunResult r = m_.debug.run(1);
            total.steps += r.steps;
            total.tStates += r.tStates;
            total.pc = r.pc;
            bool stopped = r.why != StopReason::Steps;
            if (stopped) reportStop(r, m_.debug, out, intsOff());
            if (echo) showRegs(out);
            if (stopped) break;
        }
        flush(out);
        // Push the last instruction's final bus cycle to the panel (see EXAMINE). One
        // pump reflects the resting state, not per-instruction -- the lamps show the
        // last bus cycle, as they did on real hardware.
        m_.pump();
        disasmNext_ = cpu->pc();
        if (!echo) {
            char b[96];
            std::snprintf(b, sizeof b, "%llu instructions, %llu T-states.",
                          (unsigned long long)total.steps, (unsigned long long)total.tStates);
            out << b << "\n";
            showRegs(out);
        }
        return true;
    }

    // NEXT -- STEP that does not descend. At a CALL or RST it runs the callee to
    // completion and stops at the return address, so a subroutine reads as one step;
    // anything else is a plain single STEP. The mechanism is exactly what the
    // operator would do by hand: a temporary breakpoint at the return address and a
    // RUN. So it goes through runMachine() -- the callee is LIVE (it can read the
    // console) and interruptible (ATTN, ^C), and a real breakpoint inside it still
    // stops there. The temp target lives in the Debugger, off the user's list.
    if (cmd == "NEXT") {
        CpuCore* cpu = needCpu(out);
        if (!cpu) return true;
        if (refuseHalted(cpu, out, /*finalOnly=*/true)) return true;  // as a bare RUN

        uint8_t op = m_.bus.peek(cpu->pc());
        SigintGuard guard;
        if (isCall(op) || isRst(op)) {
            uint8_t len = 1;
            if (const Disassembler* d = disassemblerFor(cpu->isa())) len = insnAt(cpu->pc(), *d).len;
            m_.debug.setStepTarget((cpu->pc() + len) & 0xFFFF);
            runMachine(out, /*stepOver=*/true);
            m_.debug.setStepTarget(-1);  // ALWAYS clear -- a real bp/HLT/ATTN may have stopped us first
        } else {
            RunResult r = m_.debug.run(1);
            if (r.why != StopReason::Steps) reportStop(r, m_.debug, out, intsOff());
        }
        flush(out);
        // Push the resting bus cycle to the panel (see EXAMINE). The CALL/RST branch
        // already pumped inside runMachine; this extra pump is diff-gated -- harmless.
        m_.pump();
        disasmNext_ = cpu->pc();
        showRegs(out);
        return true;
    }

    // RUN -- the switch on the panel. `RUN <addr>` is EXAMINE + RUN: it loads the
    // PC exactly as EXAMINE does, because on the panel that is literally the pair of
    // switches you throw. Everything else is in runMachine().
    if (cmd == "TYPE") {
        // Inject keystrokes at the guest console -- type-ahead, exactly what a key from
        // the VDM window or the terminal does (host/console.h). A `startup` line does this
        // BEFORE the RUN that boots the guest, which is how a machine file launches a
        // program the monitor cannot reach (e.g. SOLOS `XE`). See the command's HELP.
        if (!need(2, "TYPE \"text\"")) return true;
        // Quoted text comes from the raw line, not from `a`: tokenize() would end it at
        // the first `"`, escaped or not (issue #624). An unquoted word is `a[1]`, as ever.
        const std::string raw  = restOfLine(line, 1);
        const std::string keys = decodeTypeEscapes(raw[0] == '"' ? typeQuotedText(raw) : a[1]);
        // Under --mcp Console::instance() is not wired to the guest -- its console line was
        // rebound to a ScriptedStream (mcp/server.cpp), so a plain inject() would vanish
        // and TYPE would silently do nothing (issue #427). Feed the scripted line the guest
        // actually reads, the same one the send/run tools feed, so TYPE reaches it too.
        if (mcpMode_) {
            if (ScriptedStream* con = mcpScriptedConsole(m_, consoleHolds_)) {
                con->feed(keys);
                return true;
            }
            out << "TYPE: no console line under --mcp -- CONNECT a serial unit to the "
                   "console (or use the send/run tools' input)\n";
            failed_ = true;
            return true;
        }
        // Behind a PASTE the text waits its turn, so the two arrive in the order given.
        Console::instance().typeText(keys);
        return true;
    }

    if (cmd == "PASTE") {
        // A host file as keyboard input -- what a paste from the clipboard does, for a
        // file of any size. The console reads the file as the guest takes bytes
        // (host/console.h, pasteFile); it is never held whole. See the command's HELP.
        if (!need(2, "PASTE <file>")) return true;
        const std::string name = unquote(a[1]);
        const std::string path = resolveInput(name);  // beside the machine, as LOAD
        if (mcpMode_) {
            // The scripted line has no size limit, so it takes the file whole (see TYPE).
            ScriptedStream* con = mcpScriptedConsole(m_, consoleHolds_);
            if (!con) {
                out << "PASTE: no console line under --mcp -- CONNECT a serial unit to the "
                       "console\n";
                failed_ = true;
                return true;
            }
            std::ifstream f(path, std::ios::binary);
            std::error_code ec;
            if (!f.is_open() || std::filesystem::is_directory(path, ec)) {
                out << "PASTE: cannot open '" << name << "'\n";
                failed_ = true;
                return true;
            }
            std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            con->feed(bytes);
            out << "pasting " << name << " (" << bytes.size() << " bytes)\n";
            return true;
        }
        std::string err;
        if (!Console::instance().pasteFile(path, err)) {
            out << "PASTE: " << err << "\n";
            failed_ = true;
            return true;
        }
        std::error_code ec;
        out << "pasting " << name << " (" << std::filesystem::file_size(path, ec)
            << " bytes)\n";
        return true;
    }

    if (cmd == "NOPASTE") {
        const uint64_t n = Console::instance().cancelPaste();
        if (n) out << "paste stopped: " << n << " byte(s) not sent.\n";
        else   out << "nothing is being pasted.\n";
        return true;
    }

    if (cmd == "RUN") {
        CpuCore* cpu = needCpu(out);
        if (!cpu) return true;

        // A HALTED PROCESSOR (#770). The panel's RUN only lets the processor go on, and a
        // halted one goes nowhere until RESET. `RUN <addr>` is EXAMINE + RUN, and EXAMINE
        // cannot move a halted processor's PC, so it refuses any halt. A bare RUN still
        // waits out an EI/HLT for the interrupt that ends it, and refuses only a halt
        // that nothing can end.
        // RUN [addr] [UNTIL "text"] [TIMEOUT=<s>] (#1041). The words after the address
        // come in any order; a first word that is one of them means there is no address.
        RunLimits lim;
        size_t    words  = 1;  // a[1..words) is the address, if there is one
        bool      haveAt = false;
        auto isLimitWord = [&](const std::string& w) {
            return is(w, "UNTIL") || upper(w).rfind("TIMEOUT=", 0) == 0;
        };
        if (a.size() >= 2 && !isLimitWord(a[1])) {
            haveAt = true;
            words  = 2;
        }
        for (size_t i = words; i < a.size(); ++i) {
            if (is(a[i], "UNTIL")) {
                if (i + 1 >= a.size()) {
                    out << "RUN: UNTIL needs a text, as in RUN UNTIL \"A>\"\n";
                    failed_ = true;
                    return true;
                }
                const std::string& t = a[++i];
                lim.untilShown = (!t.empty() && t[0] == '"') ? t.substr(1) : t;
                lim.until      = decodeTypeEscapes(lim.untilShown);
                if (lim.until.empty()) {
                    out << "RUN: the UNTIL text is empty. Give the text the guest prints.\n";
                    failed_ = true;
                    return true;
                }
            } else if (upper(a[i]).rfind("TIMEOUT=", 0) == 0) {
                uint32_t secs = 0;
                if (!count(a[i].substr(8), secs, out)) return true;
                if (secs == 0) {
                    out << "RUN: TIMEOUT is in seconds and must be 1 or more.\n";
                    failed_ = true;
                    return true;
                }
                lim.timeoutSec = secs;
            } else {
                out << "RUN: " << a[i] << " is not understood. "
                    << "RUN [addr] [UNTIL \"text\"] [TIMEOUT=<seconds>]\n";
                failed_ = true;
                return true;
            }
        }

        // UNTIL watches the host console, so a run whose console is somewhere else (a
        // terminal window, a socket) has nothing for it to watch. Say so before it starts.
        if (!lim.until.empty() && !mcpMode_ && !lineWiring(m_).anyConsole) {
            out << "RUN: UNTIL watches the host console, and no unit holds it. "
                   "CONNECT the console unit to `console` first.\n";
            failed_ = true;
            return true;
        }

        if (refuseHalted(cpu, out, /*finalOnly=*/!haveAt)) return true;

        if (haveAt) {
            uint32_t at;
            if (!addrSym16(a[1], at, out)) return true;
            cpu->setPc((uint16_t)at);
        }

        // Under MCP the server is single-threaded and there is no keyboard to press ATTN,
        // so entering the unbounded run loop would wedge the connection forever (this is
        // also the RUN inside a CONFIG LOAD startup). Park the PC and return; the client
        // advances with the non-blocking `run` tool (mcp/server.cpp).
        if (mcpMode_) {
            char b[64];
            std::snprintf(b, sizeof b, "%04X", (unsigned)cpu->pc());
            out << "PC set to " << b
                << "; not entering the run loop under MCP -- advance with the run tool.\n";
            if (!lim.until.empty() || lim.timeoutSec)
                out << "UNTIL and TIMEOUT do nothing here: the run tool has `until` and "
                       "`timeout_ms`.\n";
            disasmNext_ = cpu->pc();
            showRegs(out);
            return true;
        }

        runMachine(out, false, lim);

        flush(out);
        disasmNext_ = cpu->pc();
        showRegs(out);
        return true;
    }

    // BREAK. Three kinds, and only ONE of them is about the CPU:
    //
    //   BREAK <addr>          PC lands here -- one comparison against a register
    //   BREAK MEM R|W <addr>  a bus CYCLE touched this address
    //   BREAK IO R|W <port>   a bus CYCLE touched this port
    //
    // The last two are bus observers (DESIGN.md 3.0.3), so they catch a DMA
    // transfer as readily as a processor, and they will work unchanged on a Z80.
    if (cmd == "BREAK") {
        if (a.size() < 2) {
            const auto& bps = m_.debug.breakpoints();
            if (bps.empty()) {
                out << "no breakpoints.\n";
                return true;
            }
            out << " id  what          hits\n";
            for (const Breakpoint& b : bps) {
                std::snprintf(buf, sizeof buf, "%3d  %-12s %5llu", b.id, b.describe().c_str(),
                              (unsigned long long)b.hits);
                out << buf << "\n";
            }
            return true;
        }

        // A trailing TRACE ON|OFF makes this a TRACEPOINT: it acts and the machine
        // keeps running. Stripped FIRST, because IF takes the whole rest of the line
        // as its expression and would otherwise eat it -- and `BREAK 200 IF HL==8000
        // TRACE ON` is exactly the combination worth having. `end` is the end of the
        // breakpoint proper from here on; nothing below may look at a.size() again.
        BreakAction action = BreakAction::Stop;
        size_t end = a.size();
        if (end >= 2 && is(a[end - 2], "TRACE") &&
            (is(a[end - 1], "ON") || is(a[end - 1], "OFF"))) {
            action = is(a[end - 1], "ON") ? BreakAction::TraceOn : BreakAction::TraceOff;
            end -= 2;
        }

        // A tracepoint may be the FIRST mention of tracing in a session, and the
        // debugger cannot default a sink for itself -- it is core, and the console is
        // the monitor's. So point it here, but leave it OFF: the tracepoint turns it
        // on when it fires, which is the whole point of arming one.
        //
        // Under --mcp there is no "here": `out` is the text of ONE tool reply and is
        // gone before the tracepoint can fire (issue #613). Refuse, and say what works.
        auto tracepointSink = [&]() {
            if (action != BreakAction::TraceOn || m_.debug.traceConfigured()) return true;
            if (mcpMode_) {
                out << "BREAK: a tracepoint needs a trace file under --mcp -- name it first: "
                       "TRACE ON <file>, then TRACE OFF\n";
                failed_ = true;
                return false;
            }
            m_.debug.traceTo(&out, 0);
            m_.debug.traceOff();
            return true;
        };

        // BREAK <kind> <action> -- a DEVICE-EVENT breakpoint (BREAK TAPE STOP, and its
        // future siblings). It fires when a board reaches a named hardware state, not on a
        // bus cycle or a PC value, so it is checked here BEFORE the address path -- a
        // <kind> word that matched must resolve to a member of that kind or error, never
        // fall through to be read as a symbol. One table (core/debug.h kDeviceEvents)
        // drives this parser, describe() and the run-loop poll together, so a new member
        // is a single row and the three cannot drift. A trailing TRACE ON|OFF was already
        // stripped, so BREAK TAPE STOP TRACE ON arms a tracepoint for free.
        for (const DeviceEvent& de : kDeviceEvents) {
            if (!is(a[1], de.kind)) continue;
            if (end == 3 && is(a[2], de.action)) {
                if (!tracepointSink()) return true;
                int id = m_.debug.add(de.bk, 0, 0, nullptr, action);
                for (const Breakpoint& b : m_.debug.breakpoints())
                    if (b.id == id) out << "breakpoint " << id << ": " << b.describe() << "\n";
                return true;
            }
            // The <kind> matched but the rest did not -- list what this kind accepts,
            // the same "which?" idiom BREAK MEM|IO uses for a bad R|W.
            out << "which? BREAK " << upper(a[1]);
            for (const DeviceEvent& e2 : kDeviceEvents)
                if (is(a[1], e2.kind)) out << " " << e2.action;
            out << "\n";
            failed_ = true;
            return true;
        }

        BreakKind kind = BreakKind::Pc;
        size_t argi = 1;
        bool io = is(a[1], "IO"), mem = is(a[1], "MEM");
        if (io || mem) {
            if (!need(3, "BREAK MEM|IO R|W <addr>")) return true;
            bool w = is(a[2], "W") || is(a[2], "WRITE");
            bool rd_ = is(a[2], "R") || is(a[2], "READ");
            if (!w && !rd_) {
                out << "which? BREAK " << upper(a[1]) << " R <addr>   or   ... W <addr>\n";
                failed_ = true;
                return true;
            }
            kind = io ? (w ? BreakKind::IoWrite : BreakKind::IoRead)
                      : (w ? BreakKind::MemWrite : BreakKind::MemRead);
            argi = 3;
        }
        if (end <= argi) {
            out << "usage: BREAK <addr> | BREAK MEM R|W <addr> | BREAK IO R|W <port>\n";
            failed_ = true;
            return true;
        }

        uint32_t lo, hi;
        if (a[argi].find('-') != std::string::npos || a[argi].find('/') != std::string::npos) {
            if (!range(a[argi], lo, hi, out)) return true;
        } else {
            // A symbol names a memory or PC break target; an I/O break wants a PORT, where a
            // symbol (a memory address) has no meaning -- so that one stays on addr().
            if (!(io ? addr(a[argi], lo, out) : addrSym16(a[argi], lo, out))) return true;
            hi = lo;
        }
        // A port is one byte. range() already holds an address range to FFFF.
        if (io && hi > 0xFF) {
            out << "port is one byte: 00-FF\n";
            failed_ = true;
            return true;
        }

        // A CONDITION on the breakpoint. Two keywords, and which is legal depends on the
        // kind:
        //   IF <expr>    -- a gate on the registers. On a plain BREAK <addr> it is the
        //                   PC-arrival state; on a MEM/IO breakpoint it is judged at the
        //                   instruction boundary against the state the instruction BEGAN
        //                   with (its inputs). Valid on every kind.
        //   LOADS <expr> -- tests the value an IN just read, judged AFTER the instruction
        //                   retires -- the one place that value is in a register. Only on
        //                   BREAK IO R <port>, where a read loads a register.
        // A MEM/IO condition used to be refused outright: it fires INSIDE an instruction,
        // where "what is A?" had no boundary-consistent answer. Deferring the judgement to
        // the boundary (core/debug.h CondWhen) is what makes it answerable. The rest of the
        // line is the expression; the parser re-tokenizes it, so spacing does not matter.
        std::shared_ptr<const Expr> cond;
        CondWhen when = CondWhen::Before;
        if (end > argi + 1 && (is(a[argi + 1], "IF") || is(a[argi + 1], "LOADS"))) {
            bool loads = is(a[argi + 1], "LOADS");
            if (loads) {
                if (kind != BreakKind::IoRead) {
                    out << "LOADS applies to BREAK IO R <port> -- it tests the value an "
                           "IN read.\n";
                    failed_ = true;
                    return true;
                }
                when = CondWhen::After;
            }
            CpuCore* cpu = needCpu(out);
            if (!cpu) return true;

            std::string src;
            for (size_t i = argi + 2; i < end; ++i) {
                if (!src.empty()) src += " ";
                src += a[i];
            }
            if (src.empty()) {
                out << "usage: BREAK ... " << (loads ? "LOADS" : "IF")
                    << " <expr>   e.g. BREAK IO R 10 "
                    << (loads ? "LOADS A>7F" : "IF A==0") << "\n";
                failed_ = true;
                return true;
            }

            // A bare word is a register if the CPU reflects one by that name -- that
            // is what tells `A` the accumulator from `0A` the number.
            std::vector<RegDef> regs = cpu->registers();
            auto known = [&regs](const std::string& name) {
                for (const RegDef& reg : regs)
                    if (upper(reg.name) == upper(name)) return true;
                return false;
            };
            // ...and a bare word that is NOT a register may be a loaded symbol, folded to
            // its value so `BREAK 200 IF HL==STACK` reads the label. Registers win.
            auto symbol = [this](const std::string& name, uint32_t& v) {
                return m_.syms.lookup(name, v);
            };
            std::string perr;
            cond = Expr::parse(src, known, perr, symbol);
            if (!cond) {
                out << "bad condition: " << perr << "\n";
                failed_ = true;
                return true;
            }
        }

        if (!tracepointSink()) return true;

        int id = m_.debug.add(kind, lo, hi, cond, action, when);
        for (const Breakpoint& b : m_.debug.breakpoints())
            if (b.id == id) out << "breakpoint " << id << ": " << b.describe() << "\n";
        return true;
    }

    if (cmd == "NOBREAK") {
        if (a.size() < 2) {
            size_t n = m_.debug.breakpoints().size();
            m_.debug.clear();
            out << n << " breakpoint(s) cleared.\n";
            return true;
        }
        uint32_t id;
        if (!count(a[1], id, out)) return true;  // an id is not on the wire: DECIMAL
        std::string err;
        if (!m_.debug.remove((int)id, err)) {
            out << err << "\n";
            failed_ = true;
            return true;
        }
        out << "breakpoint " << id << " cleared.\n";
        return true;
    }

    // TRACE and HISTORY watch the SAME cycle stream every board sees, from outside
    // the backplane (DESIGN.md 3.0.3). Not CPU features -- they catch a DMA transfer
    // as readily as the processor and work unchanged on any core.
    if (cmd == "TRACE") {
        if (a.size() < 2 || (!is(a[1], "ON") && !is(a[1], "OFF"))) {
            out << "usage: TRACE ON|OFF [file] [MASK=IN,OUT,IRQ,DMA,CONTENTION]\n";
            failed_ = true;
            return true;
        }
        if (is(a[1], "OFF")) {
            // The sink STAYS -- TRACE OFF stops the tracing, it does not forget where
            // it was going, so `TRACE ON <file> MASK=...` then `TRACE OFF` is how you
            // aim a tracepoint at a file. (The debugger flushes a file as it stops.)
            m_.debug.traceOff();
            out << "trace off.";
            if (m_.debug.traceConfigured())
                out << "  (where it goes is remembered: TRACE ON, or a tracepoint, resumes it.)";
            out << "\n";
            return true;
        }

        // TRACE ON [file] [MASK=...]. Order does not matter: a MASK= token is the
        // mask, anything else is the file (at most one).
        unsigned mask = 0;
        std::string file;
        for (size_t i = 2; i < a.size(); ++i) {
            if (upper(a[i]).rfind("MASK=", 0) == 0) {
                std::string list = a[i].substr(5);
                // A mask that names nothing would be mask 0 -- which means NO mask, every
                // cycle. Refused rather than read as the opposite of what it says.
                if (list.find_first_not_of(',') == std::string::npos) {
                    out << "TRACE: MASK= names nothing -- pick from IN,OUT,IRQ,DMA,CONTENTION\n";
                    failed_ = true;
                    return true;
                }
                size_t start = 0;
                while (start <= list.size()) {
                    size_t comma = list.find(',', start);
                    std::string tok = list.substr(start, comma - start);
                    if (!tok.empty()) {
                        if (is(tok, "IN"))              mask |= Debugger::InCycle;
                        else if (is(tok, "OUT"))        mask |= Debugger::OutCycle;
                        else if (is(tok, "IRQ"))        mask |= Debugger::Irq;
                        else if (is(tok, "DMA"))        mask |= Debugger::Dma;
                        else if (is(tok, "CONTENTION")) mask |= Debugger::Contended;
                        else {
                            out << "TRACE: unknown mask '" << tok
                                << "' -- pick from IN,OUT,IRQ,DMA,CONTENTION\n";
                            failed_ = true;
                            return true;
                        }
                    }
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            } else if (file.empty()) {
                file = a[i];
            } else {
                out << "TRACE: unexpected '" << a[i] << "'\n";
                failed_ = true;
                return true;
            }
        }

        if (!file.empty()) {
            // The debugger owns the file -- it has to outlive this Monitor (issue #613).
            file = resolveInput(file);  // rooted at the machine's dir; a typed `~` expands
            if (!m_.debug.traceToFile(file, mask)) {
                out << "TRACE: cannot open " << file << "\n";
                failed_ = true;
                return true;
            }
        } else if (mcpMode_) {
            // No file means the console, and under --mcp there is none: `out` is the text
            // of this one reply and is gone before the next cycle runs.
            out << "TRACE: name a file under --mcp (TRACE ON <file>), or read the cycles "
                   "with the bus_trace tool\n";
            failed_ = true;
            return true;
        } else {
            m_.debug.traceTo(&out, mask);  // back to the console; this closes an old file
        }
        out << "trace on" << (file.empty() ? "" : (" -> " + file));
        if (mask) out << "  (masked)";
        out << ".\n";
        return true;
    }

    if (cmd == "HISTORY") {
        // The default is the CPU: one DDT-style line per instruction, the flight recorder
        // that parallels STEP. HISTORY BUS is the bus/cycle recorder (what HISTORY used to
        // be); HISTORY CPU names the default out loud. Then an optional count -- a depth is
        // not on the wire, so DECIMAL, and 16 when omitted.
        bool bus = false;
        size_t argi = 1;
        if (a.size() >= 2) {
            std::string sub = upper(a[1]);
            if (sub == "BUS") {
                bus = true;
                argi = 2;
            } else if (sub == "CPU") {
                argi = 2;
            }
        }
        size_t n = 16;
        if (a.size() > argi) {
            uint32_t cnt;
            if (!count(a[argi], cnt, out)) return true;
            if (cnt == 0) {  // 0 asked for nothing, and the reply said the ring was empty
                out << "HISTORY: the count must be 1 or more\n";
                failed_ = true;
                return true;
            }
            n = cnt;
        }

        if (bus) {
            auto recs = m_.debug.history(n);
            if (recs.empty()) {
                out << "no bus history yet -- it records while the machine RUNs.\n";
                return true;
            }
            // Aligned to formatCycle()'s columns: T-state (10, right-justified), type (4),
            // addr/port (col 17), data (after " = ", col 24), then who drove -> who
            // answered. See Debugger::formatCycle. The handles resolve against the
            // debugger's board-name table.
            out << "   T-STATE  TYPE ADDR DATA   DROVE    -> ANSWERED\n";
            const auto& handles = m_.debug.boardHandles();
            for (const auto& rec : recs) out << Debugger::formatCycle(rec, handles) << "\n";
            return true;
        }

        // CPU: the STEP view, recorded. Each line is the machine as it stood WITH the
        // instruction it was about to run -- registers, flags and the decoded mnemonic.
        if (!needCpu(out)) return true;
        auto recs = m_.debug.insnHistory(n);
        if (recs.empty()) {
            out << "no CPU history yet -- it records while the machine RUNs.\n";
            return true;
        }
        for (const auto& rec : recs) out << renderInsn(rec) << "\n";
        return true;
    }

    // ---------------- EXECUTION ----------------
    if (cmd == "RESET") {
        // RESET CPU is a DEBUGGING CONVENIENCE AND NOT A REAL SIGNAL (DESIGN.md 6).
        // There is no wire on the backplane that resets the processor and nothing
        // else, and saying so is the difference between a tool and a lie.
        // A word that is not CPU is refused: `RESET CPUX` used to pulse RESET* to every
        // board -- the one reset the typist did NOT ask for (issue #998).
        if (a.size() > 2 || (a.size() == 2 && !is(a[1], "CPU"))) {
            out << "usage: RESET [CPU]\n";
            failed_ = true;
            return true;
        }
        if (a.size() == 2) {
            CpuCore* cpu = needCpu(out);
            if (!cpu) return true;
            cpu->reset(Reset::Bus);
            panelAfterReset();
            out << "CPU reset: PC=0000, interrupts off. The other boards were NOT told.\n";
            return true;
        }
        m_.reset(Reset::Bus);
        panelAfterReset();
        out << "RESET* pulsed. (Memory is UNTOUCHED -- only POWER loses RAM.)\n";
        return true;
    }
    if (cmd == "POWER") {
        m_.power();
        out << "power cycled: RAM re-filled, ROM images re-read, POC* (pin 76) pulsed.\n";
        flush(out);
        return true;
    }
    if (cmd == "MACHINE") {
        // Load a BUILT-IN machine by name, replacing whatever is in the backplane -- the
        // runtime twin of naming one on the command line (`altairsim <name>`), and what a
        // DO script opens with so it does not depend on how it was launched. `MACHINE
        // default` is the 64K CP/M Altair; `MACHINE none` is the empty backplane you build
        // up by hand. It is the command form of a machine file's `base = "<name>"`.
        if (!need(2, "MACHINE <name> | MACHINE none  (SHOW MACHINES lists them)")) return true;
        std::string want = a[1];

        // NONE is the empty backplane -- the same machine `-n` gives you, and where you
        // start when the DO script that follows builds its own with BOARDS ADD. It is not
        // a built-in in the catalog; it is the absence of one.
        if (is(want, "NONE")) {
            if (g_display) g_display->closeAllWindows();
            m_.clear();
            resetHostSettings();
            m_.power();
            out << "empty backplane -- build it with BOARDS ADD, then POWER.\n";
            return true;
        }

        const BuiltinMachine* bm = findMachine(want);
        if (!bm) {
            out << "no built-in machine '" << want << "'. SHOW MACHINES lists them.\n";
            failed_ = true;
            return true;
        }

        // ATOMIC, like CONFIG LOAD: build into a scratch machine first, so a load that
        // somehow fails leaves the one you had untouched. Then the windows of the old
        // machine's video boards go (host/display.h), the cards are swapped in, and it is
        // POWERED -- RAM filled, ROM images read, POC* pulsed -- so it is a live machine
        // and not a cold backplane. It does NOT run the built-in's startup: `base = "X"`
        // inherits X's HARDWARE, and the script that ran MACHINE provides its own operate
        // steps (MOUNT/LOAD/RUN) on the lines below it.
        Machine scratch;
        std::string err;
        std::vector<std::string> notes;
        if (!loadMachine(*bm, scratch, err, &notes)) {
            out << err << "\n";
            failed_ = true;
            return true;
        }
        if (g_display) g_display->closeAllWindows();
        m_.replaceWith(scratch);
        m_.power();
        out << "machine " << bm->name << ": " << m_.boards().size() << " board(s)\n";
        for (const std::string& note : notes) out << note << "\n";  // as CONFIG LOAD
        flush(out);
        return true;
    }
    if (cmd == "SNAPSHOT") {
        if (!need(2, "SNAPSHOT <file>")) return true;
        std::string shown = unquote(a[1]);
        std::string file  = resolveInput(shown);
        std::string err;
        if (!m_.snapshot(file, err)) {
            out << "SNAPSHOT: " << err << "\n";
            failed_ = true;
            return true;
        }
        out << "snapshot written to " << shown << "\n";
        return true;
    }
    if (cmd == "RESTORE") {
        if (!need(2, "RESTORE <file>")) return true;
        std::string shown = unquote(a[1]);
        std::string file  = resolveInput(shown);
        std::string err;
        std::vector<std::string> notes;
        if (!m_.restore(file, err, notes)) {
            out << "RESTORE: " << err << "\n";
            failed_ = true;
            return true;
        }
        // A partial import is not a failure: what is listed starts as at power-on.
        for (const auto& n : notes) out << "RESTORE: " << n << "\n";
        out << "restored from " << shown;
        if (!notes.empty()) out << " (" << notes.size() << " not restored; each starts as at power-on)";
        out << "\n";
        flush(out);
        return true;
    }
    if (cmd == "DO") {
        // Run a file of monitor commands, one per line, as if each were typed here. That
        // is the whole of it: the config language and the script language are one
        // language (runStartup, above), so a DO file is a machine's `startup` list living
        // in a plain text file -- and an easy landing for an AltairZ80 `.ini`, whose SET
        // and ATTACH lines are monitor commands too. It is a LINE RUNNER, not a scripting
        // language: no arguments, no IF/GOTO -- for that, drive a live guest over --mcp.
        if (!need(2, "DO <file>")) return true;
        std::string shown = unquote(a[1]);
        // The file itself is named like any typed path -- rooted where the CURRENT source
        // is rooted (resolveInput): the machine's directory at the prompt, the calling file
        // inside a startup or another DO. Its OWN lines then root at ITS directory (runLines).
        std::string file = resolveInput(shown);

        // A DO that runs itself -- directly, or round a ring of files -- would recurse
        // until the stack gives out. A depth cap ALONE cannot stop it: each level nests a
        // whole exec() frame, and 32 of those overflowed Windows' 1 MB stack (an eighth of
        // macOS's) before the cap could fire. So catch the CYCLE by identity: if this file
        // is already open above us, refuse now, at depth 1, before any recursion. A
        // canonical path makes `a.ini` and `./a.ini` the same file. (A modest depth cap
        // stays as a backstop for a long NON-cyclic chain of distinct files.)
        std::error_code cec;
        std::string canon = std::filesystem::weakly_canonical(file, cec).generic_string();
        if (cec || canon.empty()) canon = file;
        for (const auto& open : doStack_) {
            if (open == canon) {
                out << "DO: '" << shown << "' is already running -- a script cannot run itself\n";
                failed_ = true;
                return true;
            }
        }
        constexpr int kMaxDoDepth = 10;
        if (static_cast<int>(doStack_.size()) >= kMaxDoDepth) {
            out << "DO: nested too deep (" << kMaxDoDepth
                << ") -- too many script files running at once\n";
            failed_ = true;
            return true;
        }

        std::ifstream f(file);
        if (!f) {
            out << "DO: cannot open '" << shown << "'\n";
            failed_ = true;
            return true;
        }
        std::vector<std::string> lines;
        for (std::string ln; std::getline(f, ln);) {
            if (!ln.empty() && ln.back() == '\r') ln.pop_back();  // a CRLF file, POSIX host
            lines.push_back(ln);
        }

        doStack_.push_back(canon);
        runLines(lines, dirOf(file), "do> ", out);
        doStack_.pop_back();
        return true;
    }

    // ---------------- CONFIG ----------------
    if (cmd == "SYMBOLS") {
        if (!need(2, "SYMBOLS LOAD <file> [REPLACE] | SYMBOLS CLEAR")) return true;

        // Selector by prefix -- `SYMBOLS CLE` is CLEAR, `SYMBOLS LO` is LOAD.
        std::string symSel = resolveKeyword(a[1], {"CLEAR", "LOAD"});

        if (symSel == "CLEAR") {
            m_.syms.clear();
            out << "symbols cleared\n";
            return true;
        }

        if (symSel == "LOAD") {
            if (a.size() < 3) {
                out << "SYMBOLS LOAD <file> [REPLACE]\n";
                failed_ = true;
                return true;
            }
            std::string shown = unquote(a[2]);                    // the name SHOW SYMBOLS prints
            std::string file  = resolveInput(shown);  // ...and where it actually is
            // REPLACE is the one option; a misspelt one used to merge without a word.
            if (a.size() > 4 || (a.size() == 4 && !is(a[3], "REPLACE"))) {
                out << "SYMBOLS LOAD: unexpected '" << a[a.size() == 4 ? 3 : 4]
                    << "' -- the only option is REPLACE\n";
                failed_ = true;
                return true;
            }
            bool replace = a.size() == 4;

            std::ifstream f(file, std::ios::binary);
            if (!f) {
                out << "cannot open '" << file << "'\n";
                failed_ = true;
                return true;
            }
            std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)),
                                      std::istreambuf_iterator<char>());

            // .SYM vs .PRN: the extension decides, and content settles a tie -- a symbol
            // table (HHHH NAME) is not an assembler listing (core/symbols.h).
            std::string ext;
            if (size_t dot = shown.rfind('.'); dot != std::string::npos) ext = upper(shown.substr(dot + 1));
            bool asSym = ext == "SYM" ? true
                       : (ext == "PRN" || ext == "LST") ? false
                       : looksLikeSym(data);

            SymbolTable::LoadStats st;
            std::string err;
            bool ok = asSym ? loadSym(data, shown, m_.syms, replace, st, err)
                            : loadPrn(data, shown, m_.syms, replace, st, err);
            if (!ok) {  // the only hard error is a relocatable .PRN, and it names the line
                out << err << "\n";
                failed_ = true;
                return true;
            }

            out << st.added << " symbol(s) from " << shown;
            if (st.redefined) {
                out << ", " << st.redefined << " redefined (";
                for (size_t i = 0; i < st.redefinedNames.size(); ++i)
                    out << (i ? " " : "") << st.redefinedNames[i];
                if ((int)st.redefinedNames.size() < st.redefined) out << " ...";
                out << ")";
            }
            out << "\n";
            // A load that parsed NOTHING is CALLED OUT: an unrecognised listing format
            // loads nothing, and a silent success there is the exact trap SHOW SYMBOLS
            // would then hide. A re-load where every name already existed (redefined > 0)
            // did parse -- it is not that case.
            if (st.added == 0 && st.redefined == 0)
                out << "  (found no symbols -- expected a CP/M .SYM or an ASM/M80/MAC .PRN)\n";
            if (!st.unplaced.empty()) {
                out << "  (" << st.unplaced.size()
                    << " label(s) not loaded -- the listing does not show the address:";
                for (const std::string& name : st.unplaced) out << " " << name;
                out << ")\n";
            }
            return true;
        }

        out << "SYMBOLS LOAD <file> [REPLACE] | SYMBOLS CLEAR\n";
        failed_ = true;
        return true;
    }

    if (cmd == "STARTUP") {
        // The boot list is Machine::startup -- the commands runStartup replays and CONFIG
        // SAVE writes back as `startup = [...]`. Nothing wrote to it interactively before
        // (only the loader and SYMBOLS LOAD's re-emit), so this is the one place you can
        // BUILD one at the prompt. A bare STARTUP prints it, numbered so REMOVE has a line
        // to name; ADD/REMOVE/CLEAR edit it in place; CONFIG SAVE then captures the result.
        std::vector<std::string>& list = m_.startup;

        if (a.size() < 2) {
            if (list.empty()) {
                out << "startup list is empty -- STARTUP ADD <command> to build one\n";
                return true;
            }
            for (size_t i = 0; i < list.size(); ++i)
                out << "  " << (i + 1) << "  " << list[i] << "\n";
            return true;
        }

        // Selector by prefix, like SYMBOLS: `STARTUP A` is ADD, `STARTUP C` is CLEAR.
        std::string sel = resolveKeyword(a[1], {"ADD", "CLEAR", "REMOVE"});

        if (sel == "CLEAR") {
            list.clear();
            out << "startup list cleared\n";
            return true;
        }

        if (sel == "REMOVE") {
            if (a.size() < 3) {
                out << "usage: STARTUP REMOVE <n>\n";
                failed_ = true;
                return true;
            }
            // 1-based, matching the numbered display -- a line number is a count, so decimal.
            char* endp = nullptr;
            long  n    = std::strtol(a[2].c_str(), &endp, 10);
            if (endp == a[2].c_str() || *endp != '\0' || n < 1 || (size_t)n > list.size()) {
                out << "no startup line '" << a[2] << "' -- the list has " << list.size()
                    << " (STARTUP shows them)\n";
                failed_ = true;
                return true;
            }
            std::string gone = list[(size_t)n - 1];
            list.erase(list.begin() + (n - 1));
            out << "removed: " << gone << "\n";
            return true;
        }

        if (sel == "ADD") {
            // The REST OF THE LINE, verbatim. A startup entry is a command line, not a second
            // language (monitor.h), so what follows ADD is stored exactly as typed and parsed
            // nowhere here -- runStartup re-tokenizes it on replay just as if you had typed it.
            // Taken from the raw `line`, not rejoined from `a`, so the quotes and the spaces
            // inside a quoted path ("CP-M 2.2.dsk") reach the tokenizer intact.
            std::string entry = restOfLine(line, 2);
            if (entry.empty()) {
                out << "usage: STARTUP ADD <command>\n";
                failed_ = true;
                return true;
            }
            list.push_back(entry);
            out << "added: " << entry << "\n";
            return true;
        }

        out << "usage: STARTUP [ADD <command> | REMOVE <n> | CLEAR]\n";
        failed_ = true;
        return true;
    }

    if (cmd == "CONFIG") {
        if (!need(3, "CONFIG LOAD|SAVE <file.toml>")) return true;
        std::string err;
        // Selector by prefix -- `CONFIG LO` is LOAD, `CONFIG SA` is SAVE.
        std::string cfgSel = resolveKeyword(a[1], {"LOAD", "SAVE"});
        // The .toml is named like any file: rooted at the machine's directory at the prompt
        // (resolveInput), so CONFIG LOAD/SAVE of a bare name lands beside the machine you are
        // running, not in whatever shell you launched from. A LOADed file then becomes the
        // new machine's directory (loadToml sets m.dir), and typed paths follow it there.
        std::string cfgShown = unquote(a[2]);
        std::string cfgFile  = resolveInput(cfgShown);
        if (cfgSel == "LOAD") {
            // THE MACHINE YOU HAD IS GONE, and only if the file was good. loadToml()
            // builds the new machine in a scratch backplane and swaps it in whole
            // (machine.h, replaceWith), so a file that does not parse leaves you
            // exactly where you were and this branch is never reached.
            std::vector<std::string> notes;
            if (!loadToml(cfgFile, m_, err, &notes)) {
                out << err << "\n";
                failed_ = true;
                return true;
            }
            // THE OLD MACHINE'S WINDOWS GO WITH IT. Each video board owned a host window
            // keyed by its address (host/display.h), and replaceWith() just destroyed those
            // boards -- the allocator may hand a new board the same address, so a lingering
            // window would alias it. Close them all; the new machine's video boards reopen
            // their own on their first frame.
            if (g_display) g_display->closeAllWindows();

            // ...AND THEN POWER IT, because a backplane full of cards that have never
            // seen POC* is not a machine: its RAM was never filled, its ROM images were
            // never read, and no card has been told to reset. This is the same line
            // main.cpp runs after loading a machine named on the command line, and it
            // is here so that the two roads arrive at the same place -- which is the
            // whole claim `CONFIG LOAD mine.toml` makes.
            m_.power();
            out << "loaded " << cfgShown << ": " << m_.boards().size() << " board(s)\n";
            // The author's `#>` notes, before the startup commands run -- an operator reads
            // "type DIR at the A> prompt" and then watches the prompt appear, in that order.
            for (const std::string& note : notes) out << note << "\n";
            flush(out);
            runStartup(out);
            return true;
        }
        if (cfgSel == "SAVE") {
            if (!saveToml(cfgFile, m_, err, consoleHolds_)) {
                out << err << "\n";
                failed_ = true;
                return true;
            }
            out << "saved " << cfgShown << "\n";
            return true;
        }
        out << "CONFIG LOAD|SAVE <file.toml>\n";
        failed_ = true;
        return true;
    }

    // Reached only by a table entry with no handler above -- a programming error. The
    // text is the one the dispatcher gives, so there is one message for one condition.
    out << upper(a[0]) << ": unknown command. HELP lists them.\n";
    failed_ = true;
    return true;
}

void Monitor::runStartup(std::ostream& out) {
    // A startup entry is an ORDINARY MONITOR COMMAND. That is the whole idea:
    // the config language and the script language are one language, so anything
    // you can type, a config can do -- and no BOOT verb has to exist.
    //
    // ...WHICH IS EXACTLY WHY THE PATHS IN ONE NEED SAYING SOMETHING ABOUT. These
    // commands look like the ones a human types because they ARE the ones a human
    // types -- but they were WRITTEN IN A FILE, and a path written in a machine file
    // is relative to that file (core/paths.h). So for the length of this list, and
    // not one command longer, the machine's directory is where relative paths start.
    //
    // That is what makes `tapes/MitsPS2/ps2int.toml` a thing a user can be handed:
    //
    //     startup = ["MOUNT acr0:tape \"PS2-MON.TAP\"", "LOAD \"LDRPS2.HEX\"", "RUN 0"]
    //
    // names the two files lying beside it, and goes on naming them whether you `cd`
    // into that directory or point at it from somewhere else.
    runLines(m_.startup, m_.dir, "startup> ", out);
}

void Monitor::runUserInit(const std::string& path, std::ostream& out) {
    std::ifstream f(path);
    if (!f) return;  // optional: no file is the normal case
    std::vector<std::string> lines;
    for (std::string ln; std::getline(f, ln);) {
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();  // a CRLF file, POSIX host
        lines.push_back(ln);
    }
    const bool wasFailed = failed_;
    runLines(lines, dirOf(path), "ini> ", out);
    failed_ = wasFailed;  // the operator's file never decides the exit status
}

void Monitor::runLines(const std::vector<std::string>& lines, const std::string& dir,
                       const char* echoTag, std::ostream& out) {
    // FOR THE LENGTH OF THIS LIST, AND NOT ONE COMMAND LONGER, relative paths start at
    // `dir`. These are ordinary monitor commands -- the config language and the script
    // language are one language -- but they were WRITTEN IN A FILE, and a path written in
    // a file is relative to that file (core/paths.h). So a startup list, or a DO script,
    // that says `MOUNT dsk0:drive0 "cpm.dsk"` names the cpm.dsk beside it, whether you
    // launched from that directory or pointed at it from across the tree.
    //
    // Saved and restored, so it NESTS. A DO called from a machine's startup, or a DO that
    // runs another DO, each restores the caller's directory on the way out; the instant
    // the outermost list is done this is "" again and a path typed at the prompt means the
    // shell you are standing in.
    std::string prevDir = startupDir_;
    startupDir_ = dir;
    ++fileDepth_;  // a file is talking now: `~` goes literal and inputBase() is `dir`
    for (const auto& b : m_.boards()) b->setConfigDir(dir);

    for (const auto& s : lines) {
        // Re-stamp every board with the base dir before each line, so a card ADDED by an
        // earlier line (BOARDS ADD, as a from-scratch DO script does) resolves its own
        // file paths against the file too, not the cwd it happened to be created in.
        for (const auto& b : m_.boards()) b->setConfigDir(dir);
        // A blank or comment-only line runs nothing (tokenize strips `;`/`#` comments), so
        // don't echo it either -- a DO file is mostly comments, and `do> ;...` for each
        // would bury the commands that matter. exec() would no-op it anyway.
        if (tokenize(s).empty()) continue;
        if (echoTag) out << echoTag << s << "\n";
        if (!exec(s, out)) break;
    }

    // ...and the file stops talking. Whatever the caller does next is theirs.
    --fileDepth_;
    startupDir_ = prevDir;
    for (const auto& b : m_.boards()) b->setConfigDir(prevDir);
}

std::string Monitor::resolveInput(const std::string& p) const {
    // A HUMAN's leading `~` (nothing running but the prompt) is the shell's to expand;
    // a `~` written in a file is left literal, as it always was. Then root against the
    // one base -- the file's directory while a file runs, the machine's directory at the
    // prompt (inputBase).
    std::string q = (fileDepth_ == 0) ? expandUser(p) : p;
    return resolveFrom(inputBase(), q);
}

int Monitor::runScript(std::istream& in, const std::string& file, std::ostream& out) {
    // THE SAME FILE SCOPE runLines() opens for DO and a startup list: while the script
    // runs, relative paths start at its directory, and a `~` in it stays literal. Only the
    // line loop differs -- repl() keeps the `altairsim>` echo and the exit status that a
    // -s transcript and its caller rely on, and lends the file to EDIT for its follow-up
    // lines. Restored on every way out, so an -i session after it types at the machine's
    // base again.
    const std::string dir = dirOf(file);
    std::error_code   cec;
    std::string canon = std::filesystem::weakly_canonical(file, cec).generic_string();
    if (cec || canon.empty()) canon = file;

    struct Scope {
        Monitor&    m;
        std::string prevDir;
        ~Scope() {
            m.doStack_.pop_back();
            --m.fileDepth_;
            m.startupDir_ = prevDir;
            for (const auto& b : m.m_.boards()) b->setConfigDir(prevDir);
        }
    } scope{*this, startupDir_};
    doStack_.push_back(canon);  // a DO of this same file inside it is caught as a cycle
    ++fileDepth_;
    startupDir_ = dir;
    for (const auto& b : m_.boards()) b->setConfigDir(dir);

    return repl(in, out, false);
}

int Monitor::repl(std::istream& in, std::ostream& out, bool interactive) {
    std::string line;
    LineEditor ed;

    // KEEP THE BACKPLANE'S HOST SIDE ALIVE WHILE THE MACHINE IS STOPPED (DESIGN.md 7.4).
    // The run loop pumps once a slice, but a stopped machine sits here in the line editor's
    // blocking read and pumps nothing -- so anything that needs a periodic host turn stalls
    // until the first RUN. The editor runs this on each idle tick (a 50 ms input timeout):
    //
    //  * m_.pump() gives every board its host turn. The front panel dials OUT to
    //    altairsim-fp on an async socket that takes several turns to connect; without a pump
    //    at the prompt it never finishes connecting -- so STEP right after launch, and the
    //    machine's startup state, never reached the panel until a RUN loop pumped in a tight
    //    loop. Now the dial completes here and the current lamp state (the power-on state, or
    //    the rest after a STEP) ships the moment the bridge answers. pump() advances NO
    //    emulated time and cannot steal the operator's keystrokes: the console keyboard is
    //    drained by con.poll() during a RUN, not inside pump() (see the run loop), so at the
    //    prompt those keys go to THIS line editor and never enter a buffer a board reads.
    //    Board chatter (a "panel bridge connected" line) is left for the next command's
    //    drainBoardLog() -- the idle hook must not write over the line editor's redraw.
    //
    //  * pollEvents() drains SDL's whole event queue so the compositor's liveness ping is
    //    answered and the OS does not offer to Force-Quit us (it also tosses any gamepad
    //    events sharing that queue). A close box clicked HERE -- unlike one clicked mid-RUN
    //    -- means the operator is done with the window, so it closes for real. Null display
    //    (headless, a test) skips only this half; the pump still runs, because the panel is
    //    a TCP board that needs servicing with or without a local window.
    ed.setIdleHook([this] {
        m_.pump();
        if (g_display) {
            g_display->pollEvents();
            if (g_display->takeQuitRequest()) g_display->closeWindow();
        }
    });

    // Tab at the prompt completes commands, board ids, property names and their values --
    // all off the same reflection SET reads (complete(), above).
    ed.setCompleter([this](const std::string& s) { return complete(s); });

    // Lend this input to any interactive command (EDIT) for the life of the loop, and
    // take it back on the way out -- through every exit, including a `break`. Cleared to
    // null is the honest state everywhere else: a command that reads follow-up lines
    // must find nothing here when nobody is typing.
    in_ = &in;
    ed_ = &ed;
    struct Lend {
        Monitor& m;
        ~Lend() { m.in_ = nullptr; m.ed_ = nullptr; }
    } lend{*this};

    // PER-DIRECTORY COMMAND HISTORY. altairsim is run across many projects, so history
    // is per-cwd -- a hidden .altairsim_history in the directory you launched from, not
    // a per-user file (and there is no ~ on Windows to key one off anyway). Only a real
    // interactive terminal reads or writes it: -x/-s pass interactive==false, --mcp
    // returns before ever reaching repl, and a pipe (altairsim < script) is interactive
    // here but not a tty, so LineEditor::interactive() -- stdinIsTty() && stdoutIsTty()
    // -- is false. The process never chdir's, so current_path() is the launch cwd.
    // `SET CONSOLE history=0` turns the file off; a missing file just starts empty.
    std::filesystem::path histPath;
    if (interactive && LineEditor::interactive()) {
        std::error_code ec;
        std::filesystem::path cwd = std::filesystem::current_path(ec);  // no-throw overload
        if (!ec) {
            histPath = cwd / ".altairsim_history";
            int depth = Console::instance().historyDepth();
            if (depth > 0) {
                std::ifstream f(histPath);  // missing/unreadable -> falsy -> start empty
                if (f) ed.loadHistory(f, (size_t)depth);
            }
        }
    }

    // Write history back on EVERY exit -- a break, Ctrl-D/EOF, QUIT, or an exception --
    // so a session that ends any way still leaves its trail. The depth is re-read here
    // to honor a SET CONSOLE history=... made mid-session; 0 (off) or an unwritable
    // directory is a silent no-op, never a crash. `histPath` empty is the single "off"
    // signal -- it is set only on the interactive-tty path above.
    struct SaveHistory {
        const LineEditor&            ed;
        const std::filesystem::path& path;
        ~SaveHistory() {
            if (path.empty()) return;
            int depth = Console::instance().historyDepth();
            if (depth <= 0) return;
            std::ofstream f(path, std::ios::trunc);  // cannot open -> falsy -> no-op
            if (f) ed.saveHistory(f, (size_t)depth);
        }
    } saveHistory{ed, histPath};

    while (!quit_) {
        if (interactive) {
            // The editor decides for itself whether stdin is really a terminal --
            // `altairsim < script` is `interactive` here but is not a tty, and it
            // must not have raw mode done to it.
            if (!ed.read("altairsim> ", line, in)) break;
        } else {
            if (!std::getline(in, line)) break;
            // Echo the script line, but not a blank or comment-only one (tokenize strips
            // `;`/`#` comments) -- a `-s FILE` of a commented .ini would otherwise print an
            // `altairsim> ;...` for every comment, burying the commands. It runs nothing
            // either way; this just keeps the transcript to the lines that act.
            if (!tokenize(line).empty()) out << "altairsim> " << line << "\n";
            // Inside a -s script (runScript), re-stamp every board with the script's
            // directory before each line, as runLines() does: a board ADDED by an earlier
            // line then resolves its own file paths against the script too.
            if (fileDepth_ > 0)
                for (const auto& b : m_.boards()) b->setConfigDir(startupDir_);
        }
        if (interactive) {
            if (!exec(line, out)) break;
            continue;
        }
        // -x AND -s STOP AT THE FIRST COMMAND THAT FAILS (issue #916). Every command after
        // it would run on a machine that is not the one the caller wrote -- a SET that was
        // refused leaves the old value in place -- and its output would be wrong without
        // saying why. A person at the prompt (and DO, and a startup list) sees each result
        // as it comes, so those go on. failed_ is sticky and may already be set by a startup
        // entry, so judge THIS line alone, then fold it back in for the exit status.
        const bool before = failed_;
        failed_           = false;
        const bool more   = exec(line, out);
        const bool bad    = failed_;
        failed_           = before || bad;
        if (bad) {
            out << "Stopped: that command failed. The commands after it did not run.\n";
            break;
        }
        if (!more) break;
    }
    return exitCode();
}

} // namespace altair
