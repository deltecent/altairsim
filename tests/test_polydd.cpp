// The PolyMorphic 5.25" double density controller (docs/boards/polymorphic-dd.md).
//
// Real bus cycles through the decode. The host side does what the 8.1 PROM 035115 does
// (roms/POLYDISK81-1/source/V81035115.ASM, DIO5): the state byte at 1C04h, the two pages and
// PageSwitch. The answers come from ROM 035095 (reference section 13). No filesystem:
// MemoryMedia through setMediaResolver.

#include "test.h"

#include "boards/polymorphic-dd.h"
#include "boards/polymorphic-vti.h"
#include "config/toml.h"
#include "core/hex.h"
#include "core/machine.h"
#include "core/machines.h"
#include "core/statefile.h"
#include "host/cardimg.h"
#include "host/diskfaults.h"
#include "host/display_null.h"
#include "host/media.h"
#include "host/stream.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace altair;

namespace {

constexpr size_t kDisk = 1400 * 256;

constexpr uint16_t kAddr = 0x1C00, kUnit = 0x1C02, kPages = 0x1C03, kStatus = 0x1C04,
                   kSwitch = 0x1C05, kPage0 = 0x1CFE, kPage1 = 0x1DFF;

using Bytes = std::vector<uint8_t>;

// Different in every sector.
Bytes pattern(int lsn) {
    Bytes b(256);
    for (size_t i = 0; i < b.size(); ++i) b[i] = (uint8_t)(i * 7 + (size_t)lsn * 29 + (size_t)(lsn >> 8));
    return b;
}

Bytes diskOf(size_t sectors = 1400) {
    Bytes img(sectors * 256);
    for (size_t s = 0; s < sectors; ++s) {
        const Bytes p = pattern((int)s);
        std::copy(p.begin(), p.end(), img.begin() + (std::ptrdiff_t)(s * 256));
    }
    return img;
}

Bytes sectorOf(const Bytes& img, int lsn) {
    return Bytes(img.begin() + (std::ptrdiff_t)lsn * 256, img.begin() + (std::ptrdiff_t)lsn * 256 + 256);
}

uint8_t checksum(const Bytes& d) {
    uint8_t s = 0;
    for (size_t i = 0; i < 256; ++i) s = (uint8_t)(s + d[i]);
    return (uint8_t)~s;
}

struct Rig {
    Machine      m;
    PolyDdBoard* dd   = nullptr;
    MemoryMedia* disk = nullptr;
    std::string  err;

    Rig() {
        dd = dynamic_cast<PolyDdBoard*>(m.add("polydd", "dd0", err));
        m.power();
    }
    ~Rig() { setMediaResolver(openHostMedia); }

    bool load(int unit, Bytes image, bool ro = false) {
        setMediaResolver([this, img = std::move(image)](const std::string& p, bool r, std::string&) {
            auto md = std::make_unique<MemoryMedia>(p, img, r, false);
            disk    = md.get();
            return std::unique_ptr<MediaFile>(std::move(md));
        });
        return dd->mount("drive" + std::to_string(unit), "test.dd", ro, err);
    }

    uint8_t peek(uint16_t a) { return m.bus.memRead(a); }
    void    poke(uint16_t a, uint8_t v) { m.bus.memWrite(a, v); }
    uint8_t status() { return peek(kStatus); }

    void setup(int unit, int lsn, int pages) {
        poke(kAddr, (uint8_t)(lsn & 0xFF));
        poke(kAddr + 1, (uint8_t)(lsn >> 8));
        poke(kUnit, (uint8_t)unit);
        poke(kPages, (uint8_t)pages);
        poke(kSwitch, 0);
    }

    Bytes pageAt(uint16_t a) {
        Bytes b(257);
        for (size_t i = 0; i < b.size(); ++i) b[i] = peek((uint16_t)(a + i));
        return b;
    }
    uint16_t current() { return peek(kSwitch) ? kPage1 : kPage0; }

    // D5RD: RSTART, then READ for each page, toggling PageSwitch. Returns 0 or the error, and
    // the pages with their checksum bytes.
    uint8_t read(int unit, int lsn, int pages, std::vector<Bytes>& out) {
        out.clear();
        setup(unit, lsn, pages);
        poke(kStatus, 0xF9);
        if (status() != 0) return status();
        poke(kStatus, 0xFC);  // the first page
        for (int left = pages; left > 0; --left) {
            const uint8_t st = status();
            if (st != 0xCF && st != 0) return st;
            const uint16_t filled = current();
            poke(kSwitch, (uint8_t)~peek(kSwitch));
            if (left > 1) poke(kStatus, 0xFC);  // the next page at once
            out.push_back(pageAt(filled));
        }
        return status();
    }

