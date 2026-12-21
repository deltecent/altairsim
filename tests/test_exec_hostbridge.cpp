// The host bridge utilities for PolyMorphic Exec: R, W, HDIR and SIMCLK in hostbridge/exec/.
//
// The built-in `poly8813` boots the Exec disk in drive 1, with a blank disk in drive 2. The
// suite first makes the tools disk with Exec's own commands, from the committed .HEX files:
// ENABLE and INIT drive 2, then for each tool the monitor's LOAD and Exec's SAVE. The disk that
// comes out must equal tests/media/polymorphic/HOSTBRIDGE.PM byte for byte, so a .ASM that
// changes without a new disk fails here. Then the suite runs the tools from drive 2: R and W
// move a text file and a binary file, and SIMCLK sets the processor's clock.
//
// The host folder is a MemHostDir. The screen is read from the RAM of the VTI.

#include "test.h"

#include "boards/hostbridge.h"
#include "boards/polymorphic-vti.h"
#include "core/hex.h"
#include "core/machine.h"
#include "core/machines.h"
#include "host/cardimg.h"
#include "host/display_null.h"
#include "host/hostdir.h"
#include "host/media.h"
#include "host/stream.h"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace altair;

namespace {

using Bytes = std::vector<uint8_t>;

constexpr size_t   kDisk = 89600;
constexpr uint64_t kHz   = 1843200;

Bytes readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

std::string media(const std::string& name) {
    return std::string(ALTAIR_SOURCE_DIR) + "/tests/media/polymorphic/" + name;
}

// One file in an Exec directory: sectors 0-3 of the disk. Sector 0 holds the disk's name, then
// at 0B the address after the last entry (+2800), then the entries from 0F. An entry is a flag
// byte (the length of the name in the low 5 bits), the name, a 2-character extension, then the
// first sector, the count, the load and the start address, each a word.
struct ExecFile {
    bool     found = false;
    uint16_t sector = 0, count = 0, load = 0;
};

ExecFile findFile(const Bytes& img, const std::string& name, const std::string& ext) {
    ExecFile f;
    if (img.size() < 1024) return f;
    const size_t end = (size_t)(img[0x0B] | img[0x0C] << 8) - 0x2800;
    for (size_t i = 0x0F; i < end && i < 1024;) {
        const size_t n = img[i] & 0x1F;
        if (i + n + 11 > 1024) break;
        const std::string nm(img.begin() + (std::ptrdiff_t)(i + 1), img.begin() + (std::ptrdiff_t)(i + 1 + n));
        const std::string ex(img.begin() + (std::ptrdiff_t)(i + 1 + n), img.begin() + (std::ptrdiff_t)(i + 3 + n));
        auto word = [&](size_t k) { return (uint16_t)(img[i + 3 + n + k] | img[i + 4 + n + k] << 8); };
        if (!(img[i] & 0x80) && nm == name && ex == ext) {
            f.found  = true;
            f.sector = word(0);
            f.count  = word(2);
            f.load   = word(4);
        }
        i += 1 + n + 2 + 8;
    }
    return f;
}

Bytes sectors(const Bytes& img, const ExecFile& f) {
    const size_t a = (size_t)f.sector * 256, b = a + (size_t)f.count * 256;
    if (b > img.size()) return {};
    return Bytes(img.begin() + (std::ptrdiff_t)a, img.begin() + (std::ptrdiff_t)b);
}

// The built-in poly8813 with a disk in drive 1 and drive 2, and the host bridge on a MemHostDir.
struct Exec {
    Machine                     m;
    NullDisplay                 disp;
    Board*                      vti = nullptr;
    ScriptedStream*             kbd = nullptr;
    MemHostDir*                 host = nullptr;
    HostBridgeBoard*            hb   = nullptr;
    std::map<std::string, MemoryMedia*> disks;
    std::string                 err;

