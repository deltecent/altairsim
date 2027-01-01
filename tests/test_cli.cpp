// Command prefix resolution (docs/cli-commands.md, cli/commands.cpp).
//
// The abbreviations are a CONTRACT. Once `D` dumps, it must dump forever -- so
// these tests pin the priority-1 list, and they pin the two properties that make
// the whole scheme safe: an exact spelling always wins, and a command is never
// silently reinterpreted because a newer command was added above it.

#include "boards/mits-2sio.h"
#include "boards/mits-88virtc.h"
#include "boards/mits-frontpanel.h"
#include "boards/registry.h"
#include "boards/s100-memory.h"
#include "cli/commands.h"
#include "cli/lineedit.h"
#include "cli/monitor.h"
#include "config/toml.h"
#include "core/debug.h"
#include "core/machine.h"
#include "cpu/cpu.h"
#include "host/console.h"
#include "host/display_null.h"
#include "host/audio.h"
#include "host/endpoint.h"
#include "host/cardimg.h"
#include "host/media.h"
#include "host/speaker.h"
#include "host/stream.h"
#include "host/terminal/stream.h"
#include "platform/home.h"
#include "platform/pty.h"
#include "platform/socket.h"
#include "test.h"

#include <algorithm>
#include <memory>
#include <atomic>
#include <chrono>
#include <thread>
#include <span>
#include <sstream>
#include <filesystem>
#include <fstream>

using namespace altair;

namespace {

// A board that pulls pINT (pin 73) and holds it, for the halted-processor tests. It drives
// nothing in the acknowledge, so the bus floats FF: RST 7 on an 8080, the same on a Z80
// in IM 0.
class IrqLine : public Board {
public:
    std::string type() const override { return "test-irq"; }
    bool assertsInt() const override { return raised_; }
    void raise(bool on) {
        raised_ = on;
        intChanged();
    }
    std::vector<Property> properties() override { return {}; }

private:
    bool raised_ = false;
};

// Resolve `word` and return the command it names, or "" for unknown/ambiguous.
std::string R(const char* word) {
    const CommandDef* c = resolveCommand(word);
    return c ? c->name : "";
}

} // namespace


// A board that drops a ^C into one exact spot: between the monitor RUN loop's "was a stop
// requested?" check and the slice it then runs. The loop reads the backplane's rxBytes()
// between the two, so this board raises the stop request from there -- a window a few
// instructions wide, reached without timing. (Same idea as test_mcp.cpp's GapBoard.)
//
// ONE-SHOT: armed before RUN starts, the first call is the pre-slice one. Raising on every
// call would let a later raise stop the run however the slice treats the flag.
class RunGapBoard : public Board {
public:
    mutable std::atomic<bool> armed{false};
    std::string type() const override { return "test-gap"; }
    bool decodes(const BusCycle&) const override { return false; }
    std::vector<Property> properties() override { return {}; }
    uint64_t rxBytes() const override {
        if (armed.exchange(false)) Debugger::requestStop();
        return 0;
    }
};