    // D5WR: WSTART, then fill and send each page.
    uint8_t write(int unit, int lsn, const std::vector<Bytes>& pages, bool goodSum = true) {
        setup(unit, lsn, (int)pages.size());
        poke(kStatus, 0xF8);
        if (status() != 0) return status();
        for (size_t i = 0; i < pages.size(); ++i) {
            if (i > 0) {
                const uint8_t st = status();
                if (st != 0xCF && st != 0) return st;
                poke(kSwitch, (uint8_t)~peek(kSwitch));
            }
            const uint16_t a = current();
            for (size_t j = 0; j < 256; ++j) poke((uint16_t)(a + j), pages[i][j]);
            poke((uint16_t)(a + 256), (uint8_t)(checksum(pages[i]) ^ (goodSum ? 0 : 1)));
            poke(kStatus, 0xFB);
        }
        return status();
    }
};

void windowTests() {
    SECTION("polydd: the window is 1C00-1EFF, and the board is ready at power-on");
    {
        Rig g;
        CHECK(g.dd != nullptr, "the board is made");
        CHECK(g.status() == 0x00, "1C04h = 00h: the self test is done");
        CHECK(g.peek(0x1C07) == 0x0A && g.peek(0x1C08) == 0x02, "retries 0Ah, seek retries 02h");
        const uint8_t table[] = {0x19, 0x32, 0x0F, 0x23, 0xE8, 0x03};
        bool same = true;
        for (int i = 0; i < 6; ++i) same = same && g.peek((uint16_t)(0x1C0D + i)) == table[i];
        CHECK(same, "the drive table at 07E0h is at 1C0Dh");

        g.poke(0x1EFF, 0x5A);
        CHECK(g.peek(0x1EFF) == 0x5A, "1EFFh is the last byte of page 1");
        g.poke(0x1F00, 0x5A);
        g.poke(0x1BFF, 0x5A);
        CHECK(g.peek(0x1F00) == 0xFF && g.peek(0x1BFF) == 0xFF, "nothing at 1BFFh or 1F00h");
        CHECK(g.peek(0x1FEF) == 0xFF, "1FEFh is empty, so the 8.1 PROM finds no 8\" board");

        g.poke(0x1C04, 0x00);
        g.poke(0x1C04, 0x42);
        CHECK(g.status() == 0x42, "a value below D0h is the host's, and it stays");
        g.m.power();
        CHECK(g.status() == 0x00 && g.peek(0x1EFF) == 0x00, "power-on clears the window");
    }
}

void commandTests() {
    SECTION("polydd: FAh gives the size, FEh clears an error");
    {
        Rig g;
        g.poke(kStatus, 0xFA);
        CHECK(g.status() == 0 && g.peek(kAddr) == 0x78 && g.peek(kAddr + 1) == 0x05,
              "1400 sectors (0578h) at 1C00h");
        g.poke(kStatus, 0xFE);
        CHECK(g.status() == 0, "FEh becomes 00h");
    }

    SECTION("polydd: the checks of 014Bh give error 01h");
    {
        Rig g;
        g.load(0, diskOf());
        std::vector<Bytes> out;
        CHECK(g.read(0, 0, 1, out) == 0x01, "unit 0");
        CHECK(g.read(4, 0, 1, out) == 0x01, "unit 4");
        CHECK(g.read(1, 0, 0, out) == 0x01, "no pages");  // the driver never sends this
        CHECK(g.read(1, 1399, 2, out) == 0x01, "past the end");
        CHECK(g.read(1, 1399, 1, out) == 0x00, "the last sector is in");
        CHECK(g.read(1, 0xFFFF, 1, out) == 0x01, "the 16-bit sum carries");
    }

    SECTION("polydd: F7h and other commands");
    {
        Rig g;
        g.load(0, diskOf());
        g.setup(1, 0, 1);
        g.poke(kStatus, 0xF7);
        CHECK(g.status() == 0x0A, "F7h: the model cannot run Z80 code, so error 0Ah");
        g.poke(kStatus, 0xFE);
        g.poke(kStatus, 0xFC);
        CHECK(g.status() == 0xCE, "a page command with no transfer: CEh (01A1h)");
        g.setup(0, 0, 1);
        g.poke(kStatus, 0xFD);
        CHECK(g.status() == 0x01, "..but the unit check comes first");
    }
}

void readTests() {
    SECTION("polydd: a read gives the data and the checksum, and pages alternate");
    {
        Rig g;
        const Bytes img = diskOf();
        g.load(0, img);
        std::vector<Bytes> out;
        CHECK(g.read(1, 18, 5, out) == 0x00, "five pages across a track");
        bool good = out.size() == 5;
        for (size_t i = 0; good && i < out.size(); ++i) {
            const Bytes want = sectorOf(img, 18 + (int)i);
            good = std::equal(want.begin(), want.end(), out[i].begin()) &&
                   out[i][256] == checksum(want);
        }
        CHECK(good, "each page is its sector, with the complement of the sum");
    }

    SECTION("polydd: side 1 is logical tracks 35-69");
    {
        Rig g;
        Bytes img = diskOf();
        g.load(0, img);
        DiskFaults* f = g.dd->faults("drive0");
        std::string e;
        CHECK(f->add("0/1/0 data", e), "a fault on cylinder 0, side 1, sector 0");
        std::vector<Bytes> out;
        CHECK(g.read(1, 699, 1, out) == 0x00, "LSN 699 is side 0, cylinder 34");
        CHECK(g.read(1, 700, 1, out) == 0x03, "LSN 700 is side 1, cylinder 0");
        CHECK(g.read(1, 702, 1, out) == 0x00, "LSN 702 is the next physical sector");
    }

    SECTION("polydd: read errors");
    {
        Rig g;
        std::vector<Bytes> out;
        CHECK(g.read(1, 0, 1, out) == 0x06, "an empty drive: 06h, at the first page");
        g.load(1, diskOf(100));
        CHECK(g.read(2, 99, 1, out) == 0x00, "a short image reads to its end");
        CHECK(g.read(2, 100, 1, out) == 0x02, "a sector never written has no header: 02h");
        g.poke(kStatus, 0xFE);
        CHECK(g.status() == 0x00, "ERRACK");
    }

    SECTION("polydd: faults and tries");
    {
        Rig g;
        g.load(0, diskOf());
        DiskFaults* f = g.dd->faults("drive0");
        std::string e;
        CHECK(!f->add("1/0/1 write", e), "a write fault is refused");
        CHECK(f->add("1/0/1 id", e), "an id fault");
        std::vector<Bytes> out;
        CHECK(g.read(1, 22, 1, out) == 0x02, "id: 02h");
        CHECK(f->list()[0].hits == 20, "20 tries: twice the 0Ah of 1C07h");
        CHECK(g.peek(0x1C09) == 20, "each counts in 1C09h");
        CHECK(g.read(1, 24, 1, out) == 0x00, "the next physical sector is good");

        f->clearAll();
        CHECK(f->add("1/0/1 data count=19", e), "a data fault that wears off");
        CHECK(g.read(1, 23, 1, out) == 0x00, "19 failures, then a good read");
        CHECK(g.peek(0x1C0A) == 19, "1C0Ah counts them");
        CHECK(f->add("1/0/1 data count=20", e), "one more");
        CHECK(g.read(1, 23, 1, out) == 0x03, "20 failures: 03h");

        f->clearAll();
        g.poke(0x1C07, 1);
        CHECK(f->add("1/0/1 missing count=2", e), "missing, and the host sets one retry");
        CHECK(g.read(1, 22, 1, out) == 0x02, "two tries: 02h");
    }
}

void writeTests() {
    SECTION("polydd: a write reaches the image before DONE");
    {
        Rig g;
        g.load(0, diskOf());
        std::vector<Bytes> pages;
        for (int i = 0; i < 4; ++i) pages.push_back(Bytes(256, (uint8_t)(0xA0 + i)));
        CHECK(g.write(1, 38, pages) == 0x00, "four pages across a track");
        bool good = true;
        for (int i = 0; i < 4; ++i) {
            const Bytes s = sectorOf(g.disk->bytes(), 38 + i);
            good = good && std::all_of(s.begin(), s.end(), [&](uint8_t b) { return b == 0xA0 + i; });
        }
        CHECK(good, "the image has them");
        CHECK(sectorOf(g.disk->bytes(), 37) == pattern(37) && sectorOf(g.disk->bytes(), 42) == pattern(42),
              "the sectors on each side keep their data");
        std::vector<Bytes> out;
        CHECK(g.read(1, 38, 4, out) == 0 && out[3][0] == 0xA3, "and they read back");
    }

    SECTION("polydd: write errors");
    {
        Rig g;
        std::vector<Bytes> one{Bytes(256, 0x11)};
        CHECK(g.write(1, 0, one) == 0x06, "an empty drive: 06h");
        g.load(0, diskOf(), /*ro=*/true);
        CHECK(g.write(1, 0, one) == 0x05, "write protected: 05h");
        CHECK(sectorOf(g.disk->bytes(), 0) == pattern(0), "the disk keeps its bytes");
        CHECK(!g.dd->drainLog().empty(), "the board says so");
    }

    SECTION("polydd: a blank disk takes whole physical sectors, not halves");
    {
        Rig g;
        g.load(0, Bytes{});
        std::vector<Bytes> two{Bytes(256, 1), Bytes(256, 2)};
        CHECK(g.write(1, 0, two) == 0x00, "LSN 0-1 fill physical sector 0");
        CHECK(g.disk->bytes().size() == 512, "the image grows");
        std::vector<Bytes> one{Bytes(256, 3)};
        CHECK(g.write(1, 2, one) == 0x02, "LSN 2 alone needs LSN 3, which has no header");
        CHECK(g.write(1, 1, one) == 0x00, "LSN 1 alone: LSN 0 is there");
        std::vector<Bytes> out;
        CHECK(g.read(1, 0, 2, out) == 0 && out[0][0] == 1 && out[1][0] == 3, "the halves");
    }

    SECTION("polydd: a page with a wrong checksum");
    {
        Rig g;
        g.load(0, diskOf());
        std::vector<Bytes> one{Bytes(256, 0x22)};
        CHECK(g.write(1, 5, one, /*goodSum=*/false) == 0x00, "the board takes it");
        CHECK(!g.dd->drainLog().empty(), "and says the image keeps only the data");
    }
}

void protocolTests() {
    SECTION("polydd: FEh in a transfer ends it");
    {
        Rig g;
        g.load(0, diskOf());
        g.setup(1, 0, 3);
        g.poke(kStatus, 0xF9);
        g.poke(kStatus, 0xFC);
        CHECK(g.status() == 0xCF, "WORKING after the first page");
        g.poke(kStatus, 0xCF);
        CHECK(g.status() == 0xCF, "the board waits through CFh");
        g.poke(kStatus, 0xFE);
        CHECK(g.status() == 0x00, "FEh ends the transfer, then becomes 00h");
        g.poke(kStatus, 0xFC);
        CHECK(g.status() == 0xCE, "no transfer is left");
    }

    SECTION("polydd: a snapshot in the middle of a read");
    {
        Rig a;
        const Bytes img = diskOf();
        a.load(0, img);
        a.setup(1, 10, 3);
        a.poke(kStatus, 0xF9);
        a.poke(kStatus, 0xFC);
        StateWriter w;
        a.dd->serialize(w);

        Rig b;
        b.load(0, img);
        StateReader r(w.data());
        b.dd->deserialize(r);
        CHECK(r.ok(), "the blob is read in full");
        CHECK(b.status() == 0xCF && b.pageAt(kPage0)[0] == pattern(10)[0], "the first page");
        b.poke(kSwitch, 0xFF);
        b.poke(kStatus, 0xFC);
        b.poke(kSwitch, 0x00);
        b.poke(kStatus, 0xFC);
        CHECK(b.status() == 0x00, "the other machine finishes the transfer");
        CHECK(b.pageAt(kPage1)[0] == pattern(11)[0] && b.pageAt(kPage0)[0] == pattern(12)[0],
              "with the next two sectors");
    }

    SECTION("polydd: the drive table");
    {
        Rig g;
        CHECK(!g.dd->loadSubUnit("drive", {{"unit", "0"}, {"faults", "0/0/0 data"}}, g.err),
              "`faults` with no `mount` is refused");
        CHECK(!g.load(3, diskOf()), "there is no drive3");
        CHECK(!g.load(0, Bytes(1000)), "a size that is not whole sectors is refused");
        CHECK(!g.load(0, Bytes(kDisk + 256)), "a larger image is refused");
        CHECK(g.load(2, diskOf()), "drive2 is unit 3");
        std::vector<Bytes> out;
        CHECK(g.read(3, 0, 1, out) == 0, "and reads");
        CHECK(g.dd->subUnits().size() == 1, "one drive table to save");
    }
}

void strapTests() {
    using Table = std::array<uint8_t, 6>;
    const Table slow = {0x19, 0x32, 0x0F, 0x23, 0xE8, 0x03}, fast = {0x05, 0x23, 0x0F, 0x23, 0xFA, 0x00},
                one = {0x19, 0x4B, 0x0A, 0x23, 0xE8, 0x03}, t77 = {0x1E, 0x4B, 0x0A, 0x4D, 0xDC, 0x05};
    auto tableOf = [](Rig& g) {
        Table t{};
        for (size_t i = 0; i < t.size(); ++i) t[i] = g.peek((uint16_t)(0x1C0D + i));
        return t;
    };
    auto sizeOf = [](Rig& g) {
        g.poke(kStatus, 0xFA);
        return g.peek(kAddr) | (g.peek(kAddr + 1) << 8);
    };
    auto set = [](Rig& g, const char* key, const char* v) { return setProperty(*g.dd, key, v, g.err); };

    SECTION("polydd: each strap setting gives its table and its size");
    {
        struct Row { const char *sides, *tracks, *timing; int size; Table table; };
        const Row rows[] = {
            {"2", "35", "slow", 1400, slow}, {"2", "35", "fast", 1400, fast},
            {"1", "35", "slow", 700, one},   {"1", "35", "fast", 700, one},
            {"1", "77", "slow", 1540, t77},  {"1", "77", "fast", 1540, t77},
            {"2", "77", "slow", 3080, t77},  {"2", "77", "fast", 3080, t77},
        };
        for (const Row& r : rows) {
            const std::string what = std::string(r.sides) + "/" + r.tracks + "/" + r.timing;
            Rig g;
            CHECK(set(g, "sides", r.sides) && set(g, "tracks", r.tracks) && set(g, "timing", r.timing),
                  (what + ": the straps are set").c_str());
            g.m.power();
            CHECK(tableOf(g) == r.table, (what + ": the drive table").c_str());
            CHECK(sizeOf(g) == r.size, (what + ": the size from FAh").c_str());

            const size_t size = (size_t)r.size;
            CHECK(!g.load(0, diskOf(size + 1)), (what + ": one sector too many is refused").c_str());
            CHECK(g.load(0, diskOf(size)), (what + ": a whole disk mounts").c_str());
            std::vector<Bytes> out;
            CHECK(g.read(1, r.size - 1, 1, out) == 0 && out[0][0] == pattern(r.size - 1)[0],
                  (what + ": the last sector reads").c_str());
            const std::vector<Bytes> two{Bytes(256, 0x5A), Bytes(256, 0x5B)};
            CHECK(g.write(1, r.size - 2, two) == 0, (what + ": and writes").c_str());
            CHECK(sectorOf(g.disk->bytes(), r.size - 1) == two[1], (what + ": into the image").c_str());

            CHECK(g.read(1, r.size, 1, out) == 0x01, (what + ": a read past the end is 01h").c_str());
            CHECK(g.write(1, r.size, two) == 0x01, (what + ": a write past the end is 01h").c_str());
            CHECK(g.write(1, r.size - 1, two) == 0x01, (what + ": a write across the end is 01h").c_str());
            CHECK(g.disk->bytes().size() == size * 256, (what + ": the image does not grow").c_str());
        }
    }

    SECTION("polydd: with 77 tracks, side 1 starts at LSN 1540");
    {
        Rig g;
        CHECK(set(g, "tracks", "77"), "77 tracks, two sides");
        g.m.power();
        g.load(0, diskOf(3080));
        DiskFaults* f = g.dd->faults("drive0");
        std::string e;
        CHECK(f->add("0/1/0 data", e) && f->add("76/0/9 id", e), "a fault on each side of the change");
        std::vector<Bytes> out;
        CHECK(g.read(1, 700, 1, out) == 0x00, "LSN 700 is still side 0");
        CHECK(g.read(1, 1539, 1, out) == 0x02, "LSN 1539 is cylinder 76, side 0");
        CHECK(g.read(1, 1540, 1, out) == 0x03, "LSN 1540 is cylinder 0, side 1");
    }

    SECTION("polydd: the sides work at once, the table and the tracks at power-on");
    {
        Rig g;
        g.poke(0x1D00, 0x77);
        CHECK(set(g, "sides", "1"), "one side");
        CHECK(sizeOf(g) == 700 && tableOf(g) == slow, "the size changes, the table does not");
        CHECK(set(g, "tracks", "77"), "77 tracks");
        CHECK(sizeOf(g) == 700, "the board still has 35 tracks");
        g.m.reset(Reset::Bus);
        CHECK(sizeOf(g) == 700 && tableOf(g) == slow, "RESET* does not read the straps");
        CHECK(g.peek(0x1D00) == 0x77, "and SET did not clear the RAM");
        g.m.power();
        CHECK(sizeOf(g) == 1540 && tableOf(g) == t77, "power-on reads them");
    }

    SECTION("polydd: a disk in a drive holds sides and tracks, and not timing");
    {
        Rig g;
        const Bytes img = diskOf();
        g.load(1, img);
        CHECK(!set(g, "sides", "1") && g.err.find("drive1") != std::string::npos, "sides is refused");
        CHECK(!set(g, "tracks", "77"), "tracks is refused");
        CHECK(set(g, "sides", "2") && set(g, "tracks", "35"), "the present values are taken");

        // SET in the middle of a write: the transfer goes on.
        g.setup(2, 40, 2);
        g.poke(kStatus, 0xF8);
        for (int i = 0; i < 256; ++i) g.poke((uint16_t)(kPage0 + i), 0x3C);
        g.poke(kPage0 + 256, checksum(Bytes(256, 0x3C)));
        g.poke(kStatus, 0xFB);
        CHECK(g.status() == 0xCF, "the first page is taken");
        CHECK(set(g, "timing", "fast"), "timing changes with a disk in");
        CHECK(g.status() == 0xCF && tableOf(g) == slow, "nothing in the shared RAM changes");
        g.poke(kStatus, 0xFB);
        CHECK(g.status() == 0x00, "the second page finishes the write");
        CHECK(sectorOf(g.disk->bytes(), 40) == Bytes(256, 0x3C) &&
                  sectorOf(g.disk->bytes(), 41) == Bytes(256, 0x3C),
              "and both sectors are on the disk");
        g.m.power();
        CHECK(tableOf(g) == fast, "power-on takes the fast table");
        CHECK(g.dd->unmount("drive1", g.err) && set(g, "sides", "1"), "an empty drive lets sides go");
    }

    SECTION("polydd: a machine file with one side, and CONFIG SAVE");
    {
        const std::string text = "[machine]\nname = \"ss\"\nbase = \"poly8813dd\"\n\n"
                                 "[[board]]\nid = \"dd0\"\nsides = 1\ntracks = 77\n\n"
                                 "  [[board.drive]]\n  unit = 0\n  mount = \"ss.pm\"\n";
        setMediaResolver([](const std::string& p, bool r, std::string&) {
            return std::unique_ptr<MediaFile>(std::make_unique<MemoryMedia>(p, diskOf(1540), r, false));
        });
        auto size = [](Machine& m) {
            m.power();
            m.bus.memWrite(kStatus, 0xFA);
            return m.bus.memRead(kAddr) | (m.bus.memRead(kAddr + 1) << 8);
        };
        std::string err;
        Machine     a, b;
        CHECK(loadTomlText(text, "ss.toml", a, err), err.c_str());
        CHECK(size(a) == 1540, "the board has one side of 77 tracks");
        CHECK(loadTomlText(saveTomlText(a), "saved.toml", b, err), err.c_str());
        CHECK(size(b) == 1540, "the saved file gives the same board");
        setMediaResolver(openHostMedia);
    }

    SECTION("polydd: a snapshot keeps the tracks that power-on read");
    {
        Rig a;
        CHECK(set(a, "sides", "1") && set(a, "tracks", "77"), "77 tracks");
        a.m.power();
        StateWriter w;
        a.dd->serialize(w);
        Rig b;
        CHECK(set(b, "sides", "1") && set(b, "tracks", "77"), "the same straps, and no power-on");
        CHECK(sizeOf(b) == 700, "35 tracks before");
        StateReader r(w.data());
        b.dd->deserialize(r);
        CHECK(r.ok() && r.remaining() == 0 && sizeOf(b) == 1540, "77 tracks after");
    }
}

// SD2DD (disks/polymorphic-dd/exec/SD2DD.ASM) on the built-in `poly8813` with a `polydd` added:
// the v7.5 PROMs boot Exec from the single density disk, then SD2DD copies that disk to the
// double density disk. The screen is read from the RAM of the VTI at 1800.
Bytes readFile(const std::string& rel) {
    std::ifstream f(std::string(ALTAIR_SOURCE_DIR) + "/" + rel, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

struct Copier {
    Machine         m;
    NullDisplay     disp;
    MemoryMedia*    sd  = nullptr;
    MemoryMedia*    ddm = nullptr;
    Board*          vti = nullptr;
    ScriptedStream* kbd = nullptr;
    std::string     err;

    Copier(Bytes sdImage, Bytes ddImage) {
        VtiBoard::setDisplay(&disp);
        CHECK(loadMachine(*findMachine("poly8813"), m, err), "poly8813 loads");
        CHECK(m.add("polydd", "dd0", err) != nullptr, "a polydd goes in");
        vti = m.find("vti0");
        vti->connect("keyboard", "scripted", err);
        kbd = dynamic_cast<ScriptedStream*>(vti->unitStream("keyboard"));
        setMediaResolver([this, s = std::move(sdImage), d = std::move(ddImage)](
                             const std::string& p, bool r, std::string&) {
            const bool isSd = p == "sd.pm";
            auto       md   = std::make_unique<MemoryMedia>(p, isSd ? s : d, r, !isSd);
            (isSd ? sd : ddm) = md.get();
            return std::unique_ptr<MediaFile>(std::move(md));
        });
        CHECK(m.find("sd0")->mount("drive0", "sd.pm", false, err), "the Exec disk mounts");
        CHECK(m.find("dd0")->mount("drive0", "dd.pm", false, err), "the DD disk mounts");
        m.power();
    }
    // The built-in poly8813dd, with `ddImage` in drive 1. It has no SD board.
    explicit Copier(Bytes ddImage) {
        VtiBoard::setDisplay(&disp);
        CHECK(loadMachine(*findMachine("poly8813dd"), m, err), "poly8813dd loads");
        vti = m.find("vti0");
        vti->connect("keyboard", "scripted", err);
        kbd = dynamic_cast<ScriptedStream*>(vti->unitStream("keyboard"));
        setMediaResolver([this, d = std::move(ddImage)](const std::string& p, bool r, std::string&) {
            auto md = std::make_unique<MemoryMedia>(p, d, r, true);
            ddm     = md.get();
            return std::unique_ptr<MediaFile>(std::move(md));
        });
        m.power();
    }
    bool mount() {
        Board* dd = m.find("dd0");
        return dd && dd->mount("drive0", "dd.pm", false, err);
    }
    // One key at a time.
    void type(const std::string& s) {
        for (char c : s) {
            kbd->feed(std::string(1, c));
            run(30000);
        }
    }
    ~Copier() {
        VtiBoard::setDisplay(nullptr);
        setMediaResolver(openHostMedia);
    }
    void run(int n) {
        for (int i = 0; i < n; ++i) {
            if ((i & 0xFF) == 0) vti->pump();
            StepResult s = m.master()->step(m.bus);
            m.clock.advance(s.tStates + m.bus.takeWaitStates());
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
    // Runs until `text` starts a row, at most `secs` seconds of the machine's time.
    bool shows(const std::string& text, unsigned secs = 20) {
        const uint64_t end = m.clock.now() + uint64_t(secs) * 1843200u;
        do {
            for (int n = 0; n < 16; ++n)
                if (row(n).compare(0, text.size(), text) == 0) return true;
            run(5000);
        } while (m.clock.now() < end);
        return false;
    }
    // Loads SD2DD.HEX and sets the PC to 3200, as LOAD and SET REG PC=3200 do at the monitor.
    bool start() {
        const Bytes text = readFile("disks/polymorphic-dd/exec/SD2DD.HEX");
        Image       img;
        if (!loadHex(text, img, err) || img.empty()) return false;
        for (const auto& [a, b] : img.bytes) m.bus.memWrite((uint16_t)a, b);
        for (const RegDef& rd : m.cpu()->registers())
            if (rd.name == "PC") rd.set(0x3200);
        return img.lo() == 0x3200;
    }
};

void copyTests() {
    SECTION("polydd: SD2DD copies the Exec disk to a double density disk");
    {
        const Bytes exec = readFile("tests/media/polymorphic/EXEC961.PM");
        CHECK(exec.size() == 350 * 256, "EXEC961.PM is a whole single density disk");
        if (exec.size() != 350 * 256) return;
        // A formatted disk: every sector has a header. The data starts as FFh, so the zeros that
        // SD2DD writes past sector 349 show.
        Copier g(exec, Bytes(kDisk, 0xFF));
        CHECK(g.shows("(Exec 96 11/23/82- Top of RAM is FFFF)"), "Exec boots from the SD disk");
        CHECK(g.shows("$"), "to its prompt");
        CHECK(g.start(), "SD2DD loads at 3200");
        CHECK(g.shows("Done: 1400 sectors written and checked", 120), "SD2DD runs to the end");
        CHECK(g.shows("$"), "and goes back to Exec");

        const Bytes& dd = g.ddm->bytes();
        CHECK(dd.size() == kDisk, "the DD image is a whole disk");
        CHECK(dd.size() == kDisk && std::equal(exec.begin(), exec.end(), dd.begin()),
              "sectors 0-349 are the SD disk");
        CHECK(dd.size() == kDisk &&
                  std::all_of(dd.begin() + exec.size(), dd.end(), [](uint8_t b) { return b == 0; }),
              "sectors 350-1399 are zeros");
        CHECK(g.sd->bytes() == exec, "and the SD disk did not change");
    }

    SECTION("polydd: SD2DD reports an error from the DD board");
    {
        const Bytes exec = readFile("tests/media/polymorphic/EXEC961.PM");
        if (exec.size() != 350 * 256) return;
        // An empty image is an unformatted disk: no sector has a header, so the first read back
        // gives 02. The write itself is taken, because a whole physical sector needs no header
        // read first.
        Copier g(exec, Bytes());
        CHECK(g.shows("$"), "Exec boots");
        CHECK(g.start(), "SD2DD loads");
        // Exec gives error 0102 (02: no header) as its message for a bad preamble.
        CHECK(g.shows("Hard error! Preamble bad!", 60), "Exec shows the board's error 02");
        CHECK(g.m.bus.peek(0x1C04) == 0x00, "and the error was acknowledged");
    }
}

void bootTests() {
    SECTION("polydd: poly8813dd with no disk, then with an Exec disk");
    {
        const Bytes exec = readFile("tests/media/polymorphic/EXEC961.PM");
        CHECK(exec.size() == 350 * 256, "EXEC961.PM is a whole single density disk");
        if (exec.size() != 350 * 256) return;
        // The SD2DD copy test shows that SD2DD makes this image: the SD disk, then zeros.
        Bytes image(kDisk, 0);
        std::copy(exec.begin(), exec.end(), image.begin());

        Copier g(image);
        // The board answers 06 for an empty drive. The ROM tries again, and then shows 0306, the
        // code that the System 88 User's Manual gives for "no disk or door open".
        CHECK(g.shows("(Error 0306)", 120), "with no disk, the ROM cannot read the directory");
        CHECK(g.mount(), "the DD disk mounts");
        if (!g.ddm) return;
        g.m.reset(Reset::Bus);
        CHECK(g.shows("(Exec 96 11/23/82- Top of RAM is FFFF)"), "a reset boots Exec from the DD disk");
        CHECK(g.shows("$"), "which prints its prompt");
        CHECK(g.ddm->bytes() == image, "and the boot writes nothing");

        g.type("RENAME ARISE.GO WAKE\r");
        CHECK(g.shows("<1<ARISE.GO renamed to <1<WAKE.GO"), "a command that writes the directory");
        const Bytes&      now = g.ddm->bytes();
        const std::string dir(now.begin(), now.begin() + 1024);
        CHECK(now.size() == kDisk && dir.find("WAKEGO") != std::string::npos &&
                  dir.find("ARISEGO") == std::string::npos,
              "the new name is in the directory on the disk");
        CHECK(now.size() == kDisk && std::equal(now.begin() + 1024, now.end(), image.begin() + 1024),
              "and no sector after the directory changed");

        g.type("LIST\r");
        CHECK(g.shows("    2 WAKE.GO"), "LIST reads it back");
        CHECK(g.shows("347 sectors in use, 5 deleted, 1053 sectors free"),
              "and counts the 1400 sectors of the DD disk");
    }

    SECTION("polydd: Exec on a one-sided disk");
    {
        const Bytes exec = readFile("tests/media/polymorphic/EXEC961.PM");
        if (exec.size() != 350 * 256) return;
        Bytes image(700 * 256, 0);
        std::copy(exec.begin(), exec.end(), image.begin());
        Copier g(image);
        CHECK(setProperty(*g.m.find("dd0"), "sides", "1", g.err), "the one-sided strap");
        CHECK(g.mount(), "the disk mounts");
        g.m.power();
        CHECK(g.shows("(Exec 96 11/23/82- Top of RAM is FFFF)"), "Exec boots");
        CHECK(g.shows("$"), "to its prompt");
        g.type("LIST\r");
        CHECK(g.shows("347 sectors in use, 5 deleted, 353 sectors free"), "LIST counts 700 sectors");
        CHECK(g.ddm->bytes().size() == image.size(), "and the image keeps its size");
    }
}

} // namespace

void test_polydd() {
    windowTests();
    commandTests();
    readTests();
    writeTests();
    protocolTests();
    strapTests();
    copyTests();
    bootTests();
}