    Exec(Bytes drive1, Bytes drive2) {
        VtiBoard::setDisplay(&disp);
        CHECK(loadMachine(*findMachine("poly8813"), m, err), "poly8813 loads");
        hb = dynamic_cast<HostBridgeBoard*>(m.find("hb0"));
        CHECK(hb != nullptr, "poly8813 has the host bridge, hb0");
        if (hb) {
            auto d = std::make_unique<MemHostDir>();
            host   = d.get();
            hb->setDir(std::move(d));
        }
        vti = m.find("vti0");
        vti->connect("keyboard", "scripted", err);
        kbd = dynamic_cast<ScriptedStream*>(vti->unitStream("keyboard"));
        // The run loop below pumps the boards. Host time stands still, so a SIMCLK 0 runs the
        // disk on T-states, as the flat-out boot in test_polysd does.
        m.bus.busClock().setHostNs([] { return uint64_t(1000000000); });
        m.power();

        std::map<std::string, Bytes> images{{"drive1.pm", std::move(drive1)}, {"drive2.pm", std::move(drive2)}};
        setMediaResolver([this, images](const std::string& p, bool r, std::string&) {
            auto md  = std::make_unique<MemoryMedia>(p, images.at(p), r);
            disks[p] = md.get();
            return std::unique_ptr<MediaFile>(std::move(md));
        });
        CHECK(m.find("sd0")->mount("drive0", "drive1.pm", false, err), "drive 1 mounts");
        CHECK(m.find("sd0")->mount("drive1", "drive2.pm", false, err), "drive 2 mounts");
        m.reset(Reset::Bus);
    }
    ~Exec() {
        VtiBoard::setDisplay(nullptr);
        setMediaResolver(openHostMedia);
    }

    const Bytes& disk(int drive) { return disks.at(drive == 1 ? "drive1.pm" : "drive2.pm")->bytes(); }

    void run(int n) {
        for (int i = 0; i < n; ++i) {
            if ((i & 0xFF) == 0) {
                vti->pump();
                m.pump();
            }
            StepResult s = m.master()->step(m.bus);
            m.clock.advance(s.tStates + m.bus.takeWaitStates());
        }
        // A guest's SET_CLOCK, as Debugger::run applies it after each slice: through the CPU
        // board's property. This loop steps the processor itself, so that the test does not
        // keep the crystal in real time.
        long long hz = 0;
        if (hb && hb->takeClockRequest(hz)) {
            std::string why;
            const bool  ok = setProperty(*m.find("cpu0"), "clock_hz", std::to_string(hz), why);
            hb->clockRequestDone(ok, why);
        }
    }
    std::string row(int n) {
        std::string s;
        for (int i = 0; i < 64; ++i) {
            const uint8_t c = m.bus.peek((uint16_t)(0x1800 + n * 64 + i));
            s += (c & 0x80) && c != 0xFF ? (char)(c & 0x7F) : ' ';
        }
        return s;
    }
    // Runs until `text` starts a row, at most `secs` seconds of the machine's time at 1.8432 MHz.
    bool shows(const std::string& text, uint64_t secs = 20) {
        for (uint64_t steps = 0; steps < secs * kHz / 4; steps += 5000) {
            for (int n = 0; n < 16; ++n)
                if (row(n).compare(0, text.size(), text) == 0) return true;
            run(5000);
        }
        return false;
    }
    // Runs until a row holds only Exec's prompt: $, or $$ after ENABLE. The row of a command
    // that was typed starts with the prompt too, so shows("$") is not enough.
    bool prompt(uint64_t secs = 20) {
        for (uint64_t steps = 0; steps < secs * kHz / 4; steps += 5000) {
            for (int n = 0; n < 16; ++n) {
                std::string r = row(n);
                r.erase(r.find_last_not_of(' ') + 1);
                if (r == "$" || r == "$$") return true;
            }
            run(5000);
        }
        return false;
    }
    // Blank the screen, so that shows() sees only what comes after.
    void clear() {
        for (uint16_t a = 0x1800; a < 0x1C00; ++a) m.bus.memWrite(a, 0x20);
    }
    void type(const std::string& s) {
        for (char c : s) {
            kbd->feed(std::string(1, c));
            run(30000);
        }
    }
    // A command line, then the next prompt.
    bool cmd(const std::string& line, uint64_t secs = 20) {
        clear();
        type(line + "\r");
        return prompt(secs);
    }
    // Answer a prompt, and wait for the next one.
    bool answer(const std::string& text, const std::string& next, uint64_t secs = 20) {
        clear();
        type(text + "\r");
        return next == "$" ? prompt(secs) : shows(next, secs);
    }