void test_cli() {

    SECTION("RUN -- a ^C that lands between the loop's check and the slice is not erased");
    {
        // Each slice used to clear the stop-request flag on entry, so a ^C arriving between
        // slices -- the throttle's sleep, the pump, the keyboard poll -- was erased and RUN
        // carried on. Measured with a signal sent mid-RUN: paced (clock_hz and a live wire),
        // 54 of 100 lost on Windows and 92 of 100 on macOS; flat out, 7 in 1000 on Windows.
        // RunGapBoard puts the ^C in that window every time, so this fails every time
        // without the fix.
        Machine m;
        Monitor mon(m);
        std::ostringstream sink;
        mon.exec("BOARDS ADD 8080 cpu0", sink);
        mon.exec("BOARDS ADD memory mem0", sink);
        mon.exec("REGION ADD mem0 type=ram at=0 size=1K", sink);
        mon.exec("DEPOSIT 0 C3 00 00", sink);  // JMP 0 -- runs until something stops it
        auto gb = std::make_unique<RunGapBoard>();
        gb->id  = "gap0";
        RunGapBoard* gap = gb.get();
        m.adopt(std::move(gb));

        gap->armed = true;
        std::atomic<bool>  done{false};
        std::ostringstream o;
        std::thread        t([&] { mon.exec("RUN 0", o); done = true; });
        bool stopped = false;
        for (int i = 0; i < 600 && !(stopped = done.load()); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        // A failing RUN never ends on its own. Keep interrupting until it does, so a
        // failure is a failed CHECK and not a hung test binary.
        while (!done) {
            Debugger::requestStop();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        t.join();
        Debugger::clearStopRequest();

        CHECK(!gap->armed, "the board did fire -- RUN read rxBytes() before its first slice");
        CHECK(stopped, "RUN stopped on the ^C that landed between its check and the slice");
        CHECK(o.str().find("^C -- stopped") != std::string::npos,
              "and it says it stopped on a ^C");
    }

    SECTION("RUN -- a caller waiting on a socket line gets the guest's first byte (#933)");
    {
        // A listening line answers its caller only in pump(), and RUN ran a slice of the
        // guest before its first pump. So what the guest printed in that slice went to a line
        // with no carrier, although the caller had dialed before RUN. The program resets the
        // 6850 on sio0:b, prints SEND\r\n there at once, and stops on the breakpoint at 0121.
        Machine m;
        Monitor mon(m);
        std::ostringstream sink;
        mon.exec("BOARDS ADD 8080 cpu0", sink);
        mon.exec("BOARDS ADD memory mem0", sink);
        mon.exec("REGION ADD mem0 type=ram at=0 size=1K", sink);
        mon.exec("BOARDS ADD 2sio sio0", sink);
        mon.exec("DEPOSIT 100 31 00 02 3E 03 D3 12 3E 15 D3 12 21 30 01 7E B7 CA 21 01", sink);
        mon.exec("DEPOSIT 113 DB 12 E6 02 CA 13 01 7E D3 13 23 C3 0E 01 C3 21 01", sink);
        mon.exec("DEPOSIT 130 53 45 4E 44 0D 0A 00", sink);
        mon.exec("BREAK 121", sink);

        std::string err;
        uint16_t    port = 0;
        if (auto probe = platform::listenTcp(0, err)) port = probe->port();
        CHECK(port != 0, "the OS hands us a free port");
        mon.exec("CONNECT sio0:b socket:" + std::to_string(port), sink);

        auto client = platform::connectTcp("127.0.0.1", port, err);
        CHECK(client != nullptr, "the caller dials the listener");
        if (client) {
            bool up = false;
            for (int i = 0; i < 400 && !up; ++i) {
                client->poll();
                up = client->established();
                if (!up) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            CHECK(up, "the caller is on the line before RUN");

            std::ostringstream o;
            mon.exec("RUN 100", o);
            CHECK(m.cpu()->pc() == 0x121, "RUN stopped on the breakpoint after the print");

            std::string got;
            for (int i = 0; i < 400 && got.size() < 6; ++i) {
                uint8_t buf[64];
                client->poll();
                for (size_t r; (r = client->read(buf, sizeof buf)) > 0;)
                    got.append((char*)buf, r);
                if (got.size() < 6) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            CHECK(got == "SEND\r\n", ("the caller got \"" + got + "\", from the first byte").c_str());
        }
    }

    // RUN ... UNTIL and TIMEOUT on a running guest are tested in
    // tests/acceptance/run-until.cmake, in a process of their own. A run with a unit on the
    // console reads the real stdin, and in this binary an ended stdin would stay ended for
    // every later suite (Console::eof is the one Console's, and it never resets).
    SECTION("RUN UNTIL/TIMEOUT -- bad words are refused before the guest runs (#1041)");
    {
        Machine m;
        Monitor mon(m);
        std::ostringstream sink;
        mon.exec("BOARDS ADD 8080 cpu0", sink);
        mon.exec("BOARDS ADD memory mem0", sink);
        mon.exec("REGION ADD mem0 type=ram at=0 size=1K", sink);
        mon.exec("DEPOSIT 0 C3 00 00", sink);
        struct Bad { const char* cmd; const char* says; };
        for (const Bad& b : {Bad{"RUN 0 UNTIL", "UNTIL needs a text"},
                             Bad{"RUN 0 UNTIL \"\"", "the UNTIL text is empty"},
                             Bad{"RUN 0 TIMEOUT=0", "must be 1 or more"},
                             Bad{"RUN 0 TIMEOUT=x", "DECIMAL"},
                             Bad{"RUN 0 SOON", "is not understood"},
                             // No board here holds the console, so UNTIL has nothing to watch.
                             Bad{"RUN 0 UNTIL \"A>\"", "no unit holds it"}}) {
            Monitor fresh(m);
            std::ostringstream o;
            const uint16_t     before = m.cpu()->pc();  // DEPOSIT moved it; RUN 0 would too
            fresh.exec(b.cmd, o);
            CHECK(o.str().find(b.says) != std::string::npos,
                  (std::string(b.cmd) + " says: " + b.says + "\n" + o.str()).c_str());
            CHECK(fresh.failed(), (std::string(b.cmd) + " is a failure").c_str());
            CHECK(m.cpu()->pc() == before,
                  (std::string(b.cmd) + " did not set the PC or run the guest").c_str());
        }
    }

    SECTION("HISTORY -- a four-byte Z80 instruction reads back as DISASM shows it (#983)");
    {
        // The instruction ring kept three bytes of each instruction, so the fourth byte of
        // a Z80 instruction read back as 0: an operand became 00 (DD 36), the high byte of
        // an address became 00 (DD 21, ED 4B), and in DD CB d op the operation itself was
        // lost (BIT 0,(IX+05) read as RLC). Each HISTORY line must hold the mnemonic that
        // DISASM gives for the same address.
        Machine m;
        Monitor mon(m);
        std::ostringstream sink;
        mon.exec("BOARDS ADD z80 cpu0", sink);
        mon.exec("BOARDS ADD memory mem0", sink);
        // LD IX,1234 runs first, so (IX+05) is 1239 -- in RAM, and clear of the code.
        mon.exec("REGION ADD mem0 type=ram at=0 size=8K", sink);
        mon.exec("DEPOSIT 0 DD 21 34 12 DD 36 05 7B ED 4B 34 12 DD CB 05 46 76", sink);
        std::ostringstream hist;
        mon.exec("RUN 0", sink);
        mon.exec("HISTORY 5", hist);
        const std::string h = hist.str();
        struct Row { const char* at; const char* want; };
        for (const Row& r : {Row{"0", "LD IX,1234"}, Row{"4", "LD (IX+05),7B"},
                             Row{"8", "LD BC,(1234)"}, Row{"C", "BIT 0,(IX+05)"}}) {
            std::ostringstream dis;
            mon.exec(std::string("DISASM ") + r.at + " 1", dis);
            CHECK(dis.str().find(r.want) != std::string::npos,
                  (std::string("DISASM ") + r.at + " gives " + r.want).c_str());
            CHECK(h.find(r.want) != std::string::npos,
                  (std::string("HISTORY shows ") + r.want + "\n" + h).c_str());
        }
        CHECK(h.find("RLC") == std::string::npos, "no DD CB instruction reads as RLC");
    }

    SECTION("command abbreviation -- table order IS the ranking; first match wins");

    // ---- Patrick's ranking, 2026-07-11. These eight are listed first. ----
    CHECK(R("D") == "DUMP", "D dumps. A ROM monitor's D has always dumped.");
    CHECK(R("S") == "STEP", "S steps");
    CHECK(R("R") == "RUN", "R RUNS -- a bare R must never reset the machine");
    CHECK(R("H") == "HISTORY", "H is history");
    CHECK(R("M") == "MOUNT", "M mounts");
    CHECK(R("B") == "BREAK", "B breaks");
    CHECK(R("E") == "EDIT", "E edits");
    CHECK(R("C") == "CONFIG", "C configures");

    // ---- RUN REPLACED GO (Patrick, 2026-07-12) ----
    // There was never a second thing for GO to be. A headless run is not a mode the
    // operator picks -- it is what happens when nothing holds the console, and the
    // machine already knows that.
    CHECK(R("G") == "", "G is nothing now: GO is gone, and the panel's switch says RUN");
    bool hasGo = false;
    for (const CommandDef& c : commands())
        if (std::string(c.name) == "GO") hasGo = true;
    CHECK(!hasGo, "there is exactly ONE way to start the machine, and it is RUN");
    CHECK(R("RU") == "RUN", "RU runs");
    CHECK(R("RUN") == "RUN", "and RUN");

    // ---- THE R-CLUSTER (Patrick, 2026-07-13) ----
    // The same rule as D: the shortest key goes to the command that cannot destroy
    // anything, and the one that throws the machine away pays letters for it. RUN is
    // typed every session and costs nothing if you did not mean it; a bare R that
    // RESET the machine would be a machine you have to set up again. So RUN takes R,
    // REGS takes RE, and RESET pays RES. Nobody assigned these -- the order did.
    CHECK(R("RE") == "REGS", "RE is the registers -- REGS is the first RE- word in the table");
    // RECORD and REPLAY were DROPPED, not deferred (commands.cpp's R-cluster note), so
    // REC/REP resolve to nothing now -- their prefixes are free for the next claimant.
    CHECK(R("REC") == "", "REC is nothing now -- RECORD was dropped");
    CHECK(R("REP") == "", "REP is nothing now -- REPLAY was dropped");
    CHECK(R("RES") == "RESET", "RES resets -- and a reset costs you three letters, on purpose");
    CHECK(R("REST") == "RESTORE", "REST restores -- REST is not a prefix of RESET");
    CHECK(R("REGI") == "REGION", "REGI is a memory region");
    CHECK(R("RESET") == "RESET", "the invariant: RESET's own name still reaches RESET");

    // ---- and the losers, at the cost of exactly one more letter ----
    CHECK(R("DE") == "DEPOSIT", "DE deposits -- the front panel keeps its word");
    CHECK(R("DU") == "DUMP", "DU still dumps");
    CHECK(R("DUM") == "DUMP", "DUM still dumps");
    CHECK(R("SE") == "SET", "SE sets (SET outranks SEARCH)");
    CHECK(R("SEA") == "SEARCH", "SEA searches");
    CHECK(R("SH") == "SHOW", "SH shows");
    CHECK(R("SA") == "SAVE", "SA saves");
    CHECK(R("ST") == "STEP", "ST steps");
    CHECK(R("STO") == "", "STO is nothing now -- STOP was dropped");
    // STARTUP added below STEP: STEP keeps S/ST/STE, and STA -- which is not a prefix of
    // STEP -- reaches STARTUP. Neither name is a strict prefix of the other, so both stay
    // fully typeable; the invariant sweep below proves it for the whole table.
    CHECK(R("STA") == "STARTUP", "STA is the startup list -- STEP still owns S, ST and STE");
    CHECK(R("STE") == "STEP", "STE is still STEP -- STARTUP did not take it");
    CHECK(R("SN") == "SNAPSHOT", "SN snapshots");
    // ---- THE N-CLUSTER (Patrick, 2026-07-15) ----
    // NEXT took `N` from NOBREAK, by the same rule that gave RUN `R` and STEP `S`: the
    // command your fingers reach for between two steps wins the single letter, and the
    // rare one pays. NEXT is a step-over you type constantly while walking code; NOBREAK
    // clears a breakpoint now and then. So `N` is NEXT and NOBREAK pays `NO`. Neither is
    // a strict prefix of the other, so both full names stay typeable.
    CHECK(R("N") == "NEXT", "N is NEXT -- the step-over you type constantly");
    CHECK(R("NE") == "NEXT", "NE is NEXT");
    CHECK(R("NEXT") == "NEXT", "and NEXT");
    CHECK(R("NO") == "NOBREAK", "NO is NOBREAK -- it pays one letter for NEXT taking N");
    CHECK(R("NOBREAK") == "NOBREAK", "and NOBREAK's own name still reaches it");
    CHECK(R("HE") == "HELP", "HE helps");
    // The command is PLURAL, and that is what makes both spellings work: BOARD is a
    // prefix of BOARDS, and prefixes are the whole resolver. No alias, no second
    // table entry, nothing to keep in sync.
    CHECK(R("BO") == "BOARDS", "BO is the board command");
    CHECK(R("BOARD") == "BOARDS", "BOARD resolves -- it is a prefix of BOARDS");
    CHECK(R("BOARDS") == "BOARDS", "and so does BOARDS");
    // EXAMINE and DEPOSIT are the front panel's two switches, so they get the short
    // keys: DE and EX. E stays with EDIT, which outranks both.
    CHECK(R("EX") == "EXAMINE", "EX examines -- the front-panel switch, not the door");
    CHECK(R("EXA") == "EXAMINE", "and EXA");
    // `EXI` is not a prefix of EXAMINE (E-X-A), so with EXIT gone it names nothing.
    // It is an honest "unknown command", not a silent hit on something else.
    CHECK(R("EXI") == "", "EXI is now nothing at all -- EXIT is gone");

    // THERE IS NO EXIT. One word for leaving, not two: a second spelling is a second
    // thing to learn and buys nothing, and EXIT was the only reason EXAMINE could not
    // just be `EX`.
    CHECK(R("Q") == "QUIT", "Q quits");
    bool hasExit = false;
    for (const CommandDef& c : commands())
        if (std::string(c.name) == "EXIT") hasExit = true;
    CHECK(!hasExit, "EXIT does not exist -- QUIT is the only way out");
    CHECK(R("MO") == "MOUNT", "MO mounts");
    CHECK(R("MOV") == "MOVE", "MOV moves");
    CHECK(R("REG") == "REGS", "REG is registers (REGS outranks REGION)");
    CHECK(R("CON") == "CONFIG", "CON configures");
    CHECK(R("CONS") == "CONSOLE", "CONS is the console");
    CHECK(R("CONN") == "CONNECT", "CONN connects");
    CHECK(R("COM") == "COMPARE", "COM compares");
    // UNMOUNT, not DISMOUNT: the plain word, and it takes `U`, which nothing else
    // wanted. It also gets out of DISASM's way -- with the D-cluster one shorter,
    // DISASM drops from DISA to DI, and nobody had to decide that either.
    CHECK(R("U") == "UNMOUNT", "U unmounts");
    CHECK(R("DI") == "DISASM", "DI disassembles -- UNMOUNT left the D-cluster");
    CHECK(R("DISC") == "DISCONNECT", "and DISC still disconnects");
    bool hasDismount = false;
    for (const CommandDef& c : commands())
        if (std::string(c.name) == "DISMOUNT") hasDismount = true;
    CHECK(!hasDismount, "DISMOUNT does not exist");

    // ---- an exact spelling ALWAYS wins, whatever it is ranked ----
    for (const CommandDef& c : commands())
        CHECK(R(c.name) == c.name, (std::string("exact spelling wins: ") + c.name).c_str());
    CHECK(R("step") == "STEP", "case does not matter");

    // NO COMMAND MAY BE A STRICT PREFIX OF ANOTHER. If one ever is, its full,
    // correctly-spelled name becomes un-typeable -- it would resolve by priority
    // to the other command, and there would be no way to say what you meant.
    // Adding SHOWALL, or renaming REGS to REG, would trip exactly this.
    std::string offender;
    for (const CommandDef& x : commands())
        for (const CommandDef& y : commands()) {
            std::string a = x.name, b = y.name;
            if (a != b && a.size() < b.size() && b.compare(0, a.size(), a) == 0)
                offender = a + " is a strict prefix of " + b;
        }
    CHECK(offender.empty(), offender.empty() ? "no command is a strict prefix of another"
                                             : offender.c_str());

    // ---- AND THE SAME INVARIANT, FOR THE VERBS THE CARDS BRING (core/board.h) ----
    //
    // THE STATIC MENU ALWAYS WINS: the monitor resolves the built-in table first and
    // asks the boards only when nothing there matched. That is what makes a board
    // safe to plug in -- it cannot move `D` or `RE` under your fingers.
    //
    // The price is that a card CAN declare a verb that NOBODY CAN EVER TYPE: one whose
    // every prefix, up to and including its full name, a built-in claims first. A
    // board named its verb SHOW and it would simply never run.
    //
    // A USER CANNOT CREATE THAT. Only a board AUTHOR can -- so it is caught HERE, as a
    // merge gate, and not at runtime where the message would be about a word somebody
    // typed instead of about the card that is wrong. boardAbbreviation() returns the
    // bare name with no [brackets] exactly when the verb is unreachable.
    for (const BoardType& t : boardTypes()) {
        auto b = makeBoard(t.name);
        if (!b) continue;
        for (const CommandDef& v : b->commands()) {
            std::string full = v.name;
            std::string ab   = boardAbbreviation(v);
            CHECK(ab != full || full.size() == 1,
                  (t.name + " declares an UNREACHABLE verb: a built-in prefix-matches " +
                   full + " first. Rename it.")
                      .c_str());
            // And it must actually resolve to nothing, which is the same claim from
            // the other side: that is *how* the monitor reaches the card at all.
            std::string typed = ab.substr(0, ab.find('['));
            CHECK(!resolveCommand(typed),
                  (t.name + ": `" + typed + "` reaches the card, because no built-in claims it")
                      .c_str());
        }
    }

    // THE ABBREVIATION CONTRACT HELD, AND HERE IS THE PROOF.
    //
    // `S` meant STEP when STEP did not exist -- that is why it was in the table
    // reserved, rather than being left out until the CPU landed. The CPU has now
    // landed, STEP is built, and `S` means exactly what it always meant. Nobody's
    // fingers had to relearn anything, which was the entire point of paying for the
    // reservation up front.
    const CommandDef* sCmd = resolveCommand("S");
    CHECK(sCmd && std::string(sCmd->name) == "STEP", "S is STEP -- as it was before STEP existed");
    CHECK(sCmd && sCmd->built, "and now it is built");

    // TRACE and HISTORY have now landed, and they meant what they always meant: `TR`
    // is TRACE, `H` is HISTORY, exactly as reserved.
    const CommandDef* tr = resolveCommand("TR");
    CHECK(tr && std::string(tr->name) == "TRACE", "TR is TRACE -- as it was reserved");
    CHECK(tr && tr->built, "and now it is built");
    const CommandDef* hCmd = resolveCommand("H");
    CHECK(hCmd && std::string(hCmd->name) == "HISTORY" && hCmd->built, "H is HISTORY, and built");

    // TYPE landed after TRACE, so `T` still means TRACE and TYPE pays `TY`. Adding a
    // command must not silently change what a shorter prefix already resolves to.
    const CommandDef* ty = resolveCommand("TY");
    CHECK(ty && std::string(ty->name) == "TYPE" && ty->built, "TY is TYPE, and built");
    CHECK(std::string(resolveCommand("T")->name) == "TRACE", "and T is still TRACE, above it");

    // PASTE and NOPASTE landed after POWER and NOBREAK, and took nothing from them.
    const CommandDef* pa = resolveCommand("PA");
    CHECK(pa && std::string(pa->name) == "PASTE" && pa->built, "PA is PASTE, and built");
    CHECK(std::string(resolveCommand("P")->name) == "POWER", "and P is still POWER");
    const CommandDef* nop = resolveCommand("NOP");
    CHECK(nop && std::string(nop->name) == "NOPASTE" && nop->built, "NOP is NOPASTE, and built");
    CHECK(std::string(resolveCommand("NO")->name) == "NOBREAK", "and NO is still NOBREAK");

    // SNAPSHOT and RESTORE are built now (SN/REST); their prefixes are theirs.
    const CommandDef* snap = resolveCommand("SN");
    CHECK(snap && std::string(snap->name) == "SNAPSHOT" && snap->built,
          "SN is SNAPSHOT, and built");

    // RECORD, REPLAY and STOP were DROPPED, not deferred (commands.cpp). Nothing is
    // reserved today: REC/REP/STO resolve to nothing, so their prefixes are free for
    // whatever claims them next. The built=false mechanism stays for that day.
    CHECK(resolveCommand("REC") == nullptr, "REC no longer resolves -- RECORD is gone");
    CHECK(resolveCommand("REP") == nullptr, "REP no longer resolves -- REPLAY is gone");
    CHECK(resolveCommand("STO") == nullptr, "STO no longer resolves -- STOP is gone");

    // Every command in the table is either BUILT (and then it needs no excuse) or
    // RESERVED (and then it must say what it is waiting for). A reserved command
    // with nothing to say is a dead entry nobody can act on -- and, until a moment
    // ago, a null pointer this loop walked straight into. Nothing is reserved today,
    // so this holds vacuously -- but it is the guard the next reserved command needs.
    for (const CommandDef& c : commands())
        CHECK(c.built || (c.waiting && *c.waiting),
              c.built ? "built" : "a reserved command says what it waits on");

    CHECK(resolveCommand("ZORK") == nullptr, "an unknown word is unknown");
    CHECK(resolveCommand("") == nullptr, "and so is nothing at all");

    // ---- CONNECT's gloss may not fall behind endpointHelp() ----
    //
    // CONNECT's help GLOSSES each endpoint -- `null` and `scripted` tell you nothing
    // by themselves -- and a gloss is a hand-copy of somebody else's vocabulary, which
    // is the exact thing that rotted here once before: the list sat there promising
    // that socket: and serial: "are coming" long after resolveEndpoint() had shipped
    // both. The enumeration is {endpoints}'s job and cannot rot. THIS is what keeps the
    // prose beside it honest: every name endpointHelp() offers must be a word CONNECT
    // says. Add an endpoint and stay silent about it, and this fails.
    const CommandDef* conn = resolveCommand("CONNECT");
    CHECK(conn && conn->detail, "CONNECT has a detail to check");
    if (conn && conn->detail) {
        const std::string help = conn->detail;
        const std::string grammar = endpointHelp();

        // Split "a | b | socket:PORT" into names. A prefixed endpoint is glossed by its
        // PREFIX (`socket:`), because the help explains one scheme, not each of its two
        // spellings -- so cut at the colon and keep it.
        size_t at = 0;
        while (at < grammar.size()) {
            size_t bar = grammar.find('|', at);
            std::string tok = grammar.substr(at, bar == std::string::npos ? bar : bar - at);
            at = (bar == std::string::npos) ? grammar.size() : bar + 1;

            size_t b = tok.find_first_not_of(" \t\n");
            if (b == std::string::npos) continue;
            tok = tok.substr(b, tok.find_last_not_of(" \t\n") - b + 1);

            size_t colon = tok.find(':');
            if (colon != std::string::npos) tok = tok.substr(0, colon + 1);

            // A bracketed grammar (`terminal[?emulation=...]`) is glossed by its NAME, not
            // its whole option string -- keep what is before the '['.
            size_t brk = tok.find('[');
            if (brk != std::string::npos) tok = tok.substr(0, brk);

            CHECK(help.find(tok) != std::string::npos,
                  (std::string("CONNECT's help says what '") + tok +
                   "' is -- endpointHelp() offers it, so the prose must gloss it")
                      .c_str());
        }
    }

    // ---- IN and OUT (Patrick, 2026-07-11) ----
    // The two commands every ROM monitor has had since there were ROM monitors.
    // Nothing else in the table starts with I or O, so they get their initial for
    // free -- no reshuffling, no cost to anyone else's abbreviation.
    CHECK(R("I") == "IN", "I is IN");
    CHECK(R("O") == "OUT", "O is OUT");
    CHECK(R("OU") == "OUT", "and OU, and OUT");

    const CommandDef* in = resolveCommand("IN");
    CHECK(in && in->built, "IN is built -- it runs a real ioRead through the real decode");

    // ---- resolveKeyword: SUBcommand selectors abbreviate the same way ----
    // The top-level table ranks whole commands; subcommand groups (BOARDS, SHOW, SET,
    // SYMBOLS, CONFIG) rank their selector words with this, and it obeys the same
    // first-prefix-wins rule -- with EXACT winning over prefix so a spelled-out word
    // that is a prefix of a sibling still reaches itself.
    CHECK(resolveKeyword("REM", {"LIST", "ADD", "REMOVE"}) == "REMOVE", "REM is REMOVE");
    CHECK(resolveKeyword("L", {"LIST", "ADD", "REMOVE"}) == "LIST", "L is LIST");
    CHECK(resolveKeyword("A", {"LIST", "ADD", "REMOVE"}) == "ADD", "A is ADD");
    CHECK(resolveKeyword("cle", {"CLEAR", "LOAD"}) == "CLEAR", "case-blind: cle is CLEAR");
    CHECK(resolveKeyword("ZZ", {"LIST", "ADD", "REMOVE"}) == "",
          "a word that prefixes nothing resolves to nothing -- the caller falls through");
    CHECK(resolveKeyword("", {"LIST", "ADD"}) == "", "and so does an empty word");
    // EXACT-over-prefix: MACHINE and MACHINES sit on DIFFERENT SHOW branches, so a
    // fully-typed MACHINE must be MACHINE even though MACHINES is listed first and
    // MACHINE is a prefix of it. Order is irrelevant to the exact hit.
    CHECK(resolveKeyword("MACHINE", {"MACHINES", "MACHINE"}) == "MACHINE",
          "exact wins: MACHINE is MACHINE, not the longer MACHINES ahead of it");
    CHECK(resolveKeyword("MACH", {"MACHINES", "MACHINE"}) == "MACHINES",
          "but an ambiguous prefix takes the first in list order");

    // ---------------------------------------------------------------------
    // DUMP: a bare address is a PAGE, and lines align to the width
    // (Patrick, 2026-07-11)
    // ---------------------------------------------------------------------
    SECTION("DUMP -- a bare address means a page, and the columns line up");

    Machine m;
    Monitor mon(m);
    std::ostringstream sink;
    // The CPU is here because EXAMINE needs one below -- the panel's EXAMINE is a
    // bus cycle the PROCESSOR drives (see the next section). DUMP does not need it.
    mon.exec("BOARDS ADD 8080 cpu0", sink);
    mon.exec("BOARDS ADD memory mem0", sink);
    mon.exec("SET mem0 fill=zero", sink);
    mon.exec("REGION ADD mem0 type=ram at=0 size=1K", sink);
    mon.exec("DEPOSIT 0 41 42 43", sink);

    auto run = [&](const char* line) {
        std::ostringstream o;
        mon.exec(line, o);
        return o.str();
    };
    auto lines = [](const std::string& s) {
        std::vector<std::string> v;
        std::istringstream is(s);
        for (std::string l; std::getline(is, l);) v.push_back(l);
        return v;
    };

    // A single address dumps a PAGE, not one byte. `D 100` is not a request to see
    // one byte -- nobody has ever wanted that -- it is "what is at 0100".
    auto page = lines(run("D 0"));
    CHECK(page.size() == 16, "a bare address dumps a full page: 16 lines of 16");
    CHECK(page.front().compare(0, 4, "0000") == 0, "starting at 0000");
    CHECK(page.back().compare(0, 4, "00F0") == 0, "and ending on the 00F0 line");

    // LINES ALIGN TO THE WIDTH, NOT TO THE START. `D 0001` opens on the 0000 line
    // with the 0000 column BLANK, so 0001 sits under the "01" heading. Reading a
    // dump means reading the column position; if the columns shift with the start
    // address, every byte is off by one and you will not notice until it matters.
    auto off = lines(run("D 0001"));
    CHECK(off.front().compare(0, 4, "0000") == 0, "D 0001 still opens on the 0000 line");
    CHECK(off.front().compare(6, 3, "   ") == 0, "with the 0000 column held BLANK");
    CHECK(off.front().compare(9, 2, "42") == 0, "and 42 -- the byte at 0001 -- in the 01 column");

    // IT STOPS ON THE PAGE BOUNDARY (Patrick, 2026-07-11). `D 0001` is 0001-00FF --
    // it does NOT count out 256 bytes from wherever you started and dangle a
    // one-byte line at 0100. So the last line is always a full one, and dumps stay
    // page-aligned no matter where you first landed.
    CHECK(off.back().compare(0, 4, "00F0") == 0, "D 0001 stops at 00FF -- the end of the page");
    CHECK(off.size() == 16, "and it is still 16 lines, the last one full");

    // Which means the NEXT bare DUMP opens cleanly on the next page.
    CHECK(lines(run("D")).front().compare(0, 4, "0100") == 0, "so a bare D continues at 0100");

    // An explicit range means EXACTLY what it says. Only the bare form expands --
    // otherwise `FILL 100 5A` would have to expand too, and that is a footgun.
    auto one = lines(run("D 0-0"));
    CHECK(one.size() == 1 && one[0].compare(9, 2, "  ") == 0,
          "an explicit range is exact: D 0-0 shows one byte and pads the rest");

    // ---- EXAMINE: one byte, and bare EXAMINE is the panel's EXAMINE NEXT ----
    std::string e0 = run("EX 0");
    CHECK(e0.compare(0, 8, "0000  41") == 0, "EX 0 shows the byte at 0000");
    CHECK(e0.find("01000001") != std::string::npos, "with the bits, as the panel's LEDs show");
    CHECK(e0.find('A') != std::string::npos, "and the character");

    // The switch steps. EX, EX, EX walks memory a byte at a time.
    CHECK(run("EX").compare(0, 8, "0001  42") == 0, "bare EXAMINE steps to 0001 -- EXAMINE NEXT");
    CHECK(run("EX").compare(0, 8, "0002  43") == 0, "and again to 0002");

    // EXAMINE's cursor is its OWN. A DUMP walks a page; if they shared a cursor, a
    // dump would silently throw your examine position 256 bytes down the road.
    run("D 8000");
    CHECK(run("EX").compare(0, 8, "0003  00") == 0, "a DUMP does not move the EXAMINE latch");

    // Looking at ONE byte is exactly when you must know it IS one. Nothing is
    // populated at 8000, so the bus floats it -- and EXAMINE says so.
    CHECK(run("EX 8000").find("nobody drives this") != std::string::npos,
          "EXAMINE distinguishes a real FF from an empty slot");

    // ---------------------------------------------------------------------
    // `.` REPEATS THE LAST COMMAND
    // ---------------------------------------------------------------------
    // One keystroke, and no echo: it re-runs the exact last line, which is what
    // makes the continuing verbs (bare DISASM/DUMP, STEP) walk forward under it.
    SECTION(". repeats the last command, and never itself");

    // An explicit-address command has no cursor to move, so `.` reproduces it
    // byte-for-byte. That IS the test that `.` re-ran the exact line.
    std::string d0 = run("D 0");
    CHECK(run(".") == d0, ". repeats the last command exactly");

    // `.` is never recorded as the last command, so a second `.` still repeats the
    // ORIGINAL line -- if it recorded itself, exec would recurse on `.` forever.
    std::string r1 = run(".");
    std::string r2 = run(".");
    CHECK(r1 == d0 && r2 == d0, ". repeats the original, not the previous . (and cannot loop)");

    // The point of it: a bare DISASM continues from its own cursor, so `.` walks
    // forward. Two `.` after a bare DI land on different addresses each time.
    run("DI 0");                 // seat the disasm cursor
    std::string di1 = run("DI"); // bare DI continues; this line becomes the one `.` repeats
    std::string di2 = run(".");  // repeats "DI" -- continues further, so it differs
    CHECK(di1 != di2, ". re-runs a continuing verb, walking DISASM forward");

    // A `.` before anything has been typed has nothing to repeat, and says so
    // rather than doing something -- the way a bare `!` reminds you of its form.
    {
        Machine  fresh;
        Monitor  mf(fresh);
        std::ostringstream o;
        mf.exec(".", o);
        CHECK(o.str().find("nothing to repeat") != std::string::npos,
              "a . with no prior command reports there is nothing to repeat");
    }

    // ---------------------------------------------------------------------
    // EXAMINE *IS* THE CPU (Patrick, 2026-07-12)
    // ---------------------------------------------------------------------
    // On the panel this is not a side effect, it is what the switch is FOR: it
    // jams the address switches into the PROGRAM COUNTER, and the CPU drives the
    // address lines and MEMR. Two things follow, and both are tested here.
    //   1. `EX FF00` is a JMP you can see the destination of -- STEP executes THERE.
    //   2. With no CPU card, nothing drives the bus. There is no examine to do.
    SECTION("EXAMINE loads the PC, exactly as the front-panel switch does");

    // Take the CPU out and the switch stops working -- as it must. Nothing is
    // putting an address on the bus.
    {
        Machine bare;
        Monitor mb(bare);
        std::ostringstream o;
        mb.exec("BOARDS ADD memory mem0", o);
        mb.exec("REGION ADD mem0 type=ram at=0 size=1K", o);
        std::ostringstream e;
        mb.exec("EX 0", e);
        CHECK(e.str().find("no CPU") != std::string::npos,
              "EXAMINE with no CPU is an error: nothing drives the address lines");

        // DEPOSIT IS THE PANEL'S OTHER SWITCH, and it deposits through the processor
        // just as EXAMINE reads through it (#772) -- no CPU, no DEPOSIT.
        std::ostringstream d;
        mb.exec("DEPOSIT 0 41 42", d);
        CHECK(d.str().find("no CPU") != std::string::npos,
              "DEPOSIT with no CPU is an error too: the panel deposits through the processor");

        // EVERY MEMORY COMMAND THAT IS NOT A PANEL SWITCH STILL WORKS WITHOUT ONE
        // (2026-07-12): the simulator must be debuggable without a CPU. DUMP is how you
        // look at a machine with no processor in it -- it runs no cycle, so it needs
        // nobody to drive one -- and FILL, EDIT and LOAD write to it. (`EX 0 RAW mem0`
        // was the old way round this, and it went with RAW: reading behind the bus
        // bought nothing a ROM does not already give you through it.)
        std::ostringstream w;
        mb.exec("FILL 0-1 41", w);
        mb.exec("FILL 2-3 5A", w);
        mb.exec("D 0-3", w);
        CHECK(w.str().find("41 41 5A 5A") != std::string::npos,
              "FILL and DUMP work on a backplane with no processor");
    }

    SECTION("COMPARE prints the first 32 differences and counts all of them");
    {
        Machine mc;
        Monitor cmon(mc);
        std::ostringstream o;
        cmon.exec("BOARDS ADD memory mem0", o);
        cmon.exec("REGION ADD mem0 type=ram at=0 size=1K", o);
        cmon.exec("FILL 0-FF 00", o);
        cmon.exec("FILL 100-1FF 11", o);
        cmon.exec("FILL 200-2FF 00", o);
        cmon.exec("FILL 280-280 AA", o);

        std::ostringstream oneDiff;
        cmon.exec("COMPARE 0-FF 200", oneDiff);
        CHECK(oneDiff.str() == "0080 00 != 0280 AA\n1 difference(s)\n",
              "COMPARE lists one mismatch and a total of 1");

        std::ostringstream all;
        cmon.exec("COMPARE 0-FF 100", all);
        const std::string s = all.str();
        size_t shown = 0;
        for (size_t p = s.find(" != "); p != std::string::npos; p = s.find(" != ", p + 1)) ++shown;
        CHECK(shown == 32, "COMPARE prints 32 mismatches, no more");
        CHECK(s.find("001F 00 != 011F 11\n... (more)\n") != std::string::npos,
              "the 32nd mismatch is 001F, then the cut is marked");
        CHECK(s.find("256 difference(s)") != std::string::npos,
              "COMPARE counts every mismatch past the 32 it prints: 256, not 33");
    }

    SECTION("a range past FFFF, and a byte or port over FF, is refused -- never cut (#996)");
    {
        Machine mw;
        Monitor wm(mw);
        std::ostringstream o;
        wm.exec("BOARDS ADD memory mem0", o);
        wm.exec("REGION ADD mem0 type=ram at=0 size=64K", o);
        wm.exec("FILL 0-FFFF 00", o);
        auto exec1 = [&](const std::string& line) {
            std::ostringstream r;
            wm.exec(line, r);
            return r.str();
        };
        auto has = [](const std::string& s, const char* what) {
            return s.find(what) != std::string::npos;
        };

        CHECK(has(exec1("FILL 0-F 1FF"), "byte is 8 bits: 00-FF (1FF)"),
              "FILL refuses a byte over FF");
        CHECK(mw.bus.peek(0) == 0x00, "...and fills nothing");
        CHECK(has(exec1("OUT 10 1FF"), "byte is 8 bits: 00-FF (1FF)"),
              "OUT refuses a byte over FF");
        CHECK(has(exec1("SEARCH 0-F 1234"), "byte is 8 bits: 00-FF (1234)"),
              "SEARCH refuses a pattern byte over FF, rather than searching for 34");
        const std::string empty = exec1("SEARCH 10-13 \"\"");
        CHECK(has(empty, "SEARCH: the pattern is empty") && !has(empty, "match"),
              "an empty SEARCH pattern is an error, not a match at every address");

        CHECK(has(exec1("FILL FFF8/10 AA"), "range runs past FFFF: FFF8/10"),
              "FILL refuses a range past FFFF");
        CHECK(mw.bus.peek(0x0000) == 0x00 && mw.bus.peek(0xFFF8) == 0x00,
              "...and writes neither end -- 0000 is not filled by a wrap");
        CHECK(has(exec1("FILL 0/FFFFFFFF AA"), "range runs past FFFF"),
              "a LEN so large it would wrap 32 bits is still refused");
        CHECK(has(exec1("D 0-1FFFF"), "range runs past FFFF"), "DUMP refuses, not clamps");
        CHECK(has(exec1("DISASM 10000 CPU=8080"), "address is 16 bits"),
              "DISASM refuses an address over FFFF");
        const std::filesystem::path savedFile =
            std::filesystem::temp_directory_path() / "altairsim-996.bin";
        std::filesystem::remove(savedFile);
        CHECK(has(exec1("SAVE \"" + savedFile.generic_string() + "\" 0-1FFFF"),
                  "range runs past FFFF"),
              "SAVE refuses a range past FFFF");
        CHECK(!std::filesystem::exists(savedFile), "...and writes no file");
        std::filesystem::remove(savedFile);

        wm.exec("FILL 0-F 11", o);
        CHECK(has(exec1("MOVE 0-F FFF8"), "the destination runs past FFFF"),
              "MOVE refuses a block whose end lands past FFFF");
        CHECK(mw.bus.peek(0xFFF8) == 0x00, "...and moves nothing");
        CHECK(has(exec1("COMPARE FFF0-FFFF FFF8"), "the destination runs past FFFF"),
              "COMPARE refuses a second block past FFFF");

        const size_t nBreaks = mw.debug.breakpoints().size();
        CHECK(has(exec1("BREAK 10000"), "address is 16 bits"), "BREAK refuses a PC over FFFF");
        CHECK(has(exec1("BREAK MEM W 10000"), "address is 16 bits"),
              "BREAK MEM refuses an address over FFFF");
        CHECK(has(exec1("BREAK IO R 100"), "port is one byte: 00-FF"),
              "BREAK IO refuses a port over FF");
        CHECK(has(exec1("BREAK IO R F0-100"), "port is one byte: 00-FF"),
              "BREAK IO refuses a port range that ends over FF");
        CHECK(mw.debug.breakpoints().size() == nBreaks, "none of them was added");

        // The edges stay legal.
        CHECK(has(exec1("FILL FFF0-FFFF 22"), "filled FFF0-FFFF with 22"), "FILL may end at FFFF");
        CHECK(has(exec1("MOVE 0-F FFF0"), "16 bytes moved") && mw.bus.peek(0xFFFF) == 0x11,
              "MOVE may end at FFFF");
        CHECK(has(exec1("D FFFF"), "FFF0"), "DUMP FFFF works");
        CHECK(has(exec1("BREAK IO R FF"), "io r"), "BREAK IO R FF is a port");
    }

    SECTION("a number past 32 bits, and a wrong word, is refused -- never cut or ignored (#998)");
    {
        Machine mx;
        Monitor xm(mx);
        std::ostringstream o;
        xm.exec("MACHINE default", o);  // a CPU, memory, and a disk board with empty drives
        auto exec1 = [&](const std::string& line) {
            std::ostringstream r;
            xm.exec(line, r);
            return r.str();
        };
        auto has = [](const std::string& s, const char* what) {
            return s.find(what) != std::string::npos;
        };

        // Past 32 bits the low bits used to be kept, past every 16-bit check after it.
        xm.exec("SET REG PC 123", o);
        const uint8_t at0 = mx.bus.peek(0);
        CHECK(has(exec1("EX 100000000"), "too large: '100000000'"), "EXAMINE refuses 2^32");
        CHECK(mx.cpu()->pc() == 0x123, "...and does not move the PC to 0000");
        CHECK(has(exec1("FILL 0 100000041"), "too large"), "FILL refuses a byte past 32 bits");
        CHECK(mx.bus.peek(0) == at0, "...and fills nothing");
        CHECK(has(exec1("IN 100000010"), "too large"), "IN refuses a port past 32 bits");
        CHECK(has(exec1("STEP 4294967297"), "too large"), "STEP refuses a count past 32 bits");
        CHECK(mx.cpu()->pc() == 0x123, "...and runs nothing");

        // WHO looked up the cut value.
        CHECK(has(exec1("WHO 10000"), "address is 16 bits: 0000-FFFF"), "WHO refuses 10000");
        CHECK(has(exec1("WHO IO 110"), "port is one byte: 00-FF"), "WHO IO refuses 110");
        CHECK(has(exec1("WHO FFFF"), "FFFF read"), "WHO FFFF still answers");
        CHECK(has(exec1("WHO IO FF"), "port FF IN:"), "WHO IO FF still answers");

        // RESET CPUX pulsed RESET* to the whole bus.
        CHECK(has(exec1("RESET CPUX"), "usage: RESET [CPU]"), "RESET refuses a word that is not CPU");
        CHECK(mx.cpu()->pc() == 0x123, "...and resets nothing");
        CHECK(has(exec1("RESET CPU"), "CPU reset") && mx.cpu()->pc() == 0, "RESET CPU still works");

        // HISTORY 0 said the history was empty.
        xm.exec("STEP 3", o);
        CHECK(has(exec1("HISTORY 0"), "HISTORY: the count must be 1 or more"), "HISTORY 0 is refused");
        CHECK(has(exec1("HISTORY BUS 0"), "the count must be 1 or more"), "HISTORY BUS 0 is refused");
        const std::string two = exec1("HISTORY 2");
        CHECK(std::count(two.begin(), two.end(), '\n') == 2, "HISTORY 2 gives two lines");

        // MASK= naming nothing was mask 0: every cycle.
        CHECK(has(exec1("TRACE ON MASK="), "TRACE: MASK= names nothing"), "an empty MASK= is refused");
        CHECK(has(exec1("TRACE ON MASK=,"), "MASK= names nothing"), "a MASK= of commas is refused");
        CHECK(has(exec1("TRACE ON MASK=IN"), "trace on"), "MASK=IN is accepted");
        xm.exec("TRACE OFF", o);

        // A misspelt REPLACE merged without a word.
        const std::filesystem::path sym = std::filesystem::temp_directory_path() / "altairsim-998.sym";
        {
            std::ofstream f(sym, std::ios::binary);
            f << "0100 START\r\n";
        }
        const std::string symName = "\"" + sym.generic_string() + "\"";
        CHECK(has(exec1("SYMBOLS LOAD " + symName + " REPLAC"),
                  "SYMBOLS LOAD: unexpected 'REPLAC' -- the only option is REPLACE"),
              "SYMBOLS LOAD refuses a word that is not REPLACE");
        CHECK(has(exec1("SYMBOLS LOAD " + symName + " REPLACE X"), "unexpected 'X'"),
              "...and a second word");
        CHECK(mx.syms.empty(), "...and loads nothing");
        CHECK(has(exec1("SYMBOLS LOAD " + symName + " REPLACE"), "1 symbol(s)"), "REPLACE still loads");
        std::filesystem::remove(sym);

        // A label that the listing gives no address for was left out without a word (#1087).
        const std::filesystem::path prn = std::filesystem::temp_directory_path() / "altairsim-1087.prn";
        {
            std::ofstream f(prn, std::ios::binary);
            f << " 0100 00        START:\tNOP\r\n"
                 "                \tIF\tX\r\n                LOST:\r\n                \tENDIF\r\n"
                 " 0101           \tEND\r\n";
        }
        const std::string left = exec1("SYMBOLS LOAD \"" + prn.generic_string() + "\" REPLACE");
        CHECK(has(left, "1 symbol(s)") &&
                  has(left, "1 label(s) not loaded -- the listing does not show the address: LOST"),
              "SYMBOLS LOAD names the label that it did not load");
        std::filesystem::remove(prn);

        // UNMOUNT named the board twice: `dsk0: dsk0:drive0 is empty`.
        const std::string um = exec1("UNMOUNT dsk0:drive0");
        CHECK(has(um, "dsk0:drive0 is empty") && !has(um, "dsk0: dsk0:"),
              "UNMOUNT of an empty drive names the board once");
    }

    SECTION("SET CONSOLE base=octal -- the wire class reads and writes SPLIT octal");
    {
        // MITS documentation and the front panel speak octal. base=octal moves the
        // WIRE class -- addresses, ports, data bytes -- and nothing else, on input
        // (the default parse base) and output (split octal: each byte 000..377, a
        // 16-bit value its two bytes hi-then-lo). The decimal class does not move.
        Machine mo;
        Monitor mono(mo);
        std::ostringstream so;
        mono.exec("BOARDS ADD 8080 cpu0", so);
        mono.exec("BOARDS ADD memory mem0", so);
        mono.exec("SET mem0 fill=zero", so);
        mono.exec("REGION ADD mem0 type=ram at=0 size=1K", so);
        mono.exec("SET CONSOLE base=octal", so);

        auto runOct = [&](const char* line) {
            std::ostringstream o;
            mono.exec(line, o);
            return o.str();
        };

        // A bare number is now octal, so `100` is the 65th byte (0x40), and it reads
        // back as split octal. `377q` and `0o` still force octal; `0x` still forces hex.
        runOct("DEPOSIT 100 0o76 377q");
        std::string e = runOct("EX 100");
        CHECK(e.compare(0, 9, "000 100  ") == 0, "the address 0x0040 reads as split octal 000 100");
        CHECK(e.compare(9, 3, "076") == 0, "and the byte 0x3E as octal 076");

        // A byte typed with an explicit hex marker still lands, in octal mode.
        runOct("DEPOSIT 0x40 0xFF");
        CHECK(runOct("EX 100").compare(9, 3, "377") == 0, "0xFF deposited via a hex marker reads back 377");

        // DUMP: the address column and every byte are octal; the ASCII column is not.
        auto dl = runOct("D 100-100");
        CHECK(dl.compare(0, 7, "000 100") == 0, "DUMP's address column is split octal");
        CHECK(dl.find("377") != std::string::npos, "and its byte column is octal");

        // DISASM: opcode bytes AND the 16-bit operand render in the chosen base.
        runOct("DEPOSIT 0 0xC3 0x34 0x12");  // JMP 1234
        std::string d = runOct("DISASM 0 1");
        CHECK(d.find("JMP 022 064") != std::string::npos,
              "a JMP target renders as split octal (0x1234 -> 022 064)");

        // base=hex comes straight back -- and a bare number is hex again, so 40 (not
        // 100) is the byte we filled, proving the DEFAULT parse base flipped too.
        runOct("SET CONSOLE base=hex");
        CHECK(runOct("EX 40").compare(0, 6, "0040  ") == 0, "base=hex restores four-hex-digit addresses");
    }

    SECTION("cli: a value, a board type and an endpoint are words in any case (#761)");
    {
        // An enum value was matched in any case and then compared exactly by the board:
        // `fill=ZERO` was accepted, echoed, and left the board on `random`.
        Machine mc;
        Monitor monc(mc);
        std::ostringstream sc;
        monc.exec("BOARDS ADD Memory mem0", sc);
        CHECK(mc.find("mem0") && mc.find("mem0")->type() == "memory",
              "BOARDS ADD Memory fits a `memory` board");
        std::ostringstream echo;
        monc.exec("SET mem0 fill=ZERO", echo);
        CHECK(echo.str() == "mem0: fill=zero\n", "SET mem0 fill=ZERO echoes the value as stored (#792)");
        std::ostringstream show;
        monc.exec("SHOW mem0", show);
        const std::string t = show.str();
        const size_t      f = t.find("  fill ");
        CHECK(f != std::string::npos &&
                  t.substr(f, t.find('\n', f) - f).find(" zero ") != std::string::npos,
              "SET mem0 fill=ZERO sets fill to zero");

        monc.exec("BOARDS ADD 2SIO sio0", sc);
        Board* sio = mc.find("sio0");
        CHECK(sio && sio->type() == "2sio", "BOARDS ADD 2SIO fits a `2sio` board");
        std::ostringstream cecho;
        monc.exec("CONNECT sio0:a LoopBack", cecho);
        CHECK(cecho.str() == "sio0:a: connected to loopback\n",
              "CONNECT sio0:a LoopBack echoes the endpoint as stored (#792)");
        bool loop = false;
        if (sio)
            for (const auto& u : sio->units())
                if (u.name == "a") loop = u.state == "loopback";
        CHECK(loop, "CONNECT sio0:a LoopBack connects the loopback");
    }

    SECTION("CONNECT takes one endpoint word, quoted or not (#952)");
    {
        namespace fs = std::filesystem;
        Machine mq;
        Monitor monq(mq);
        std::ostringstream sq;
        monq.exec("BOARDS ADD 2sio sio0", sq);
        Board* sio = mq.find("sio0");
        auto unitState = [&](const std::string& unit) {
            if (sio)
                for (const auto& u : sio->units())
                    if (u.name == unit) return u.state;
            return std::string("?");
        };
        auto ex = [&](const std::string& cmd) {
            std::ostringstream o;
            monq.exec(cmd, o);
            return o.str();
        };

        // The tokenizer keeps the opening quote of a quoted word; CONNECT must drop it.
        CHECK(ex("CONNECT sio0:b \"loopback\"") == "sio0:b: connected to loopback\n",
              "CONNECT sio0:b \"loopback\" connects the loopback");
        CHECK(unitState("b") == "loopback", "and the unit says loopback, with no quote");

        // A path with a space, in quotes, is one endpoint and opens that file.
        const fs::path dir = fs::temp_directory_path() / "altairsim-952 dir";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const std::string path = (dir / "log file.txt").generic_string();
        const std::string r    = ex("CONNECT sio0:b \"out:" + path + "\"");
        CHECK(r == "sio0:b: connected to out:" + path + "\n",
              "a quoted out: path with a space connects to that path");
        CHECK(fs::exists(dir / "log file.txt"), "and opens the file whose name has the space");
        CHECK(!fs::exists(dir / "log"), "and not a file named after the first word");
        monq.exec("CONNECT sio0:b null", sq);

        // An unquoted path with a space is two words: refused, and nothing is connected.
        // (A folder with no space in its name, so the split falls where this test says.)
        const fs::path plain = fs::temp_directory_path() / "altairsim-952";
        fs::remove_all(plain);
        fs::create_directories(plain);
        monq.exec("CONNECT sio0:b loopback", sq);
        const std::string bad = ex("CONNECT sio0:b out:" + (plain / "sp").generic_string() +
                                   " dir/log.txt");
        CHECK(bad.find("unexpected 'dir/log.txt'") != std::string::npos,
              "a second word is refused and named");
        CHECK(bad.find("goes in quotes") != std::string::npos, "and the error says to quote it");
        CHECK(!fs::exists(plain / "sp"), "no file is opened for the first word");
        CHECK(unitState("b") == "loopback", "and the unit keeps its old endpoint");
        fs::remove_all(dir);
        fs::remove_all(plain);
    }

    SECTION("a connected line reports the endpoint as typed, not the path it opened (#953)");
    {
        // A PATH in an endpoint opens against the machine's folder. The line was given the
        // rebased spec, and SHOW and CONFIG SAVE printed it: `out:o.txt` came back as
        // `out:<folder>/o.txt`, and a saved machine file was nailed to that folder.
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "altairsim-953";
        fs::remove_all(dir);
        fs::create_directories(dir);
        { std::ofstream(dir / "i.txt") << "x"; }
        const std::string where  = dir.generic_string();
        const std::string native = dir.string();  // with backslashes on Windows
        auto noFolder = [&](const std::string& t) {
            return t.find(where) == std::string::npos && t.find(native) == std::string::npos;
        };

        Machine mp;
        Monitor monp(mp);
        mp.dir = where;  // as a machine loaded from a file in that folder has
        std::ostringstream sp;
        monp.exec("BOARDS ADD 2sio sio0", sp);  // the 6850 pair: Sio2Port opens the line
        monp.exec("BOARDS ADD sio sio1", sp);   // a serial board: SerialBoardBase opens it
        auto state = [](Machine& mach, const std::string& id, const std::string& unit) {
            if (Board* b = mach.find(id))
                for (const auto& u : b->units())
                    if (u.name == unit) return u.state;
            return std::string("?");
        };
        monp.exec("CONNECT sio0:a out:o.txt", sp);
        monp.exec("CONNECT sio0:b in:i.txt", sp);
        monp.exec("CONNECT sio1:tty \"in:i.txt|cap.log\"", sp);
        CHECK(fs::exists(dir / "o.txt"), "out:o.txt opens o.txt in the machine's folder");
        CHECK(fs::exists(dir / "cap.log"), "and the tee's log goes there too");
        CHECK(state(mp, "sio0", "a") == "out:o.txt", "the 2SIO's out: unit says out:o.txt");
        CHECK(state(mp, "sio0", "b") == "in:i.txt", "the 2SIO's in: unit says in:i.txt");
        CHECK(state(mp, "sio1", "tty") == "in:i.txt|cap.log",
              "the SIO's tee says in:i.txt|cap.log");

        std::ostringstream show;
        monp.exec("SHOW sio0", show);
        CHECK(show.str().find("out:o.txt") != std::string::npos &&
                  noFolder(show.str()),
              "SHOW prints the path as typed, without the folder");

        const std::string saved = saveTomlText(mp);
        CHECK(saved.find("\"out:o.txt\"") != std::string::npos &&
                  saved.find("\"in:i.txt\"") != std::string::npos &&
                  saved.find("\"in:i.txt|cap.log\"") != std::string::npos,
              "CONFIG SAVE writes each endpoint as typed");
        CHECK(noFolder(saved), "and never the machine's folder");

        // The saved file loads from its own folder and opens the same files there.
        monp.exec("CONNECT sio0:a null", sp);
        monp.exec("CONNECT sio0:b null", sp);
        monp.exec("CONNECT sio1:tty null", sp);
        fs::remove(dir / "o.txt");
        { std::ofstream(dir / "x.toml") << saved; }
        {
            // In a block: `ml` holds o.txt and i.txt open, and Windows cannot delete an
            // open file, so the machine must be gone before the folder is removed.
            Machine     ml;
            std::string err;
            CHECK(loadToml((dir / "x.toml").string(), ml, err), "the saved machine file loads");
            CHECK(fs::exists(dir / "o.txt"), "and opens o.txt in its own folder again");
            CHECK(state(ml, "sio0", "a") == "out:o.txt" &&
                      state(ml, "sio1", "tty") == "in:i.txt|cap.log",
                  "and the loaded lines still say what was typed");
            CHECK(noFolder(saveTomlText(ml)), "and saving it again does not add the folder");
        }

        // pty:LINK names a path too: the link is made in the machine's folder.
        if (platform::havePty()) {
            std::ostringstream pr;
            monp.exec("CONNECT sio0:a pty:con", pr);
            CHECK(fs::is_symlink(dir / "con"), "pty:con makes the link in the machine's folder");
            CHECK(state(mp, "sio0", "a") == "pty:con", "and the unit says pty:con");
            monp.exec("CONNECT sio0:a null", sp);
        }
        std::error_code ec;
        fs::remove_all(dir, ec);
        CHECK(!ec, ("the test folder is removed: " + ec.message()).c_str());
    }

    SECTION("SHOW <id>:<unit> -- one unit, and a serial line's backlog (#934)");
    {
        Machine mu;
        Monitor monu(mu);
        std::ostringstream su;
        monu.exec("BOARDS ADD 2sio sio0", su);
        monu.exec("BOARDS ADD dcdd dsk0", su);
        monu.exec("CONNECT sio0:a loopback", su);
        auto show = [&](const std::string& cmd) {
            std::ostringstream o;
            monu.exec(cmd, o);
            return o.str();
        };

        // Bytes the line holds for the guest: the loopback keeps what was written to it
        // until the guest reads it, so 5 written is 5 waiting.
        Board* sio = mu.find("sio0");
        ByteStream* line = sio ? sio->unitStream("a") : nullptr;
        CHECK(line != nullptr, "sio0:a has a stream once it is connected");
        if (line) {
            const uint8_t five[] = {'H', 'E', 'L', 'L', 'O'};
            line->write(five, sizeof five);
        }
        std::string t = show("SHOW sio0:a");
        CHECK(t.rfind("sio0:a  (serial)\n  holds       loopback\n", 0) == 0,
              "SHOW sio0:a heads with the unit, its kind and what it holds");
        CHECK(t.find("  rx waiting  5\n") != std::string::npos,
              "rx waiting counts the bytes the guest has not read");
        CHECK(t.find("  tx waiting  0\n") != std::string::npos,
              "tx waiting is 0: a loopback holds nothing for the host");
        CHECK(t.find("  baud ") != std::string::npos, "and the unit's properties follow");
        CHECK(t.find("sio0:b") == std::string::npos, "and only that unit: not its sibling");

        // A serial unit with nothing connected still answers, with 0 both ways.
        t = show("SHOW sio0:b");
        CHECK(t.find("  rx waiting  0\n  tx waiting  0\n") != std::string::npos,
              "an unconnected serial unit shows 0 waiting both ways");

        // A disk drive has no backlog, so it has no count lines.
        t = show("SHOW dsk0:drive0");
        CHECK(t.rfind("dsk0:drive0  (disk)\n  holds       (empty)\n", 0) == 0,
              "SHOW of a disk unit shows what it holds");
        CHECK(t.find("waiting") == std::string::npos, "and no rx/tx lines: a disk is not a line");

        // The errors are subunit()'s, the same as SET <id>:<unit> gives.
        t = show("SHOW sio0:zz");
        CHECK(t.find("sio0 has no unit 'zz'.") != std::string::npos, "an unknown unit is named");
        t = show("SHOW nosuch:a");
        CHECK(t.find("no board 'nosuch'") != std::string::npos, "an unknown board is named");
        t = show("SHOW sio0:a junk");
        CHECK(t.find("unexpected 'junk'") != std::string::npos, "a word after the unit is refused");
        CHECK(t.find("rx waiting") == std::string::npos, "and nothing is shown");
    }

    SECTION("a hex operand that starts with 0B is hex; % is the binary marker (#730)");
    {
        Machine mh;
        Monitor monh(mh);
        std::ostringstream sh;
        monh.exec("BOARDS ADD 8080 cpu0", sh);
        monh.exec("BOARDS ADD memory mem0", sh);
        monh.exec("SET mem0 fill=zero", sh);
        monh.exec("REGION ADD mem0 type=ram at=0 size=4K", sh);
        monh.exec("BOARDS ADD fp fp0", sh);

        auto runHex = [&](const char* line) {
            std::ostringstream o;
            monh.exec(line, o);
            return o.str();
        };

        // The address 0B10 used to be read as binary 10, so the byte went to 0002
        // and the command said nothing.
        runHex("DEPOSIT 0B10 AA");
        CHECK(mh.bus.peek(0x0B10) == 0xAA, "DEPOSIT 0B10 AA writes at 0B10");
        CHECK(mh.bus.peek(0x0002) == 0x00, "and leaves 0002 alone");

        // The byte 0B, as a listing prints it, used to have no digits.
        std::string d = runHex("DEPOSIT 100 0B %1010");
        CHECK(d.find("no digits") == std::string::npos, "DEPOSIT 100 0B is accepted");
        CHECK(mh.bus.peek(0x0100) == 0x0B, "and deposits 0B");
        CHECK(mh.bus.peek(0x0101) == 0x0A, "%1010 is binary in a hex field");

        // The sense switches are a hex setting: one binary digit a switch is `%`.
        runHex("SET fp0 sense=%10001110");
        CHECK(runHex("SHOW fp0").find("0x8E") != std::string::npos, "sense=%10001110 is 8E");
        std::string r = runHex("SET fp0 sense=0b10001110");
        CHECK(r.find("sense must be") != std::string::npos,
              "sense=0b10001110 is the hex number B10001110, and is refused as out of range");
        CHECK(runHex("SHOW fp0").find("0x8E") != std::string::npos, "and the switches did not move");
    }

    Machine m2;
    Monitor mon2(m2);
    std::ostringstream s2;
    mon2.exec("BOARDS ADD 8080 cpu0", s2);
    mon2.exec("BOARDS ADD memory mem0", s2);
    mon2.exec("SET mem0 fill=zero", s2);
    mon2.exec("REGION ADD mem0 type=ram at=0 size=64K", s2);
    mon2.exec("POWER ON", s2);
    CpuCore* c = m2.cpu();
    CHECK(c && c->pc() == 0x0000, "power-on leaves the PC at 0000");

    // 3C = INR A. One at FF00, one at 0100, so we can tell WHICH one ran.
    mon2.exec("DEPOSIT FF00 3C", s2);
    mon2.exec("DEPOSIT 0100 00", s2);
    CHECK(c->pc() == 0x0100, "DEPOSIT <addr> leaves the PC on the byte it wrote, as the panel does");

    std::ostringstream ex0;
    mon2.exec("EX FF00", ex0);
    CHECK(c->pc() == 0xFF00, "EX FF00 loads the PC -- the switch latches the address");
    // EX <addr> jams the PC on purpose, so it also reads out what the CPU now points
    // at: the register line at the NEW PC (PC=FF00, before any STEP has run) and the
    // disassembled instruction there -- what the next STEP will execute.
    CHECK(ex0.str().compare(0, 4, "FF00") == 0, "EX FF00 still leads with the byte line");
    CHECK(ex0.str().find("PC=FF00") != std::string::npos,
          "EX <addr> also shows the register line, at the address it just loaded");
    CHECK(ex0.str().find("INR") != std::string::npos,
          "and the disassembled instruction the PC now points at -- the next STEP runs it");

    std::ostringstream st;
    mon2.exec("STEP", st);
    // STEP prints one line, AFTER the instruction runs: the machine as it now stands.
    // The INR A at FF00 executed, so A is 01 and the PC has moved on to FF01 -- which
    // together prove it ran AT FF00, not at some other 3C. (It used to also print a
    // line BEFORE the instruction, so a single step showed two lines and looked like
    // two ran.)
    CHECK(st.str().find("A=01") != std::string::npos,
          "the INR A at FF00 actually ran -- A went 00 -> 01");
    CHECK(st.str().find("PC=FF01") != std::string::npos,
          "so STEP executed AT FF00, not wherever it was, and the PC moved one on");
    CHECK(c->pc() == 0xFF01, "and one instruction later the PC has moved");

    // A COUNT prints one line per instruction, not one plus a trailing snapshot. Three
    // NOPs at 0100.. give `S 3` three register lines -- the old code printed four.
    mon2.exec("DEPOSIT 0100 00 00 00", s2);
    mon2.exec("EX 0100", s2);
    {
        std::ostringstream ss;
        mon2.exec("S 3", ss);
        size_t nLines = 0;
        for (size_t p = ss.str().find("PC="); p != std::string::npos;
             p = ss.str().find("PC=", p + 1))
            ++nLines;
        CHECK(nLines == 3, "S 3 prints three instruction lines, one per step -- not four");
        CHECK(c->pc() == 0x0103, "and three NOPs later the PC has advanced by three");
    }

    // EXAMINE NEXT drags the PC with it. The panel's counter IS the cursor -- it
    // has no other, which is why the switch is wired to it in the first place.
    mon2.exec("EX 0200", s2);
    std::ostringstream exNext;
    mon2.exec("EX", exNext);
    CHECK(c->pc() == 0x0201, "EXAMINE NEXT steps the PC too -- it is the same counter");
    // Bare EXAMINE is a quiet byte-at-a-time memory walk: it does NOT print the
    // register line, so walking a page does not bury each byte under a register dump.
    CHECK(exNext.str().find("PC=") == std::string::npos,
          "bare EXAMINE (NEXT) stays a single byte line -- no register line");

    // There is no longer an EXAMINE that leaves the PC alone. `EX <addr> RAW mem0` was
    // one -- it ran no bus cycle, so the CPU never saw an address -- and it went with
    // RAW (DESIGN.md 10.2). Every EXAMINE is the panel switch now, and the panel has
    // exactly one counter.

    // -----------------------------------------------------------------------
    // A HALTED PROCESSOR (#770). It fetches nothing, so on a real panel RUN, EXAMINE,
    // EXAMINE NEXT, DEPOSIT and DEPOSIT NEXT all do nothing until RESET. The registers
    // and flags are unaffected (Intel). The same rule holds for all three processors.
    // -----------------------------------------------------------------------
    SECTION("a halted processor: RUN, STEP, EXAMINE and DEPOSIT refuse until RESET");
    for (const char* isa : {"8080", "8085", "z80"}) {
        IrqLine irq;  // first, so it outlives the machine whose bus holds it
        irq.id = "irq0";
        Machine mh;
        Monitor monH(mh);
        std::ostringstream sh;
        monH.exec(std::string("BOARDS ADD ") + isa + " cpu0", sh);
        monH.exec("BOARDS ADD memory mem0", sh);
        monH.exec("SET mem0 fill=zero", sh);
        monH.exec("REGION ADD mem0 type=ram at=0 size=64K", sh);
        monH.exec("BOARDS ADD fp fp0", sh);
        monH.exec("POWER ON", sh);
        CpuCore* ch = mh.cpu();
        auto* fp = dynamic_cast<FrontPanelBoard*>(mh.find("fp0"));
        const std::string who = std::string(" (") + isa + ")";
        std::string       msg;  // CHECK takes a C string; this keeps one alive per check
        auto W = [&](const std::string& text) { return (msg = text + who).c_str(); };

        std::ostringstream ran;
        monH.exec("DEPOSIT 100 76", ran);  // HLT
        monH.exec("RUN 100", ran);
        CHECK(ch->halted() && ch->pc() == 0x0101, W("set up: halted after the HLT at 0100"));
        CHECK(ran.str().find("RESET ends the halt") != std::string::npos,
              W("the stop line says RESET ends the halt"));
        const bool floats = std::string(isa) != "z80";
        CHECK(fp && fp->haltLamp(), W("HLTA is lit"));
        CHECK(fp && (fp->addressLamps() == 0xFFFF && fp->dataLamps() == 0xFF) == floats,
              W(floats ? "the ADDRESS and DATA lamps read the floating bus: FFFF and FF"
                       : "a halted Z80 does not float its buses, so the lamps are not FFFF/FF"));

        std::vector<uint32_t> before;
        ch->captureRegs(before);
        const uint8_t at200 = mh.bus.peek(0x200);
        for (const char* cmd : {"RUN", "RUN 200", "EXAMINE 200", "EXAMINE", "STEP", "NEXT",
                                "DEPOSIT 200 C3", "DEPOSIT C3", "DEPOSIT NEXT C3"}) {
            std::ostringstream o;
            monH.exec(cmd, o);
            CHECK(o.str().find("processor halted at PC=0101 -- RESET ends the halt.") !=
                      std::string::npos,
                  W(std::string(cmd) + " on a halted processor refuses and says RESET"));
            std::vector<uint32_t> now;
            ch->captureRegs(now);
            CHECK(now == before, W(std::string(cmd) + " leaves every register as it was"));
        }
        CHECK(mh.bus.peek(0x200) == at200 && mh.bus.peek(0x101) == 0x00,
              W("and no DEPOSIT wrote anything"));
        CHECK(fp && fp->haltLamp(), W("HLTA stays lit through all of them"));

        std::ostringstream rs;
        monH.exec("RESET", rs);
        CHECK(!ch->halted() && ch->pc() == 0x0000, W("RESET ends the halt: PC=0000"));
        CHECK(fp && !fp->haltLamp() && !(fp->addressLamps() == 0xFFFF && fp->dataLamps() == 0xFF),
              W("and HLTA goes out, and the lamps stop reading the floating bus"));
        std::ostringstream ex;
        monH.exec("EXAMINE 200", ex);
        CHECK(ch->pc() == 0x0200, W("after RESET, EXAMINE loads the PC again"));

        // A HALT AN INTERRUPT CAN STILL END is waiting, not finished: STEP lets the time
        // pass that the interrupt needs, and the interrupt ends the halt. Only the
        // commands that move the PC or write refuse it.
        std::ostringstream w;
        monH.exec("DEPOSIT 300 FB 76", w);  // EI ; HLT
        monH.exec("RUN 300", w);
        CHECK(ch->halted() && ch->interruptsEnabled(), W("set up: EI ; HLT, halted"));
        mh.bus.attach(&irq);
        irq.raise(true);
        std::ostringstream ra;
        monH.exec("RUN 200", ra);
        CHECK(ra.str().find("processor halted") != std::string::npos && ch->pc() == 0x0302,
              W("RUN <addr> still refuses a halt that is waiting on an interrupt"));
        std::ostringstream stp;
        monH.exec("STEP", stp);
        CHECK(stp.str().find("processor halted") == std::string::npos && !ch->halted(),
              W("STEP does not refuse it, and the interrupt ends the halt"));
        irq.raise(false);
    }

    // THE 8085's TRAP IS NON-MASKABLE: a pending TRAP ends a halt with interrupts off, so
    // that halt is not final. "Interrupts are off" alone is not the test (haltCanEnd).
    {
        Machine m5;
        Monitor mon5(m5);
        std::ostringstream s5;
        mon5.exec("BOARDS ADD 8085 cpu0", s5);
        mon5.exec("BOARDS ADD memory mem0", s5);
        mon5.exec("SET mem0 fill=zero", s5);
        mon5.exec("REGION ADD mem0 type=ram at=0 size=64K", s5);
        mon5.exec("POWER ON", s5);
        mon5.exec("DEPOSIT 100 F3 76", s5);  // DI ; HLT
        mon5.exec("RUN 100", s5);
        CHECK(m5.cpu()->halted() && m5.debug.haltIsFinal(), "8085: DI ; HLT is final");
        mon5.exec("SET REG TRAP=1", s5);
        CHECK(!m5.debug.haltIsFinal(), "8085: a pending TRAP ends it, whatever INTE says");
        std::ostringstream stp;
        mon5.exec("STEP", stp);
        CHECK(!m5.cpu()->halted() && m5.cpu()->pc() == 0x0024,
              "and STEP takes the TRAP to 0024");
    }

    // -----------------------------------------------------------------------
    // DEPOSIT, AS THE PANEL DOES IT (#772). The PC is the panel's address.
    // -----------------------------------------------------------------------
    SECTION("DEPOSIT <addr>, DEPOSIT NEXT and DEPOSIT <byte> move the PC as the panel does");
    {
        Machine md;
        Monitor monD(md);
        std::ostringstream sd;
        monD.exec("BOARDS ADD 8080 cpu0", sd);
        monD.exec("BOARDS ADD memory mem0", sd);
        monD.exec("SET mem0 fill=zero", sd);
        monD.exec("REGION ADD mem0 type=ram at=0 size=64K", sd);
        monD.exec("POWER ON", sd);
        CpuCore* cd = md.cpu();

        monD.exec("DEPOSIT 200 11 22 33", sd);
        CHECK(md.bus.peek(0x200) == 0x11 && md.bus.peek(0x201) == 0x22 &&
                  md.bus.peek(0x202) == 0x33,
              "DEPOSIT <addr> b0 b1 b2 writes them in order");
        CHECK(cd->pc() == 0x0202, "and the PC ends on the last byte written");

        monD.exec("DEPOSIT NEXT 44 55", sd);
        CHECK(md.bus.peek(0x203) == 0x44 && md.bus.peek(0x204) == 0x55 && cd->pc() == 0x0204,
              "DEPOSIT NEXT steps the PC, then writes, per byte");

        monD.exec("DEPOSIT 66", sd);
        CHECK(md.bus.peek(0x204) == 0x66 && cd->pc() == 0x0204,
              "DEPOSIT <byte> writes at the PC and leaves it there");

        std::ostringstream big;
        monD.exec("DEPOSIT 300", big);
        CHECK(big.str().find("byte is 8 bits") != std::string::npos && cd->pc() == 0x0204 &&
                  md.bus.peek(0x204) == 0x66,
              "DEPOSIT 300 (an address with its byte forgotten) is an error, and writes nothing");

        std::ostringstream bad;
        monD.exec("DEPOSIT 400 01 02 1FF", bad);
        CHECK(bad.str().find("byte is 8 bits") != std::string::npos && md.bus.peek(0x400) == 0 &&
                  cd->pc() == 0x0204,
              "a bad byte anywhere in the list writes none of them");

        std::ostringstream nn;
        monD.exec("DEPOSIT NEXT", nn);
        CHECK(nn.str().find("usage: DEPOSIT NEXT") != std::string::npos,
              "DEPOSIT NEXT needs a byte");
    }

    // -----------------------------------------------------------------------
    // NEXT -- STEP that runs OVER a CALL/RST instead of into it. It is a temporary
    // breakpoint at the return address plus a RUN, so a subroutine reads as one step.
    // -----------------------------------------------------------------------
    SECTION("NEXT -- a CALL/RST runs to its return; anything else is a single step");

    Machine mn;
    Monitor monN(mn);
    std::ostringstream sn;
    monN.exec("BOARDS ADD 8080 cpu0", sn);
    monN.exec("BOARDS ADD memory mem0", sn);
    monN.exec("SET mem0 fill=zero", sn);
    monN.exec("REGION ADD mem0 type=ram at=0 size=64K", sn);
    monN.exec("POWER ON", sn);
    CpuCore* cn = mn.cpu();

    // 0200: LXI SP,0400   give the CALL a real stack (top of RAM is not present)
    // 0203: CALL 0209     the instruction under test
    // 0206: HLT           where a completed step-over must land (the return address)
    // 0209: INR A / RET   the callee: proves it ran AND returned
    monN.exec("DEPOSIT 0200 31 00 04 CD 09 02 76 00 00 3C C9", sn);
    monN.exec("EX 0200", sn);
    monN.exec("STEP", sn);  // execute the LXI SP, leaving the PC on the CALL
    CHECK(cn->pc() == 0x0203, "set up: the PC is sitting on the CALL");

    {
        std::ostringstream out;
        monN.exec("NEXT", out);
        CHECK(cn->pc() == 0x0206,
              "NEXT over a CALL stops at the RETURN address -- the callee ran and came back");
        // A completion is SILENT: no breakpoint line, no instruction tally. Just the
        // register line NEXT prints itself, exactly as STEP would.
        CHECK(out.str().find("breakpoint") == std::string::npos,
              "a clean step-over says nothing about breakpoints");
        CHECK(out.str().find("instructions,") == std::string::npos,
              "and prints no run tally -- it is one logical step");
    }

    // RST is a one-byte call to a fixed vector -- step over it the same way. RST 1
    // (CF) calls 0008; put a RET there, and NEXT must land on the byte after the RST.
    monN.exec("DEPOSIT 0008 C9", sn);           // RET at the RST 1 vector
    monN.exec("DEPOSIT 0300 31 00 04 CF 76", sn);  // LXI SP,0400 ; RST 1 ; HLT
    monN.exec("EX 0300", sn);
    monN.exec("STEP", sn);                      // execute the LXI SP
    CHECK(cn->pc() == 0x0303, "set up: the PC is sitting on the RST");
    monN.exec("NEXT", sn);
    CHECK(cn->pc() == 0x0304, "NEXT over an RST stops one byte on -- RST is a 1-byte call");

    // Not a call: NEXT is just a single step. 3C = INR A at 0500.
    monN.exec("DEPOSIT 0500 3C 76", sn);
    monN.exec("EX 0500", sn);
    monN.exec("NEXT", sn);
    CHECK(cn->pc() == 0x0501, "NEXT on a non-call advances exactly one instruction, like STEP");

    // NEXT decides from the byte at the PC, and that byte can be in a boot PROM. The Tarbell
    // PROM starts with IN FC, which is not a call (#1093: NEXT saw FF there, an RST 7, and ran).
    {
        Machine            mp;
        Monitor            monP(mp);
        std::ostringstream sp;
        monP.exec("BOARDS ADD 8080 cpu0", sp);
        monP.exec("BOARDS ADD memory mem0", sp);
        monP.exec("SET mem0 fill=zero", sp);
        monP.exec("SET mem0 honors_phantom=read", sp);
        monP.exec("REGION ADD mem0 type=ram at=0 size=64K", sp);
        monP.exec("BOARDS ADD tarbell fdc0", sp);
        monP.exec("POWER ON", sp);
        monP.exec("EX 0", sp);
        monP.exec("NEXT", sp);
        CHECK(mp.cpu()->pc() == 0x0002, "NEXT on the IN FC of the Tarbell PROM is a single step");
    }

    // A REAL breakpoint inside the callee still wins -- NEXT's temp target does not
    // hide it, and the stop is reported as the breakpoint it is.
    monN.exec("EX 0200", sn);
    monN.exec("STEP", sn);                      // back onto the CALL at 0203
    CHECK(cn->pc() == 0x0203, "set up: on the CALL again");
    monN.exec("BREAK 0209", sn);                // a breakpoint in the callee
    {
        std::ostringstream out;
        monN.exec("NEXT", out);
        CHECK(cn->pc() == 0x0209,
              "a breakpoint inside the callee stops NEXT there, not at the return");
        CHECK(out.str().find("breakpoint") != std::string::npos,
              "and it is reported as the breakpoint it is, not swallowed");
    }
    monN.exec("NOBREAK", sn);

    // -----------------------------------------------------------------------
    // TRACEPOINTS -- BREAK <addr> [IF <expr>] TRACE ON|OFF.
    //
    // THE PARSE IS THE RISK. IF takes the WHOLE REST OF THE LINE as its
    // expression, so a trailing TRACE ON must be stripped before the expression
    // parser ever sees it -- otherwise it is handed `HL==8000 TRACE ON` and the
    // combination the feature was asked for is the one that cannot be typed.
    // -----------------------------------------------------------------------
    SECTION("BREAK ... TRACE ON|OFF -- a tracepoint, and IF still composes");

    monN.exec("NOBREAK", sn);
    {
        std::ostringstream out;
        monN.exec("BREAK 0400 TRACE ON", out);
        CHECK(out.str().find("trace on") != std::string::npos, "a plain tracepoint sets");
        CHECK(mn.debug.breakpoints().back().action == BreakAction::TraceOn, "with the action on it");
    }
    {
        std::ostringstream out;
        monN.exec("BREAK MEM W 2000 TRACE OFF", out);
        CHECK(mn.debug.breakpoints().back().action == BreakAction::TraceOff,
              "TRACE OFF on a CYCLE breakpoint is allowed -- a plain tracepoint reads no registers");
        CHECK(mn.debug.breakpoints().back().kind == BreakKind::MemWrite, "and the kind survives it");
    }
    {
        // The one that would break if TRACE were stripped after IF instead of before.
        std::ostringstream out;
        monN.exec("BREAK 0500 IF HL==8000 TRACE ON", out);
        const Breakpoint& b = mn.debug.breakpoints().back();
        CHECK(b.action == BreakAction::TraceOn, "IF and TRACE compose: the action is read");
        CHECK(b.cond != nullptr, "and the condition parsed");
        CHECK(b.cond->text().find("TRACE") == std::string::npos,
              "the expression does NOT swallow the TRACE ON tokens");
        CHECK(out.str().find("bad condition") == std::string::npos, "so it is not a parse error");
    }
    {
        // A bare BREAK is still a stop, and says nothing about tracing.
        std::ostringstream out;
        monN.exec("BREAK 0600", out);
        CHECK(mn.debug.breakpoints().back().action == BreakAction::Stop, "the default is still Stop");
        CHECK(out.str().find("trace") == std::string::npos, "and it does not mention tracing");
    }
    {
        // TRACE ON without an address is not a tracepoint on nothing -- it is a usage
        // error. `end` collapsing onto argi is what catches it.
        std::ostringstream out;
        monN.exec("BREAK TRACE ON", out);
        CHECK(out.str().find("usage") != std::string::npos, "BREAK TRACE ON alone is a usage error");
    }
    monN.exec("NOBREAK", sn);

    SECTION("BREAK MEM/IO ... IF|LOADS -- conditions on a cycle breakpoint");

    // IF is no longer refused on a cycle kind: it is judged at the instruction boundary
    // (core/debug.h CondWhen), so a MEM/IO breakpoint may carry one. It records a Before
    // condition -- the pre-instruction state, the inputs.
    {
        std::ostringstream out;
        monN.exec("BREAK IO R 10 IF B==5", out);
        const Breakpoint& b = mn.debug.breakpoints().back();
        CHECK(b.kind == BreakKind::IoRead && b.cond != nullptr, "IF is accepted on BREAK IO");
        CHECK(b.condWhen == CondWhen::Before, "and it is a Before condition -- the instruction's inputs");
        CHECK(out.str().find("io r   10 if B==5") != std::string::npos, "described as an IF");
    }
    // LOADS is the After condition, and only on an IO READ -- where an IN loads a register.
    {
        std::ostringstream out;
        monN.exec("BREAK IO R 10 LOADS A>7F", out);
        const Breakpoint& b = mn.debug.breakpoints().back();
        CHECK(b.condWhen == CondWhen::After, "LOADS records an After condition -- judged post-read");
        CHECK(out.str().find("io r   10 loads A>7F") != std::string::npos, "described as LOADS, not IF");
    }
    // LOADS on anything but an IO read has no value to test, and is refused with a reason.
    {
        std::ostringstream out;
        size_t before = mn.debug.breakpoints().size();
        monN.exec("BREAK IO W 10 LOADS A==0", out);
        CHECK(out.str().find("LOADS applies to BREAK IO R") != std::string::npos,
              "LOADS on an IO WRITE is refused -- a write loads nothing");
        CHECK(mn.debug.breakpoints().size() == before, "and no breakpoint was added");
    }
    monN.exec("NOBREAK", sn);

    // -----------------------------------------------------------------------
    // Breakpoint IDs restart at 1 once the set goes empty -- via NOBREAK
    // (clear all) OR removing the last one -- so the numbers do not march off
    // to the hundreds across a session of add/clear cycles.
    // -----------------------------------------------------------------------
    SECTION("NOBREAK resets the id counter when the set becomes empty");

    monN.exec("NOBREAK", sn);
    {
        monN.exec("BREAK 0100", sn);
        monN.exec("BREAK 0200", sn);
        CHECK(mn.debug.breakpoints().back().id == 2, "the second breakpoint is id 2");
        monN.exec("NOBREAK", sn);              // clears all -> counter rewinds
        std::ostringstream out;
        monN.exec("BREAK 0300", out);
        CHECK(mn.debug.breakpoints().back().id == 1,
              "after NOBREAK cleared everything, the next breakpoint is id 1 again");
    }
    {
        // Removing breakpoints one at a time: the reset fires only on the last one.
        monN.exec("NOBREAK", sn);
        monN.exec("BREAK 0100", sn);
        monN.exec("BREAK 0200", sn);
        int id1 = mn.debug.breakpoints().front().id;
        int id2 = mn.debug.breakpoints().back().id;
        monN.exec("NOBREAK " + std::to_string(id2), sn);   // set not yet empty
        monN.exec("BREAK 0300", sn);
        CHECK(mn.debug.breakpoints().back().id > id1,
              "with one breakpoint still live, the counter does NOT rewind");
        monN.exec("NOBREAK", sn);                          // now empty -> rewind
        std::ostringstream out;
        monN.exec("BREAK 0400", out);
        CHECK(mn.debug.breakpoints().back().id == 1, "emptied by NOBREAK, ids restart at 1");
    }
    monN.exec("NOBREAK", sn);

    // -----------------------------------------------------------------------
    // BOARDS names the RAM and the ROM apart, and says WHICH ROM.
    //
    // The old listing printed `mem:0000-DFFF,FF00-FFFF` -- two ranges squashed
    // into one comma list, with no way to tell which was the ROM or what was in
    // it. Both facts were in the MapEntry all along and were being dropped.
    // -----------------------------------------------------------------------
    SECTION("BOARDS -- RAM and ROM are named apart, and the ROM says which chip");

    Machine m3;
    Monitor mon3(m3);
    std::ostringstream s3;
    mon3.exec("BOARDS ADD memory mem0", s3);
    mon3.exec("REGION ADD mem0 type=ram at=0 size=56K", s3);
    mon3.exec("REGION ADD mem0 type=rom at=FF00 mount=builtin:dbl", s3);
    mon3.exec("REGION ADD mem0 type=rom at=F800", s3);  // a socket with no chip in it

    std::ostringstream bl;
    mon3.exec("BOARDS", bl);
    std::string L = bl.str();
    CHECK(L.find("UNITS") != std::string::npos && L.find("MEMORY") != std::string::npos,
          "BOARDS has a header");
    CHECK(L.find("0000-DFFF  ram  56K") != std::string::npos, "the RAM says it is RAM, and how big");
    CHECK(L.find("FF00-FFFF  rom  dbl") != std::string::npos,
          "the ROM says it is ROM, and WHICH ROM is in it");
    CHECK(L.find("2 rom: rom0, rom1(empty)") != std::string::npos,
          "the units are counted and named, and the empty socket says so");

    // AN EMPTY SOCKET DECODES NOTHING, so it is not in the memory column at all --
    // those pages float, exactly as they do on the bench.
    CHECK(L.find("F800") == std::string::npos, "an empty socket is not in the memory map");

    // Both spellings run, because BOARD is a prefix of BOARDS.
    std::ostringstream bs;
    mon3.exec("BOARD", bs);
    CHECK(bs.str() == L, "BOARD and BOARDS are the same command");

    // UNMOUNT PULLS THE CHIP; IT DOES NOT UNSOLDER THE SOCKET. Erasing the region
    // would renumber the sockets behind it -- pull rom0 and the chip sitting in
    // rom1 silently BECOMES rom0, so MOUNTing rom0 back would put it in the wrong
    // socket. The socket stays, empty, and keeps its name.
    std::ostringstream um;
    mon3.exec("UNMOUNT mem0:rom0", um);
    CHECK(um.str().find("the socket is now EMPTY -- those pages float to FF") != std::string::npos,
          "a ROM socket's UNMOUNT says its pages float");
    std::ostringstream b2;
    mon3.exec("BOARDS", b2);
    CHECK(b2.str().find("rom0(empty)") != std::string::npos, "the socket survives its chip");
    CHECK(b2.str().find("FF00") == std::string::npos,
          "and stops decoding: the pages it held now float");

    std::ostringstream rm;
    mon3.exec("MOUNT mem0:rom0 builtin:dbl", rm);
    std::ostringstream b3;
    mon3.exec("BOARDS", b3);
    CHECK(b3.str().find("FF00-FFFF  rom  dbl") != std::string::npos,
          "and the chip goes back into the SAME socket it came out of");

    // -----------------------------------------------------------------------
    SECTION("REGION ADD, SHOW <board> and SHOW MOUNTS print a long ROM path whole (#905)");
    {
        // Each line was formatted into a fixed buffer, so a long mount path was cut off with
        // nothing to show it. The path here is long only as WRITTEN: the machine has a
        // directory, as one loaded from a file does, so a typed path is resolved against it
        // and normalized, and what the board opens is short. That keeps the test off the
        // host's own path length limit.
        const auto dir = std::filesystem::temp_directory_path() / "altairsim-905";
        std::filesystem::create_directories(dir);
        {
            std::ofstream f(dir / "rom.bin", std::ios::binary);
            f << std::string(256, '\xFF');
        }
        std::string longPath;
        while (longPath.size() < 600) longPath += "./";  // past every buffer: 128, 256, 512
        longPath += "rom.bin";

        Machine ml;
        Monitor monL(ml);
        std::ostringstream sl;
        ml.dir = dir.generic_string();
        monL.exec("BOARDS ADD memory mem0", sl);
        std::ostringstream ra;
        monL.exec("REGION ADD mem0 type=rom at=F000 mount=" + longPath, ra);
        CHECK(ra.str() == "mem0:0: rom  F000-F0FF  " + longPath + "\n",
              "the REGION ADD reply holds the whole path");
        std::ostringstream sb;
        monL.exec("SHOW mem0", sb);
        CHECK(sb.str().find("0  rom  F000-F0FF  " + longPath + "\n") != std::string::npos,
              "SHOW <board> lists the region with the whole path");
        CHECK(sb.str().find(" " + longPath, sb.str().find("holds")) != std::string::npos,
              "SHOW <board> lists the unit with the whole path");
        std::ostringstream sm;
        monL.exec("SHOW MOUNTS", sm);
        CHECK(sm.str().find(" " + longPath) != std::string::npos,
              "SHOW MOUNTS holds the whole path");
        std::filesystem::remove_all(dir);
    }

    SECTION("SHOW tables size each column from its entries (#920)");
    {
        // A column was a fixed `%-16s` (or 7, 8, 14, 20), so a longer entry pushed the next
        // column along and its text read as part of this one. Each check finds a header
        // word's column, then asserts a row's text starts in that same column.
        auto splitLines = [](const std::string& text) {
            std::vector<std::string> v;
            std::istringstream       is(text);
            for (std::string l; std::getline(is, l);) v.push_back(l);
            return v;
        };
        // The line that starts with `lead` (after its indent), or "" if none does.
        auto row = [&](const std::string& text, const std::string& lead) {
            for (const auto& l : splitLines(text)) {
                size_t i = l.find_first_not_of(' ');
                if (i != std::string::npos && l.compare(i, lead.size(), lead) == 0) return l;
            }
            return std::string();
        };
        // The column where `word` starts in the header line that holds `header`.
        auto col = [&](const std::string& text, const std::string& header,
                       const std::string& word) {
            std::string h = row(text, header);
            return h.empty() ? std::string::npos : h.find(word);
        };
        // The column where the next field starts after the first field of `line`.
        auto field = [](const std::string& line, int n) {
            size_t i = line.find_first_not_of(' ');
            for (int k = 0; k < n && i != std::string::npos; ++k) {
                i = line.find(' ', i);
                if (i != std::string::npos) i = line.find_first_not_of(' ', i);
            }
            return i;
        };

        Machine mw;
        Monitor monW(mw);
        auto    show = [&](const std::string& cmd) {
            std::ostringstream os;
            monW.exec(cmd, os);
            return os.str();
        };

        // ---- SHOW <id>: the value column, wider than 16 and under the cap ----
        show("BOARDS ADD memory mem0");
        show("REGION ADD mem0 type=ram at=0000 size=4096");
        show("REGION ADD mem0 type=ram at=F000 size=256");
        std::string t = show("SHOW mem0");
        CHECK(row(t, "pages").find("0000-0FFF,F000-F0FF") != std::string::npos,
              "pages is 19 characters -- wider than the old column");
        const size_t legal = col(t, "property", "legal");
        CHECK(legal != std::string::npos && row(t, "pages").find("(show-only)") == legal,
              "pages: the legal column starts under 'legal'");
        CHECK(row(t, "phantom").find("none|read|all") == legal,
              "every other row's legal text is in the same column");
        CHECK(t.find("  property         value               legal\n"
                     "  ---------------- ------------------- -------------\n") != std::string::npos,
              "a line of dashes under the header, one run per column, each as wide as it");

        // ---- SHOW <id>: the name column, wider than 16 ----
        show("BOARDS ADD disk1a dsk0");
        t = show("SHOW dsk0");
        CHECK(field(row(t, "mini_motor_control"), 1) == col(t, "property", "value"),
              "mini_motor_control (18): its value starts under 'value'");
        CHECK(field(row(t, "port"), 1) == col(t, "property", "value"),
              "and so does every short name's value");
        CHECK(field(row(t, "port"), 2) == col(t, "property", "legal"), "and the legal column");

        // ---- SHOW BOARD <type>'s sub-unit schema: the key column ----
        CHECK(field(row(t, "writeprotect"), 1) == col(t, "key", "type"),
              "an alias's text starts under 'type'");

        // ---- SHOW <id>: units, and a unit name longer than 7 ----
        show("BOARDS ADD vgfwii fw0 base=E000");
        t = show("SHOW fw0");
        const std::string kb = row(t, "keyboard");
        CHECK(!kb.empty() && field(kb, 1) == col(t, "unit", "kind"),
              "unit 'keyboard' (8): its kind starts under 'kind'");
        CHECK(field(kb, 2) == col(t, "unit", "holds"), "and what it holds under 'holds'");

        // ---- SHOW <id>: a value over the cap puts its legal text on the next line ----
        namespace fs        = std::filesystem;
        const fs::path root = fs::temp_directory_path() /
                              "altairsim-920-a-folder-whose-name-is-longer-than-the-cap";
        fs::create_directories(root);
        show("BOARDS ADD hostbridge hb0");
        show("SET hb0 hostdir=" + root.generic_string());
        t                  = show("SHOW hb0");
        const std::string r = row(t, "hostdir_root");
        CHECK(r.find("(show-only)") == std::string::npos,
              "a long hostdir_root has nothing after it on its line");
        const auto ls = splitLines(t);
        auto       it = std::find(ls.begin(), ls.end(), r);
        CHECK(it != ls.end() && it + 1 != ls.end() &&
                  *(it + 1) == std::string(col(t, "property", "legal"), ' ') + "(show-only)",
              "its legal text is on the next line, under 'legal'");
        CHECK(field(row(t, "readonly"), 2) == col(t, "property", "legal"),
              "and the rows below still line up");

        // ---- SHOW <id>: a value of any length prints whole ----
        std::string longDir = root.generic_string();
        while (longDir.size() < 300) longDir += "/.";
        show("SET hb0 hostdir=" + longDir);
        CHECK(show("SHOW hb0").find("  hostdir          " + longDir + "\n") != std::string::npos,
              "a 300-character value is not cut off");
        fs::remove_all(root);

        // ---- SHOW BUS MAP and IO: a board id longer than 8 ----
        show("BOARDS ADD memory memorylongname0");
        show("REGION ADD memorylongname0 type=ram at=8000 size=256");
        t = show("SHOW BUS MAP");
        CHECK(field(row(t, "8000-80FF"), 2) == field(row(t, "F000-F0FF"), 2),
              "SHOW BUS MAP: 'ram' after a long id is in the same column as after a short one");
        show("BOARDS ADD 2sio serialboard1");
        t = show("SHOW BUS IO");
        CHECK(field(row(t, "10-11"), 2) == field(row(t, "B0"), 2),
              "SHOW BUS IO: IN/-- after a long id is in the same column as after a short one");

        // ---- SHOW BUS IRQ: two boards strapped to one line ----
        show("SET serialboard1:a interrupt=vi3");
        show("SET serialboard1:b interrupt=vi3");
        t = show("SHOW BUS IRQ");
        const size_t now = col(t, "LINE", "NOW");
        CHECK(row(t, "VI3").find("serialboard1:a,serialboard1:b") != std::string::npos,
              "VI3 lists both straps");
        CHECK(now != std::string::npos && row(t, "VI3").rfind("--") == now &&
                  row(t, "VI0").rfind("--") == now,
              "the NOW column lines up under 'NOW' on every line");

        // ---- SHOW SYMBOLS: a source file name longer than 14 ----
        const fs::path symDir = fs::temp_directory_path() / "altairsim-920-sym";
        fs::create_directories(symDir);
        const std::string symA = (symDir / "a-long-file-name.SYM").generic_string();
        const std::string symB = (symDir / "B.SYM").generic_string();
        {
            std::ofstream f(symA, std::ios::binary);
            f << "0100 START\r\n\x1a";
        }
        {
            std::ofstream f(symB, std::ios::binary);
            f << "0200 OTHER\r\n\x1a";
        }
        show("SYMBOLS LOAD " + symA);
        show("SYMBOLS LOAD " + symB);
        t = show("SHOW SYMBOLS");
        // Each row ends in the EQU flag, after the source column: a short source is padded
        // to the long one's width, so both rows end in the same column.
        CHECK(!row(t, "START").empty() && row(t, "START").size() == row(t, "OTHER").size(),
              "a short source is padded to the long one's width");
        fs::remove_all(symDir);
    }

    // -----------------------------------------------------------------------
    SECTION("BOARDS -- UNITS and MEMORY wrap at 32, only between items, and never cut");
    {
        // A chip name with no break point in it, longer than the 32 the columns wrap at.
        const std::string chip = "a-rom-image-name-with-no-break-point-at-all.bin";
        const auto romPath = std::filesystem::temp_directory_path() / chip;
        {
            std::ofstream f(romPath, std::ios::binary);
            f << std::string(256, '\xFF');
        }

        Machine mw;
        Monitor monW(mw);
        std::ostringstream sw;
        monW.exec("BOARDS ADD dcdd dsk0", sw);
        monW.exec("BOARDS ADD vgmdc mdc0", sw);
        monW.exec("BOARDS ADD memory mem0", sw);
        monW.exec("REGION ADD mem0 type=ram at=0 size=48K", sw);
        monW.exec("REGION ADD mem0 type=rom at=EF00 mount=" + romPath.string(), sw);
        std::ostringstream bw;
        monW.exec("BOARDS", bw);
        std::filesystem::remove(romPath);

        std::vector<std::string> wrapped;
        {
            std::istringstream inW(bw.str());
            for (std::string l; std::getline(inW, l);) wrapped.push_back(l);
        }
        auto lineWith = [&](const std::string& s) -> std::string {
            for (const auto& l : wrapped)
                if (l.find(s) != std::string::npos) return l;
            return {};
        };
        // Where a column starts, from the header.
        const size_t unCol = lineWith("UNITS").find("UNITS");
        const size_t memCol = lineWith("MEMORY").find("MEMORY");

        const std::string dsk0Line = lineWith("4 disk: drive0(empty),");
        CHECK(dsk0Line.rfind("  dsk0", 0) == 0, "the first UNITS line is on the board's own row");
        CHECK(dsk0Line.find("drive2") == std::string::npos, "and the list wraps before drive2");
        const std::string dsk1Line = lineWith("drive1(empty), drive2(empty),");
        CHECK(dsk1Line.find_first_not_of(' ') == unCol + 2,
              "a UNITS continuation has no ID and is indented 2 under UNITS");
        CHECK(lineWith("drive3(empty)").find_first_not_of(' ') == unCol + 2,
              "and so is the last one");

        const std::string rw = lineWith("read/write  512 bytes");
        CHECK(rw.find("sector") == std::string::npos, "a long MEMORY note wraps");
        CHECK(lineWith("sector, status, data,").find_first_not_of(' ') == memCol + 11,
              "and a wrapped note sits under the column after the address range");
        CHECK(lineWith("command, repeated").find_first_not_of(' ') == memCol + 11,
              "at a comma, never inside a word");

        CHECK(lineWith("EF00-EFFF  rom").find(chip) == std::string::npos,
              "a piece too long for the address line goes on a line of its own");
        const std::string chipLine = lineWith(chip);
        CHECK(chipLine.find_first_not_of(' ') == memCol + 11 && chipLine.size() > memCol + 32,
              "where it is printed whole, past the wrap -- never cut");

        CHECK(memCol - unCol <= 32 + 2, "the UNITS column is no wider than the wrap");
        for (const auto& l : wrapped) {
            if (l.find(chip) != std::string::npos || l.rfind("  --", 0) == 0) continue;
            CHECK(l.size() <= memCol + 32, ("no other line passes the wrap: " + l).c_str());
        }
    }

    // -----------------------------------------------------------------------
    // Subcommand SELECTORS abbreviate by prefix, the way every command word does
    // (resolveKeyword). `BOARDS REM` was the report that started this; the rest ride
    // the same helper. This drives the real dispatcher, not the resolver in isolation.
    // -----------------------------------------------------------------------
    SECTION("cli: subcommand selectors abbreviate -- BOARDS REM, SHOW MOU, SET CON, ...");
    {
        Machine ma;
        Monitor monA(ma);
        std::ostringstream s;
        monA.exec("BOARDS ADD 8080 cpu0", s);
        monA.exec("BOARDS ADD memory mem0", s);

        auto ex = [&](const std::string& line) {
            std::ostringstream o;
            monA.exec(line.c_str(), o);
            return o.str();
        };

        // BOARDS REM reaches REMOVE -- the reported bug.
        CHECK(ex("BOARDS REM cpu0").find("cpu0: removed") != std::string::npos,
              "BOARDS REM removes, like BOARDS REMOVE");
        // ADD abbreviates too, and a bare BOARDS/BOARDS L both list.
        CHECK(ex("BOARDS A memory memZ").find("memZ: memory added") != std::string::npos,
              "BOARDS A adds");
        CHECK(ex("BOARDS L").find("memZ") != std::string::npos, "BOARDS L lists");
        // An unknown selector is untouched: still the usage line, not a misfire.
        CHECK(ex("BOARDS ZZ").find("REMOVE <id>") != std::string::npos,
              "an unknown selector still prints usage");

        // SHOW: keyword prefixes resolve; a non-keyword falls through to a board.
        // MOU reaches the MOUNTS table (here empty -- these boards have no sockets),
        // NOT a board lookup, which would answer "no board 'MOU'".
        CHECK(ex("SHOW MOU").find("no board") == std::string::npos &&
                  ex("SHOW MOU").find("mountable") != std::string::npos,
              "SHOW MOU shows the mount table (SHOW MOUNTS), not a board lookup");
        CHECK(ex("SHOW VER").find("altairsim") != std::string::npos, "SHOW VER is SHOW VERSION");
        // SER reaches the host port list. The ports themselves are this host's, so only the
        // frame of the answer is checked -- never a device name.
        CHECK(ex("SHOW SER").find("no board") == std::string::npos &&
                  ex("SHOW SER").find("host serial ports") != std::string::npos &&
                  ex("SHOW SER").find("still opens with serial:<path>") != std::string::npos,
              "SHOW SER shows the host serial ports (SHOW SERIAL), not a board lookup");
        // EXACT-over-prefix through the real command: MACHINE is the live machine,
        // MACHINES is the catalog -- and the spelled-out MACHINE must not collapse
        // into the catalog just because MACHINES is checked first.
        CHECK(ex("SHOW MACHINE").find("name      ") != std::string::npos,
              "SHOW MACHINE describes the live machine");
        CHECK(ex("SHOW MACHINES").find("DESCRIPTION") != std::string::npos,
              "SHOW MACHINES lists the catalog -- a different branch");
        // A non-keyword word is still a board lookup (the fall-through is intact).
        CHECK(ex("SHOW mem0").find("mem0") != std::string::npos,
              "SHOW mem0 still inspects the board -- no keyword prefixes it");

        // SET: the target-kind selector abbreviates; board targets untouched.
        CHECK(ex("SET CON base=octal").find("console: base=octal") != std::string::npos,
              "SET CON sets the console");
        // The console is a PROCESS-WIDE singleton -- put it back, or the next section's
        // SHOW BUS IRQ prints octal addresses and fails on hex.
        ex("SET CON base=hex");

        // SYMBOLS and CONFIG selectors.
        CHECK(ex("SYMBOLS CLE").find("symbols cleared") != std::string::npos,
              "SYMBOLS CLE clears");
        CHECK(ex("CONFIG SA " + (std::filesystem::temp_directory_path() / "abbr.toml").string())
                  .find("saved") != std::string::npos,
              "CONFIG SA saves");
    }

    // -----------------------------------------------------------------------
    // SHOW BOARD <type> lists a property's LEGAL VALUES under its help, the same
    // facts the generated ref/boards.md prints -- so an operator can read the choices
    // (e.g. a strap-serial built-in profile) straight off the type card, not just its prose.
    // propio carries these as board-level properties (a single-channel strap-serial card).
    // -----------------------------------------------------------------------
    SECTION("cli: SHOW BOARD lists a property's legal values under its help");
    {
        Machine mp;
        Monitor monP(mp);
        std::ostringstream o;
        monP.exec("SHOW BOARD propio", o);
        const std::string s = o.str();
        // The enum's choices, including every built-in profile name.
        // The enum header plus each built-in name -- the list can word-wrap across lines,
        // so assert the members individually rather than one contiguous string.
        CHECK(s.find("values: custom | sior1 | sior0 | tuart") != std::string::npos,
              "the profile enum lists custom plus each built-in as its legal values");
        CHECK(s.find("compupro-if2") != std::string::npos, "compupro-if2 is a listed profile");
        CHECK(s.find("compupro-ss1") != std::string::npos, "compupro-ss1 is a listed profile");
        // A bounded int prints its range in the property's own radix...
        CHECK(s.find("values: 0x0 .. 0xFF") != std::string::npos,
              "a port's range is shown in hex, the radix it is written in");
        // ...a bit field in decimal, and a bool as true | false -- the spelling of its
        // default and of CONFIG SAVE, not on | off.
        CHECK(s.find("values: 0 .. 7") != std::string::npos, "a bit field's range is 0 .. 7");
        CHECK(s.find("values: true | false") != std::string::npos, "a bool is true | false");
        CHECK(s.find("on | off") == std::string::npos, "a bool is not on | off");
        // A free-form endpoint string constrains nothing, so it gets NO values line:
        // `connect` is the last property, so nothing after it may advertise values.
        const size_t cAt = s.find("\n  connect ");
        CHECK(cAt != std::string::npos, "the connect property is listed");
        CHECK(s.find("values:", cAt) == std::string::npos,
              "a free-form string property advertises no values line of its own");
        // Every settable property shows the value it has when a machine file leaves it out,
        // in its own radix. The free-form string has no `values:` line but still has a default.
        CHECK(s.find("default: 0x") != std::string::npos, "a port's default is shown in hex");
        CHECK(s.find("default: ", cAt) != std::string::npos,
              "a property with no values line still shows its default");
    }

    // -----------------------------------------------------------------------
    // SHOW BOARDS is the catalog: ONE line per board type, alphabetical, its summary, inside the
    // monitor's 78 columns. The full description belongs to SHOW BOARD <type>. A summary
    // too long for the column would wrap the whole list back to pages -- this is the check
    // that stops the next board from doing that.
    // -----------------------------------------------------------------------
    SECTION("cli: SHOW BOARDS lists one line per board, A-Z; SHOW BOARD has the full text");
    {
        Machine mc;
        Monitor monC(mc);
        std::ostringstream o;
        monC.exec("SHOW BOARDS", o);
        std::vector<std::string> rows;
        {
            std::istringstream catalog(o.str());
            for (std::string l; std::getline(catalog, l);) rows.push_back(l);
        }
        // Alphabetical by type name, not registry (build) order.
        auto types = boardTypes();
        std::sort(types.begin(), types.end(),
                  [](const BoardType& x, const BoardType& y) { return x.name < y.name; });
        // TYPE header + rule, a row per type, a blank, the SHOW BOARD footer.
        CHECK(rows.size() == types.size() + 4, "one catalog row per board type");
        for (const auto& l : rows) {
            std::string why = "catalog line fits 78 columns: '" + l + "'";
            CHECK(l.size() <= 78, why.c_str());
        }
        for (size_t i = 0; i < types.size() && i + 2 < rows.size(); ++i) {
            const auto& t   = types[i];
            const auto& row = rows[i + 2];
            std::string why = "board '" + t.name + "' has a one-line summary on its row";
            CHECK(!t.summary.empty() && t.summary.find('\n') == std::string::npos &&
                      row.starts_with("  " + t.name + " ") && row.ends_with(t.summary),
                  why.c_str());
        }
        CHECK(o.str().find("two 6850 ACIAs, units 'a' and 'b'") == std::string::npos,
              "the full description is not in the catalog");

        std::ostringstream od;
        monC.exec("SHOW BOARD 2sio", od);
        CHECK(od.str().find("two 6850 ACIAs, units 'a' and 'b'") != std::string::npos,
              "SHOW BOARD <type> still prints the full description");
    }

    // -----------------------------------------------------------------------
    // SHOW BOARD <type> (the full view) shows the board's own properties, then -- if it
    // has units -- a footer NAMING them and pointing at the UNITS view for their settings.
    // The unit tables themselves live in `SHOW BOARD <type> UNITS`, not stacked here.
    // -----------------------------------------------------------------------
    SECTION("cli: SHOW BOARD names a board's units and points at the UNITS view");
    {
        Machine mu;
        Monitor monU(mu);
        std::ostringstream o;
        monU.exec("SHOW BOARD acr", o);
        const std::string s = o.str();
        // The footer names the unit and directs the reader to the UNITS view...
        CHECK(s.find("This board has units: tape") != std::string::npos,
              "the footer names the tape unit");
        CHECK(s.find("SHOW BOARD acr UNITS for their properties") != std::string::npos,
              "the footer points at the UNITS view");
        // ...but the unit's own property table is NOT stacked under the board here.
        CHECK(s.find("Unit 'tape'  (tape, MOUNT)") == std::string::npos,
              "the unit table is deferred to the UNITS view");
        CHECK(s.find("values: full | real") == std::string::npos,
              "the unit's rate choices are not in the full view");

        // A controller's [[board.drive]] schema is named in the footer too -- the disk you
        // may declare in a machine file, before any drive exists to SHOW.
        std::ostringstream od;
        Machine            md;
        Monitor            monD(md);
        monD.exec("SHOW BOARD tarbell", od);
        const std::string sd = od.str();
        CHECK(sd.find("This board has units: drive") != std::string::npos,
              "the footer names the drive sub-unit table");
        CHECK(sd.find("[[board.drive]]  (in a machine file)") == std::string::npos,
              "the drive schema itself is deferred to the UNITS view");
    }

    // -----------------------------------------------------------------------
    // SHOW BOARD <type> UNITS narrows to just the units: no board description, no
    // board-level property table, only the unit and sub-unit schemas -- with a full-width
    // rule setting each heading off so it does not get lost between two tables.
    // -----------------------------------------------------------------------
    SECTION("cli: SHOW BOARD <type> UNITS shows only the units");
    {
        Machine mu;
        Monitor monU(mu);
        std::ostringstream o;
        monU.exec("SHOW BOARD acr units", o);
        const std::string s = o.str();
        // The unit is present, with its motivating property...
        CHECK(s.find("Unit 'tape'  (tape, MOUNT)") != std::string::npos, "the tape unit is shown");
        CHECK(s.find("values: full | real") != std::string::npos, "rate's choices are shown");
        // ...but the board's OWN properties are not: `port` heads the board table only.
        CHECK(s.find("\n  port ") == std::string::npos,
              "the board's own properties are omitted in units view");
        // The unit heading sits on its own line.
        CHECK(s.find("\n  Unit 'tape'") != std::string::npos, "the unit heading is on its own line");

        // With two stacked entries (a serial unit AND a [[board.drive]] schema), two blank
        // lines set the second heading off from the table above it.
        std::ostringstream of;
        Machine            mf;
        Monitor            monF(mf);
        monF.exec("SHOW BOARD 16fdc units", of);
        CHECK(of.str().find("\n\n\n  [[board.drive]]") != std::string::npos,
              "two blank lines set a stacked heading off from the table above");

        // The PROPERTY/HELP header prints once, over the first unit, not per-unit -- so a
        // board with several units reads as one list. sol has five.
        std::ostringstream os;
        Machine            ms;
        Monitor            monS(ms);
        monS.exec("SHOW BOARD sol units", os);
        const std::string ss = os.str();
        CHECK(ss.find("PROPERTY") != std::string::npos, "the header is present");
        CHECK(ss.find("PROPERTY", ss.find("PROPERTY") + 1) == std::string::npos,
              "the header is printed only once, not per unit");
        // A serial unit's heading names its verb: CONNECT, not MOUNT.
        CHECK(ss.find(", CONNECT)") != std::string::npos,
              "a serial unit's heading names its verb");

        // A prefix of UNITS works -- `u` is the shortest -- first match wins.
        std::ostringstream ou;
        Monitor            monU2(mu);
        monU2.exec("SHOW BOARD acr u", ou);
        CHECK(ou.str().find("Unit 'tape'  (tape, MOUNT)") != std::string::npos,
              "a prefix of UNITS is accepted");

        // A board with no unit properties says so, plainly, rather than printing nothing.
        std::ostringstream oe;
        Machine            me;
        Monitor            monE(me);
        monE.exec("SHOW BOARD fp units", oe);
        CHECK(oe.str().find("has no unit properties") != std::string::npos,
              "an empty units view is explained");

        // An unknown trailing word is a usage error, not a silent full listing.
        std::ostringstream ob;
        Machine            mb;
        Monitor            monB(mb);
        monB.exec("SHOW BOARD acr wat", ob);
        CHECK(ob.str().find("SHOW BOARD <type> [units]") != std::string::npos,
              "a bogus option prints usage");
        CHECK(ob.str().find("unit 'tape'") == std::string::npos,
              "a bogus option does not fall through to a listing");
    }

    // -----------------------------------------------------------------------
    // #921: a sub-unit table's keys are labelled by WHERE they can be used, they are
    // printed by the type view and only pointed at by SHOW <id>, and HELP REGION lists
    // every key REGION ADD takes, from the same schema.
    // -----------------------------------------------------------------------
    SECTION("cli: sub-unit keys -- where they work, where they show, HELP REGION (#921)");
    {
        // REGION ADD fills [[board.region]], so the region heading names it...
        Machine            mr;
        Monitor            monR(mr);
        std::ostringstream orr;
        monR.exec("SHOW BOARD memory units", orr);
        CHECK(orr.str().find("[[board.region]]  (in a machine file, or REGION ADD)") !=
                  std::string::npos,
              "the region keys are labelled with REGION ADD too");

        // ...and no monitor command adds a drive, so the drive heading does not.
        Machine            md;
        Monitor            monD(md);
        std::ostringstream od;
        monD.exec("SHOW BOARD tarbell units", od);
        CHECK(od.str().find("[[board.drive]]  (in a machine file)\n") != std::string::npos,
              "the drive keys are labelled machine file only");
        CHECK(od.str().find("REGION ADD") == std::string::npos,
              "the drive heading does not name REGION ADD");

        // SHOW <id> points at the type view and prints no copy of the key table.
        Machine            mi;
        Monitor            monI(mi);
        std::ostringstream oi;
        monI.exec("BOARDS ADD memory m9", oi);
        monI.exec("REGION ADD m9 type=ram at=0 size=4K", oi);
        std::ostringstream os;
        monI.exec("SHOW m9", os);
        CHECK(os.str().find("[[board.region]] keys: SHOW BOARD memory UNITS") != std::string::npos,
              "SHOW <id> points at SHOW BOARD <type> UNITS");
        CHECK(os.str().find("relocate") == std::string::npos,
              "SHOW <id> no longer prints the key table");

        // HELP REGION lists every key in the schema -- relocate was the one it left out.
        Machine            mh;
        Monitor            monH(mh);
        std::ostringstream oh;
        monH.exec("HELP REGION", oh);
        const auto keys = MemoryBoard::regionKeys();
        CHECK(!keys.empty(), "the region schema has keys");
        for (const auto& k : keys)
            CHECK(oh.str().find("\n    " + k.name + " ") != std::string::npos ||
                      oh.str().find("\n    " + k.name + "\n") != std::string::npos,
                  ("HELP REGION lists the key '" + k.name + "'").c_str());
        CHECK(oh.str().find("{region-keys}") == std::string::npos, "the token is expanded");
    }

    // -----------------------------------------------------------------------
    // A SHOW subcommand that has consumed every argument it understands must REJECT a
    // trailing token, not silently drop it. The reported trap was `SHOW cpu regs`, which
    // ran as `SHOW cpu` and looked, to the operator, like it had answered -- when REGS is
    // a separate verb entirely. The rejection precedes any board lookup, so it fires on a
    // plain machine with no such board, and it covers the no-arg leaves and the ones that
    // take an argument of their own (past their ceiling) alike.
    // -----------------------------------------------------------------------
    // SHOW SERIAL's IN USE BY column reads a unit's endpoint as it describes itself. The
    // device has to be the whole name, at the start of the endpoint or of one half of a
    // mirror or tap -- a unit on /dev/ttyS10 does not hold /dev/ttyS1.
    SECTION("cli: SHOW SERIAL names the unit that holds a port");
    {
        const std::string d = "/dev/cu.usbserial-A6";
        CHECK(unitHoldsDevice("serial:" + d, d), "a plain serial: endpoint holds its device");
        CHECK(unitHoldsDevice("serial:" + d + "?baud=300", d), "options after ? do not hide it");
        CHECK(unitHoldsDevice("serial:" + d + "|log.txt", d), "a tap on the line does not hide it");
        CHECK(unitHoldsDevice("socket:2323|serial:" + d, d), "a serial mirror sink holds its device");
        CHECK(unitHoldsDevice("console|serial:" + d + "?ro", d), "a watch-only mirror sink too");
        CHECK(!unitHoldsDevice("serial:" + d + "7", d), "a longer device name is another port");
        CHECK(!unitHoldsDevice("serial:/dev/ttyS10", "/dev/ttyS1"), "ttyS10 is not ttyS1");
        CHECK(!unitHoldsDevice("console", d), "the console holds no port");
        CHECK(!unitHoldsDevice("null", d), "null holds no port");
        CHECK(!unitHoldsDevice("in:serial:" + d, d), "a file path that contains the text is not the port");
    }

    SECTION("cli: SHOW rejects a trailing token instead of dropping it");
    {
        Machine mx;
        Monitor monX(mx);

        auto rejects = [&](const std::string& cmd, const std::string& tok) {
            std::ostringstream o;
            monX.exec(cmd, o);
            CHECK(o.str().find("SHOW: unexpected '" + tok + "'") != std::string::npos,
                  (cmd + " reports the leftover token").c_str());
        };
        // The reported case: a board id takes no further word.
        rejects("SHOW cpu regs", "regs");
        // A no-arg subcommand.
        rejects("SHOW MOUNTS foo", "foo");
        rejects("SHOW SERIAL foo", "foo");
        // An arg-taking subcommand, one token past its ceiling.
        rejects("SHOW BUS MAP extra", "extra");
        rejects("SHOW BOARD acr units foo", "foo");
        rejects("SHOW MACHINE altair extra", "extra");

        // The valid forms are untouched -- none of them emits the rejection.
        for (const char* ok : {"SHOW MOUNTS", "SHOW BUS MAP", "SHOW BOARD acr units",
                               "SHOW MACHINES"}) {
            std::ostringstream o;
            monX.exec(ok, o);
            CHECK(o.str().find("SHOW: unexpected") == std::string::npos,
                  (std::string(ok) + " is accepted").c_str());
        }
    }

    // -----------------------------------------------------------------------
    // SET keeps the same contract as SHOW: once the target and its key=value are parsed,
    // a leftover token is an error, not a silent drop. Both grammars -- `key=value` and
    // the spaced `key value` -- and both the console/board and BUS/REG targets.
    // -----------------------------------------------------------------------
    SECTION("cli: SET rejects a trailing token instead of dropping it");
    {
        Machine            ms;
        Monitor            monS(ms);
        std::ostringstream setup;
        monS.exec("BOARDS ADD 8080 cpu0", setup);
        monS.exec("BOARDS ADD memory mem0", setup);

        auto rejects = [&](const std::string& cmd, const std::string& tok) {
            std::ostringstream o;
            monS.exec(cmd, o);
            CHECK(o.str().find("SET: unexpected '" + tok + "'") != std::string::npos,
                  (cmd + " reports the leftover token").c_str());
        };
        // key=value form: the value is in one token, so a third word is junk.
        rejects("SET mem0 fill=zero junk", "junk");
        rejects("SET CONSOLE base=hex junk", "junk");
        rejects("SET REG A=3F junk", "junk");
        rejects("SET BUS CONTENTION=WARN junk", "junk");
        // spaced `key value` form: the value is a[3], so a fourth word is junk.
        rejects("SET mem0 fill zero junk", "junk");
        rejects("SET REG A 3F junk", "junk");

        // Both accepted forms still go through untouched.
        for (const char* ok : {"SET mem0 fill=zero", "SET mem0 fill zero", "SET REG A=3F",
                               "SET BUS CONTENTION=WARN"}) {
            std::ostringstream o;
            monS.exec(ok, o);
            CHECK(o.str().find("SET: unexpected") == std::string::npos,
                  (std::string(ok) + " is accepted").c_str());
        }
    }

    // -----------------------------------------------------------------------
    // HELP <cmd> <sub>: extra words narrow the help to that sub-level. The text is
    // FILTERED from the command's own detail block (commands.cpp), never a second list,
    // so `HELP SHOW BOARD` shows the BOARD line(s) and drops the unrelated siblings. A
    // sub-topic that matches nothing falls back to the whole block, today's behaviour.
    // -----------------------------------------------------------------------
    SECTION("cli: HELP narrows to the sub-level you asked for");
    {
        Machine mh;
        Monitor monH(mh);

        // Baseline: bare HELP SHOW is the whole menu -- many siblings at once.
        std::ostringstream all;
        monH.exec("HELP SHOW", all);
        CHECK(all.str().find("SHOW BOARD") != std::string::npos, "HELP SHOW lists BOARD");
        CHECK(all.str().find("SHOW MOUNTS") != std::string::npos, "HELP SHOW lists MOUNTS");
        CHECK(all.str().find("SHOW PATHS") != std::string::npos, "HELP SHOW lists PATHS");
        CHECK(all.str().find("SHOW SERIAL") != std::string::npos, "HELP SHOW lists SERIAL");

        // HELP SHOW BOARD keeps only the board lines and drops the siblings.
        std::ostringstream bd;
        monH.exec("HELP SHOW BOARD", bd);
        CHECK(bd.str().find("SHOW BOARD") != std::string::npos,
              "HELP SHOW BOARD keeps the BOARD line");
        CHECK(bd.str().find("SHOW MOUNTS") == std::string::npos,
              "HELP SHOW BOARD drops the MOUNTS sibling");
        CHECK(bd.str().find("SHOW PATHS") == std::string::npos,
              "HELP SHOW BOARD drops the PATHS sibling");

        // A third word narrows further: HELP SHOW BUS IRQ is the IRQ line, not MAP.
        std::ostringstream irq;
        monH.exec("HELP SHOW BUS IRQ", irq);
        CHECK(irq.str().find("VI0") != std::string::npos, "HELP SHOW BUS IRQ keeps the IRQ line");
        CHECK(irq.str().find("who decodes what") == std::string::npos,
              "HELP SHOW BUS IRQ drops the MAP sibling");

        // A sub-topic that matches nothing falls back to the full block, not an error.
        std::ostringstream no;
        monH.exec("HELP SHOW nonsense", no);
        CHECK(no.str().find("SHOW MOUNTS") != std::string::npos,
              "an unmatched sub-topic falls back to the whole of SHOW");

        // Every keyword on SET's usage line has an example line of its own, so HELP SET
        // <keyword> narrows to it. With no such line HELP falls back to the whole of SET,
        // which said nothing about TERMINAL or CONSOLE (issue #740).
        for (const char* kw : {"CONSOLE", "DISPLAY", "TERMINAL", "MACHINE", "REG", "BUS"}) {
            std::ostringstream h;
            monH.exec(std::string("HELP SET ") + kw, h);
            CHECK(h.str().find(std::string("SET ") + kw + " ") != std::string::npos,
                  (std::string("HELP SET ") + kw + " keeps the " + kw + " line").c_str());
            CHECK(h.str().find("SET mem0") == std::string::npos,
                  (std::string("HELP SET ") + kw + " drops the board siblings").c_str());
        }

        // ONE COMMAND, ONE ANSWER (issue #745). SET CONSOLE is the primary spelling of
        // the console settings, so HELP SET CONSOLE is their whole help; CONSOLE is a
        // shortcut for it, says so, and prints the same text. HELP CONSOLE had the keys
        // and HELP SET CONSOLE one example line.
        {
            auto help = [&](const char* line) {
                std::ostringstream o;
                monH.exec(line, o);
                return o.str();
            };
            auto has = [](const std::string& s, const char* w) {
                return s.find(w) != std::string::npos;
            };
            const std::string setCon = help("HELP SET CONSOLE");
            CHECK(has(setCon, "SET CONSOLE <k>=<v>") && has(setCon, "strip7out") &&
                      has(setCon, "bsdel") && has(setCon, "STOP is the key"),
                  "HELP SET CONSOLE is the whole console help: every key, and STOP");
            CHECK(has(setCon, "SHOW DEBUG lists") && !has(setCon, "SET ... DEBUG"),
                  "and its DEBUG note leads to SHOW DEBUG, which exists");
            CHECK(help("help se cons") == setCon, "HELP SE CONS (abbreviated, lower case) is the same");

            const std::string con = help("HELP CONSOLE");
            CHECK(has(con, "A shortcut for SET CONSOLE.") && has(con, "CONSOLE [<k>=<v>...]"),
                  "HELP CONSOLE says it is a shortcut, and gives its own usage");
            const size_t      at   = setCon.find("The console is the window");
            const std::string body = at == std::string::npos ? setCon : setCon.substr(at);
            CHECK(at != std::string::npos && has(con, body.c_str()),
                  "and then prints the SET CONSOLE text, word for word");

            CHECK(has(help("HELP DISCONNECT"), "A shortcut for CONNECT <id>:<u> null"),
                  "HELP DISCONNECT says it is a shortcut for CONNECT ... null");

            // An explicit link, not a rule: SET MACHINE renames, MACHINE loads a built-in.
            CHECK(!has(help("HELP SET MACHINE"), "MACHINE <name> | MACHINE none"),
                  "HELP SET MACHINE does not print the MACHINE command's help");
            const std::string setDisp = help("HELP SET DISPLAY");
            CHECK(has(setDisp, "SET DISPLAY crt=on") && has(setDisp, "SHOW DISPLAY lists"),
                  "HELP SET DISPLAY still narrows, and points to SHOW DISPLAY");

            // And one code path: CONSOLE k=v is SET CONSOLE k=v.
            CHECK(help("CONSOLE upper=on") == help("SET CONSOLE upper=on"),
                  "CONSOLE k=v and SET CONSOLE k=v give the same reply");
            const std::string bad =
                (std::filesystem::temp_directory_path() / "no_such_dir_altairsim" / "d.log").string();
            CHECK(help(("CONSOLE DEBUG=" + bad).c_str()) ==
                      help(("SET CONSOLE DEBUG=" + bad).c_str()),
                  "a bad DEBUG= file fails the same way under both");
            help("SET CONSOLE upper=off");
        }

        // The same for SHOW DEBUG, which SHOW accepted and its help did not list.
        std::ostringstream dbg;
        monH.exec("HELP SHOW DEBUG", dbg);
        CHECK(dbg.str().find("SHOW DEBUG") != std::string::npos,
              "HELP SHOW DEBUG keeps the DEBUG line");
        CHECK(dbg.str().find("SHOW MOUNTS") == std::string::npos,
              "HELP SHOW DEBUG drops the MOUNTS sibling");
    }

    // -----------------------------------------------------------------------
    // SHOW PATHS: whether the machine is "built in" is a claim about ORIGIN -- whether a
    // file was loaded -- NOT about whether the machine file's dirname is empty. A file
    // NAMED IN THE CWD (`altairsim foo.toml` from foo.toml's own folder, which is how
    // every example README starts) has an empty dirname and is still a file; reading
    // empty-dir as built-in made SHOW PATHS lie precisely there. `fromFile` carries the
    // fact. There is one base directory row now (typed paths and a machine file's own
    // both resolve against it); the prose is what tells a built-in from a file.
    // -----------------------------------------------------------------------
    SECTION("cli: SHOW PATHS tells a cwd machine file from a built-in machine");
    {
        std::string err;
        const char* kText = "[machine]\nname = \"t\"\n";

        // Built-in: the source is a scheme, not a file. SHOW PATHS says so -- the base is
        // the launch directory, because a built-in has none of its own.
        Machine mbi;
        CHECK(loadTomlText(kText, "builtin:default", mbi, err), "a built-in source loads");
        CHECK(!mbi.fromFile, "a builtin: source is not a file");
        Monitor            monbi(mbi);
        std::ostringstream obi;
        monbi.exec("SHOW PATHS", obi);
        CHECK(obi.str().find("built in") != std::string::npos,
              "a built-in machine reports it is built in");
        CHECK(obi.str().find("loaded from") == std::string::npos,
              "...and does NOT claim a directory it was loaded from");

        // A file NAMED IN THE CWD -- a bare filename, empty dirname. It is NOT built in.
        Machine mcwd;
        CHECK(loadTomlText(kText, "trek80.toml", mcwd, err), "a cwd file source loads");
        CHECK(mcwd.fromFile, "a bare .toml source is a file");
        CHECK(mcwd.dir.empty(), "...with an empty dirname -- which is the whole trap");
        Monitor            moncwd(mcwd);
        std::ostringstream ocwd;
        moncwd.exec("SHOW PATHS", ocwd);
        CHECK(ocwd.str().find("built in") == std::string::npos,
              "a machine file in the cwd is NOT reported built in (the bug this fixes)");
        CHECK(ocwd.str().find("loaded from") != std::string::npos,
              "...it says the base is the directory the machine was loaded from");

        // A file named THROUGH a directory keeps behaving as before: its dir is shown.
        Machine msub;
        CHECK(loadTomlText(kText, "fixtures/sol20/trek80.toml", msub, err), "a subdir file loads");
        CHECK(msub.fromFile, "a path'd .toml is a file");
        CHECK(msub.dir == "fixtures/sol20", "its dirname is carried through");
        Monitor            monsub(msub);
        std::ostringstream osub;
        monsub.exec("SHOW PATHS", osub);
        CHECK(osub.str().find("built in") == std::string::npos,
              "a machine file in a subdir is not built in either");
        // SHOW PATHS renders the resolved absolute path with NATIVE separators, so on Windows
        // the row reads `...\fixtures\sol20`. Normalise to forward slashes before matching -- the
        // claim is that the directory is shown, not which slash the host spells it with.
        std::string osubNorm = osub.str();
        for (char& ch : osubNorm)
            if (ch == '\\') ch = '/';
        CHECK(osubNorm.find("fixtures/sol20") != std::string::npos,
              "...and its directory is shown, resolved absolute");
    }

    // -----------------------------------------------------------------------
    // A REFUSED `MOUNT ... CREATE` MUST NOT LEAVE ITS ZERO-BYTE FILE BEHIND.
    //
    // CREATE pre-creates the file so the board can open it; a controller with a
    // fixed geometry (hdsk) then refuses the 0-byte image. The file we made has to
    // go -- and ONLY the file we made: a file that was already there is the
    // operator's, and survives a failed mount. (monitor.cpp, the MOUNT handler.)
    // -----------------------------------------------------------------------
    SECTION("cli: a refused MOUNT ... CREATE leaves no zero-byte file behind");
    {
        // This test touches the real filesystem (CREATE writes a file, we check it is
        // gone), so it needs the real resolver -- not whatever MemoryMedia stub a board
        // test ran before us in the same process may have left behind. tests/main.cpp
        // installs openHostFile by default; make it explicit so ordering cannot break us.
        setMediaResolver(openHostFile);

        std::filesystem::path tmp =
            std::filesystem::temp_directory_path() / "altairsim-create-turd.dsk";
        std::error_code ec;
        std::filesystem::remove(tmp, ec);

        Machine            mHd;
        Monitor            monHd(mHd);
        std::ostringstream sinkHd;
        monHd.exec("BOARDS ADD hdsk h0", sinkHd);

        // hdsk has a fixed multi-megabyte geometry, so a 0-byte CREATE is refused -- and the
        // refusal names the MISTAKE (you cannot make a blank platter here), not the symptom
        // "0 bytes", which is just the size of the file CREATE made and we are deleting.
        std::ostringstream o;
        monHd.exec("MOUNT h0:drive0 \"" + tmp.string() + "\" CREATE", o);
        CHECK(o.str().find("cannot make a blank platter") != std::string::npos,
              "hdsk refuses the zero-byte image CREATE made, naming the mistake not the size");
        CHECK(!std::filesystem::exists(tmp, ec),
              "...and the zero-byte file it created is removed, not left as a turd");

        // BUT ONLY THE FILE WE MADE. Pre-place a file: CREATE sees it exists and
        // leaves it, the mount still fails on size, and the operator's file must
        // survive -- we unlink our own litter, never theirs.
        { std::ofstream(tmp) << "not a disk"; }
        std::ostringstream o2;
        monHd.exec("MOUNT h0:drive0 \"" + tmp.string() + "\" CREATE", o2);
        CHECK(std::filesystem::exists(tmp, ec),
              "a pre-existing file that fails to mount is the operator's -- NOT removed");
        std::filesystem::remove(tmp, ec);
    }

    // THE BOARD DECIDES WHAT NEEDS A `.geo`, NOT THE FILE NAME (#1007). Every `.img` was taken
    // for a flash card, so a floppy named `.img` would not mount and CREATE asked it for a
    // sector count.
    SECTION("cli: a floppy named .img mounts and is created with no .geo");
    {
        namespace fs = std::filesystem;
        setMediaResolver(openHostMedia);
        const fs::path dir = fs::temp_directory_path() / "altairsim_img_floppy_test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        {
            Machine mImg;
            Monitor monImg(mImg);
            auto    runImg = [&](const std::string& line) {
                std::ostringstream o;
                monImg.exec(line, o);
                return o.str();
            };
            auto mount = [&](const char* unit, const char* name, const char* rest) {
                return runImg(std::string("MOUNT ") + unit + " \"" + (dir / name).string() + "\"" + rest);
            };
            runImg("BOARDS ADD tarbell fd0");
            runImg("BOARDS ADD dcdd dsk0");
            runImg("BOARDS ADD dualsd sd0");

            { std::ofstream(dir / "eight.img", std::ios::binary) << std::string(256256, '\0'); }
            std::string o = mount("fd0:drive0", "eight.img", "");
            CHECK(o.find(": mounted ") != std::string::npos, o.c_str());

            o = mount("dsk0:drive0", "blank.img", " CREATE");
            CHECK(o.find(": mounted ") != std::string::npos, o.c_str());
            CHECK(fs::exists(dir / "blank.img") && !fs::exists(dir / "blank.geo"),
                  "CREATE on a floppy makes one file, with no .geo");

            o = mount("sd0:drive0", "card.img", " CREATE");
            CHECK(o.find("format=") != std::string::npos,
                  "CREATE on a card board with no size says how to give one");
            CHECK(!fs::exists(dir / "card.img") && !fs::exists(dir / "card.geo"),
                  "...and leaves no file behind");

            o = mount("sd0:drive0", "card.img", " CREATE format=dualsd");
            CHECK(o.find(": mounted ") != std::string::npos, o.c_str());
            CHECK(fs::exists(dir / "card.img") && fs::exists(dir / "card.geo"),
                  "CREATE format= makes the image and its .geo");
        }
        fs::remove_all(dir);
    }

    // `media` AT MOUNT GOES IN WITH THE DISK (#777). It was applied after the mount, as a unit
    // property no disk has: "has no property 'media'", and the disk went in without it. A
    // blank that needs it was then refused, with an error that said to set the `media` the
    // command had just given.
    SECTION("cli: MOUNT ... media= shapes the disk before it goes in");
    {
        setMediaResolver(openHostFile);
        const auto dir = std::filesystem::temp_directory_path() / "altairsim-mount-media-777";
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        const std::string five = (dir / "five.dsk").string(), none = (dir / "none.dsk").string(),
                          vf   = (dir / "vf.dsk").string();

        Machine            m777;
        Monitor            mon777(m777);
        std::ostringstream sink777;
        mon777.exec("BOARDS ADD disk1a fd0", sink777);
        mon777.exec("BOARDS ADD versafloppy vf0", sink777);
        Board* fd = m777.find("fd0");
        CHECK(fd != nullptr, "a disk1a to mount on");

        std::ostringstream oa;
        mon777.exec("MOUNT fd0:drive2 \"" + five + "\" CREATE media=5DS", oa);
        CHECK(oa.str().find("mounted") != std::string::npos &&
                  oa.str().find("no property") == std::string::npos,
              ("a blank with media=5DS mounts: " + oa.str()).c_str());
        bool saved = false;
        for (const auto& su : fd->subUnits())
            for (const auto& f : su.fields)
                if (f.key == "media" && f.text == "5ds") saved = true;
        CHECK(saved, "...and the drive keeps media = 5ds, in the schema's spelling");

        std::ostringstream ob;
        mon777.exec("MOUNT fd0:drive1 \"" + none + "\" CREATE", ob);
        CHECK(ob.str().find("set `media`") != std::string::npos && !std::filesystem::exists(none, ec),
              "a blank with no media is refused, and the file CREATE made is removed");

        std::ostringstream oc;
        mon777.exec("MOUNT fd0:drive1 \"" + none + "\" CREATE media=bogus", oc);
        CHECK(oc.str().find("must be one of") != std::string::npos && !std::filesystem::exists(none, ec),
              "a media that is not one is refused before CREATE makes a file");

        std::ostringstream od;
        mon777.exec("MOUNT fd0:drive1 \"" + none + "\" CREATE nosuch=1", od);
        CHECK(od.str().find("has no MOUNT option `nosuch`") != std::string::npos &&
                  od.str().find("media") != std::string::npos && od.str().find("mounted") == std::string::npos &&
                  !std::filesystem::exists(none, ec),
              "an unknown option is refused before anything is made or mounted, with the options");

        std::ostringstream oe;
        mon777.exec("MOUNT vf0:drive1 \"" + vf + "\" CREATE media=8sd", oe);
        CHECK(oe.str().find("mounted") != std::string::npos,
              ("the VersaFloppy's documented MOUNT ... CREATE media= mounts a blank: " + oe.str()).c_str());

        std::string uerr;
        fd->unmount("drive2", uerr);
        Board* vb = m777.find("vf0");
        if (vb) vb->unmount("drive1", uerr);

        // A refused MOUNT leaves the drive's media as it was, on every board that takes one.
        // A board with one media starts with none, so the refused mount still changes it.
        const std::string missing = (dir / "missing.dsk").string();
        for (const char* type : {"dcdd", "mds", "versafloppy", "disk1a"}) {
            Machine            mk;
            Monitor            monk(mk);
            std::ostringstream sk;
            monk.exec(std::string("BOARDS ADD ") + type + " kb0", sk);
            Board* kb = mk.find("kb0");
            CHECK(kb != nullptr, (std::string(type) + ": added").c_str());
            if (!kb) continue;
            const auto keys = kb->mountKeys("drive0");
            CHECK(keys.size() == 1 && !keys[0].choices.empty(),
                  (std::string(type) + ": drive0 takes a media").c_str());
            if (keys.size() != 1 || keys[0].choices.empty()) continue;
            const auto&       ch    = keys[0].choices;
            const std::string first = ch.size() > 1 ? ch.front() : "", second = ch.back();
            const std::string blank = (dir / (std::string(type) + ".dsk")).string();
            std::ofstream{blank, std::ios::binary};
            std::string kerr;
            CHECK(kb->mountWith("drive0", blank, false, {{"media", first}}, kerr),
                  (std::string(type) + ": a blank with media = " + first + " mounts: " + kerr).c_str());
            CHECK(!kb->mountWith("drive0", missing, false, {{"media", second}}, kerr),
                  (std::string(type) + ": a missing file is refused").c_str());
            std::string kept;
            for (const auto& su : kb->subUnits())
                for (const auto& f : su.fields)
                    if (f.key == "media") kept = f.text;
            CHECK(kept == first,
                  (std::string(type) + ": the refused mount leaves media = " + first + ", not " + kept).c_str());
            kb->unmount("drive0", kerr);
        }
        std::filesystem::remove_all(dir, ec);
    }

    // -----------------------------------------------------------------------
    // THE MOUNT AND UNMOUNT MESSAGES SAY WHAT IS TRUE OF THE UNIT (#574, #577).
    //
    // The CREATE hint is a command to paste back, so a quoted path must come back with
    // BOTH its quotes. And UNMOUNT describes the unit it emptied: only a ROM socket has
    // pages that float to FF -- a drive or a recorder just has nothing in it.
    // -----------------------------------------------------------------------
    SECTION("cli: the MOUNT hint and the UNMOUNT message fit what was typed and the unit");
    {
        setMediaResolver(openHostFile);
        const auto dir = std::filesystem::temp_directory_path();
        const std::string dskPath = (dir / "altairsim-574-577.dsk").string();
        const std::string tapPath = (dir / "altairsim-574-577.tap").string();
        std::error_code ec;
        std::filesystem::remove(dskPath, ec);
        std::filesystem::remove(tapPath, ec);

        Machine            mm;
        Monitor            mmon(mm);
        std::ostringstream msink;
        mmon.exec("BOARDS ADD dcdd dsk0", msink);
        mmon.exec("BOARDS ADD acr acr0", msink);

        std::ostringstream q;
        mmon.exec("MOUNT dsk0:drive0 \"" + dskPath + "\"", q);
        CHECK(q.str().find("add CREATE: MOUNT dsk0:drive0 \"" + dskPath + "\" CREATE\n") !=
                  std::string::npos,
              "a quoted path comes back in the CREATE hint with both quotes (#574)");

        std::ostringstream p;
        mmon.exec("MOUNT dsk0:drive0 no-such-574.dsk", p);
        CHECK(p.str().find("add CREATE: MOUNT dsk0:drive0 no-such-574.dsk CREATE\n") !=
                  std::string::npos,
              "an unquoted path comes back as it was typed, with no quotes added");

        std::ostringstream d;
        mmon.exec("MOUNT dsk0:drive0 \"" + dskPath + "\" CREATE", msink);
        mmon.exec("UNMOUNT dsk0:drive0", d);
        CHECK(d.str().find("dsk0:drive0: unmounted (the drive is now empty)") != std::string::npos,
              "UNMOUNT of a disk says the drive is empty (#577)");
        CHECK(d.str().find("float") == std::string::npos, "...and nothing about pages floating");

        std::ostringstream t;
        mmon.exec("MOUNT acr0:tape \"" + tapPath + "\" CREATE", msink);
        mmon.exec("UNMOUNT acr0:tape", t);
        CHECK(t.str().find("acr0:tape: unmounted (the recorder is now empty)") !=
                  std::string::npos,
              "UNMOUNT of a tape says the recorder is empty (#577)");
        CHECK(t.str().find("float") == std::string::npos, "...and nothing about pages floating");

        std::filesystem::remove(dskPath, ec);
        std::filesystem::remove(tapPath, ec);
    }

    // FAULT -- bad sectors on a mounted disk (#966). The monitor half: the command, its list,
    // its errors, the SHOW MOUNTS marker, and FA as its short form.
    SECTION("cli: FAULT adds, lists and clears the bad sectors of a mounted disk");
    {
        setMediaResolver([](const std::string& path, bool ro, std::string&) {
            return std::make_unique<MemoryMedia>(path, std::vector<uint8_t>(256256, 0xE5), ro);
        });
        Machine            fm;
        Monitor            fmon(fm);
        std::ostringstream fsink;
        fmon.exec("BOARDS ADD tarbell fdc0", fsink);
        fmon.exec("BOARDS ADD acr acr0", fsink);

        CHECK(resolveCommand("FA") && std::string(resolveCommand("FA")->name) == "FAULT", "FA is FAULT");
        CHECK(std::string(resolveCommand("FI")->name) == "FILL", "...and FI is still FILL");

        auto fx = [&](const std::string& line) {
            std::ostringstream o;
            fmon.exec(line, o);
            return o.str();
        };
        CHECK(fx("FAULT") == "  (no faults)\n", "no faults anywhere");
        std::string o = fx("FAULT fdc0:drive0 ADD 2/0/1 data");
        CHECK(o.find("no disk is mounted") != std::string::npos && fmon.failed(), "an empty drive: refused");

        fx("MOUNT fdc0:drive0 a.dsk");
        o = fx("FA fdc0:drive0 ADD 2/0/1 DATA count=2");
        CHECK(o == "fdc0:drive0: fault 2/0/1 data count=2\n", "ADD says what it added");
        fx("FAULT fdc0:drive0 ADD 5/*/* id");
        o = fx("FAULT");
        CHECK(o.find("UNIT") != std::string::npos && o.find("HITS") != std::string::npos &&
                  o.find("LEFT") != std::string::npos,
              "the list has a header");
        CHECK(o.find("2/0/1 data count=2      0      2") != std::string::npos, "a count fault: 0 hits, 2 left");
        CHECK(o.find("5/*/* id                0      -") != std::string::npos, "a hard fault: no LEFT");
        CHECK(fx("FAULT fdc0:drive0") == fx("FAULT fdc0:drive0 LIST"), "LIST is the same as no word");
        CHECK(fx("SHOW MOUNTS").find("(2 faults)") != std::string::npos, "SHOW MOUNTS marks the drive");

        o = fx("FAULT fdc0:drive0 ADD 2/0/1 nonsense");
        CHECK(o.find("bad fault kind") != std::string::npos, "a bad kind: the parser's reason");
        o = fx("FAULT fdc0:drive0 ADD 2/0/1");
        CHECK(o.find("bad fault '2/0/1'") != std::string::npos, "no kind: the parser's reason");
        o = fx("FAULT fdc0:drive0 ZAP");
        CHECK(o.find("usage: FAULT") != std::string::npos, "an unknown word: usage");
        o = fx("FAULT acr0:tape ADD 0/0/1 data");
        CHECK(o == "acr0:tape: the acr board does not take faults on its tape\n", "a tape recorder: refused");

        o = fx("FAULT fdc0:drive0 CLEAR 5/*/*");
        CHECK(o == "fdc0:drive0: cleared 5/*/*\n", "CLEAR one address");
        o = fx("FAULT fdc0:drive0 CLEAR 9/0/1");
        CHECK(o.find("no fault at 9/0/1") != std::string::npos, "CLEAR what is not there: refused");
        CHECK(fx("SHOW MOUNTS").find("(1 fault)") != std::string::npos, "one fault, singular");
        o = fx("FAULT fdc0:drive0 CLEAR ALL");
        CHECK(o == "fdc0:drive0: no faults\n" && fx("FAULT") == "  (no faults)\n", "CLEAR ALL");
        CHECK(fx("SHOW MOUNTS").find("fault") == std::string::npos, "...and SHOW MOUNTS says nothing");

        fx("FAULT fdc0:drive0 ADD 1/0/1 write");
        fx("UNMOUNT fdc0:drive0");
        fx("MOUNT fdc0:drive0 a.dsk");
        CHECK(fx("FAULT fdc0:drive0") == "  fdc0:drive0: no faults\n", "a new disk brings no faults");

        CHECK(fx("SHOW DEBUG").find("fault") != std::string::npos, "SHOW DEBUG lists the fault flag");

        // A North Star sector has no ID field, so its drives refuse an id fault (#970).
        setMediaResolver([](const std::string& path, bool ro, std::string&) {
            return std::make_unique<MemoryMedia>(path, std::vector<uint8_t>(179200, 0xE5), ro);
        });
        fx("BOARDS ADD mdsad fd0");
        fx("MOUNT fd0:drive0 n.nsi");
        o = fx("FAULT fd0:drive0 ADD 2/0/1 id");
        CHECK(o == "fd0:drive0: bad fault '2/0/1 id': a North Star sector has no ID field. Give data, missing or write\n" &&
                  fmon.failed(),
              o.c_str());
        CHECK(fx("FAULT fd0:drive0 ADD 2/0/1 missing") == "fd0:drive0: fault 2/0/1 missing\n", "a missing fault is taken");

        // The Vector Graphic Micropolis board takes every kind (#971).
        setMediaResolver([](const std::string& path, bool ro, std::string&) {
            return std::make_unique<MemoryMedia>(path, std::vector<uint8_t>(338800, 0), ro);
        });
        fx("BOARDS ADD vgmdc mdc0");
        fx("MOUNT mdc0:drive0 v.vgi");
        CHECK(fx("FAULT mdc0:drive0 ADD 2/0/1 id") == "mdc0:drive0: fault 2/0/1 id\n", "the vgmdc takes an id fault");

        // The 88-HDSK takes them too, on its own error byte (#972).
        setMediaResolver([](const std::string& path, bool ro, std::string&) {
            return std::make_unique<MemoryMedia>(path, std::vector<uint8_t>(4988928, 0), ro);
        });
        fx("BOARDS ADD hdsk hd0");
        fx("MOUNT hd0:drive0 h.dsk");
        CHECK(fx("FAULT hd0:drive0 ADD 405/1/23 missing") == "hd0:drive0: fault 405/1/23 missing\n",
              "the hdsk takes a missing fault");
        setMediaResolver(openHostFile);
    }

    // -----------------------------------------------------------------------
    // A VERB EXISTS ONLY WHILE THE CARD THAT BRINGS IT IS IN A SLOT (core/board.h).
    //
    // This is the whole claim of board-injected commands, and it is why REWIND is not
    // in the static table: a machine with no cassette in it cannot rewind anything,
    // and should say so rather than offer a verb that always fails.
    // -----------------------------------------------------------------------
    SECTION("cli: the cards bring their own verbs, and take them away again");
    {
        Machine m4;
        Monitor mon4(m4);

        // No 88-ACR in the machine: there is no such command. Not "no tape" -- no
        // COMMAND. Nothing in this machine has ever heard of rewinding.
        std::ostringstream no;
        mon4.exec("REW", no);
        CHECK(no.str().find("unknown command") != std::string::npos,
              "with no cassette card in the machine, REW is not a command at all");

        std::string err;
        m4.add("acr", "acr0", err);

        // ...and now it is. Nothing was recompiled and no table was edited.
        std::ostringstream yes;
        mon4.exec("REW acr0:tape", yes);
        CHECK(yes.str().find("unknown command") == std::string::npos,
              "plug the card in and the verb is there");
        CHECK(yes.str().find("no cassette") != std::string::npos,
              "...and it runs, and complains about the TAPE -- not about the word");

        // THE STATIC MENU STILL WINS, and this is the guarantee that lets a card be
        // plugged in safely at all. The built-ins own R (RUN), RE (REGS) and RES
        // (RESET). The cassette gets REW, and only because nothing built-in claims
        // those three letters.
        std::ostringstream re;
        mon4.exec("RE", re);
        CHECK(re.str().find("unknown") == std::string::npos && no.str() != re.str(),
              "RE is still REGS -- a card cannot move a built-in abbreviation");

        // HELP finds it, or a verb you can type is a verb you cannot look up.
        std::ostringstream h;
        mon4.exec("HELP REW", h);
        CHECK(h.str().find("REW[IND]") != std::string::npos,
              "HELP REW shows the abbreviation the resolver actually honours");

        // And when the card comes out, so does the verb.
        m4.remove("acr0", err);
        std::ostringstream gone;
        mon4.exec("REW acr0:tape", gone);
        CHECK(gone.str().find("unknown command") != std::string::npos,
              "pull the card and REWIND goes with it");
    }

    SECTION("cli: BOARDS ADD with a bad property adds no board (#984)");
    {
        Machine mb;
        Monitor monb(mb);
        auto add = [&](const std::string& cmd) {
            Monitor fresh(mb);  // failed() is sticky: one Monitor per command
            std::ostringstream o;
            fresh.exec(cmd, o);
            return std::make_pair(fresh.failed(), o.str());
        };

        auto [badKeyFailed, badKey] = add("BOARDS ADD 2sio sx bogus=1");
        CHECK(badKeyFailed, "BOARDS ADD with an unknown key fails");
        CHECK(badKey.find("sx: not added") != std::string::npos &&
                  badKey.find("2sio added") == std::string::npos,
              "BOARDS ADD with an unknown key says the board is not added");
        CHECK(!mb.find("sx"), "BOARDS ADD with an unknown key leaves no board behind");

        auto [noEqFailed, noEq] = add("BOARDS ADD 2sio sy junk");
        CHECK(noEqFailed, "BOARDS ADD with a word that has no '=' fails");
        CHECK(noEq.find("junk: not a key=value property") != std::string::npos &&
                  noEq.find("sy: not added") != std::string::npos,
              "BOARDS ADD names the word that has no '=' and adds nothing");
        CHECK(!mb.find("sy"), "BOARDS ADD with a word that has no '=' leaves no board behind");

        CHECK(add("BOARDS ADD 2sio sw port=0x40 bogus=1").first && !mb.find("sw"),
              "a good property before a bad one does not keep the board");

        auto [goodFailed, good] = add("BOARDS ADD 2sio sx port=0x20");
        CHECK(!goodFailed && good == "sx: 2sio added\n" && mb.find("sx"),
              "the id is free again, and a good property adds the board");
        std::ostringstream show;
        monb.exec("SHOW sx", show);
        CHECK(show.str().find("0x20") != std::string::npos, "the good property was set");
    }

    // -----------------------------------------------------------------------
    // NAMING A CARD: CASE-BLIND, AND THE INDEX IS OPTIONAL (cli/monitor.cpp).
    //
    // Three claims, and the third is the one with teeth:
    //
    //   - `ACR0` and `acr0` are ONE BOARD. That is an identity (core/machine.cpp),
    //     not a kindness, which is why adding both is refused.
    //   - `acr` finds acr0, because the `0` was only ever there to tell two cassettes
    //     apart, and there are not two. It is NOT prefix matching: `ac` finds nothing.
    //   - and the moment there ARE two, the short name STOPS WORKING and says why.
    //     A shorthand that silently picked one would be worse than no shorthand.
    // -----------------------------------------------------------------------
    SECTION("cli: a board is named case-blind, and its index is optional");
    {
        Machine m5;
        Monitor mon5(m5);
        std::string err;
        m5.add("acr", "acr0", err);
        m5.add("dcdd", "dsk0", err);
        m5.add("2sio", "sio0", err);

        // The bug this all started from: MOUNT in the case the user actually typed.
        // The tape file does not exist, and that is fine -- the ERROR IS ABOUT THE
        // FILE, which is proof the name resolved all the way to the card.
        for (const char* spec : {"ACR0:TAPE", "acr0:TAPE", "ACR:tape", "ACR"}) {
            std::ostringstream o;
            mon5.exec(std::string("MOUNT ") + spec + " nosuch.tap", o);
            CHECK(o.str().find("no board") == std::string::npos &&
                      o.str().find("has no unit") == std::string::npos &&
                      o.str().find("expected") == std::string::npos,
                  "every spelling of the card and its tape reaches acr0:tape");
            CHECK(o.str().find("acr0") == 0, "...and the card answers under its own name");
        }

        // A LONE UNIT NEEDS NO NAMING -- but four drives do, and two serial ports do.
        std::ostringstream d;
        mon5.exec("MOUNT DSK0 cpm.dsk", d);
        CHECK(d.str().find("drive0 drive1 drive2 drive3") != std::string::npos,
              "a card with four drives will not guess -- and it names all four");

        std::ostringstream cOut;
        mon5.exec("CONNECT SIO console", cOut);
        CHECK(cOut.str().find("a b") != std::string::npos,
              "...nor will a 2SIO, whose two ports are both serial");

        // The kind filter is what makes the inference safe: a 2SIO has units, and
        // NONE of them is something you could put a tape in.
        std::ostringstream ms;
        mon5.exec("MOUNT SIO x.dsk", ms);
        CHECK(ms.str().find("nothing you can mount into") != std::string::npos,
              "a card with no mountable unit says so, rather than picking a serial port");

        // THIS IS NOT PREFIX MATCHING. Only the trailing INDEX may be dropped.
        std::ostringstream ac;
        mon5.exec("MOUNT AC:TAPE x.tap", ac);
        CHECK(ac.str().find("no board 'AC'") != std::string::npos,
              "`ac` is not `acr` -- an index may be dropped, letters may not");

        // Every command that names a card goes through the one resolver.
        std::ostringstream sh;
        mon5.exec("SHOW ACR", sh);
        CHECK(sh.str().find("acr0") != std::string::npos, "SHOW resolves it");
        std::ostringstream rw;
        mon5.exec("REW ACR", rw);
        CHECK(rw.str().find("no cassette") != std::string::npos,
              "a board's own verb resolves it, and complains about the TAPE");

        // ONE BOARD. Adding acr0 twice under two spellings is not two cards.
        std::string dup;
        CHECK(m5.add("acr", "ACR0", dup) == nullptr,
              "ACR0 and acr0 are the same board, so the second one is refused");

        // ...and now a SECOND cassette, which is what the index was for all along.
        m5.add("acr", "acr1", err);
        std::ostringstream amb;
        mon5.exec("MOUNT ACR:TAPE x.tap", amb);
        CHECK(amb.str().find("ambiguous") != std::string::npos &&
                  amb.str().find("acr0") != std::string::npos &&
                  amb.str().find("acr1") != std::string::npos,
              "with two cassettes the short name stops working, and names both");

        std::ostringstream ok;
        mon5.exec("MOUNT ACR1:TAPE nosuch.tap", ok);
        CHECK(ok.str().find("acr1") == 0, "the long name still says exactly which");

        // BOARDS REMOVE resolves like everything else, and removes the CARD it found
        // -- not the string that was typed.
        std::ostringstream rm5;
        mon5.exec("BOARDS REMOVE ACR1", rm5);
        CHECK(rm5.str().find("acr1: removed") != std::string::npos,
              "BOARDS REMOVE resolves the name, and reports the card's own");
        std::ostringstream back;
        mon5.exec("REW ACR", back);
        CHECK(back.str().find("no cassette") != std::string::npos,
              "...and with the second card gone, the short name works again");
    }

    // -----------------------------------------------------------------------
    // SHOW BUS IRQ (DESIGN.md 10, cli/monitor.cpp).
    //
    // The interrupt wiring is the one part of the backplane with no other window
    // onto it: eight wires and a pin, none of them addressable, and the two ways
    // of mis-wiring it BOTH FAIL IN SILENCE. So the warnings are tested as hard as
    // the table is -- a view that renders a dead wire beautifully and says nothing
    // about it being dead would be worse than no view.
    // -----------------------------------------------------------------------
    SECTION("cli: SHOW BUS IRQ -- the eight wires, and the two silent ways to get them wrong");
    {
        // A machine wired like machines/ps2int.toml: 88-VI at FE, console 6850 on VI7.
        struct Rig {
            Machine         m;
            VirtcBoard*     vi  = nullptr;
            Sio2Board*      sio = nullptr;
            ScriptedStream* tty = nullptr;

            explicit Rig(bool withVi) {
                std::string err;
                m.bus.setVerify(true);  // eight wires: re-derive them all, every step
                auto* mem = dynamic_cast<MemoryBoard*>(m.add("memory", "mem0", err));
                Region r;
                r.kind = RegionKind::Ram;
                r.at   = 0;
                r.size = 0x10000;
                mem->addRegion(r, err);
                m.add("8080", "cpu0", err);
                if (withVi) vi = dynamic_cast<VirtcBoard*>(m.add("virtc", "vi0", err));
                sio = dynamic_cast<Sio2Board*>(m.add("2sio", "sio0", err));
                setProperty(*sio, "port", "10", err);
                auto s = std::make_unique<ScriptedStream>();
                tty    = s.get();
                sio->channel("a")->connect(std::move(s));
                m.power();
            }
            std::string irq() {
                Monitor           mon(m);
                std::ostringstream o;
                mon.exec("SHOW BUS IRQ", o);
                return o.str();
            }
            // Through the MONITOR, not through setUnitProperty -- so the CLI path that
            // an operator actually uses is the one under test.
            void strap(const char* where) {
                Monitor            mon(m);
                std::ostringstream o;
                mon.exec(std::string("SET sio0:a interrupt=") + where, o);
            }
            void ctl(uint8_t v) { m.bus.ioWrite(0xFE, v); }
        };

        // ---- the vector table. A row a floating bus could not have produced. ----
        {
            Rig         g(true);
            std::string s = g.irq();
            CHECK(s.find("VI0   RST 0  C7 -> 0000") != std::string::npos,
                  "VI0 is RST 0 at 0000 -- and it is the HIGHEST priority, not the lowest");
            CHECK(s.find("VI2   RST 2  D7 -> 0010") != std::string::npos,
                  "VI2 is RST 2 (D7) at 0010");
            CHECK(s.find("VI7   RST 7  FF -> 0038") != std::string::npos,
                  "VI7 is RST 7 at 0038 -- which is what the PS2 ReadMe means by 'vector 7'");
        }

        // ---- the strap is found generically, through Property::irqJumper ----
        {
            Rig g(true);
            g.strap("vi7");
            std::string s = g.irq();
            CHECK(s.find("VI7   RST 7  FF -> 0038  sio0:a") != std::string::npos,
                  "the 6850 on channel a is named on the line it is soldered to");
            CHECK(s.find("88-VI   vi0") != std::string::npos, "and the card that watches it");
            CHECK(s.find("WARNINGS") == std::string::npos,
                  "a correctly wired machine is not nagged at");
        }

        // ---- THE DEAD WIRE. This tree shipped it for months. ----
        {
            Rig g(false);  // no 88-VI in the machine
            g.strap("vi7");
            std::string s = g.irq();
            CHECK(s.find("WARNINGS") != std::string::npos,
                  "a vi* strap with nothing watching the VI lines is a BUG, and is reported");
            CHECK(s.find("sio0:a is strapped to VI7") != std::string::npos &&
                      s.find("goes nowhere") != std::string::npos,
                  "...by name, and by line, and it says exactly what is wrong with it");
        }

        // ---- THE FORBIDDEN MIX. The manual is blunt about it. ----
        {
            Rig g(true);
            g.strap("int");
            std::string s = g.irq();
            CHECK(s.find("strapped to pINT while an 88-VI (vi0) is present") != std::string::npos,
                  "an `int` strap in a VI machine is forbidden, and SHOW BUS IRQ quotes the "
                  "manual saying so");
        }

        // ---- LIVE: a character arrives, and the whole chain lights up ----
        {
            Rig g(true);
            g.strap("vi7");
            g.ctl(0x80);  // bit 7: enable the VI structure. Compare off (bit 3 clear).

            g.m.bus.ioWrite(0x10, 0x03);  // 6850 master reset
            g.m.bus.ioWrite(0x10, 0x95);  // 8N2, and the RECEIVE INTERRUPT enabled
            g.tty->feed("A");
            g.sio->pump();
            for (int i = 0; i < 200; ++i) g.m.clock.advance(1000);  // it clocks in on its own

            std::string s = g.irq();
            CHECK(g.vi->intWinner() == 7, "the encoder picks VI7");
            CHECK(s.find("pINT    ASSERTED") != std::string::npos, "pin 73 is pulled...");
            CHECK(s.find("pulled by vi0") != std::string::npos, "...by the 88-VI, not by the 6850");
            CHECK(s.find("VI7   RST 7  FF -> 0038  sio0:a               WINS") != std::string::npos,
                  "and VI7 is the line that wins");
            CHECK(s.find("vi0 will jam FF") != std::string::npos,
                  "and the view says which byte the acknowledge will produce");

            // ---- MASKED: the same wire, still pulled, and now refused. ----
            //
            // This is what the PS2 monitor's own ISR does on entry (level 7, bit 3
            // set) so that another level 7 cannot interrupt it -- and it is invisible
            // in every other view: the wire is still pulled, the CPU just never sees
            // it. Getting this wrong looks exactly like a lost interrupt.
            g.ctl(0x88);  // level 7, and bit 3 makes the compare live
            std::string t = g.irq();
            CHECK(g.vi->intWinner() == -1, "nothing at or below the current level may interrupt");
            CHECK(t.find("MASKED") != std::string::npos,
                  "the line is still PULLED -- and the view says it is masked, not idle");
            CHECK(t.find("pINT    idle") != std::string::npos, "and pin 73 has dropped");
        }

        // ---- a backplane with no CPU is legal, and still has wiring worth seeing ----
        {
            Machine            m5;
            Monitor            mon5(m5);
            std::ostringstream o;
            mon5.exec("SHOW BUS IRQ", o);
            CHECK(o.str().find("CPU     (none)") != std::string::npos,
                  "no processor: say so, and print the wires anyway");
            CHECK(o.str().find("88-VI   (none)") != std::string::npos,
                  "no 88-VI: an acknowledged interrupt would float FF = RST 7");
        }
    }

    // -----------------------------------------------------------------------
    // THE CPU CARD CARRIES BOTH SLEEPING POLICIES (Patrick, 2026-07-13)
    // -----------------------------------------------------------------------
    // `clock_hz` is the crystal: does the run loop keep time? `idle` is the nap: does
    // it stand down when the guest has nothing to do but poll an empty keyboard? Two
    // questions, two properties, one card -- and the card publishes BOTH to the Clock,
    // on power and on every SET, which is what makes `SET cpu0 idle=off` bite mid-run.
    SECTION("cli: the CPU card publishes the crystal AND the idle nap, and they are separate");
    {
        Machine            m6;
        Monitor            mon6(m6);
        std::ostringstream o;
        std::string        err;
        m6.add("8080", "cpu0", err);
        m6.power();

        CHECK(m6.clock.free(), "flat out is the default (clock_hz = 0)");
        CHECK(m6.clock.idle(), "...and a machine at a prompt STANDS DOWN by default");

        // The knob. Before this, CP/M at `A0>` spun a host core at 100% for ever, and
        // there was no way to say otherwise -- because there was nothing to say it to.
        mon6.exec("SET cpu0 idle=off", o);
        CHECK(!m6.clock.idle(), "SET cpu0 idle=off reaches the run loop's policy");

        // AND THE CRYSTAL MUST NOT PUT IT BACK. Same card, same publish, two policies:
        // an operator who asked for the spin has to keep it when they ask for 2 MHz.
        mon6.exec("SET cpu0 clock_hz=2000000", o);
        CHECK(!m6.clock.free(), "the crystal is real now");
        CHECK(!m6.clock.idle(), "and it did not quietly turn the nap back on");

        mon6.exec("SET cpu0 idle=on", o);
        CHECK(m6.clock.idle() && !m6.clock.free(),
              "`idle` is on beside a 2 MHz crystal -- the two are set separately");
    }

    // TYPE puts keystrokes in the console's input buffer, as though a key were pressed --
    // which is how a machine file's `startup` reaches a program the monitor cannot, like
    // SOLOS `XE` (tests/acceptance/trek80-tap.toml). Here the whole point is the DECODING: the escapes turn
    // into control bytes, so `XE TRK80\r` ends in a real carriage return and SOLOS runs it.
    SECTION("cli: TYPE injects keystrokes at the guest, escapes decoded");
    {
        Console& con = Console::instance();
        uint8_t  drop;
        while (con.read(&drop, 1)) {}     // start from an empty buffer

        Machine            mt;
        Monitor            mont(mt);
        std::ostringstream ts;

        mont.exec("TYPE \"XE TRK80\\r\"", ts);
        std::string got;
        uint8_t     b;
        while (con.read(&b, 1)) got += (char)b;
        CHECK(got == "XE TRK80\r", "the text verbatim, with \\r decoded to a carriage return");

        // \t decodes; an unknown escape (\z) keeps its backslash rather than vanishing.
        mont.exec("TYPE \"a\\tb\\zc\"", ts);
        got.clear();
        while (con.read(&b, 1)) got += (char)b;
        CHECK(got == "a\tb\\zc", "a tab, and an unknown escape left as written");

        auto typed = [&](const std::string& cmd) {
            mont.exec(cmd, ts);
            std::string s;
            while (con.read(&b, 1)) s += (char)b;
            return s;
        };

        // A QUOTE INSIDE THE TEXT (issue #624). tokenize() ends a quoted token at the first
        // `"`, so `\"` stopped the text there and the guest got `PRINT \`. TYPE reads its
        // own argument from the raw line; a backslash takes the next character with it.
        CHECK(typed(R"(TYPE "PRINT \"HI\"\r")") == "PRINT \"HI\"\r",
              "\\\" is a quote, and the text goes on past it");
        CHECK(typed(R"(TYPE "a\\")") == "a\\", "\\\\ before the closing quote is one backslash");
        CHECK(typed(R"(TYPE "a\\\"b")") == "a\\\"b", "\\\\ then \\\" is a backslash and a quote");
        CHECK(typed(R"(TYPE "X"  ; said the comment)") == "X",
              "text after the closing quote is not typed");
        CHECK(typed(R"(TYPE "a;b#c")") == "a;b#c", "; and # inside the quotes are text");
        CHECK(typed(R"(TYPE "no end)") == "no end", "no closing quote: the text runs to the end");
        CHECK(typed(R"(TYPE DIR\r)") == "DIR\r", "an unquoted word is still typed, escapes decoded");

        // CONTROL BYTES. \^X is the key Ctrl-X; \xHH is any byte.
        CHECK(typed(R"(TYPE "\^C\^Z\^[\^?\^@\^a")") == std::string("\x03\x1a\x1b\x7f\x00\x01", 6),
              "\\^X is Ctrl-X: ^C, ^Z, ESC, DEL, NUL, and a lowercase letter");
        CHECK(typed(R"(TYPE "\x00\xFF\x1b\x41")") == std::string("\x00\xff\x1b\x41", 4),
              "\\xHH is the byte HH, in upper or lower case hex");
        CHECK(typed(R"(TYPE "\xZ1|\x4")") == "\\xZ1|\\x4",
              "\\x without two hex digits is left as written");
        CHECK(typed(R"(TYPE "\^1|\^")") == "\\^1|\\^",
              "\\^ without a control key after it is left as written");
        CHECK(typed(R"(TYPE "\^\")") == "\x1c", "\\^\\ is Ctrl-\\, and the quote after it closes");
        CHECK(!mont.failed(), "none of these is an error");
    }

    // PASTE sends a FILE to the same keyboard. TYPE is for a line; a file does not fit
    // in the 256-byte buffer, so PASTE reads it as the guest takes bytes (test_console
    // proves the stream). Here: the command, its order against TYPE, and its refusals.
    SECTION("cli: PASTE sends a file to the guest, a later TYPE follows it, NOPASTE drops it");
    {
        namespace pfs = std::filesystem;
        Console& con = Console::instance();
        uint8_t  b;
        while (con.read(&b, 1)) {}

        std::string script = "ENTER 0000\n";
        for (int i = 0; i < 400; ++i) script += "0000: AF C3 5C 1D 3E 03 32 BD\n";  // > 256 bytes
        script += "/\n";
        const pfs::path sp = pfs::temp_directory_path() / "altairsim paste test.ent";
        {
            std::ofstream f(sp, std::ios::binary);
            f << script;
        }

        Machine            mp;
        Monitor            monp(mp);
        std::ostringstream ps;
        monp.exec("PASTE \"" + sp.string() + "\"", ps);
        monp.exec("TYPE \"EX 0000\\r\"", ps);
        CHECK(!monp.failed(), "PASTE of a quoted path with a space in it is accepted");
        CHECK(ps.str().find(std::to_string(script.size()) + " bytes") != std::string::npos,
              "and it reports the size of the file");
        std::string got;
        while (con.read(&b, 1)) got += (char)b;
        CHECK(got == script + "EX 0000\r", "the whole file, then the TYPE that came after it");

        ps.str("");
        monp.exec("NOPASTE", ps);
        CHECK(ps.str().find("nothing is being pasted") != std::string::npos,
              "NOPASTE with no paste says so");
        monp.exec("PA \"" + sp.string() + "\"", ps);
        for (int i = 0; i < 10; ++i) con.read(&b, 1);
        ps.str("");
        monp.exec("NOP", ps);
        CHECK(ps.str().find(std::to_string(script.size() - 10) + " byte(s) not sent") != std::string::npos,
              "NOPASTE part-way reports the bytes the guest did not read");
        CHECK(con.read(&b, 1) == 0, "and the guest gets no more of it");
        CHECK(!monp.failed(), "none of that is a failure");

        // The refusal last: failed() is sticky.
        ps.str("");
        monp.exec("PASTE \"" + (pfs::temp_directory_path() / "altairsim-no-such.ent").string() + "\"", ps);
        CHECK(monp.failed() && ps.str().find("cannot open") != std::string::npos,
              "a file that is not there is an error, and names itself");
        CHECK(con.pending() == 0, "and nothing was queued");
        std::error_code pec;
        pfs::remove(sp, pec);
    }

    // ---------------------------------------------------------------------
    // STARTUP -- build the boot list at the prompt, and CONFIG SAVE captures it
    // ---------------------------------------------------------------------
    // Before this, Machine::startup was written in exactly one place -- the loader --
    // so a list could only be composed by hand-editing the .toml. STARTUP edits it in
    // place, and the point of it is the round trip: what you ADD is what CONFIG SAVE
    // writes and CONFIG LOAD reads back, byte for byte, quotes and all. A fresh Machine
    // keeps this away from the DUMP fixture's memory state; the intentional refusal is
    // saved for last, because failed() is STICKY and would poison every check after it.
    SECTION("STARTUP -- ADD/REMOVE/CLEAR edit the boot list, and it survives a save/load");
    {
        Machine sm;
        Monitor smon(sm);
        auto    sr = [&](const char* cmdline) {
            std::ostringstream o;
            smon.exec(cmdline, o);
            return o.str();
        };

        CHECK(sr("STARTUP").find("empty") != std::string::npos,
              "a fresh machine's startup list is empty, and STARTUP says so");
        CHECK(sm.startup.empty(), "...and nothing is in it");

        // ADD stores the REST OF THE LINE verbatim: a startup entry is a command line,
        // and the one thing it is for -- MOUNT a period tape/disk -- has a SPACE in the
        // path, so the quotes must survive intact or the tokenizer loses the filename.
        sr("STARTUP ADD MOUNT dsk0:drive0 \"CP-M 2.2.dsk\"");
        sr("STA A RUN FF00");  // and the prefix forms resolve: STA is STARTUP, A is ADD
        CHECK(sm.startup.size() == 2, "two ADDs make two entries");
        CHECK(sm.startup[0] == "MOUNT dsk0:drive0 \"CP-M 2.2.dsk\"",
              "the quoted path is stored exactly as typed -- space and quotes and all");
        CHECK(sm.startup[1] == "RUN FF00", "and STA A RUN FF00 stored the whole command line");

        // The bare list is NUMBERED, so REMOVE has a line to name.
        std::string shown = sr("STARTUP");
        CHECK(shown.find("1  MOUNT dsk0:drive0") != std::string::npos, "line 1 is numbered");
        CHECK(shown.find("2  RUN FF00") != std::string::npos, "line 2 is numbered");

        // The round trip, the reason the command exists: CONFIG SAVE's escaping of a startup
        // entry (quotes doubled) is exactly what CONFIG LOAD unescapes, so a list ADDed at the
        // prompt reloads identical -- the same guarantee test_machines pins for a hand-written
        // list, now reached through the command. Run while the list still holds the quoted line.
        std::string text = saveTomlText(sm);
        Machine     back;
        std::string serr;
        CHECK(loadTomlText(text, "startup (saved)", back, serr),
              ("CONFIG SAVE's output loads back in: " + serr).c_str());
        CHECK(back.startup == sm.startup,
              "...with every startup line byte-identical -- the quotes round-trip");

        // REMOVE is 1-based, matching the display, and the list closes up around the gap.
        sr("STARTUP REMOVE 1");
        CHECK(sm.startup.size() == 1 && sm.startup[0] == "RUN FF00",
              "REMOVE 1 drops the first line and the list closes up");
        sr("STARTUP CLEAR");
        CHECK(sm.startup.empty(), "CLEAR empties the list");

        // Everything up to here was a valid command, so nothing has tripped failed() yet.
        CHECK(!smon.failed(), "a run of valid STARTUP commands leaves failed() clear");

        // The one refusal, LAST because failed() is sticky: REMOVE past the end changes
        // nothing and is an error, not a silent no-op.
        CHECK(sr("STARTUP REMOVE 9").find("no startup line") != std::string::npos,
              "REMOVE past the end is refused and says how many there are");
        CHECK(sm.startup.empty(), "...and it removes nothing");
        CHECK(smon.failed(), "...and it trips failed()");
    }

    // ---------------------------------------------------------------------
    // SET MACHINE name= -- the one [machine] line that could not be set at the prompt
    // ---------------------------------------------------------------------
    // The name was written only by the loader, so a machine built at the prompt saved as
    // whatever it came from -- `none` after -n -- and the file had to be hand-edited to
    // name it. The round trip must bring the name back byte for byte.
    SECTION("SET MACHINE name= -- names the machine, and CONFIG SAVE carries it");
    {
        Machine nm;
        nm.name = "none";  // what -n leaves
        Monitor nmon(nm);
        auto    nr = [&](const char* cmdline) {
            std::ostringstream o;
            nmon.exec(cmdline, o);
            return o.str();
        };

        CHECK(nr("SET MACHINE name=mybox").find("machine: name=mybox") != std::string::npos,
              "SET MACHINE name= says what it set");
        CHECK(nm.name == "mybox", "...and the machine is renamed");
        CHECK(nr("SHOW MACHINE").find("name      mybox") != std::string::npos,
              "SHOW MACHINE reports the new name");
        nr("SET MACHINE name other");
        CHECK(nm.name == "other", "the spaced `key value` form works too");
        nr("SET MAC NAME=box2");
        CHECK(nm.name == "box2", "MAC resolves to MACHINE and the key is case-insensitive");

        auto roundTrips = [&](const std::string& want) {
            nm.name          = want;
            std::string text = saveTomlText(nm);
            Machine     back;
            std::string err;
            return loadTomlText(text, "name (saved)", back, err) && back.name == want;
        };
        CHECK(roundTrips("box2"), "CONFIG SAVE writes the name and CONFIG LOAD reads it back");
        CHECK(roundTrips("my #1 C:\\box"),
              "a name with a space, a '#' and a backslash survives the round trip");
        // A value with a space in it (issue #785): quoted after `=`, or as the spaced word.
        nr("SET MACHINE name=\"my box\"");
        CHECK(nm.name == "my box", "name=\"my box\" is one value, with the quotes dropped");
        nr("SET MACHINE name \"your box\"");
        CHECK(nm.name == "your box", "the spaced form drops the quotes as well");
        nr("SET MACHINE name=\"two\"");
        CHECK(nm.name == "two", "a quoted value with no space loses its quotes too");
        nr("SET MACHINE name=box2");
        CHECK(!nmon.failed(), "a run of valid SET MACHINE commands leaves failed() clear");

        // The refusals, each on its own monitor because failed() is sticky.
        auto refused = [](const char* cmdline, const char* expect) {
            Machine            fresh;
            Monitor            rmon(fresh);
            std::ostringstream o;
            rmon.exec(cmdline, o);
            return rmon.failed() && o.str().find(expect) != std::string::npos;
        };
        CHECK(refused("SET MACHINE name=", "cannot be empty"), "an empty name is refused");
        CHECK(refused("SET MACHINE name=\"a\\\"b\"", "double quote"),
              "a name with a double quote is refused -- CONFIG SAVE could not write it back");
        CHECK(refused("SET MACHINE bogus=1", "bogus"), "an unknown machine key is refused");
        CHECK(refused("SET MACHINE name=a junk", "junk"), "trailing junk is refused");
    }

    // ---------------------------------------------------------------------
    // CONFIG SAVE: a text value holding a '"' (issue #538)
    // ---------------------------------------------------------------------
    // A single string value resolves no escapes, so a '"' was written raw -- and a '#' after
    // it started a comment, cutting the value short: `mount = "odd"name#1.dsk"` saved fine
    // and would not load. A value with a '"' is now written '...', and one holding BOTH
    // quote characters is refused rather than written into a file that will not load.
    SECTION("CONFIG SAVE -- a value with a '\"' in it saves and loads back (#538)");
    {
        auto roundTrips = [](const std::string& want) {
            Machine qm;
            qm.name          = want;
            std::string text = saveTomlText(qm);
            Machine     back;
            std::string err;
            return loadTomlText(text, "quote (saved)", back, err) && back.name == want;
        };
        CHECK(roundTrips("odd\"name#1"), "a '\"' followed by a '#' survives the round trip");
        CHECK(roundTrips("it's #1"), "...and so does a ' with a '#' after it");
        CHECK(roundTrips("say \"hi\" #1"),
              "...and a PAIR of '\"' before the '#' -- the reader has to know it is inside "
              "'...', or the second '\"' reads as the string's end and the '#' cuts the line");

        Machine plain;
        plain.name = "my #1 C:\\box";
        CHECK(saveTomlText(plain).find("name     = \"my #1 C:\\box\"\n") != std::string::npos,
              "a value with no '\"' is written double-quoted exactly as before");

        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "altairsim-quotetest";
        std::error_code ec;
        fs::create_directories(dir, ec);
        const std::string cfg = (dir / "both.toml").generic_string();
        {
            std::ofstream f(cfg);
            f << "keep\n";
        }
        Machine both;
        both.name = "a'b\"c";
        std::string err;
        CHECK(!saveToml(cfg, both, err), "a value holding both ' and '\"' is refused");
        CHECK(err.find("machine name") != std::string::npos, "...and the message names it");
        std::ifstream kept(cfg);
        std::string   line;
        std::getline(kept, line);
        CHECK(line == "keep", "...and the file already there is left untouched");

        // The issue's own repro, through MOUNT and CONFIG SAVE: a disk image whose name holds
        // '"' and '#'. The disk is a MemoryMedia -- Windows forbids '"' in a real filename,
        // and the bug is in the writer and the reader, not the host's filesystem.
        setMediaResolver([](const std::string& path, bool ro, std::string&) {
            return std::make_unique<MemoryMedia>(path, std::vector<uint8_t>(337568), ro);
        });
        const std::string save = (dir / "q.toml").generic_string();

        Machine dm;
        std::string derr;
        CHECK(loadTomlText("[machine]\nname = \"q\"\nbase = \"default\"\n", "q", dm, derr),
              "the default machine loads");
        Monitor            dmon(dm);
        std::ostringstream o;
        dmon.exec("MOUNT dsk0:drive1 " + (dir / "odd\"name#1.dsk").generic_string(), o);
        dmon.exec("CONFIG SAVE " + save, o);
        CHECK(!dmon.failed(), ("MOUNT and CONFIG SAVE succeed: " + o.str()).c_str());

        Machine     back;
        std::string berr;
        CHECK(loadToml(save, back, berr), ("the saved file loads back: " + berr).c_str());
        Monitor            bmon(back);
        std::ostringstream shown;
        bmon.exec("SHOW MOUNTS", shown);
        CHECK(shown.str().find("odd\"name#1.dsk") != std::string::npos,
              "...with the disk mounted under its whole name");
        setMediaResolver(openHostFile);
        fs::remove(save, ec);
        fs::remove(cfg, ec);
    }
}

// ---------------------------------------------------------------------------
// THE IDLE JUDGEMENT (cli/monitor.h, guestIsWaiting).
//
// This is the run loop's decision to stand down and stop pinning a host core while the
// guest spins on a UART status bit waiting for a human. It used to be an inline expression
// in runMachine() that nothing could reach, and it was WRONG in a way no test could have
// been written to catch -- so the first move was to make it a pure function of one slice's
// four deltas. It is a policy, so it gets pinned like one.
//
// THE ONE THAT MATTERS IS `received`. A guest taking XMODEM down a wire prints nothing for
// a whole 128-byte block and polls its line exactly as a CP/M prompt polls the keyboard: by
// every other signal here it IS a prompt. The only thing that tells them apart is that one
// of them IS GETTING BYTES -- and if the run loop naps through a transfer it drags it to a
// crawl (measured: 7.7 kB/s -> 250 B/s in an early draft).
// ---------------------------------------------------------------------------
void test_idle_judgement() {
    SECTION("guestIsWaiting: a prompt naps, a transfer never does");

    // A CP/M prompt: 2,000 instructions, said nothing, got nothing, and hit an empty line
    // ~600 times (a CONIN spin is three instructions).
    CHECK(guestIsWaiting({2000, 0, 0, 600}), "a CONIN spin IS waiting -- this is the nap's whole job");

    // THE TRANSFER. Identical in every respect but one: bytes are arriving.
    CHECK(!guestIsWaiting({2000, 0, 1, 600}),
          "ONE byte arriving means it is NOT a prompt, however quiet and however hungry it looks");
    CHECK(!guestIsWaiting({2000, 0, 128, 600}), "...and a whole XMODEM block certainly is not");

    // A guest with something to say is working, not waiting -- excluded before we even count.
    CHECK(!guestIsWaiting({2000, 1, 0, 600}), "a guest that PRINTED something is not waiting");
    // `wrote` is every line's bytes, not the console's (#948): an XMODEM sender sends a block
    // on port B and polls it for the ACK, with nothing on the console. It is working.
    CHECK(!guestIsWaiting({2000, 132, 0, 600}),
          "a slice that only TRANSMITTED, on any line, is not waiting");

    // A stopped machine is not an idle one. A slice that retired nothing hit a breakpoint or
    // a HLT, and napping on it would be napping on a machine that is not running at all.
    CHECK(!guestIsWaiting({0, 0, 0, 0}), "a slice that retired NO instructions is stopped, not waiting");

    // THE RATIO IS THE DISCRIMINATION. A program that computes and checks for an abort key
    // every few hundred instructions must never be taken for a prompt.
    CHECK(!guestIsWaiting({2000, 0, 0, 4}),
          "a program that computes and peeks at the keyboard now and then is WORKING");
    // The bar is exactly `hungry * 32 >= steps` -- 2,000/32 = 62.5, so 62 is working and 63
    // is a spin. Pinned on both sides, because an off-by-one here is a machine that either
    // naps through real work or never naps at all.
    CHECK(!guestIsWaiting({2000, 0, 0, 62}), "...62 empty polls in 2,000 instructions is still working");
    CHECK(guestIsWaiting({2000, 0, 0, 63}),
          "...but 63 is one poll every 32 instructions -- a spin, and that is the bar");
}

// ---------------------------------------------------------------------------
// THE THROTTLE DECISION: A CRYSTAL IS ALWAYS KEPT (#731).
//
// Whether the run loop sleeps to hold the machine to the CPU card's crystal. The answer
// is the crystal, alone. It used to be a list of observers -- a console on a terminal, a
// socket or serial line (#6), a speaker that played (#726) -- and a script with a crystal
// and none of them ran flat out. A test has no terminal, so every RUN here is that script.
// ---------------------------------------------------------------------------
void test_should_pace() {
    SECTION("SHOW CLOCK's pacing row has two answers, and the crystal picks one");

    CHECK(pacingRow(/*free=*/true).rfind("free --", 0) == 0, "no crystal reads free");
    CHECK(pacingRow(/*free=*/false).rfind("paced --", 0) == 0, "a crystal reads paced");

    SECTION("RUN with no terminal keeps the crystal, and is flat out without one");
    {
        // 0000: a loop of 73 x 256 passes at 32 T-states, 0.299 s at 2 MHz, then HLT.
        auto run = [&](const char* clockHz, std::string& clockRow) {
            Machine m;
            Monitor mon(m);
            std::ostringstream sink;
            mon.exec("BOARDS ADD 8080 cpu0", sink);
            mon.exec("BOARDS ADD memory mem0", sink);
            mon.exec("REGION ADD mem0 type=ram at=0 size=1K", sink);
            mon.exec(std::string("SET cpu0 clock_hz=") + clockHz, sink);
            mon.exec("DEPOSIT 0 06 49 3E FC 00 00 EE FC 0D C2 04 00 05 C2 04 00 76", sink);
            const auto t0 = std::chrono::steady_clock::now();
            mon.exec("RUN 0", sink);
            const double s =
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            CHECK(m.cpu()->pc() == 0x0011, "precondition: the program ran to its HLT");
            std::ostringstream show;
            mon.exec("SHOW CLOCK", show);
            clockRow = show.str();
            return s;
        };

        // A lower bound only: a sleep is never short.
        std::string row;
        const double kept = run("2000000", row);
        CHECK(kept >= 0.25, "0.3 emulated seconds take 0.3 s: a script keeps the crystal");
        CHECK(row.find("pacing     paced --") != std::string::npos, "and SHOW CLOCK reads paced");
        CHECK(row.find("full speed") == std::string::npos,
              "there is no third answer for a run with no terminal");

        const double flat = run("0", row);
        CHECK(flat < 0.15, "with no crystal the same run is flat out");
        CHECK(row.find("pacing     free --") != std::string::npos, "and SHOW CLOCK reads free");
    }
}

// ---------------------------------------------------------------------------
// THE NAP DECISION (cli/monitor.h, mayNap).
//
// Whether the run loop may nap at an idle prompt at all this run. The nap is for a machine
// that runs flat out. It used to be taken on a paced run too, in place of the throttle, and
// a guest at a prompt then ran 1.3 times its crystal (#606).
// ---------------------------------------------------------------------------
void test_may_nap() {
    SECTION("mayNap: a flat-out prompt naps, a paced run never does");

    // The nap's own job: flat out, an interactive console, `idle` on.
    CHECK(mayNap(/*idle=*/true, true, true, /*paced=*/false), "flat out at a tty console -> may nap");

    // THE BUG. The throttle is the sleep of a paced run, and it keeps the crystal's time.
    CHECK(!mayNap(/*idle=*/true, true, true, /*paced=*/true),
          "a paced run never naps -- the nap replaced the throttle and the guest outran its crystal");

    // `SET cpu0 idle=off` ends the argument.
    CHECK(!mayNap(/*idle=*/false, true, true, /*paced=*/false), "idle=off -> never");

    // WHERE THE CONSOLE IS DOES NOT MATTER (#948). A machine whose console is on a serial
    // port, a socket or a terminal window has no line on the host console, and it waits at a
    // prompt all the same. It used to need a line on the host console, so CP/M at A> on a
    // serial console held a host core at 100%.
    CHECK(mayNap(/*idle=*/true, /*stdioConsole=*/false, /*tty=*/true, /*paced=*/false),
          "a console on a serial port or a socket, run from a terminal -> may nap");
    CHECK(mayNap(/*idle=*/true, /*stdioConsole=*/false, /*tty=*/false, /*paced=*/false),
          "no line on the host console, stdin not a terminal -> may nap: stdin is not read");

    // A piped console is a script: it has a byte or it is at its end, so it never naps.
    CHECK(!mayNap(/*idle=*/true, /*stdioConsole=*/true, /*tty=*/false, /*paced=*/false),
          "a piped console is a script -> never");

    SECTION("RUN naps on a guest waiting on port B, with no line on the host console (#948)");
    {
        // The guest spins on the 2SIO's port B status with nothing on either line, and counts
        // its passes in DE:HL. Five instructions a pass, one empty status read: a wait. The
        // console was the only line the nap watched, so this guest never napped: an XMODEM
        // sender waiting on port B timed out at its own speed only when port A was not on
        // the host console.
        //
        // The checks count the naps the run loop takes (Monitor::idleNaps). They used to
        // compare the guest's speed over 150 ms with and without `idle`, and a busy host
        // that stopped the test for part of one run failed it (#1000).
        //
        // 0000 MVI A,03 / OUT 12 / MVI A,15 / OUT 12  -- reset port B's 6850, then 8N1
        // 0008 IN 12 / INX H / MOV A,H / ORA L / JNZ 0008 / INX D / JMP 0008
        //
        // untilNap: run until the first nap, for 10 s at most. Otherwise run 150 ms. A slow
        // host only naps less in 150 ms, so a check for no nap cannot fail on one.
        struct Run { uint64_t naps; uint64_t passes; };
        auto run = [&](bool idle, const char* program, bool untilNap) {
            Machine m;
            Monitor mon(m);
            std::ostringstream sink;
            mon.exec("BOARDS ADD 8080 cpu0", sink);
            mon.exec("BOARDS ADD memory mem0", sink);
            mon.exec("REGION ADD mem0 type=ram at=0 size=1K", sink);
            mon.exec("BOARDS ADD 2sio sio0", sink);
            mon.exec(std::string("SET cpu0 idle=") + (idle ? "on" : "off"), sink);
            mon.exec(std::string("DEPOSIT 0 ") + program, sink);
            CHECK(m.clock.free(), "precondition: flat out");

            std::atomic<bool>  done{false};
            std::ostringstream o;
            std::thread        t([&] { mon.exec("RUN 0", o); done = true; });
            const auto t0 = std::chrono::steady_clock::now();
            const auto limit = untilNap ? std::chrono::milliseconds(10000)
                                        : std::chrono::milliseconds(150);
            while (std::chrono::steady_clock::now() - t0 < limit &&
                   !(untilNap && mon.idleNaps() > 0))
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            while (!done) {
                Debugger::requestStop();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            t.join();
            Debugger::clearStopRequest();

            uint64_t de = 0, hl = 0;
            for (auto& rd : m.cpu()->registers()) {
                if (rd.name == "DE") de = rd.get();
                if (rd.name == "HL") hl = rd.get();
            }
            return Run{mon.idleNaps(), de * 65536 + hl};
        };

        const char* wait = "3E 03 D3 12 3E 15 D3 12 DB 12 23 7C B5 C2 08 00 13 C3 08 00";
        const Run   spun   = run(/*idle=*/false, wait, /*untilNap=*/false);
        const Run   napped = run(/*idle=*/true, wait, /*untilNap=*/true);
        CHECK(spun.passes > 0 && napped.passes > 0, "precondition: both guests ran");
        CHECK(spun.naps == 0, "with idle=off the waiting guest never naps");
        CHECK(napped.naps > 0,
              "a guest waiting on port B naps, with its console on no host line at all");

        // The same spin, but it sends a byte on port B each time TDRE is set, as an XMODEM
        // sender sends a block. It reads an empty receiver just as often, and it is WORKING.
        // A transfer is never slowed, so it takes no nap with `idle` on.
        //
        // 0008 IN 12 / ANI 02 / JZ 0011 / OUT 13 / 0011 INX H / MOV A,H / ORA L / JNZ 0008
        //      / INX D / JMP 0008
        const char* send = "3E 03 D3 12 3E 15 D3 12 DB 12 E6 02 CA 11 00 D3 13 "
                           "23 7C B5 C2 08 00 13 C3 08 00";
        const Run   sender = run(/*idle=*/true, send, /*untilNap=*/false);
        CHECK(sender.passes > 0, "precondition: the sender ran");
        CHECK(sender.naps == 0, "a guest sending on port B never naps");
    }
}

// ---------------------------------------------------------------------------
// THE THROTTLE'S BASELINE (cli/monitor.h, CrystalPacer).
//
// The guest can change the crystal during a run (SIMCLK, #918). The throttle kept the rate
// and the baseline from the start of the run, so a switch from flat out to 2 MHz counted
// every flat-out T-state at 2 MHz and slept for all of them. Driven with synthetic T-states
// and wall times: no clock, no sleep.
// ---------------------------------------------------------------------------
void test_crystal_pacer() {
    using clk = CrystalPacer::clk;
    const clk::time_point t0{};
    auto at = [&](double s) {
        return t0 + std::chrono::duration_cast<clk::duration>(std::chrono::duration<double>(s));
    };
    auto near = [](double a, double b) { return a > b - 1e-6 && a < b + 1e-6; };

    SECTION("CrystalPacer: steady pacing at one crystal");
    {
        CrystalPacer p;
        p.start(0, 2000000, at(0));
        // 1,000,000 T-states at 2 MHz are 0.5 s. 0.1 s of wall time has gone.
        CHECK(near(p.sleepFor(1000000, 2000000, at(0.1)), 0.4), "ahead -> sleep the difference");
        CHECK(p.sleepFor(1000000, 2000000, at(0.6)) == 0, "behind wall time -> no sleep");
    }

    SECTION("CrystalPacer: flat out never sleeps");
    {
        CrystalPacer p;
        p.start(0, 0, at(0));
        CHECK(p.sleepFor(500000000, 0, at(0.01)) == 0, "hz 0 is flat out");
    }

    SECTION("CrystalPacer: flat out, then 2 MHz, owes nothing for the flat-out work");
    {
        CrystalPacer p;
        p.start(0, 0, at(0));
        // A flat-out build: 100,000,000 T-states in 1 s of wall time.
        CHECK(p.sleepFor(100000000, 0, at(1.0)) == 0, "flat out");
        // The guest asks for 2 MHz. At the old baseline this is a 49 s sleep.
        CHECK(p.sleepFor(100000000, 2000000, at(1.0)) == 0, "the switch itself starts a new baseline");
        // 2,000 more T-states at 2 MHz are 1 ms.
        CHECK(near(p.sleepFor(100002000, 2000000, at(1.0)), 0.001),
              "paced from the switch, not from the start of the run");
    }

    SECTION("CrystalPacer: 2 MHz, then 4 MHz, paces at the new rate");
    {
        CrystalPacer p;
        p.start(0, 2000000, at(0));
        CHECK(near(p.sleepFor(2000000, 2000000, at(0.5)), 0.5), "1 s owed at 2 MHz, 0.5 s gone");
        CHECK(p.sleepFor(2000000, 4000000, at(1.0)) == 0, "new crystal, new baseline");
        CHECK(near(p.sleepFor(6000000, 4000000, at(1.0)), 1.0), "4,000,000 T-states at 4 MHz are 1 s");
    }
}

// The achieved crystal, as the reflection layer sees it: read-only, and the run loop's
// measurement reaches it through the CpuCard seam -- not the wall-clock timing itself
// (that needs a run loop and a real clock), but the plumbing SHOW depends on.
static std::string cliProp(Board& b, const std::string& name) {
    for (Property& p : b.properties())
        if (p.name == name) return p.get().text(p.radix);
    return "(no such property)";
}

void test_achieved_hz() {
    SECTION("achieved_hz: the crystal you got, read-only, reached through CpuCard");

    std::string err;
    Machine     m;
    Board*      cpu = m.add("8080", "cpu0", err);
    CHECK(cpu != nullptr, "a CPU card goes in");

    // The run loop finds the CARD, not just the running core, to hand back what it
    // measured. cpuCard() must be that same board.
    CpuCard* card = m.cpuCard();
    CHECK(card != nullptr, "cpuCard() finds the CPU card");
    CHECK(dynamic_cast<Board*>(card) == cpu, "...and it is the very board we added");

    // Before it has run, the honest answer is 0 -- "not measured", not a missing value.
    CHECK(cliProp(*cpu, "achieved_hz") == "0", "achieved_hz reads 0 until the machine runs");
    CHECK(card->achievedHz() == 0, "...and the card agrees");

    // The run loop's report is what SHOW then reads back -- the same number, through the
    // reflection layer that SHOW and the MCP server use, so the test cannot see a value
    // the operator cannot.
    card->reportAchievedHz(1500000);
    CHECK(cliProp(*cpu, "achieved_hz") == "1500000", "a reported rate shows through the property");
    CHECK(card->achievedHz() == 1500000, "...and reportAchievedHz round-trips");

    // READ-ONLY IS THE ABSENCE OF A SETTER, and the ONE property path enforces it: you
    // cannot SET a measurement, and CONFIG SAVE will not write one back (config/toml.cpp).
    CHECK(!setProperty(*cpu, "achieved_hz", "42", err),
          "achieved_hz is read-only -- SET is refused");
    CHECK(card->achievedHz() == 1500000, "...and the refused SET did not perturb it");

    // A backplane with no processor has no crystal to have achieved anything.
    Machine bare;
    CHECK(bare.cpuCard() == nullptr, "no CPU card -> cpuCard() is null, like cpu()");

    // -----------------------------------------------------------------------
    // LOAD and SAVE: FORMAT=, and ROM (DESIGN.md 10.2)
    //
    // FORMAT= was ADVERTISED IN THE HELP AND PARSED NOWHERE -- you could type
    // FORMAT=HEX and it was dropped on the floor without a word. ROM replaced
    // `RAW <id>`: same burner, no board id, no board-local offsets.
    // -----------------------------------------------------------------------
    SECTION("LOAD/SAVE -- FORMAT= overrides, and ROM programs a ROM");
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "altairsim-loadtest";
        std::error_code ec;
        fs::create_directories(dir, ec);
        const std::string hex = (dir / "img.hex").generic_string();
        const std::string srec = (dir / "img.txt").generic_string();
        const std::string dat = (dir / "out.dat").generic_string();

        {
            std::ofstream f(hex);
            f << ":02010000AABB98\n:00000001FF\n";  // AA BB at 0100
        }
        {
            // The same CC DD at 0400, but as Motorola S-records. The .txt name
            // hides it from the sniff so FORMAT=SREC has to do the work.
            std::ofstream f(srec);
            f << "S1050400CCDD4D\nS9030000FC\n";  // CC DD at 0400
        }

        Machine mm;
        Monitor mon(mm);
        std::ostringstream o;
        mon.exec("BOARDS ADD 8080 cpu0", o);
        mon.exec("BOARDS ADD memory mem0", o);
        mon.exec("REGION ADD mem0 type=ram at=0 size=32K", o);
        // dbl is a HEX file and places ITSELF at FF00, so the region must say FF00 --
        // ask for anywhere else and REGION ADD refuses. Check the socket really exists:
        // every ROM assertion below would pass just as happily against an unmapped hole,
        // which is exactly the false pass this test shipped with for ten minutes.
        std::ostringstream rr;
        mon.exec("REGION ADD mem0 type=rom at=FF00 mount=builtin:dbl", rr);
        CHECK(rr.str().find("rom") != std::string::npos && rr.str().find("FF00") != std::string::npos,
              "the ROM socket is real and populated -- not an unmapped hole");

        // AT relocates a HEX file to where you said, through the monitor.
        std::ostringstream a1;
        mon.exec("LOAD " + hex + " AT 200", a1);
        CHECK(mm.bus.memRead(0x0200) == 0xAA && mm.bus.memRead(0x0201) == 0xBB,
              "LOAD ... AT relocates a HEX file to the address you asked for");

        // FORMAT=BIN forces the same file to load as the literal text it is.
        std::ostringstream a2;
        mon.exec("LOAD " + hex + " AT 300 FORMAT=BIN", a2);
        CHECK(mm.bus.memRead(0x0300) == ':',
              "FORMAT=BIN overrides the sniff -- the file loads as the ASCII it literally is");

        // FORMAT=SREC forces the S-record reader even when the name (.txt) hides it
        // from the sniff -- the Motorola-world counterpart to Intel HEX.
        std::ostringstream a3;
        mon.exec("LOAD " + srec + " FORMAT=SREC", a3);
        CHECK(mm.bus.memRead(0x0400) == 0xCC && mm.bus.memRead(0x0401) == 0xDD,
              "FORMAT=SREC reads a Motorola S-record file the sniff would have missed");

        // A format that is none of the three is refused, not ignored.
        std::ostringstream a4;
        mon.exec("LOAD " + hex + " FORMAT=OINK", a4);
        CHECK(a4.str().find("BIN, HEX or SREC") != std::string::npos,
              "an unknown FORMAT= is refused and the message names the three it takes");

        // THROUGH THE BUS, A ROM DOES NOT TAKE THE WRITE. It never answers the cycle.
        uint8_t romWas = mm.bus.memRead(0xFF00);
        std::ostringstream b1;
        mon.exec("LOAD " + hex + " AT FF00", b1);
        CHECK(mm.bus.memRead(0xFF00) == romWas, "a plain LOAD does not reach a ROM...");
        CHECK(b1.str().find("landed nowhere") != std::string::npos,
              "...and it SAYS SO rather than half-loading in silence");
        CHECK(b1.str().find("LOAD") != std::string::npos && b1.str().find("ROM") != std::string::npos,
              "...and it names the thing that would have worked");

        // ...and the burner does.
        std::ostringstream b2;
        mon.exec("LOAD " + hex + " AT FF00 ROM", b2);
        CHECK(mm.bus.memRead(0xFF00) == 0xAA && mm.bus.memRead(0xFF01) == 0xBB,
              "LOAD ... ROM programs it: the operator can write ROM, the guest cannot");

        // Nobody home is a different bug from a ROM, and it says which.
        std::ostringstream b3;
        mon.exec("LOAD " + hex + " AT 9000 ROM", b3);
        CHECK(b3.str().find("no board answers here") != std::string::npos,
              "burning where no chip exists says so, and does not invent one");

        // DEPOSIT is the panel switch and keeps its own honesty; ROM is the override.
        std::ostringstream c1;
        mon.exec("DEPOSIT FF10 42", c1);
        CHECK(mm.bus.memRead(0xFF10) != 0x42, "DEPOSIT is a bus write, so a ROM ignores it");
        std::ostringstream c2;
        mon.exec("DEPOSIT FF10 42 ROM", c2);
        CHECK(mm.bus.memRead(0xFF10) == 0x42, "DEPOSIT ... ROM programs it");

        // SAVE: the NAME decides, FORMAT= overrides. It cannot sniff -- there is no
        // file yet -- so this is the other half of LOAD's rule, not the same half.
        std::ostringstream d1;
        mon.exec("SAVE " + dat + " 200-201", d1);
        CHECK(d1.str().find("(bin)") != std::string::npos, "a name that is not .hex saves binary");
        std::ostringstream d2;
        mon.exec("SAVE " + dat + " 200-201 FORMAT=HEX", d2);
        CHECK(d2.str().find("(hex)") != std::string::npos, "...and FORMAT=HEX overrides the name");
        {
            std::ifstream f(dat);
            std::string first;
            std::getline(f, first);
            CHECK(!first.empty() && first[0] == ':',
                  "...and what landed on disk really is Intel HEX, not just a label");
        }

        // OCTAL is the third, WRITE-ONLY format: a .OCT name picks it, FORMAT=OCTAL
        // overrides, and the bytes are split-octal addresses + octal 000-377, eight to
        // a line -- always octal whatever base the console prints in. LOAD never reads
        // it back; this test only asserts what SAVE writes.
        mm.bus.memWrite(0x0200, 0x3E);  // 076
        mm.bus.memWrite(0x0201, 0x41);  // 101
        const std::string oct = (dir / "img.oct").generic_string();
        std::ostringstream d3;
        mon.exec("SAVE " + oct + " 200-201", d3);
        CHECK(d3.str().find("(octal)") != std::string::npos, "a .OCT name saves octal");
        {
            std::ifstream f(oct);
            std::string hdr, row;
            std::getline(f, hdr);
            std::getline(f, row);
            CHECK(hdr.rfind("; altairsim octal image", 0) == 0,
                  "...the file opens with the octal header comment");
            CHECK(row == "002 000  076 101",
                  "...split-octal address, two spaces, octal bytes -- and it really is octal");
        }
        std::ostringstream d4;
        mon.exec("SAVE " + dat + " 200-201 FORMAT=OCTAL", d4);
        CHECK(d4.str().find("(octal)") != std::string::npos,
              "...and FORMAT=OCTAL overrides a name that is not .oct");
        std::ostringstream d5;
        mon.exec("SAVE " + dat + " 200-201 FORMAT=DECIMAL", d5);
        CHECK(d5.str().find("BIN, HEX, OCTAL, PRN or ASM") != std::string::npos,
              "...and an unknown FORMAT names all five");

        // PRN is the fourth, WRITE-ONLY format (issue #176): a .PRN or .LST name picks
        // it, FORMAT=PRN overrides, and the file is the DISASM listing -- address,
        // object bytes, mnemonic -- written for reading, not loading. The bytes at 0200
        // are 3E 41, which is MVI A,41; the listing must decode them as such.
        const std::string prnf = (dir / "img.prn").generic_string();
        std::ostringstream d6;
        mon.exec("SAVE " + prnf + " 200-201", d6);
        CHECK(d6.str().find("(listing)") != std::string::npos, "a .PRN name saves a listing");
        {
            std::ifstream f(prnf);
            std::string hdr, row;
            std::getline(f, hdr);
            std::getline(f, row);
            CHECK(hdr.rfind("; altairsim disassembly", 0) == 0,
                  "...the file opens with the disassembly header comment");
            CHECK(row.rfind("0200", 0) == 0 && row.find("3E 41") != std::string::npos &&
                      row.find("MVI A,41") != std::string::npos,
                  "...and the listing decodes 3E 41 at 0200 as MVI A,41");
        }
        std::ostringstream d7;
        mon.exec("SAVE " + dat + " 200-201 FORMAT=PRN", d7);
        CHECK(d7.str().find("(listing)") != std::string::npos,
              "...and FORMAT=PRN overrides a name that is not .prn/.lst");

        // A listing needs a decoder, so a machine with no CPU refuses it BEFORE it
        // truncates the file -- and it names the formats that would have worked.
        Machine noCpu;
        Monitor mc(noCpu);
        std::ostringstream ne;
        mc.exec("BOARDS ADD memory mem0", ne);
        mc.exec("REGION ADD mem0 type=ram at=0 size=1K", ne);
        std::ostringstream d8;
        mc.exec("SAVE " + dat + " 0-1 FORMAT=PRN", d8);
        CHECK(d8.str().find("no CPU") != std::string::npos,
              "a .PRN with no CPU to disassemble is refused, not written empty");

        // ASM is source, 8080 only (issue #1083, DESIGN.md 10.3.3). 0100 is CALL 0106 / RET,
        // then data, then the RET at 0106. test_asmsource.cpp checks the text itself.
        {
            const uint8_t code[] = {0xCD, 0x06, 0x01, 0xC9, 0x08, 0xE9, 0xC9};
            for (uint16_t i = 0; i < sizeof code; ++i) mm.bus.memWrite((uint16_t)(0x0100 + i), code[i]);
            const std::string asmf = (dir / "img.asm").generic_string();
            auto save = [](Monitor& to, const std::string& args) {
                std::ostringstream said;
                to.exec("SAVE " + args, said);
                return said.str();
            };
            auto slurp = [](const std::string& path) {
                std::ifstream in(path, std::ios::binary);
                return std::string(std::istreambuf_iterator<char>(in), {});
            };

            std::string r = save(mon, asmf + " 100-106");
            CHECK(r.find("(asm)") != std::string::npos, "a .ASM name saves source");
            CHECK(r.find("5 of 7 bytes are code. DB: 0104-0105") != std::string::npos,
                  "...traced from the start of the range, and the DB range is printed");
            CHECK(slurp(asmf).find("L0100:\tCALL\tL0106\r\n") != std::string::npos,
                  "...and the file is source with CR LF line ends");
            r = save(mon, asmf + " 100-106 ENTRY=100,105");
            CHECK(r.find("6 of 7 bytes are code. DB: 0104\n") != std::string::npos,
                  "ENTRY= takes a list, and a one-byte DB range prints once");
            CHECK(r.find("PCHL at 0105 was not followed.\n") != std::string::npos,
                  "...and the PCHL is reported");
            r = save(mon, asmf + " 100-106 ENTRY=100,104");
            CHECK(r.find("undocumented opcode: 0104") != std::string::npos,
                  "...and so is an undocumented opcode");
            r = save(mon, dat + " 100-106 FORMAT=ASM cpu=8080 entry=100");
            CHECK(r.find("(asm)") != std::string::npos, "FORMAT=ASM overrides the name, in any case");
            r = save(mon, asmf + " 100-106 FORMAT=BIN");
            CHECK(r.find("(bin)") != std::string::npos && slurp(asmf).size() == 7,
                  "...and FORMAT=BIN overrides .ASM");

            // Each refusal comes before the file is opened, so the 7 bytes are still there.
            struct { const char* args; const char* why; } bad[] = {
                {" 100-106 ENTRY=107", "ENTRY 0107 is not in 0100-0106"},
                {" 100-106 ENTRY=FF", "ENTRY 00FF is not in 0100-0106"},
                {" 100-106 ENTRY=100,", "ENTRY= has an address missing"},
                {" 100-106 ENTRY=", "ENTRY= has an address missing"},
                {" 100-106 ENTRY=100, 105", "ENTRY= has an address missing"},
                {" 100-106 ENTRY=NOSUCH", "not a number"},
                {" 100-106 ENTRY 105", "SAVE does not know 'ENTRY'"},
                {" 100-106 CPU=Z80", "CPU=Z80?"},
                {" 100-106 FORMAT=HEX ENTRY=100", "ENTRY= is for source"},
                {" 100-106 CPU=8080 FORMAT=PRN", "CPU= is for source"},
            };
            for (const auto& b : bad) {
                r = save(mon, asmf + b.args);
                CHECK(r.find(b.why) != std::string::npos && r.find("saved") == std::string::npos,
                      ("SAVE x.asm" + std::string(b.args) + " is refused: " + r).c_str());
                CHECK(slurp(asmf).size() == 7, "...and the file is not touched");
            }

            r = save(mc, asmf + " 0-1");
            CHECK(r.find("no CPU") != std::string::npos && r.find("add CPU=8080") != std::string::npos,
                  "with no CPU, it is refused, and the message says what to add");
            CHECK(slurp(asmf).size() == 7, "...and the file is not touched");
            r = save(mc, asmf + " 0-1 CPU=8080");
            CHECK(r.find("(asm)") != std::string::npos, "...and CPU=8080 is enough");

            for (const char* cpuType : {"z80", "8085"}) {
                Machine other;
                Monitor mo(other);
                std::ostringstream added;
                mo.exec("BOARDS ADD " + std::string(cpuType) + " cpu0", added);
                r = save(mo, asmf + " 0-1");
                CHECK(r.find("SAVE writes source for the 8080 only") != std::string::npos &&
                          r.find("add CPU=8080") != std::string::npos,
                      (std::string(cpuType) + " is refused: " + added.str() + r).c_str());
            }
        }

        // A start record is reported, and LOAD leaves the PC alone. The message said
        // "(no CPU yet)" on every machine, a CPU or not (#996).
        const std::string startHex = (dir / "start.hex").generic_string();
        {
            std::ofstream f(startHex);
            f << ":02010000AABB98\n:0400000500000100F6\n:00000001FF\n";  // start 0100
        }
        mon.exec("EXAMINE 0", o);  // PC = 0000, so a PC set by LOAD would show
        std::ostringstream s1;
        mon.exec("LOAD " + startHex, s1);
        CHECK(s1.str().find("start address 0100 (the PC is not set)") != std::string::npos,
              "LOAD reports a HEX start address and says the PC is not set");
        CHECK(s1.str().find("no CPU") == std::string::npos,
              "LOAD on a machine with a CPU does not say there is no CPU");
        CHECK(mm.cpu() && mm.cpu()->pc() == 0x0000, "LOAD does not move the PC to the start address");

        fs::remove_all(dir, ec);
    }

    SECTION("SYMBOLS -- load, merge, REPLACE, reference by name, and refuse a relocatable");
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "altairsim-symtest";
        std::error_code ec;
        fs::create_directories(dir, ec);
        const std::string prn   = (dir / "prog.PRN").generic_string();
        const std::string sym   = (dir / "prog.SYM").generic_string();
        const std::string reloc = (dir / "reloc.PRN").generic_string();

        // A .PRN with the real column geometry: an EQU (BDOS, '=' in column 7) and two
        // labels (START, LOOP). CRLF, because these are CP/M files.
        {
            std::ofstream f(prn, std::ios::binary);
            f << " 0005 =         BDOS\tEQU\t5\r\n"
                 " 0100 314201    START:\tLXI\tSP,STACK\r\n"
                 " 0106 7E        LOOP:\tMOV\tA,M\r\n";
        }
        // The exact bytes DR MAC writes: HHHH NAME, tab-separated, ^Z-padded.
        {
            std::ofstream f(sym, std::ios::binary);
            f << "0005 BDOS\t0200 OTHER\t0100 START\r\n\x1a\x1a";
        }
        // A relocatable value carries a trailing apostrophe in the object field.
        {
            std::ofstream f(reloc, std::ios::binary);
            f << "\tMACRO-80 3.44\t09-Dec-81\tPAGE\t1\r\n"
                 "  0000'   C3 0000               START:\tJMP\t0\r\n";
        }

        Machine mm;
        Monitor mon(mm);
        std::ostringstream o;
        mon.exec("BOARDS ADD 8080 cpu0", o);
        mon.exec("BOARDS ADD memory mem0", o);
        mon.exec("REGION ADD mem0 type=ram at=0 size=32K", o);

        std::ostringstream s1;
        mon.exec("SYMBOLS LOAD " + prn, s1);
        CHECK(s1.str().find("3 symbol") != std::string::npos, "the .PRN loads its three symbols");

        // DISASM reads symbolic once they are loaded. Lay down CALL 0005 / JMP 0106 /
        // MVI A,05 at the START label and disassemble it: BDOS (an EQU-address) names
        // the CALL, LOOP (a label) names the JMP, START and LOOP each head their own
        // line -- and the *byte* operand 05 stays a number even though BDOS equals 5,
        // because only a 16-bit operand is an address.
        mon.exec("DEPOSIT 0100 CD 05 00 C3 06 01 3E 05", o);
        std::ostringstream dis;
        mon.exec("DISASM 0100 3", dis);
        const std::string dtext = dis.str();
        CHECK(dtext.find("\nSTART:\n") != std::string::npos || dtext.compare(0, 7, "START:\n") == 0,
              "the START label heads its own line");
        CHECK(dtext.find("CALL BDOS") != std::string::npos, "CALL 0005 reads as CALL BDOS");
        CHECK(dtext.find("JMP LOOP") != std::string::npos, "JMP 0106 reads as JMP LOOP");
        CHECK(dtext.find("LOOP:\n") != std::string::npos, "the LOOP label heads its line where it lands");
        CHECK(dtext.find("MVI A,05") != std::string::npos && dtext.find("MVI A,BDOS") == std::string::npos,
              "a byte operand stays a number -- 05 is not the EQU BDOS");

        // A symbol resolves anywhere a true address is typed. BREAK names the address it set.
        std::ostringstream b1;
        mon.exec("BREAK START", b1);
        CHECK(b1.str().find("0100") != std::string::npos, "BREAK START breaks at 0100");

        // And an EQU resolves too -- EXAMINE reads the byte at the EQU's value.
        std::ostringstream e1;
        mon.exec("EXAMINE BDOS", e1);
        CHECK(e1.str().find("0005") != std::string::npos, "EXAMINE BDOS looks at 0005");

        // SHOW SYMBOLS lists them; the EQU is flagged, the label is not.
        std::ostringstream sh;
        mon.exec("SHOW SYMBOLS", sh);
        CHECK(sh.str().find("START") != std::string::npos && sh.str().find("0100") != std::string::npos,
              "SHOW SYMBOLS lists the label");
        std::ostringstream shp;
        mon.exec("SHOW SYMBOLS LO*", shp);
        CHECK(shp.str().find("LOOP") != std::string::npos && shp.str().find("START") == std::string::npos,
              "SHOW SYMBOLS <glob> filters");

        // Merge: the .SYM shares BDOS and START (redefined) and adds OTHER.
        std::ostringstream s2;
        mon.exec("SYMBOLS LOAD " + sym, s2);
        CHECK(s2.str().find("redefined") != std::string::npos, "a merge reports the redefinitions");
        std::ostringstream e2;
        mon.exec("EXAMINE OTHER", e2);
        CHECK(e2.str().find("0200") != std::string::npos, "the merged-in OTHER resolves to 0200");

        // A file that only moves names we already have is in the saved machine too. Without
        // it, the saved file loads back with START at its old address.
        const std::string moved = (dir / "moved.SYM").generic_string();
        {
            std::ofstream f(moved, std::ios::binary);
            f << "0300 START\r\n\x1a";
        }
        mon.exec("SYMBOLS LOAD " + moved, o);
        CHECK(saveTomlText(mm).find("SYMBOLS LOAD \\\"" + moved) != std::string::npos,
              "CONFIG SAVE names a symbol file that only redefined names");

        // CONFIG SAVE and a file that `startup` names too: the saved list must load the files in
        // the order they were loaded here, and must not take one name for a part of another.
        {
            auto symbolLines = [](Machine& saved) {
                std::istringstream in(saveTomlText(saved));
                std::string all, row;
                while (std::getline(in, row))
                    if (row.find("SYMBOLS LOAD") != std::string::npos) all += row + "\n";
                return all;
            };
            auto quoted = [](const std::string& path) {
                return "  \"SYMBOLS LOAD \\\"" + path + "\\\"\",\n";
            };
            Machine m3;
            Monitor mon3(m3);
            mon3.exec("STARTUP ADD SYMBOLS LOAD \"" + sym + "\"", o);
            mon3.exec("SYMBOLS LOAD " + sym, o);
            CHECK(symbolLines(m3) == quoted(sym), "a file that startup loads is not doubled");
            mon3.exec("SYMBOLS LOAD " + moved, o);
            CHECK(symbolLines(m3) == quoted(sym) + quoted(moved), "a later file follows startup");
            mon3.exec("SYMBOLS LOAD " + sym, o);
            CHECK(symbolLines(m3) == quoted(sym) + quoted(moved) + quoted(sym),
                  "a startup file loaded again after another is saved after it");

            Machine m4;
            Monitor mon4(m4);
            mon4.exec("STARTUP ADD SYMBOLS LOAD " + moved + ".old", o);
            mon4.exec("SYMBOLS LOAD " + moved, o);
            CHECK(symbolLines(m4).find(quoted(moved)) != std::string::npos,
                  "a file whose name is part of a startup file's name is saved");
        }

        // REPLACE clears first: after it, LOOP (from the .PRN) is gone.
        std::ostringstream s3;
        mon.exec("SYMBOLS LOAD " + sym + " REPLACE", s3);
        std::ostringstream sh2;
        mon.exec("SHOW SYMBOLS LOOP", sh2);
        CHECK(sh2.str().find("no symbol matches") != std::string::npos,
              "REPLACE cleared the .PRN symbols");

        // A relocatable listing is REFUSED, by the line, and nothing is loaded from it.
        std::ostringstream s4;
        mon.exec("SYMBOLS LOAD " + reloc, s4);
        CHECK(s4.str().find("relocatable") != std::string::npos, "a relocatable .PRN is refused");
        CHECK(s4.str().find("line 2") != std::string::npos, "and the line is named");

        // Refused with REPLACE, it clears nothing: OTHER (from the .SYM) still resolves.
        std::ostringstream s5;
        mon.exec("SYMBOLS LOAD " + reloc + " REPLACE", s5);
        CHECK(s5.str().find("relocatable") != std::string::npos, "REPLACE does not get it loaded");
        std::ostringstream e3;
        mon.exec("EXAMINE OTHER", e3);
        CHECK(e3.str().find("0200") != std::string::npos, "and the symbols from before are kept");

        // CLEAR empties it.
        mon.exec("SYMBOLS CLEAR", o);
        std::ostringstream sh3;
        mon.exec("SHOW SYMBOLS", sh3);
        CHECK(sh3.str().find("no symbols loaded") != std::string::npos, "SYMBOLS CLEAR empties the table");

        // A symbol no longer defined is not silently zero -- the reference fails to parse.
        std::ostringstream b2;
        mon.exec("BREAK START", b2);
        CHECK(b2.str().find("0100") == std::string::npos, "and a cleared name no longer resolves");

        fs::remove_all(dir, ec);
    }

    SECTION("closing the video window stops the guest and hands back the monitor");
    {
        // A window nobody has closed answers no forever; one that has been closed
        // says so ONCE. That is the whole contract SdlDisplay implements against a
        // real close box, minus SDL -- so this runs headless, on every platform.
        struct ClosableDisplay : NullDisplay {
            bool closed = false;
            bool takeQuitRequest() override {
                bool q = closed;
                closed = false;
                return q;
            }
        };
        ClosableDisplay disp;
        Monitor::setDisplay(&disp);

        Machine mw;
        Monitor monW(mw);
        std::ostringstream sw;
        monW.exec("BOARDS ADD 8080 cpu0", sw);
        monW.exec("BOARDS ADD memory mem0", sw);
        monW.exec("SET mem0 fill=zero", sw);
        monW.exec("REGION ADD mem0 type=ram at=0 size=64K", sw);
        monW.exec("POWER ON", sw);

        // 0200: JMP 0200 -- a guest that will NEVER stop on its own. If the close box
        // is not read, this test hangs rather than fails, which is the honest shape:
        // the bug is that nothing stops the run.
        monW.exec("DEPOSIT 0200 C3 00 02", sw);
        // 0300: HLT -- the same machine, stopping for a reason of its own.
        monW.exec("DEPOSIT 0300 76", sw);

        {
            disp.closed = true;
            std::ostringstream out;
            monW.exec("EX 0200", sw);
            monW.exec("RUN", out);
            CHECK(out.str().find("window closed") != std::string::npos,
                  "closing the window stops the run, and the monitor says so");
            CHECK(mw.cpu()->pc() == 0x0200,
                  "and the machine is exactly where it was -- RUN resumes it");
            // Same family as ATTN: the operator stopped it, so there is no work to
            // tally. A tally here would read as though the guest had finished.
            CHECK(out.str().find("instructions,") == std::string::npos,
                  "an operator stop prints no instruction tally");
        }

        {
            // CONSUMING. One click stops one run: the next RUN must stop for its own
            // reason, not inherit a stale close. This is the bug takeAttn() already
            // learned to avoid.
            std::ostringstream out;
            monW.exec("EX 0300", sw);
            monW.exec("RUN", out);
            CHECK(out.str().find("window closed") == std::string::npos,
                  "the close is consumed -- it cannot stop the NEXT run too");
            CHECK(out.str().find("HLT") != std::string::npos,
                  "which leaves the guest free to stop for its own reason");
        }

        // setDisplay is a process-global. Put it back, or every test that runs after
        // this one inherits a pointer to a destroyed stack object.
        Monitor::setDisplay(nullptr);
    }

    SECTION("the window is named after the MACHINE, and renaming the machine renames it");
    {
        // The board that draws cannot answer this: the same VDM-1 is the screen of a
        // bare `vdm1` and of a Sol-20, so the run loop publishes the machine's name
        // instead (host/display.h). What SdlDisplay does with the string is SDL's
        // business; that it is TOLD, and told again when the machine changes, is not.
        struct TitledDisplay : NullDisplay {
            std::string title;
            int         calls = 0;
            void setTitle(const std::string& t) override { title = t; ++calls; }
        };
        TitledDisplay disp;
        Monitor::setDisplay(&disp);

        Machine mt;
        mt.name = "sol20";
        Monitor monT(mt);
        std::ostringstream st;
        monT.exec("BOARDS ADD 8080 cpu0", st);
        monT.exec("BOARDS ADD memory mem0", st);
        monT.exec("SET mem0 fill=zero", st);
        monT.exec("REGION ADD mem0 type=ram at=0 size=1K", st);
        monT.exec("POWER ON", st);
        monT.exec("DEPOSIT 0100 76", st);  // HLT -- stops on its own

        CHECK(disp.calls == 0, "nothing is published before the guest has ever been run");

        monT.exec("EX 0100", st);
        monT.exec("RUN", st);
        CHECK(disp.title == "sol20", "starting the guest names the window after the machine");

        // THE POINT OF PUBLISHING RATHER THAN WIRING. CONFIG LOAD replaces the machine
        // wholesale, and it can do it with the window still open -- so a name captured
        // once would leave the window claiming to be a machine that no longer exists.
        mt.name = "cuter";
        monT.exec("RESET", st);  // the HLT holds until RESET (#770)
        monT.exec("EX 0100", st);
        monT.exec("RUN", st);
        CHECK(disp.title == "cuter", "and the next run re-publishes it, so a swap is caught");

        Monitor::setDisplay(nullptr);
    }

    SECTION("stopping the guest hands the keyboard back to the terminal");
    {
        // The video window is an input device, so clicking it takes the keyboard --
        // and then the guest stops and the monitor prompts into a terminal that cannot
        // be typed into (host/display.h). What a windowed host DOES about that is the
        // platform layer's business and is macOS-only; that the run loop ASKS, on every
        // stop, is this layer's and is testable everywhere.
        struct FocusDisplay : NullDisplay {
            int yields = 0;
            void yieldFocus() override { ++yields; }
        };
        FocusDisplay disp;
        Monitor::setDisplay(&disp);

        Machine mf;
        Monitor monF(mf);
        std::ostringstream sf;
        monF.exec("BOARDS ADD 8080 cpu0", sf);
        monF.exec("BOARDS ADD memory mem0", sf);
        monF.exec("SET mem0 fill=zero", sf);
        monF.exec("REGION ADD mem0 type=ram at=0 size=1K", sf);
        monF.exec("POWER ON", sf);
        monF.exec("DEPOSIT 0100 76", sf);  // HLT -- stops on its own

        CHECK(disp.yields == 0, "nothing is asked of the window before a run");

        monF.exec("EX 0100", sf);
        monF.exec("RUN", sf);
        CHECK(disp.yields == 1, "a guest that stops gives the keyboard back");

        // EVERY stop of a RUN, not just the close box: a breakpoint and a HLT leave you
        // at the same prompt with the same window in front of it, and this one was a HLT.
        monF.exec("RESET", sf);  // the HLT holds until RESET (#770)
        monF.exec("EX 0100", sf);
        monF.exec("RUN", sf);
        CHECK(disp.yields == 2, "and again on the next stop -- it is not a once-per-session thing");

        // STEP is NOT one of these, and that is not an oversight. It never enters the
        // run loop -- it drives the debugger an instruction at a time and never takes
        // the terminal, pumps a board or polls the window -- so there is no moment at
        // which the window could have taken the keyboard for it to be given back.
        monF.exec("RESET", sf);
        monF.exec("STEP", sf);
        CHECK(disp.yields == 2, "a STEP does not run the guest, so it has nothing to give back");

        // ...UNLESS THE WINDOW IS MEANT TO HAVE THE KEYBOARD. The run loop still asks
        // on every stop; what changes is the answer the display gives, which is where
        // the policy belongs -- the run loop has no business knowing about windows.
        Display::setFocusPolicy(true);
        monF.exec("RESET", sf);
        monF.exec("EX 0100", sf);
        monF.exec("RUN", sf);
        CHECK(disp.yields == 3, "the run loop asks regardless -- the display decides");
        Display::setFocusPolicy(false);

        Monitor::setDisplay(nullptr);
    }

    SECTION("the video window's focus is a display setting, not a board's");
    {
        // A 1975 video card has no opinion about window managers, and a machine with
        // two of them still has one operator with one keyboard -- so this is the
        // display's, alongside the console's own transforms, and it answers even in a
        // build with no video at all (host/display.h).
        CHECK(!Display::focusPolicy(), "a window opens behind the console by default");

        Machine md;
        Monitor monD(md);
        std::ostringstream sd;

        monD.exec("SET DISPLAY focus=on", sd);
        CHECK(Display::focusPolicy(), "SET DISPLAY reaches it");

        sd.str("");
        monD.exec("SHOW DISPLAY", sd);
        CHECK(sd.str().find("focus") != std::string::npos, "and SHOW DISPLAY reports it");

        // A bad value is refused by the same Property layer as everything else, which
        // is the point of it being a Property and not a flag parsed here.
        sd.str("");
        monD.exec("SET DISPLAY focus=maybe", sd);
        CHECK(Display::focusPolicy(), "a value that does not parse leaves it alone");

        sd.str("");
        monD.exec("SET DISPLAY nosuchkey=1", sd);
        CHECK(sd.str().find("nosuchkey") != std::string::npos, "and an unknown key is named");

        // THE REASON IT IS ANSWERABLE BEFORE A WINDOW EXISTS: a machine file says what
        // it wants at load time, and the window does not open until the first frame.
        Display::setFocusPolicy(false);
        Machine mc;
        std::string perr;
        CHECK(loadTomlText("[display]\nfocus = true\n", "test", mc, perr),
              "a machine file can ask for it");
        CHECK(Display::focusPolicy(), "and it takes effect with no window in sight");

        Display::setFocusPolicy(false);  // a process-wide setting: put it back
    }

    SECTION("SHOW MACHINE <name> is a read, and MACHINE none is the -n machine (#864)");
    {
        const HostSettings before = saveHostSettings();
        Machine            mh;
        Monitor            monH(mh);
        std::ostringstream sh;
        auto strip = [] { return storedText(Console::instance().properties(), "strip7out", "?"); };

        // basic4k says strip7out = true. Loading it to print it set that on the live console.
        monH.exec("SET CONSOLE strip7out=off", sh);
        monH.exec("SHOW MACHINE basic4k", sh);
        CHECK(sh.str().find("basic4k") != std::string::npos, "SHOW MACHINE prints the built-in");
        CHECK(strip() == "false", "...and it leaves the live console as it was");

        monH.exec("SET CONSOLE strip7out=on", sh);
        monH.exec("SET CONSOLE history=33", sh);
        monH.exec("SET DISPLAY crt=on", sh);
        TerminalStream::settings().strip7in = true;
        monH.exec("MACHINE none", sh);
        CHECK(strip() == "false" && !Display::crt() && !TerminalStream::settings().strip7in,
              "MACHINE none has the default host settings, as -n does");
        CHECK(storedText(Console::instance().properties(), "history", "?") == "33",
              "...and it keeps the operator's history");

        restoreHostSettings(before);
    }

    SECTION("the CRT look is a display setting, opt-in, and answerable before a window");
    {
        // Painting the window like the original tube (scan lines + the 4:3 stretch) is purely
        // how the HOST presents an existing frame -- no board sees it -- so it lives on the
        // display alongside focus, and answers even in a build with no video (host/display.h).
        CHECK(!Display::crt(), "crisp integer scaling is the default");

        Machine mr;
        Monitor monR(mr);
        std::ostringstream sr;

        monR.exec("SET DISPLAY crt=on", sr);
        CHECK(Display::crt(), "SET DISPLAY reaches it");

        sr.str("");
        monR.exec("SHOW DISPLAY", sr);
        CHECK(sr.str().find("crt") != std::string::npos, "and SHOW DISPLAY reports it");

        // Refused by the same Property layer as every other setting.
        sr.str("");
        monR.exec("SET DISPLAY crt=maybe", sr);
        CHECK(Display::crt(), "a value that does not parse leaves it alone");

        // A machine file can ask for it at load time, long before the window opens.
        Display::setCrt(false);
        Machine mc;
        std::string perr;
        CHECK(loadTomlText("[display]\ncrt = true\n", "test", mc, perr),
              "a machine file can ask for it");
        CHECK(Display::crt(), "and it takes effect with no window in sight");

        Display::setCrt(false);  // a process-wide setting: put it back
    }

    SECTION("a video board's window width is its own, in pixels (per-board, not [display])");
    {
        // Patrick went looking for this on the board, and a real Altair has one video-out
        // cable per board -> its own monitor. So `width` lives on the video board, parsed
        // through the same Property layer as everything else. The window math is untestable
        // without a display (host/display_sdl.cpp), but the property round-trip is not.
        Machine     mv;
        std::string perr;
        Board*      vdm = mv.add("vdm1", "vdm0", perr);
        CHECK(vdm != nullptr, "a VDM-1 goes in");

        Monitor            monV(mv);
        std::ostringstream sv;

        monV.exec("SET vdm0 width=1024", sv);
        sv.str("");
        monV.exec("SHOW vdm0", sv);
        CHECK(sv.str().find("width") != std::string::npos, "SHOW names the width knob");
        CHECK(sv.str().find("1024") != std::string::npos, "and reports the pixels set");

        sv.str("");
        monV.exec("SET vdm0 width=auto", sv);
        sv.str("");
        monV.exec("SHOW vdm0", sv);
        CHECK(sv.str().find("auto") != std::string::npos, "auto restores the default");

        // Out of range and non-numeric are refused by the same layer, and the message names
        // the range in pixels -- so a width the window could never honor never reaches it.
        sv.str("");
        monV.exec("SET vdm0 width=1", sv);
        CHECK(sv.str().find("128 to 8192") != std::string::npos,
              "a too-small width is refused, with the pixel range");
        sv.str("");
        monV.exec("SET vdm0 width=nope", sv);
        CHECK(sv.str().find("128 to 8192") != std::string::npos, "and so is a non-number");
    }

    SECTION("SET BUS UNCLAIMED -- the floating-bus diagnostic, from the CLI (DESIGN.md 4.6.1)");
    {
        // A guest that OUTs to a port no board decodes, then HLTs: OUT FE ; HLT. Each
        // policy gets a FRESH machine, because a CPU that reached HLT stays halted and a
        // second RUN would not re-execute the OUT (that is 8080 HLT, not this feature).
        auto fresh = [](Monitor& mon) {
            std::ostringstream s;
            mon.exec("BOARDS ADD 8080 cpu0", s);
            mon.exec("BOARDS ADD memory mem0", s);
            mon.exec("SET mem0 fill=zero", s);
            mon.exec("REGION ADD mem0 type=ram at=0 size=64K", s);
            mon.exec("POWER ON", s);
            mon.exec("DEPOSIT 0100 D3 FE 76", s);  // OUT FE ; HLT
        };
        auto run = [](Monitor& mon, const char* line) {
            std::ostringstream o;
            mon.exec(line, o);
            return o.str();
        };

        // The command parses and echoes the policy it set -- it is NOT the old error.
        {
            Machine mp;
            Monitor mon(mp);
            fresh(mon);
            CHECK(run(mon, "SET BUS UNCLAIMED=WARN").find("bus: unclaimed=WARN") != std::string::npos,
                  "SET BUS UNCLAIMED=WARN is accepted and echoed");
            CHECK(run(mon, "SET BUS UNCLAIMED=HALT").find("bus: unclaimed=HALT") != std::string::npos,
                  "and HALT");
            CHECK(run(mon, "SET BUS UNCLAIMED=SILENT").find("bus: unclaimed=SILENT") !=
                      std::string::npos,
                  "and SILENT");
            CHECK(run(mon, "SET BUS NONSENSE=1").find("UNCLAIMED=WARN|HALT|SILENT") !=
                      std::string::npos,
                  "a bad SET BUS subcommand names UNCLAIMED alongside CONTENTION");
        }

        // WARN: the machine runs to the HLT and the warning names the port and PC.
        {
            Machine mw;
            Monitor mon(mw);
            fresh(mon);
            run(mon, "SET BUS UNCLAIMED=WARN");
            std::string warn = run(mon, "RUN 0100");
            CHECK(warn.find("warning: OUT FE <- 00 at PC=0100: no board decodes port 0xFE") !=
                      std::string::npos,
                  "under WARN the run finishes and the port+PC are named");
            CHECK(warn.find("HLT at 0103") != std::string::npos, "the guest ran on to its HLT");
        }

        // HALT: the machine stops at the offending cycle, before the HLT.
        {
            Machine mh;
            Monitor mon(mh);
            fresh(mon);
            run(mon, "SET BUS UNCLAIMED=HALT");
            std::string halt = run(mon, "RUN 0100");
            CHECK(halt.find("stopped: OUT to port 0xFE") != std::string::npos,
                  "under HALT the guest is stopped at the unclaimed access");
        }

        // SILENT is the default -- an unclaimed port says nothing, so no existing
        // machine or acceptance transcript gains a line.
        {
            Machine md;
            Monitor mon(md);
            fresh(mon);
            CHECK(run(mon, "RUN 0100").find("no board decodes") == std::string::npos,
                  "the default is SILENT");
        }
    }

    SECTION("WHO IO reports BOTH sides of a port -- IN and OUT decode independently");
    {
        // A port is two doors. The 2SIO answers both, so WHO IO must show both -- the
        // old command probed only OUT and hid the IN side, which read as if a serial
        // board could be written to but never read from.
        Machine mio;
        Monitor mon(mio);
        std::ostringstream s;
        mon.exec("BOARDS ADD 8080 cpu0", s);
        mon.exec("BOARDS ADD memory mem0", s);
        mon.exec("BOARDS ADD 2sio sio0", s);
        mon.exec("BOARDS ADD fp fp0", s);
        auto run = [&](const char* line) {
            std::ostringstream o;
            mon.exec(line, o);
            return o.str();
        };

        std::string w = run("WHO IO 10");
        CHECK(w.find("port 10 IN:") != std::string::npos, "WHO IO prints the IN side");
        CHECK(w.find("port 10 OUT:") != std::string::npos, "and the OUT side");
        CHECK(w.find("IN:  sio0") != std::string::npos, "the 2SIO answers an IN at 10");
        CHECK(w.find("OUT: sio0") != std::string::npos, "and an OUT at 10");

        // The whole point of showing both: they can differ. The front panel drives the
        // sense switches onto IN FF but decodes no OUT there, so one line names it and
        // the other says nobody. The old OUT-only WHO could never have shown this.
        std::string ff = run("WHO IO FF");
        CHECK(ff.find("IN:  fp0") != std::string::npos,
              "the front panel answers IN FF (sense switches)");
        CHECK(ff.find("OUT: nobody") != std::string::npos, "but nothing decodes OUT FF");

        // A port nobody touches: both sides say nobody, each in its own words.
        std::string dead = run("WHO IO 80");
        CHECK(dead.find("IN:  nobody (an IN here reads FF)") != std::string::npos,
              "an unclaimed IN reads the floating FF");
        CHECK(dead.find("OUT: nobody (an OUT here goes nowhere)") != std::string::npos,
              "and an unclaimed OUT is simply gone");
    }

    SECTION("SHOW BUS CONTENTION checks IN and OUT separately (#1013)");
    {
        Machine mc;
        Monitor mon(mc);
        auto run = [&](const char* line) {
            std::ostringstream o;
            mon.exec(line, o);
            return o.str();
        };
        // One port number, two boards, no contention: the front panel answers only IN FF,
        // and the ExpandoRAM II takes only OUT FF.
        run("BOARDS ADD fp fp0");
        run("BOARDS ADD bankmem bm0");
        run("SET bm0 card=expandoram2");
        std::string io = run("WHO IO FF");
        CHECK(io.find("IN:  fp0") != std::string::npos && io.find("OUT: bm0") != std::string::npos,
              "fp0 answers IN FF and bm0 answers OUT FF");
        CHECK(run("SHOW BUS CONTENTION") == "  none.\n", "IN on one board and OUT on another is fine");

        // The Flashwriter II answers IN only. The 88-DCDD answers both at 08 and 09.
        // bm0 goes first: its RAM would share F000 with the Flashwriter II's screen.
        run("BOARDS REMOVE bm0");
        run("BOARDS ADD dcdd dsk0");
        run("BOARDS ADD vgfwii fw0");
        run("SET fw0 port=08");
        CHECK(run("SHOW BUS CONTENTION") ==
                  "  port 08 IN  driven by dsk0 fw0\n  port 09 IN  driven by dsk0 fw0\n",
              "both shared IN ports are named, and no OUT");

        // The mds shares 08-0A with the 88-DCDD in both directions.
        run("BOARDS REMOVE fw0");
        run("BOARDS ADD mds mds0");
        std::string both = run("SHOW BUS CONTENTION");
        CHECK(both.find("port 0A IN  driven by dsk0 mds0") != std::string::npos &&
                  both.find("port 0A OUT driven by dsk0 mds0") != std::string::npos,
              "a port shared both ways has an IN line and an OUT line");
    }

    SECTION("SHOW BUS IO -- separate IN and OUT columns, and the port range");
    {
        Machine mio;
        Monitor mon(mio);
        std::ostringstream s;
        mon.exec("BOARDS ADD 8080 cpu0", s);
        mon.exec("BOARDS ADD memory mem0", s);
        mon.exec("BOARDS ADD 2sio sio0", s);
        mon.exec("BOARDS ADD fp fp0", s);
        mon.exec("BOARDS ADD c700 lp0", s);
        std::ostringstream o;
        mon.exec("SHOW BUS IO", o);
        std::string io = o.str();

        // The 2SIO's first channel spans two ports and answers both directions: the row
        // shows the RANGE, not just the low port, and both columns are lit.
        CHECK(io.find("10-11") != std::string::npos, "a two-port entry shows its range");
        CHECK(io.find("10-11      sio0     IN  OUT    6850") != std::string::npos,
              "the 2SIO answers both IN and OUT across 10-11");

        // The front panel is read-only: IN is named, OUT is a dash. This is the whole
        // reason the columns are split -- a merged 'read/write' column could not say it.
        CHECK(io.find("FF         fp0      IN  --") != std::string::npos,
              "the front panel reads FF (sense switches) but decodes no OUT there");

        // The C700 data port is the mirror case: write-only, so OUT is named and IN is
        // a dash. Its decode() actually distinguishes the two, unlike the coarse boards.
        CHECK(io.find("lp0      --  OUT    C700 -- data") != std::string::npos,
              "the C700 data port is OUT-only");

        // The notes carry FUNCTION, not direction -- the columns carry direction now.
        // No 'out:' / 'in:' / '(read)' / '(write)' survives in the I/O rows.
        CHECK(io.find("out:") == std::string::npos && io.find("in:") == std::string::npos,
              "direction words are stripped from the notes -- the columns say it");
        CHECK(io.find("(read)") == std::string::npos && io.find("(write)") == std::string::npos,
              "and so are the parenthesised (read)/(write) markers");
    }

    // HELP examples. A remark after a command reads as part of the command unless it is
    // marked, so every remark starts with `;` (the monitor's own comment mark, so a pasted
    // line still runs), all remarks of a block start in one column, and the block is set
    // off from the prose by a blank line above and below.
    SECTION("HELP examples -- remarks are ';' comments, aligned, and the block is set off");
    {
        auto splitLines = [](const std::string& t) {
            std::vector<std::string> v;
            std::istringstream       in(t);
            for (std::string l; std::getline(in, l);) v.push_back(l);
            return v;
        };
        auto firstWord = [](const std::string& l) {
            size_t b = l.find_first_not_of(' ');
            size_t e = l.find(' ', b);
            return l.substr(b, e == std::string::npos ? std::string::npos : e - b);
        };
        // The column of a remark: a ';' that follows two or more blanks.
        auto remarkCol = [](const std::string& l) -> int {
            for (size_t i = 3; i < l.size(); ++i)
                if (l[i] == ';' && l[i - 1] == ' ' && l[i - 2] == ' ' && l[i - 3] != ' ') return (int)i;
            return -1;
        };

        int topics = 0;
        for (const auto& c : commands()) {
            if (!c.detail) continue;
            ++topics;
            auto v = splitLines(c.detail);
            auto isExample = [&](const std::string& l) {
                if (l.size() < 3 || l[0] != ' ' || l[1] != ' ' || l[2] == ' ') return false;
                std::string w = firstWord(l);
                if (w == "altairsim>" || w == "SET") return true;
                const CommandDef* r = resolveCommand(w);
                return r && r == resolveCommand(c.name) && std::none_of(w.begin(), w.end(), [](unsigned char ch) { return std::islower(ch); });
            };
            for (size_t i = 0; i < v.size();) {
                if (v[i].empty() || v[i][0] != ' ') { ++i; continue; }
                size_t j = i;
                while (j < v.size() && !v[j].empty() && v[j][0] == ' ') ++j;  // the indented run [i,j)
                bool  hasExample = false;
                int   col        = -1;
                bool  aligned    = true, marked = true;
                for (size_t k = i; k < j; ++k) {
                    if (!isExample(v[k])) continue;
                    hasExample = true;
                    // Two or more blanks then text that is not a ';' = an unmarked remark.
                    size_t gap = v[k].find("  ", 2);
                    if (gap != std::string::npos) {
                        size_t t = v[k].find_first_not_of(' ', gap);
                        if (t != std::string::npos && v[k][t] != ';') marked = false;
                    }
                    int rc = remarkCol(v[k]);
                    if (rc >= 0) {
                        if (col < 0) col = rc;
                        else if (rc != col) aligned = false;
                    }
                }
                if (hasExample) {
                    CHECK(marked, (std::string("HELP ") + c.name +
                                   ": a remark after an example must start with ';'").c_str());
                    CHECK(aligned, (std::string("HELP ") + c.name +
                                    ": the remarks of an example block start in one column").c_str());
                    CHECK(i == 0 || v[i - 1].empty(),
                          (std::string("HELP ") + c.name +
                           ": a blank line above an example block").c_str());
                    CHECK(j >= v.size() || v[j].empty(),
                          (std::string("HELP ") + c.name +
                           ": a blank line below an example block").c_str());
                }
                i = j;
            }
        }
        CHECK(topics > 30, "the HELP example check looked at the command table");
    }

    // The columns of SHOW BUS / ROMS / JOYSTICKS. A table is only readable if each
    // column starts in the same place on every row, so these compare where a column
    // BEGINS on the header (or the row above) with where it begins on each row.
    // SHOW BUS MAP is the bus NOW, so it and WHO give one answer. A board's memMap() is
    // how the board is built: SHOW MACHINE prints it, and a guest's IN must not change it.
    SECTION("SHOW BUS MAP -- a range a board has switched out is not listed (#658)");
    {
        for (const char* honors : {"read", "all"}) {
            Machine     mb;
            Monitor     mon(mb);
            std::string berr;
            Board*      tk = mb.add("turnkey", "tk0", berr);
            CHECK(tk && tk->loadSubUnit("socket", {{"at", "FF00"}, {"mount", "builtin:dbl"}}, berr),
                  "a turnkey board with dbl at FF00");
            auto* mb0 = dynamic_cast<MemoryBoard*>(mb.add("memory", "mem0", berr));
            Region rg;
            rg.kind = RegionKind::Ram;
            rg.at   = 0;
            rg.size = 0x10000;
            mb0->addRegion(rg, berr);
            CHECK(setProperty(*mb0, "honors_phantom", honors, berr), "the RAM honors PHANTOM*");
            mb.add("8080", "cpu0", berr);
            mb.power();
            // Use up the Auto-Start jam, so that only the PROM window is in question.
            for (uint16_t a = 0; a < 3; ++a) mb.bus.memRead(a);

            auto ex = [&](const char* cmd) {
                std::ostringstream o;
                mon.exec(cmd, o);
                return o.str();
            };
            const std::string machine = ex("SHOW MACHINE");
            std::string       map     = ex("SHOW BUS MAP");
            CHECK(map.find("FC00-FFFF  tk0") != std::string::npos,
                  "armed: SHOW BUS MAP lists the boot PROM");
            // RAM that honors PHANTOM* for reads only still takes the writes under the
            // PROM, so it answers there. RAM that honors it for both does not.
            const bool all = std::string(honors) == "all";
            CHECK(map.find(all ? "0000-FBFF  mem0" : "0000-FFFF  mem0") != std::string::npos,
                  "armed: the RAM row is the part of the RAM that answers");
            CHECK(ex("WHO FF00").find("tk0") != std::string::npos, "armed: WHO FF00 says tk0");

            mb.bus.ioRead(0xFF);  // the guest's IN FF switches the PROM out
            map = ex("SHOW BUS MAP");
            CHECK(map.find("tk0") == std::string::npos,
                  "switched out: SHOW BUS MAP does not list the boot PROM");
            CHECK(map.find("0000-FFFF  mem0") != std::string::npos,
                  "switched out: all of the RAM answers");
            CHECK(ex("WHO FF00").find("tk0") == std::string::npos,
                  "switched out: WHO FF00 does not say tk0");
            CHECK(ex("SHOW MACHINE") == machine,
                  "SHOW MACHINE is how the machine is built: the IN did not change it");
        }
    }

    SECTION("SHOW BUS / SHOW ROMS -- columns line up, in hex and in octal");
    {
        auto lines = [](const std::string& t) {
            std::vector<std::string> v;
            std::istringstream       in(t);
            for (std::string l; std::getline(in, l);) v.push_back(l);
            return v;
        };
        auto lineWith = [&](const std::vector<std::string>& v, const char* word) {
            for (const auto& l : v)
                if (l.find(word) != std::string::npos) return l;
            return std::string();
        };

        for (const char* base : {"hex", "octal"}) {
            Machine mb;
            Monitor mon(mb);
            std::ostringstream s;
            std::string berr;
            auto* mb0 = dynamic_cast<MemoryBoard*>(mb.add("memory", "mem0", berr));
            Region rg;
            rg.kind = RegionKind::Ram;
            rg.at   = 0;
            rg.size = 0x8000;
            mb0->addRegion(rg, berr);
            mb.add("8080", "cpu0", berr);
            mb.add("2sio", "sio0", berr);
            mon.exec(std::string("SET CONSOLE base=") + base, s);
            std::ostringstream o;
            mon.exec("SHOW BUS", o);
            auto v = lines(o.str());

            // The board id starts in one column for a MEMORY row and an I/O row.
            std::string mem = lineWith(v, "mem0");
            std::string io  = lineWith(v, "sio0");
            CHECK(!mem.empty() && !io.empty(), "SHOW BUS names mem0 and sio0");
            CHECK(mem.find("mem0") == io.find("sio0"),
                  "SHOW BUS: MEMORY and I/O board ids share a column");

            // No processor: the INTERRUPTS notes start where the ones above them do.
            std::string inte = lineWith(v, "pINT");
            std::string vi   = lineWith(v, "88-VI");
            CHECK(inte.find("pin 73") == vi.find("nothing watches"),
                  "SHOW BUS: the (none) 88-VI note starts in the pINT note's column");
            CHECK(mem.empty() || mem.back() != ' ', "SHOW BUS: no trailing blanks on a row");

            std::ostringstream r;
            mon.exec("SHOW ROMS", r);
            auto rv = lines(r.str());
            CHECK(rv.size() > 3, "SHOW ROMS lists the ROMs");
            // Every ROM row starts CRC32, decodes and description where the header does.
            size_t crc = rv[0].find("CRC32"), dec = rv[0].find("decodes"),
                   des = rv[0].find("description");
            for (size_t i = 1; i < rv.size() && !rv[i].empty(); ++i) {
                const std::string& l = rv[i];
                // The CRC is 8 hex digits, then two blanks, then the span.
                CHECK(l.size() > des && l[crc - 1] == ' ' && l[crc + 8] == ' ' &&
                          l[dec - 1] == ' ' && l[des - 1] == ' ' && l[des] != ' ',
                      "SHOW ROMS: every row's columns start where the header's do");
            }
            mon.exec("SET CONSOLE base=hex", s);  // the base is process-wide; leave it as found
        }
    }

    // -----------------------------------------------------------------------
    // The `!` shell escape. The monitor's OWN behaviour is what a unit test can
    // reach: the parse (a leading `!`, after any whitespace, is recognised and
    // never mistaken for a command word) and the bare-`!` help. The actual
    // shell-out -- whose child writes to the real fd, not to this ostream -- is
    // proved on a real pty in tests/acceptance/cli.exp.
    // -----------------------------------------------------------------------
    SECTION("! -- a leading bang is the shell escape, not a command word");
    {
        Machine mb;
        Monitor mon(mb);

        std::ostringstream bareOut;
        mon.exec("!", bareOut);
        CHECK(bareOut.str().find("host shell") != std::string::npos,
              "a bare ! reminds you of the form");

        // Whitespace before the bang still counts -- it is the first non-blank
        // character that decides, so a spaced-out empty escape is the same help.
        std::ostringstream spaced;
        mon.exec("   !  ", spaced);
        CHECK(spaced.str().find("host shell") != std::string::npos,
              "leading whitespace before ! is skipped, and an empty escape is the help");

        // `!echo ...` is DISPATCHED as a shell line, not resolved as a command.
        // `echo` is a builtin of both /bin/sh and cmd.exe, so this is portable
        // and harmless; we assert only that the monitor did not reject it. (Its
        // output goes to the process stdout, not to `out`, so there is nothing
        // to match there.)
        std::ostringstream shell;
        mon.exec("!echo altairsim-shell-test", shell);
        CHECK(shell.str().find("unknown command") == std::string::npos,
              "!echo is handed to the shell, never resolved as a command");
    }

    // ---------------------------------------------------------------------
    // EDIT -- interactive DEPOSIT. It reads its follow-up bytes from the
    // monitor's own input, so it is driven through repl(), not a bare exec()
    // (which is exactly the case that has no keyboard -- see the last check).
    // ---------------------------------------------------------------------
    SECTION("EDIT -- interactive DEPOSIT: type a byte and drop to the next, '.' stops");
    {
        Machine me;
        Monitor mon(me);
        std::ostringstream setup;
        mon.exec("BOARDS ADD memory mem0", setup);
        mon.exec("SET mem0 fill=zero", setup);
        mon.exec("REGION ADD mem0 type=ram at=0 size=64K", setup);
        mon.exec("DEPOSIT 0100 00 00 00", setup);

        // A whole session: a byte written, a bare Enter that LEAVES the byte, a bad
        // token that re-prompts without advancing, a byte written, then '.' to stop.
        // The follow-up lines are EDIT's -- if it did not consume them, repl would
        // see them as commands and answer "unknown command".
        std::istringstream in(
            "EDIT 0100\n"
            "3E\n"       // 0100 <- 3E, advance
            "\n"         // 0101 left at 00, advance
            "ZZ\n"       // not a byte -> re-prompt, stay on 0102
            "C3\n"       // 0102 <- C3, advance
            ".\n"        // stop
            "DUMP 0100-0102\n"
            "QUIT\n");
        std::ostringstream out;
        mon.repl(in, out, /*interactive=*/false);
        std::string s = out.str();

        CHECK(s.find("3E 00 C3") != std::string::npos,
              "0100<-3E, 0101 left at 00 by a bare Enter, 0102<-C3");
        CHECK(s.find("a byte is 00-FF") != std::string::npos,
              "a token that is not a byte re-prompts instead of writing garbage");
        CHECK(s.find("unknown command") == std::string::npos,
              "EDIT consumed its own follow-up lines -- none reached the command loop");

        // No REPL, no keyboard: a bare exec() has nothing to read the bytes from, so
        // EDIT says so rather than spinning. This is the MCP/startup path.
        std::ostringstream noinput;
        mon.exec("EDIT 0100", noinput);
        CHECK(noinput.str().find("interactive or piped session") != std::string::npos,
              "EDIT with no input stream points you at DEPOSIT");
    }

    // ---------------------------------------------------------------------
    // EDIT assembles a mnemonic in place, when the machine has a CPU whose ISA we
    // assemble for. The encoding falls out, so the prompt drops by the instruction
    // length -- `IN 10` at 0100 lands the next prompt at 0102. A byte still deposits
    // a byte first (byte-first rule), and a bad mnemonic re-prompts without moving.
    // ---------------------------------------------------------------------
    SECTION("EDIT -- type a mnemonic and it assembles in place, dropping by its length");
    {
        Machine me;
        std::string perr;
        me.add("8080", "cpu0", perr);  // an ISA we assemble for -> EDIT accepts mnemonics
        Monitor mon(me);
        std::ostringstream setup;
        mon.exec("BOARDS ADD memory mem0", setup);
        mon.exec("SET mem0 fill=zero", setup);
        mon.exec("REGION ADD mem0 type=ram at=0 size=64K", setup);

        std::istringstream in(
            "EDIT 0100\n"
            "IN 10\n"          // 0100 <- DB 10, drop to 0102
            "LXI H,FF13\n"     // 0102 <- 21 13 FF, drop to 0105
            "C3\n"             // 0105 <- C3 as a BYTE (byte-first), drop to 0106
            "FOO 1\n"          // not an instruction -> re-prompt, stay on 0106
            "MVI C,EB\n"       // 0106 <- 0E EB, drop to 0108
            ".\n"
            "DISASM 0100 3\n"
            "DUMP 0100-0107\n"
            "QUIT\n");
        std::ostringstream out;
        mon.repl(in, out, /*interactive=*/false);
        std::string s = out.str();

        // The DUMP is the proof of the whole address progression at once: a
        // CONTIGUOUS byte layout only appears if each line dropped by exactly its
        // encoding length. IN 10 (DB 10) at 0100, LXI H,FF13 (21 13 FF) at 0102 --
        // the +2 drop -- C3 as a plain byte at 0105 -- byte-first, +1 -- and after
        // FOO 1 re-prompted in place, MVI C,EB (0E EB) at 0106.
        CHECK(s.find("DB 10 21 13 FF C3 0E EB") != std::string::npos,
              "each line dropped by its own length -- the bytes land contiguous 0100..0107");
        CHECK(s.find("IN 10") != std::string::npos && s.find("LXI H,FF13") != std::string::npos,
              "and DISASM reads the assembled bytes straight back");
        CHECK(s.find("unknown command") == std::string::npos,
              "EDIT consumed every mnemonic line -- none reached the command loop");
    }

    // -----------------------------------------------------------------
    // Tab completion (cli/monitor.cpp Monitor::complete). A pure read over the same
    // reflection SET uses -- no editor, no pty.
    // -----------------------------------------------------------------
    SECTION("Tab completion walks command -> board -> property -> value");
    {
        Machine cm;
        Monitor cmon(cm);
        std::ostringstream csink;
        cmon.exec("BOARDS ADD 8080 cpu0", csink);
        cmon.exec("BOARDS ADD memory mem0", csink);
        cmon.exec("BOARDS ADD 2sio sio0", csink);   // two serial units 'a' and 'b'
        cmon.exec("BOARDS ADD dcdd disk0", csink);  // four mountable drives 'drive0..3'
        cmon.exec("BOARDS ADD acr acr0", csink);    // brings the REWIND/WIND/EXTRACT verbs

        auto has = [](const Completions& c, const std::string& want) {
            for (const std::string& mt : c.matches)
                if (mt == want) return true;
            return false;
        };

        // Word 0: command names. The empty line offers everything; a fragment narrows it,
        // and the span to replace starts at column 0 with a trailing space on completion.
        Completions c0 = cmon.complete("");
        CHECK(has(c0, "SET") && has(c0, "DUMP"), "an empty line offers the command names");
        Completions cS = cmon.complete("SE");
        CHECK(has(cS, "SET"), "'SE' narrows to SET");
        CHECK(cS.replaceFrom == 0 && cS.suffix == " ", "word 0 replaces from the start, suffix is a space");

        // SET word 1: board ids plus the pseudo-targets.
        Completions ct = cmon.complete("SET ");
        CHECK(has(ct, "mem0") && has(ct, "cpu0"), "SET offers the board ids in the machine");
        CHECK(has(ct, "CONSOLE") && has(ct, "DISPLAY"), "and CONSOLE / DISPLAY");
        // Debug channels are SET targets too: a library channel (6850, socket) is no
        // board, so it appears only because the completer walks the channel registry.
        CHECK(has(ct, "6850") && has(ct, "socket"), "SET offers the library debug channels");
        CHECK(cmon.complete("SET me").replaceFrom == 4, "the target fragment replaces from just after 'SET '");

        // SET word 2, no '=': property NAMES, suffix '=' so the value types straight on.
        Completions ck = cmon.complete("SET mem0 ");
        CHECK(has(ck, "fill"), "a board's property names come from its own reflection");
        CHECK(ck.suffix == "=", "a property name completes with an '=' ready for the value");

        // SET word 2, past '=': the property's legal enum values, replacing only after '='.
        Completions cv = cmon.complete("SET mem0 fill=");
        CHECK(has(cv, "zero") && has(cv, "random"), "fill's choices are its Kind::Enum values");
        CHECK(cv.suffix == " ", "a chosen value completes with a trailing space");
        Completions cvz = cmon.complete("SET mem0 fill=z");
        CHECK(has(cvz, "zero") && !has(cvz, "random"), "and the value fragment narrows them");
        CHECK(cvz.replaceFrom == std::string("SET mem0 fill=").size(),
              "only the run after '=' is replaced");

        // CONSOLE resolves to the host console's own schema, not a board's.
        CHECK(has(cmon.complete("SET CONSOLE base="), "octal"),
              "SET CONSOLE base= offers the console's enum values");

        // MACHINE is a SET target, and its one key is the name.
        CHECK(has(cmon.complete("SET MA"), "MACHINE"), "SET MA offers the MACHINE target");
        Completions cmk = cmon.complete("SET MACHINE ");
        CHECK(has(cmk, "name") && cmk.suffix == "=", "SET MACHINE offers name=");

        // SET word 1, a unit target: past the ':' the board's unit NAMES, replacing
        // only the run after the colon (so the id typed already stays put).
        Completions cu = cmon.complete("SET sio0:");
        CHECK(has(cu, "a") && has(cu, "b"), "SET sio0: offers the 2SIO's two serial units");
        CHECK(cu.replaceFrom == std::string("SET sio0:").size(),
              "a unit fragment replaces from just after the ':'");
        CHECK(has(cmon.complete("SET sio0:a"), "a") && !has(cmon.complete("SET sio0:a"), "b"),
              "and the unit fragment narrows them");

        // SET word 2 on a unit target: the UNIT's own properties (not the board's),
        // resolved the way the SET executor resolves a unit.
        Completions cuk = cmon.complete("SET sio0:a ");
        CHECK(has(cuk, "baud") && has(cuk, "dcd"), "a unit target's word-2 keys are its unitProperties");
        CHECK(cuk.suffix == "=", "a unit property name completes with an '=' too");

        // SET word 2 value on a unit's enum property.
        Completions cuv = cmon.complete("SET sio0:a dcd=");
        CHECK(has(cuv, "ground") && has(cuv, "wired"), "dcd's Kind::Enum choices complete after '='");
        CHECK(cuv.replaceFrom == std::string("SET sio0:a dcd=").size(),
              "only the run after '=' is replaced on a unit value");

        // MOUNT: word 1 is a target filtered to MOUNTABLE units. A disk board offers its
        // drives; a serial-only board offers none past the colon.
        Completions cm1 = cmon.complete("MOUNT ");
        CHECK(has(cm1, "disk0") && has(cm1, "sio0"), "MOUNT offers the board ids");
        CHECK(has(cmon.complete("MOUNT disk0:"), "drive0"), "MOUNT disk0: offers the mountable drives");
        CHECK(cmon.complete("MOUNT sio0:").matches.empty(),
              "a serial-only board has no mountable units, so MOUNT sio0: is inert");

        // The board-id half's suffix depends on the board. disk0 has four mountable drives,
        // so a bare id cannot finish the target -- it completes with a ':' ready for the
        // unit name, not a space that would force a backspace. acr0 has one thing to mount
        // (its tape), so the lone-unit rule finishes a bare id and it completes with a space.
        Completions cmd = cmon.complete("MOUNT disk");
        CHECK(cmd.matches.size() == 1 && cmd.matches[0] == "disk0" && cmd.suffix == ":",
              "MOUNT completing a multi-drive board ends on ':' so the unit can follow");
        Completions cma = cmon.complete("MOUNT acr");
        CHECK(cma.matches.size() == 1 && cma.matches[0] == "acr0" && cma.suffix == " ",
              "MOUNT completing a lone-unit board ends on a space -- the bare id resolves");
        // SET is unaffected: a bare board id targets the board's own properties, always
        // a finished word, so it keeps its trailing space even for a multi-unit board.
        Completions csd = cmon.complete("SET disk");
        CHECK(csd.matches.size() == 1 && csd.matches[0] == "disk0" && csd.suffix == " ",
              "SET's bare-id target stays a space -- it names the board, not a unit");

        // CONNECT: word 1 is a target filtered to SERIAL units -- the mirror image.
        CHECK(has(cmon.complete("CONNECT sio0:"), "a"), "CONNECT sio0: offers the serial units");
        CHECK(cmon.complete("CONNECT disk0:").matches.empty(),
              "a disk board has no serial units, so CONNECT disk0: is inert");

        // A verb a board brought (the 88-ACR declares REWIND): word 1 completes as an
        // Any-kind target, so the ACR's id is offered.
        CHECK(has(cmon.complete("REWIND "), "acr0"), "a board verb completes its word-1 target ids");

        // BOARDS REMOVE is a built-in word-2 id. BOARDS word 1 offers its keywords; REMOVE then ids.
        Completions cb = cmon.complete("BOARDS ");
        CHECK(has(cb, "LIST") && has(cb, "REMOVE"), "BOARDS offers its subcommands");
        CHECK(has(cmon.complete("BOARDS REMOVE "), "disk0"), "BOARDS REMOVE offers the board ids");
        CHECK(has(cmon.complete("BOARDS ADD "), "2sio") && has(cmon.complete("BOARDS ADD 2"), "2sio"),
              "BOARDS ADD offers the registry's board type names");

        // SHOW: word 1 is a board id OR a sub-command keyword -- both are offered.
        Completions csh = cmon.complete("SHOW ");
        CHECK(has(csh, "sio0") && has(csh, "disk0"), "SHOW offers the board ids");
        CHECK(has(csh, "BUS") && has(csh, "MOUNTS"), "SHOW offers its sub-command keywords");
        CHECK(has(cmon.complete("SHOW d"), "disk0") && has(cmon.complete("SHOW d"), "DISPLAY"),
              "SHOW prefix-matches ids and keywords together");

        // SHOW keyword set includes DEBUG.
        CHECK(has(cmon.complete("SHOW "), "DEBUG"), "SHOW offers the DEBUG keyword");
        CHECK(has(cmon.complete("SHOW CL"), "CLOCK"), "SHOW offers the CLOCK keyword");

        // -------- DEBUG on a channel: the facility's keys ride with the board's --------
        // disk0 is a dcdd, a channel carrying `sector`/`seek`. Its word-2 keys are its
        // own properties PLUS DEBUG/NODEBUG, which are the facility's, not schema rows.
        Completions cdk = cmon.complete("SET disk0 ");
        CHECK(has(cdk, "DEBUG") && has(cdk, "NODEBUG"),
              "a channel board offers DEBUG/NODEBUG alongside its own property keys");

        // DEBUG= value: the channel's flags, plus the all/none wildcards.
        Completions cdv = cmon.complete("SET disk0 DEBUG=");
        CHECK(has(cdv, "sector") && has(cdv, "seek") && has(cdv, "all") && has(cdv, "none"),
              "DEBUG= offers the channel's flags and the all/none wildcards");
        CHECK(has(cmon.complete("SET disk0 DEBUG=se"), "sector") &&
                  has(cmon.complete("SET disk0 DEBUG=se"), "seek"),
              "the fragment 'se' narrows to both matching flags");
        CHECK(has(cmon.complete("SET disk0 NODEBUG="), "seek"), "NODEBUG= offers the flags too");

        // A comma-separated list: only the run past the last comma is completed/replaced.
        Completions cdc = cmon.complete("SET disk0 DEBUG=sector,se");
        CHECK(has(cdc, "seek") && has(cdc, "sector"),
              "after a comma the run 'se' still matches both flags");
        CHECK(cdc.replaceFrom == std::string("SET disk0 DEBUG=sector,").size(),
              "only the run after the last comma is replaced, not the whole value");

        // The console's DEBUG is the SINK, not a channel flag: its key and its values.
        CHECK(has(cmon.complete("SET CONSOLE "), "DEBUG"),
              "SET CONSOLE offers DEBUG -- the one global sink");
        Completions ccs = cmon.complete("SET CONSOLE DEBUG=");
        CHECK(has(ccs, "stderr") && has(ccs, "stdout"),
              "SET CONSOLE DEBUG= offers the reserved sink words");

        // A command with no completion grammar wired is simply inert -- no matches, no throw.
        CHECK(cmon.complete("DUMP ").matches.empty(), "DUMP takes no completion, so Tab is inert there");
    }

    // -----------------------------------------------------------------
    // SET / SHOW DEBUG -- the runtime diagnostic facility (core/debuglog.h) driven
    // through the monitor. The channels are process-global, so this section leaves the
    // sink and every flag it touched back at their defaults for the suites that follow.
    // -----------------------------------------------------------------
    SECTION("SET / SHOW DEBUG drive the diagnostic facility");
    {
        Machine dm;
        Monitor dmon(dm);
        std::ostringstream ds;
        dmon.exec("BOARDS ADD dcdd disk0", ds);  // a channel carrying sector/seek
        auto run = [&](const std::string& l) {
            std::ostringstream o;
            dmon.exec(l, o);
            return o.str();
        };
        const auto npos = std::string::npos;

        // Enabling flags on a channel, and SHOW DEBUG reflecting it: an ON flag prints
        // in UPPER CASE, so the state reads and greps at a glance.
        CHECK(run("SET disk0 DEBUG=sector,seek").find("disk0: debug=sector,seek") != npos,
              "SET <channel> DEBUG= enables its flags and echoes them");
        CHECK(run("SHOW DEBUG").find("SECTOR SEEK") != npos,
              "SHOW DEBUG upper-cases the enabled flags");

        // NODEBUG is subtractive -- it removes just the named flag.
        CHECK(run("SET disk0 NODEBUG=seek").find("disk0: nodebug=seek") != npos,
              "SET <channel> NODEBUG= disables a flag");
        CHECK(run("SHOW DEBUG").find("SECTOR seek") != npos,
              "and SHOW DEBUG shows sector still on, seek back off");

        // An unknown flag is reported and changes nothing (Channel::enable is atomic).
        CHECK(run("SET disk0 DEBUG=nope").find("nope") != npos,
              "an unknown flag is named in the error");
        CHECK(run("SHOW DEBUG").find("SECTOR seek") != npos,
              "and the mask is unchanged after the rejected flag");

        // A library channel is settable by NAME with no board at all.
        CHECK(run("SET 6850 DEBUG=serial").find("6850: debug=serial") != npos,
              "a library channel (the 6850) sets by its name");

        // The one global SINK: SET CONSOLE DEBUG=<sink>.
        CHECK(run("SET CONSOLE DEBUG=stdout").find("sink=stdout") != npos,
              "SET CONSOLE DEBUG= points the sink");
        CHECK(run("SHOW DEBUG").find("sink  stdout") != npos, "SHOW DEBUG names the sink");
        // A bad path fails and KEEPS the prior sink (dbg::setSink is all-or-nothing).
        run("SET CONSOLE DEBUG=/no_such_dir_altairsim/x.log");
        CHECK(run("SHOW DEBUG").find("sink  stdout") != npos,
              "a bad sink path leaves the prior sink in place");

        // Leave the process-global facility exactly as the other suites expect it.
        run("SET disk0 NODEBUG=all");
        run("SET 6850 NODEBUG=all");
        run("SET CONSOLE DEBUG=stderr");
    }

    // -----------------------------------------------------------------
    // SHOW CLOCK -- emulated time (issue #492). The machine has always counted
    // T-states; before this nothing printed them, so "how long has the guest run,
    // in its own seconds" could only be estimated from an instruction count.
    // -----------------------------------------------------------------
    SECTION("SHOW CLOCK reports emulated time, derived from the crystal");
    {
        Machine cm;
        Monitor cmon(cm);
        std::ostringstream setup;
        cmon.exec("BOARDS ADD 8080 cpu0", setup);
        cmon.exec("BOARDS ADD memory mem0", setup);
        cmon.exec("REGION ADD mem0 type=ram at=0 size=1K", setup);  // RAM at the reset vector
        auto run = [&](const std::string& l) {
            std::ostringstream o;
            cmon.exec(l, o);
            return o.str();
        };
        const auto npos = std::string::npos;

        CHECK(run("SHOW CLOCK").find("0.000000 s") != npos,
              "a machine that has not run reports zero elapsed");

        // NOPs are 4 T-states each on an 8080, so ten of them is exactly 40 -- and at the
        // default 2 MHz crystal, 40 T-states is 20 microseconds. Both numbers are checked
        // because the pair is the point: a count that cannot be converted is what #492 had.
        cmon.exec("FILL 0-9 00", setup);   // ten NOPs at the reset vector
        cmon.exec("SET REG PC=0", setup);
        cmon.exec("STEP 10", setup);
        const std::string after = run("SHOW CLOCK");
        CHECK(after.find("(40 T-states)") != npos, "ten NOPs are 40 T-states");
        CHECK(after.find("0.000020 s") != npos, "and 40 T-states at 2 MHz is 20 microseconds");
        CHECK(after.find("2000000 Hz") != npos, "the crystal it divided by is named");

        // The seconds follow the CRYSTAL, not the host: same T-states, a different divisor,
        // a different answer. This is what keeps the figure true under replay.
        cmon.exec("SET cpu0 clock_hz=4000000", setup);
        CHECK(run("SHOW CLOCK").find("0.000010 s") != npos,
              "doubling the crystal halves the elapsed seconds for the same T-states");

        // Pacing is a separate axis from the divisor: clock_hz=0 runs flat out but STILL
        // divides by a real rate, so the guest's seconds stay defined (clock.h: hz() is a
        // divisor and is never 0, free() is the policy).
        cmon.exec("SET cpu0 clock_hz=0", setup);
        const std::string flat = run("SHOW CLOCK");
        CHECK(flat.find("free") != npos, "clock_hz=0 reads as free-running");
        CHECK(flat.find("(40 T-states)") != npos, "and the T-state count is unaffected by pacing");

        CHECK(run("SHOW TIME").find("clock  (emulated time") != npos, "SHOW TIME is the same command");
        CHECK(run("SHOW CLO").find("clock  (emulated time") != npos, "and it resolves by prefix");
    }

    // The RUN banner names WHERE the console is (issue #244 follow-up). A machine whose
    // console lives on a `terminal:`/`socket:` line still HAS a console -- it just is not
    // the stdio one, so the old banner libelled it as "(no console connected)". We drive a
    // HLT at the reset vector so RUN prints the banner and returns at once, with the line on
    // a non-blocking loopback (a socket would block on accept, a terminal needs a window).
    SECTION("RUN banner -- a live non-stdio line reads as a console, not 'none'");
    {
        Machine bm;
        Monitor bmon(bm);
        std::ostringstream setup;
        bmon.exec("BOARDS ADD 8080 cpu0", setup);
        bmon.exec("BOARDS ADD memory mem0", setup);
        bmon.exec("SET mem0 fill=zero", setup);
        bmon.exec("REGION ADD mem0 type=ram at=0 size=64K", setup);
        bmon.exec("BOARDS ADD 2sio sio0", setup);
        bmon.exec("POWER ON", setup);
        bmon.exec("DEPOSIT 0 76", setup);  // HLT at the reset vector: RUN halts immediately

        // A live wire that is not the stdio console: the banner should NAME its scheme.
        bmon.exec("CONNECT sio0:a loopback", setup);
        {
            std::ostringstream out;
            bmon.exec("EX 0", out);   // park the PC on the HLT
            bmon.exec("RUN", out);
            CHECK(out.str().find("(console on loopback)") != std::string::npos,
                  "a loopback console is named, not called 'no console connected'");
            CHECK(out.str().find("no console connected") == std::string::npos,
                  "and the misleading phrase is gone for a live line");
        }

        // A truly bare backplane -- no live serial line at all -- keeps the honest old
        // message: this is the ROM-talking-to-a-disk / CPU-test-talking-to-nobody case.
        bmon.exec("CONNECT sio0:a null", setup);
        {
            std::ostringstream out;
            bmon.exec("RESET", out);  // the first RUN left it halted; only RESET ends that (#770)
            bmon.exec("EX 0", out);
            bmon.exec("RUN", out);
            CHECK(out.str().find("(no console connected)") != std::string::npos,
                  "with every serial line dark the banner still says so");
            CHECK(out.str().find("console on") == std::string::npos,
                  "and it does not invent a console that is not there");
        }
    }

    // ---------------------------------------------------------------------
    // MACHINE and DO -- pick a machine by name, and run a file of commands
    // ---------------------------------------------------------------------
    SECTION("MACHINE loads a built-in by name, or empties the backplane with `none`");
    {
        // Prefix resolution: the two new verbs resolve, and neither disturbs the
        // shorter prefixes that were already spoken for (M is still MOUNT, D still DUMP).
        CHECK(R("MACHINE") == "MACHINE", "MACHINE resolves to itself");
        CHECK(R("MAC") == "MACHINE", "MAC reaches MACHINE");
        CHECK(R("DO") == "DO", "DO resolves to itself");
        CHECK(R("M") == "MOUNT", "M still MOUNTs -- MACHINE did not steal it");
        CHECK(R("D") == "DUMP", "D still DUMPs -- DO did not steal it");

        Machine mx;
        Monitor monx(mx);
        std::ostringstream ox;

        monx.exec("MACHINE default", ox);
        CHECK(mx.find("dsk0") != nullptr && mx.find("mem0") != nullptr,
              "MACHINE default fits the built-in's boards");
        CHECK(!mx.boards().empty(), "and the backplane is not empty");

        monx.exec("MACHINE none", ox);
        CHECK(mx.boards().empty(), "MACHINE none empties the backplane, like -n");

        // A name that is not a built-in is a refusal, and it trips failed().
        Machine mb;
        Monitor bad(mb);
        std::ostringstream bo;
        bad.exec("MACHINE nosuchmachine", bo);
        CHECK(bo.str().find("no built-in machine") != std::string::npos,
              "an unknown machine name is refused by name");
        CHECK(bad.failed(), "and refusing a machine is a failure");

        // MACHINE none is where a from-scratch build starts.
        monx.exec("MACHINE none", ox);
        monx.exec("BOARDS ADD 8080 cpu0", ox);
        monx.exec("BOARDS ADD memory mem0", ox);
        monx.exec("REGION ADD mem0 type=ram at=0 size=4K", ox);
        monx.exec("POWER", ox);
        CHECK(mx.find("cpu0") != nullptr && mx.find("mem0") != nullptr,
              "MACHINE none then BOARDS ADD builds a machine by hand");
    }

    SECTION("runUserInit runs the operator's ~/altairsim.ini: quiet when absent, never fails the run");
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "altairsim-userinit";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        const std::string ini = (dir / "altairsim.ini").generic_string();
        const auto npos = std::string::npos;

        Machine mu;
        Monitor monu(mu);

        // No file: silence, and nothing tripped. The file is optional.
        std::ostringstream none;
        monu.runUserInit(ini, none);
        CHECK(none.str().empty(), "no altairsim.ini prints nothing");
        CHECK(!monu.failed(), "no altairsim.ini does not trip failed()");

        // A file: each line runs behind `ini> `, comments and blanks are skipped, and a
        // relative debug sink lands beside the file (the home folder), not in the cwd.
        {
            std::ofstream f(ini);
            f << "; the operator's own settings\n\n";
            f << "SET CONSOLE DEBUG=userinit.log\n";
            f << "NO_SUCH_COMMAND\n";  // a bad line: reported, and the next line still runs
            f << "SHOW DEBUG\n";
        }
        std::ostringstream ran;
        monu.runUserInit(ini, ran);
        const std::string t = ran.str();
        CHECK(t.find("ini> SET CONSOLE DEBUG=userinit.log") != npos, "each line is echoed behind ini>");
        CHECK(t.find("userinit.log") != npos && t.find("sink=") != npos,
              "the file's SET CONSOLE DEBUG took effect");
        CHECK(t.find("ini> SHOW DEBUG") != npos, "a line after a bad one still runs");
        CHECK(!monu.failed(), "a bad line in the operator's file never changes the exit status");
        CHECK(fs::exists(dir / "userinit.log"), "a relative sink is rooted at the file's folder");

        // Leave the process-global sink as the other suites expect it.
        std::ostringstream reset;
        monu.exec("SET CONSOLE DEBUG=stderr", reset);
        fs::remove_all(dir, ec);
    }

    SECTION("SET CONSOLE log= and [console] log start from the folder of their file (#1095)");
    {
        // `log` was opened from the launch folder. Every other file that the monitor writes
        // is beside the machine, or beside the script that names it.
        namespace fs = std::filesystem;
        const fs::path  dir = fs::temp_directory_path() / "altairsim-logpath";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "s", ec);

        Machine ml;
        Monitor monl(ml);
        ml.dir   = dir.generic_string();
        auto run = [&](const std::string& c) {
            std::ostringstream os;
            monl.exec(c, os);
            return os.str();
        };
        auto isOnly = [&](const char* leaf, const fs::path& where) {
            return fs::exists(where / leaf) && !fs::exists(leaf);
        };

        const std::string said = run("SET CONSOLE LOG=typed1095.log");
        CHECK(isOnly("typed1095.log", dir), "a typed log is beside the machine");
        CHECK(said.find((dir / "typed1095.log").generic_string()) != std::string::npos,
              "the reply names the file that was opened");
        CHECK(run("SET CONSOLE log=off").find("log=\n") != std::string::npos, "off still closes it");
        CHECK(!fs::exists(dir / "off") && !fs::exists("off"), "and is not a file name");
        run("CONSOLE log=short1095.log");
        CHECK(isOnly("short1095.log", dir), "the CONSOLE command follows the same rule");

        { std::ofstream(dir / "s" / "a.do") << "SET CONSOLE log=script1095.log\n"; }
        run("DO s/a.do");
        CHECK(isOnly("script1095.log", dir / "s"), "a log in a script is beside the script");
        run("SET CONSOLE log=off");

        {
            std::ofstream(dir / "s" / "m.toml")
                << "[machine]\nname = \"logged\"\n[console]\nlog = \"file1095.log\"\n";
        }
        Machine     mf;
        std::string why;
        CHECK(loadToml((dir / "s" / "m.toml").string(), mf, why), ("it loads: " + why).c_str());
        CHECK(isOnly("file1095.log", dir / "s"), "a [console] log is beside the machine file");
        run("SET CONSOLE log=off");
        fs::remove_all(dir, ec);
    }

    SECTION("a typed ~ is the home folder; a ~ in a script is not (#1101)");
    if (const std::string home = platform::homeDir(); !home.empty()) {
        // Nothing here makes a file in the real home folder: `hostdir` opens nothing, and the
        // endpoint names a folder that is not there. acceptance-tilde opens real files.
        namespace fs = std::filesystem;
        const fs::path  dir = fs::temp_directory_path() / "altairsim-tilde";
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        for (const std::string& base : {std::string(), dir.generic_string()}) {
            Machine mt;
            Monitor mont(mt);
            mt.dir   = base;
            auto run = [&](const std::string& c) {
                std::ostringstream os;
                mont.exec(c, os);
                return os.str();
            };
            run("BOARDS ADD 2sio sio0");
            run("BOARDS ADD hostbridge hb0 hostdir=~/x");
            auto hostdir = [&] { return storedText(mt.find("hb0")->properties(), "hostdir", "?"); };
            CHECK(hostdir() == home + "/x", "BOARDS ADD stores the full path");
            run("SET hb0 hostdir=~/y");
            CHECK(hostdir() == home + "/y", "SET stores the full path");

            const std::string want = home + "/no-such-dir-1101/t.tap";
            CHECK(run("CONNECT sio0:b in:~/no-such-dir-1101/t.tap").find(want) != std::string::npos,
                  "CONNECT looks in the home folder");
            CHECK(run("SET sio0:b connect=in:~/no-such-dir-1101/t.tap").find(want) != std::string::npos,
                  "SET connect= looks in the home folder");

            { std::ofstream(dir / "t.do") << "SET hb0 hostdir=~/z\n"; }
            run("DO " + (dir / "t.do").generic_string());
            CHECK(hostdir() == "~/z", "a ~ in a script is an ordinary character");
        }
        fs::remove_all(dir, ec);
    }

    SECTION("DO runs a file of commands as if typed, and guards against a runaway");
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "altairsim-dotest";
        std::error_code ec;
        fs::create_directories(dir, ec);
        const std::string script = (dir / "build.ini").generic_string();
        {
            std::ofstream f(script);
            f << "; a from-scratch machine, comments and blanks and all\n";
            f << "MACHINE none\n";
            f << "\n";
            f << "BOARDS ADD 8080 cpu0    ; the processor\n";
            f << "BOARDS ADD memory mem0\n";
            f << "REGION ADD mem0 type=ram at=0 size=4K\n";
            f << "POWER\n";
        }

        Machine md;
        Monitor mond(md);
        std::ostringstream od;
        mond.exec("DO " + script, od);
        CHECK(md.find("cpu0") != nullptr && md.find("mem0") != nullptr,
              "DO ran the file's commands and built its machine");
        CHECK(!mond.failed(), "a clean DO does not trip failed()");

        // A file that is not there is a refusal, not a crash.
        Machine m2;
        Monitor mon2(m2);
        std::ostringstream o2;
        mon2.exec("DO " + (dir / "nope.ini").generic_string(), o2);
        CHECK(o2.str().find("cannot open") != std::string::npos,
              "DO on a missing file says it cannot open it");
        CHECK(mon2.failed(), "and a missing DO file is a failure");

        // A DO that runs itself would recurse until the stack gives out; the cycle guard
        // catches it by identity at depth 1, before any recursion -- so it cannot overflow
        // the stack on the way to a depth cap (which, on a 1 MB stack, it would).
        const std::string loop = (dir / "loop.ini").generic_string();
        {
            std::ofstream f(loop);
            f << "DO " << loop << "\n";  // reaches for itself
        }
        Machine m3;
        Monitor mon3(m3);
        std::ostringstream o3;
        mon3.exec("DO " + loop, o3);
        CHECK(o3.str().find("already running") != std::string::npos,
              "a self-referential DO is refused by the cycle guard, not a stack overflow");
    }

}