    // The monitor's LOAD of a committed .HEX, on memory that was zeroed first, then Exec's SAVE
    // of the pages it covers to drive 2.
    bool install(const std::string& name) {
        Image img;
        const Bytes text = readFile(std::string(ALTAIR_SOURCE_DIR) + "/hostbridge/exec/" + name + ".HEX");
        CHECK(loadHex(text, img, err), (name + ".HEX loads").c_str());
        CHECK(img.contiguous() && img.lo() == 0x3200, (name + ".HEX is one block from 3200").c_str());
        if (!img.contiguous() || img.lo() != 0x3200) return false;
        for (uint32_t a = 0x3200; a < 0xF800; ++a) m.bus.memWrite((uint16_t)a, 0);
        for (const auto& [a, v] : img.bytes) m.bus.memWrite((uint16_t)a, v);
        const unsigned n = (img.hi() - 0x3200) / 256 + 1;
        char count[8];
        std::snprintf(count, sizeof count, "%X", n);

        clear();
        type("SAVE\r");
        return shows("From address =") && answer("3200", "Start address =") &&
               answer("3200", "Load address =") && answer("3200", "# of sectors") &&
               answer(count, "File name") && answer("<2>" + name, "$", 60);
    }

    long long cpuClockHz() {
        for (auto& p : m.find("cpu0")->properties())
            if (p.name == "clock_hz") return p.get().i();
        return -1;
    }
};

// The disk the recipe makes, or empty if a step failed.
Bytes makeToolsDisk() {
    const Bytes boot = readFile(media("EXEC961.PM"));
    CHECK(boot.size() == kDisk, "EXEC961.PM is a whole disk");
    if (boot.size() != kDisk) return {};
    Exec e(boot, Bytes(kDisk));
    CHECK(e.shows("(Exec 96 11/23/82- Top of RAM is FFFF)") && e.prompt(), "Exec boots from drive 1");

    // INIT is a system command: ENABLE turns those on, and the prompt becomes $$.
    CHECK(e.cmd("ENABLE"), "ENABLE");
    e.clear();
    e.type("INIT\r");
    bool ok = e.shows("Which drive?") && e.answer("2", "Disk name (up to 8 characters)?", 60) &&
              e.answer("HOSTBRDG", "$", 60);
    CHECK(ok, "INIT makes an empty disk in drive 2");
    for (const char* t : {"R", "W", "HDIR", "SIMCLK"}) {
        const bool saved = e.install(t);
        CHECK(saved, (std::string("SAVE <2>") + t).c_str());
        ok = ok && saved;
    }
    CHECK(e.disk(1) == boot, "the boot disk does not change");
    return ok ? e.disk(2) : Bytes{};
}

void diskTests() {
    SECTION("exechb: the tools disk is what the recipe makes from the committed .HEX files");
    const Bytes made    = makeToolsDisk();
    const Bytes tracked = readFile(media("HOSTBRIDGE.PM"));
    for (const char* t : {"R", "W", "HDIR", "SIMCLK"})
        CHECK(findFile(made, t, "GO").load == 0x3200, (std::string(t) + ".GO is on the disk, at 3200").c_str());
    if (!made.empty() && made != tracked) {
        const auto out = (std::filesystem::temp_directory_path() / "HOSTBRIDGE.PM").string();
        std::ofstream(out, std::ios::binary).write((const char*)made.data(), (std::streamsize)made.size());
        const std::string stale = std::string("tests/media/polymorphic/HOSTBRIDGE.PM is stale. The new disk is " + out +
                         ". Copy it into tests/media/polymorphic/.");
        CHECK(false, stale.c_str());
    } else {
        CHECK(made == tracked, "the tracked HOSTBRIDGE.PM equals the disk the recipe makes");
    }
}

void toolTests() {
    const Bytes boot  = readFile(media("EXEC961.PM"));
    const Bytes tools = readFile(media("HOSTBRIDGE.PM"));
    if (boot.size() != kDisk || tools.size() != kDisk) {
        CHECK(false, "EXEC961.PM and HOSTBRIDGE.PM are whole disks");
        return;
    }
    Exec e(boot, tools);
    CHECK(e.prompt(), "Exec boots");

    // Every byte that a text conversion could change: NUL, CR, LF and ^Z.
    Bytes all(256);
    for (size_t i = 0; i < all.size(); ++i) all[i] = (uint8_t)i;
    const std::string lines = "one\ntwo\r\nthree\n\nfive\n\x1aJUNK";
    e.host->put("lines.txt", Bytes(lines.begin(), lines.end()));
    e.host->put("all.bin", all);

    SECTION("exechb: R copies a text file and a binary file to drive 1");
    {
        CHECK(e.cmd("<2>R lines.txt"), "R lines.txt");
        CHECK(e.cmd("<2>R all.bin"), "R all.bin");
        const ExecFile t = findFile(e.disk(1), "lines", "TX");
        const ExecFile b = findFile(e.disk(1), "all", "BI");
        CHECK(t.found && t.count == 1 && t.load == 0, "lines.TX: one sector, address 0");
        CHECK(b.found && b.count == 1 && b.load == 0, "all.BI: one sector, address 0");
        Bytes want(256);
        const std::string exec = std::string("one\rtwo\rthree\r\rfive\r");
        std::copy(exec.begin(), exec.end(), want.begin());
        CHECK(sectors(e.disk(1), t) == want, "text: each line ends in CR, ^Z ends it, NUL fills the sector");
        CHECK(sectors(e.disk(1), b) == all, "binary: the 256 bytes as they are");
    }

    SECTION("exechb: W copies them back");
    {
        CHECK(e.cmd("<2>W lines.TX"), "W lines.TX");
        const std::string crlf = "one\r\ntwo\r\nthree\r\n\r\nfive\r\n";
        CHECK(e.host->has("lines.TX") && e.host->get("lines.TX") == Bytes(crlf.begin(), crlf.end()),
              "text: the NUL ends it, and each CR becomes CR LF");
        CHECK(e.cmd("<2>W all.BI out.bin"), "W all.BI out.bin");
        CHECK(e.host->has("out.bin") && e.host->get("out.bin") == all, "binary: the same 256 bytes");
        CHECK(e.cmd("<2>W lines.TX raw.bin B"), "W lines.TX raw.bin B");
        CHECK(e.host->has("raw.bin") && e.host->get("raw.bin") == sectors(e.disk(1), findFile(e.disk(1), "lines", "TX")),
              "B: every byte of the sector");
        CHECK(e.cmd("<2>W ARISE.GO"), "W ARISE.GO");
        CHECK(e.host->has("ARISE.GO") && e.host->get("ARISE.GO") == sectors(boot, findFile(boot, "ARISE", "GO")),
              "a file that Exec wrote: its sectors");
    }

    SECTION("exechb: SIMCLK sets the processor's clock");
    {
        e.clear();
        e.type("<2>SIMCLK 0\r");
        CHECK(e.shows("SIMCLK: flat out"), "SIMCLK 0 prints flat out");
        CHECK(e.cpuClockHz() == 0, "and cpu0 runs flat out");
        CHECK(e.prompt(), "the prompt");
        e.clear();
        e.type("<2>SIMCLK 1843200\r");
        CHECK(e.shows("SIMCLK: 1843200 Hz"), "SIMCLK 1843200 loads from the disk flat out, and prints the rate");
        CHECK(e.cpuClockHz() == 1843200, "and cpu0 runs at 1843200 Hz");
        CHECK(e.prompt(), "the prompt");
    }

    CHECK(e.disk(2) == tools, "the tools disk does not change");

    SECTION("exechb: R with a wildcard and a drive alone");
    {
        CHECK(e.cmd("<2>R *.txt <2>"), "R *.txt <2>");
        const ExecFile t = findFile(e.disk(2), "lines", "TX");
        CHECK(t.found && t.count == 1, "lines.TX is on drive 2, under the host name");
        CHECK(sectors(e.disk(2), t) == sectors(e.disk(1), findFile(e.disk(1), "lines", "TX")),
              "with the same sector as on drive 1");
    }
}

} // namespace

void test_exec_hostbridge() {
    diskTests();
    toolTests();
}
