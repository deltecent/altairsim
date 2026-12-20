// The PolyMorphic single-density disk controller (docs/boards/polymorphic-sd.md).
//
// Real bus cycles through the decode, with the setup and the loops of the v7.5 disk ROM
// (DISK75.ASM), on images made up here. No filesystem: MemoryMedia through setMediaResolver.

#include "test.h"

#include "boards/polymorphic-sd.h"
#include "boards/polymorphic-vti.h"
#include "core/machine.h"
#include "core/machines.h"
#include "core/statefile.h"
#include "host/cardimg.h"
#include "host/display_null.h"
#include "host/media.h"
#include "host/stream.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace altair;

namespace {

constexpr size_t   kDisk   = 89600;
constexpr uint64_t kSector = 40000;  // 2 MHz, 300 rpm, 10 sectors: 20 ms
constexpr uint64_t kChar   = 128;    // 64 us

// The bit set and reset words of port 2B, with the ROM's names.
constexpr uint8_t kWrDis = 0x08, kWrEn = 0x09, kRdDis = 0x0A, kRdEn = 0x0B;
constexpr uint8_t kMotorOff = 0x06, kMotorOn = 0x07, kOut = 0x0C, kIn = 0x0D;
constexpr uint8_t kStepOff = 0x0E, kStepOn = 0x0F, kIntOn = 0x05;

constexpr uint8_t kRda = 0x01, kTdra = 0x02;

using Bytes = std::vector<uint8_t>;

size_t at(int track, int sector) { return ((size_t)track * 10 + (size_t)sector) * 256; }

// Different in every sector, and 16-bit sums that carry.
Bytes pattern(int track, int sector) {
    Bytes b(256);
    for (size_t i = 0; i < b.size(); ++i) b[i] = (uint8_t)(i * 7 + (size_t)track * 13 + (size_t)sector * 29);
    return b;
}

Bytes diskOf() {
    Bytes img(kDisk);
    for (int t = 0; t < 35; ++t)
        for (int s = 0; s < 10; ++s) {
            const Bytes p = pattern(t, s);
            std::copy(p.begin(), p.end(), img.begin() + (std::ptrdiff_t)at(t, s));
        }
    return img;
}

// The sum the ROM makes: 128 words, low byte first.
uint16_t wordSum(const Bytes& d) {
    uint32_t sum = 0;
    for (size_t i = 0; i < 256; i += 2) sum += (uint32_t)d[i] + 256u * d[i + 1];
    return (uint16_t)sum;
}

struct Rig {
    Machine      m;
    PolySdBoard* sd   = nullptr;
    MemoryMedia* disk = nullptr;
    std::string  err;

    Rig() {
        sd = dynamic_cast<PolySdBoard*>(m.add("polysd", "sd0", err));
        m.power();
    }
    ~Rig() { setMediaResolver(openHostMedia); }

    bool load(int unit, Bytes image, bool ro = false, bool forced = false) {
        setMediaResolver([this, img = std::move(image), forced](const std::string& p, bool r, std::string&) {
            auto md = std::make_unique<MemoryMedia>(p, img, r || forced, forced);
            disk    = md.get();
            return std::unique_ptr<MediaFile>(std::move(md));
        });
        return sd->mount("drive" + std::to_string(unit), "test.pm", ro, err);
    }

    uint8_t in(uint8_t p) { return m.bus.ioRead(p); }
    void    out(uint8_t p, uint8_t v) { m.bus.ioWrite(p, v); }
    bool    vi5() { return (m.bus.viLines() & 0x20) != 0; }
    bool    pending() { return (in(0x2A) & 1) != 0; }

    // COLD, then drive 1 to 3 with its motor on and the sector interrupt on.
    void cold() {
        out(0x2B, 0x86);
        out(0x28, 0);
        out(0x2A, 0);
        const uint8_t words[][2] = {{0x0B, 0x18}, {0x40, 0x0C}, {0x80, 0xE6}};
        for (const auto& w : words) {
            out(0x20, w[0]);
            out(0x21, w[1]);
        }
        out(0x20, 0xC0);
        out(0x2B, kIntOn);
    }
    void start(int drive = 1) {
        cold();
        out(0x28, (uint8_t)drive);
        out(0x2B, kMotorOn);
    }

    // To just past the next sector pulse.
    void pulse() { m.clock.advance(kSector - m.clock.now() % kSector); }
    // To the pulse of `sector`, as a guest that counts the interrupts gets there.
    void pulseOf(int sector) {
        do {
            pulse();
        } while ((in(0x29) & 0x0F) != sector);
    }
    void before(int sector) { pulseOf((sector + 9) % 10); }

    void step(bool inward, int n = 1) {
        out(0x2B, inward ? kIn : kOut);
        for (int i = 0; i < n; ++i) {
            out(0x2B, kStepOn);
            out(0x2B, kStepOff);
        }
    }
    void ureset() {
        out(0x20, 0xCB);
        out(0x20, 0xC0);
    }

    // Wait for a status bit of the 6852, at most to the end of the sector.
    bool wait(uint8_t bit) {
        for (int i = 0; i < 2000; ++i) {
            if (in(0x20) & bit) return true;
            m.clock.advance(20);
        }
        return false;
    }

    // The ROM's read of one sector, from the pulse before it. Two header bytes, the data and
    // the checksum, or empty when no sync comes in 1.436 ms.
    Bytes readSector(int sector) {
        before(sector);
        ureset();
        out(0x2B, kRdEn);
        (void)in(0x29);
        pulse();
        Bytes  b(260);
        size_t n      = 0;
        bool   timely = false;
        for (int i = 0; i < 64 && !timely; ++i) {
            timely = (in(0x20) & kRda) != 0;
            m.clock.advance(42);
        }
        if (timely) n = take(b, 0, b.size());
        out(0x2B, kRdDis);
        return Bytes(b.begin(), b.begin() + (std::ptrdiff_t)n);
    }
    // Reads pairs into b[from] up to b[to]. Returns where it stopped.
    size_t take(Bytes& b, size_t from, size_t to) {
        while (from < to && wait(kRda)) {
            b[from]     = in(0x21);
            b[from + 1] = in(0x21);
            from += 2;
        }
        return from;
    }

    // The ROM's order for a write: sync, header, data, checksum, in pairs.
    Bytes frame(int track, int sector, const Bytes& data) {
        Bytes f(272);
        f[10] = f[11] = 0xE6;
        f[12] = (uint8_t)(0x80 | sector);
        f[13] = (uint8_t)track;
        std::copy(data.begin(), data.end(), f.begin() + 14);
        const uint16_t sum = (uint16_t)~wordSum(data);
        f[270] = (uint8_t)sum;
        f[271] = (uint8_t)(sum >> 8);
        return f;
    }
    bool send(const Bytes& f) {
        for (size_t i = 0; i < f.size(); i += 2) {
            if (!wait(kTdra)) return false;
            out(0x21, f[i]);
            out(0x21, f[i + 1]);
        }
        return true;
    }
    // One sector, from the pulse before it to the pulse after it.
    bool writeFrame(int sector, const Bytes& f) {
        before(sector);
        ureset();
        out(0x2B, kWrEn);
        pulse();
        const bool ok = send(f);
        out(0x2B, kWrDis);
        pulse();
        return ok;
    }

    Bytes onDisk(int track, int sector) {
        const auto b = disk->bytes().begin() + (std::ptrdiff_t)at(track, sector);
        return {b, b + 256};
    }
    std::string log() {
        std::string all;
        for (const auto& l : sd->drainLog()) all += l + "\n";
        return all;
    }
};

bool sumsToZero(const Bytes& b) {
    const Bytes    data(b.begin() + 2, b.begin() + 258);
    const uint16_t sum = (uint16_t)(b[258] + 256u * b[259]);
    return (uint16_t)(wordSum(data) + sum + 1) == 0;  // the ROM's own test
}

bool isGood(const Bytes& b, int track, int sector, const Bytes& data) {
    return b.size() == 260 && b[0] == (0x80 | sector) && b[1] == track &&
           std::equal(data.begin(), data.end(), b.begin() + 2) && sumsToZero(b);
}

void portTests() {
    SECTION("polysd: the ports and the copies");
    {
        Rig g;
        g.cold();
        for (int p = 0x20; p < 0x28; p += 2)
            CHECK(g.in((uint8_t)p) == g.in(0x20) && g.in((uint8_t)p) != 0xFF,
                  ("6852 status at " + std::to_string(p)).c_str());
        g.out(0x28, 2);
        CHECK(g.in(0x28) == 2 && g.in(0x2C) == 2, "port A at 28 and 2C");
        g.out(0x2C, 3);
        CHECK(g.in(0x28) == 3, "a write at 2C reaches port A");
        g.out(0x2F, kMotorOn);
        CHECK((g.in(0x2E) & 0x08) && (g.in(0x2A) & 0x08), "2F is the control port, and 2E is port C");
        BusCycle c;
        c.type = Cycle::IoRead;
        c.addr = 0x1F;
        CHECK(!g.sd->decodes(c), "1F is not decoded");
        c.addr = 0x30;
        CHECK(!g.sd->decodes(c), "30 is not decoded");
        c.type = Cycle::MemRead;
        c.addr = 0x20;
        CHECK(!g.sd->decodes(c), "memory is not decoded");
    }

    SECTION("polysd: drives and images");
    {
        Rig g;
        CHECK(g.sd->units().size() == 3, "three drives");
        CHECK(g.load(2, diskOf()), "drive2 takes 89,600 bytes");
        CHECK(!g.load(3, diskOf()), "there is no drive3");
        CHECK(!g.load(0, Bytes(89600 + 256)), "a longer image is refused");
        CHECK(!g.load(0, Bytes(1000)), "an image that is not whole sectors is refused");
        CHECK(g.err.find("89600") != std::string::npos, "the message gives the size");
        CHECK(!g.load(2, Bytes(1000)) && g.sd->units()[2].state == "test.pm",
              "a refused image leaves the old disk in the drive");
        CHECK(g.load(0, Bytes()), "an empty file is a blank disk");
        CHECK(g.sd->unmount("drive2", g.err) && !g.sd->unmount("drive2", g.err), "unmount, once");
        CHECK(g.load(1, diskOf(), false, true), "a file the host protects");
        CHECK(g.log().find("write-protected") != std::string::npos, "the board says so");
    }
}

void pulseTests() {
    SECTION("polysd: ten interrupts a turn, on VI5");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        CHECK(!g.vi5(), "nothing before the first pulse");
        int count = 0, order = 0;
        g.pulse();
        int last = g.in(0x29) & 0x0F;
        for (int i = 0; i < 400; ++i) {  // two turns
            g.m.clock.advance(kSector * 20 / 400);
            if (!g.vi5()) continue;
            ++count;
            CHECK(g.pending(), "port C bit 0 is the same request");
            const int s = g.in(0x29) & 0x0F;
            order += s == (last + 1) % 10 ? 1 : 0;
            last = s;
            CHECK(!g.vi5(), "the read of port 29 clears it");
        }
        CHECK(count == 20, "ten in each turn");
        CHECK(order == 20, "0 to 9 in order");

        g.pulse();
        CHECK(g.m.bus.viLines() == 0x20, "VI5 and no other line");
        g.out(0x2B, 0x04);
        CHECK(!g.vi5(), "INTE B off stops the request");
        CHECK(!g.sd->assertsInt(), "pin 73 is not used");
    }

    SECTION("polysd: no pulses without a drive, a motor and a disk");
    {
        Rig        g;
        const auto idle = g.m.clock.queued();
        g.load(0, diskOf());
        g.cold();
        g.out(0x2B, kMotorOn);
        g.m.clock.advance(kSector * 3);
        CHECK(!g.vi5() && g.m.clock.queued() == idle, "no drive selected");
        g.out(0x28, 2);
        g.m.clock.advance(kSector * 3);
        CHECK(!g.vi5() && g.m.clock.queued() == idle, "drive 2 is empty");
        g.out(0x28, 1);
        CHECK(g.m.clock.queued() == idle + 1, "one event with a disk turning");
        g.pulse();
        CHECK(g.vi5(), "and a pulse");
        (void)g.in(0x29);
        g.out(0x2B, kMotorOff);
        CHECK(g.m.clock.queued() == idle, "the motor stops, and the event goes");
        g.m.clock.advance(kSector * 3);
        CHECK(!g.vi5(), "no pulse");
        g.out(0x2B, kMotorOn);
        CHECK(g.sd->unmount("drive0", g.err) && g.m.clock.queued() == idle, "no disk, no event");
        g.load(0, diskOf());
        CHECK(g.m.clock.queued() == idle + 1, "a new disk starts the pulses again");
    }

    SECTION("polysd: track 0 and write protect are latched at the pulse");
    {
        Rig g;
        g.load(0, diskOf());
        g.load(1, diskOf(), /*ro=*/true);
        g.start();
        g.pulse();
        CHECK((g.in(0x29) & 0x30) == 0x10, "at track 0, not protected");
        g.step(true);
        CHECK((g.in(0x29) & 0x10) != 0, "the head moved, and port 29 still shows track 0");
        g.pulse();
        CHECK((g.in(0x29) & 0x10) == 0, "the next pulse shows the change");
        g.out(0x28, 2);
        CHECK((g.in(0x29) & 0x20) == 0, "another drive, before its first pulse");
        g.pulse();
        CHECK((g.in(0x29) & 0x30) == 0x30, "protected, and its own head is at track 0");
    }

    SECTION("polysd: stepping");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.step(true, 3);
        CHECK(g.sd->driveTrack(0) == 3, "three steps in");
        g.out(0x2B, kStepOn);
        g.out(0x2B, kStepOn);
        CHECK(g.sd->driveTrack(0) == 4, "one step for each rising edge");
        g.out(0x2B, kStepOff);
        CHECK(g.sd->driveTrack(0) == 4, "and none for the falling edge");
        g.step(true, 40);
        CHECK(g.sd->driveTrack(0) == 34, "it stops at track 34");
        g.step(false, 2);
        CHECK(g.sd->driveTrack(0) == 32, "out");
        g.step(false, 40);
        CHECK(g.sd->driveTrack(0) == 0, "and at track 0");
        g.out(0x2A, 0xC8);
        CHECK(g.sd->driveTrack(0) == 1, "a write of port C steps too, in its own direction");
        CHECK(g.sd->driveTrack(1) == 0, "the other drives did not move");
        g.out(0x28, 0);
        g.out(0x2A, 0);
        g.step(true);
        CHECK(g.sd->driveTrack(0) == 1 && g.sd->driveTrack(2) == 0, "no drive selected");
    }
}

void gateTests() {
    SECTION("polysd: the gates");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.pulse();
        g.out(0x2B, kRdEn);
        CHECK(!g.sd->readGate() && (g.in(0x20) & 0x04), "read waits for the pulse, DCD* is high");
        g.pulse();
        CHECK(g.sd->readGate() && !(g.in(0x20) & 0x04), "on at the pulse");
        g.out(0x2B, kRdDis);
        CHECK(!g.sd->readGate() && (g.in(0x20) & 0x04), "off at once");

        g.ureset();
        g.out(0x2B, kWrEn);
        CHECK(!g.sd->writeGate() && !(g.in(0x20) & kTdra), "write waits too, and CTS* holds TDRA");
        g.pulse();
        CHECK(g.sd->writeGate() && (g.in(0x20) & kTdra), "on at the pulse");
        g.out(0x2B, kWrDis);
        CHECK(g.sd->writeGate(), "it stays on");
        g.m.clock.advance(kSector - 100);
        CHECK(g.sd->writeGate(), "to the end of the sector");
        g.pulse();
        CHECK(!g.sd->writeGate() && (g.in(0x20) & 0x08), "and off at the next pulse");
    }
}

void readTests() {
    SECTION("polysd: read a sector");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        for (int s : {0, 1, 9}) CHECK(isGood(g.readSector(s), 0, s, pattern(0, s)), "track 0");
        g.step(true, 34);
        CHECK(isGood(g.readSector(9), 34, 9, pattern(34, 9)), "track 34 sector 9, the last");
        g.step(false, 17);
        CHECK(isGood(g.readSector(4), 17, 4, pattern(17, 4)), "track 17");

        // A sum that the 8080 can check by hand: 0102 128 times is 8100, and its complement 7EFF.
        Bytes img(kDisk);
        for (size_t i = 0; i < 256; ++i) img[i] = i % 2 ? 0x01 : 0x02;
        g.load(1, img);
        g.out(0x28, 2);
        const Bytes b = g.readSector(0);
        CHECK(b.size() == 260 && b[258] == 0xFF && b[259] == 0x7E, "the checksum, low byte first");
    }

    SECTION("polysd: the place of the sync in the sector");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.before(3);
        g.ureset();
        g.out(0x2B, kRdEn);
        g.pulse();
        g.m.clock.advance(14 * kChar - 1);
        CHECK(!(g.in(0x20) & kRda), "ten 00, two sync and two header characters take 14 times");
        g.m.clock.advance(1);
        CHECK((g.in(0x20) & kRda) && g.in(0x21) == 0x83 && g.in(0x21) == 0, "then the header waits");
        g.m.clock.advance(10 * kChar);
        CHECK((g.in(0x20) & 0x20) != 0, "a guest that does not read loses characters: overrun");
    }

    SECTION("polysd: a blank disk has no sync");
    {
        Rig g;
        g.load(0, Bytes());
        g.start();
        CHECK(g.readSector(0).empty(), "no data");
        CHECK(g.writeFrame(2, g.frame(0, 2, pattern(5, 5))), "write sector 2");
        CHECK(g.disk->bytes().size() == 3 * 256, "the file grows to that sector");
        CHECK(isGood(g.readSector(2), 0, 2, pattern(5, 5)), "it reads back");
        CHECK(g.readSector(3).empty(), "sector 3 is still blank");
        const Bytes part = g.disk->bytes();
        CHECK(g.load(0, part), "a disk written in part mounts again");
    }
}

void writeTests() {
    SECTION("polysd: write a sector");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.step(true, 5);
        const Bytes fresh = pattern(31, 8);
        Bytes       want  = g.disk->bytes();
        std::copy(fresh.begin(), fresh.end(), want.begin() + (std::ptrdiff_t)at(5, 7));
        CHECK(g.writeFrame(7, g.frame(5, 7, fresh)), "the 6852 asks for every byte");
        CHECK(g.disk->bytes() == want, "the 256 bytes are there, and nothing else changed");
        CHECK(g.disk->syncs() > 0, "and they reached the file");
        CHECK(g.log().empty(), "a standard sector is not logged");
        CHECK(isGood(g.readSector(7), 5, 7, fresh), "it reads back");
    }

    SECTION("polysd: two sectors with the gate on between them");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.before(8);
        g.ureset();
        g.out(0x2B, kWrEn);
        g.pulse();
        CHECK(g.send(g.frame(0, 8, pattern(20, 1))), "the first");
        g.out(0x2B, kWrDis);  // the ROM turns the line off and on again
        g.out(0x2B, kWrEn);
        (void)g.in(0x29);
        while (!g.pending()) g.m.clock.advance(20);
        CHECK(g.sd->writeGate() && (g.in(0x29) & 0x0F) == 9, "the gate did not go off");
        CHECK(g.send(g.frame(0, 9, pattern(21, 2))), "the second");
        g.out(0x2B, kWrDis);
        g.pulse();
        CHECK(g.onDisk(0, 8) == pattern(20, 1) && g.onDisk(0, 9) == pattern(21, 2), "both are there");
        CHECK(g.onDisk(0, 0) == pattern(0, 0) && g.onDisk(0, 7) == pattern(0, 7), "and only those");
        CHECK(g.log().empty(), "nothing to say");
    }

    SECTION("polysd: an odd header or checksum keeps the data");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        const size_t places[] = {12, 13, 270, 271};
        int          n        = 0;
        for (size_t p : places) {
            Rig h;
            h.load(0, diskOf());
            h.start();
            Bytes f = h.frame(0, 4, pattern(9, 9));
            f[p] ^= 0x01;
            h.writeFrame(4, f);
            CHECK(h.onDisk(0, 4) == pattern(9, 9), "the data is stored");
            n += h.log().find("track 0 sector 4") != std::string::npos ? 1 : 0;
            CHECK(isGood(h.readSector(4), 0, 4, pattern(9, 9)), "a read gives the standard ones");
        }
        CHECK(n == 4, "each of the four bytes is checked, and the log names the sector");

        Bytes f = g.frame(0, 4, pattern(9, 9));
        f[12]   = 0;
        g.writeFrame(4, f);
        CHECK(!g.log().empty(), "said once");
        g.writeFrame(4, f);
        CHECK(g.log().empty(), "and not again");
    }

    SECTION("polysd: no complete sector");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        const Bytes before = g.disk->bytes();
        Bytes       f      = g.frame(0, 1, pattern(9, 9));
        f[11]              = 0;  // one sync character is not enough
        g.writeFrame(1, f);
        CHECK(g.disk->bytes() == before, "no sync: nothing is stored");
        CHECK(g.log().find("no complete sector") != std::string::npos, "and the board says so");

        // The motor stops in the middle of the data.
        f = g.frame(0, 1, pattern(9, 9));
        g.before(1);
        g.ureset();
        g.out(0x2B, kWrEn);
        g.pulse();
        g.send(Bytes(f.begin(), f.begin() + 200));
        g.out(0x2B, kMotorOff);
        CHECK(g.disk->bytes() == before, "a part of the data: nothing is stored");
    }

    SECTION("polysd: write protect");
    {
        Rig g;
        g.load(0, diskOf(), /*ro=*/true);
        g.start();
        CHECK(g.writeFrame(1, g.frame(0, 1, pattern(9, 9))), "the guest sees no difference");
        CHECK(g.disk->bytes() == diskOf(), "the disk keeps its bytes");
        CHECK(g.log().find("write-protected") != std::string::npos, "said once");
        g.writeFrame(1, g.frame(0, 1, pattern(9, 9)));
        CHECK(g.log().empty(), "and not again");
    }
}

void faultTests() {
    SECTION("polysd: bad sectors");
    {
        Rig g;
        CHECK(g.sd->takesFaults("drive2") && !g.sd->takesFaults("drive3"), "drive0 to drive2");
        CHECK(g.sd->faults("drive0") == nullptr, "an empty drive has no table");
        g.load(0, diskOf());
        g.start();
        DiskFaults* f = g.sd->faults("drive0");

        f->add("0/0/3 data count=1", g.err);
        Bytes b = g.readSector(3);
        CHECK(b.size() == 260 && b[1] == 0 && std::equal(b.begin() + 2, b.begin() + 258, pattern(0, 3).begin()),
              "data: the data is intact");
        CHECK(!sumsToZero(b) && f->list()[0].hits == 1, "and the sum fails, with one hit");
        CHECK(isGood(g.readSector(3), 0, 3, pattern(0, 3)), "the fault wears off");
        f->clearAll();

        f->add("0/0/4 id", g.err);
        b = g.readSector(4);
        CHECK(b.size() == 260 && b[0] == 0x84 && b[1] == 0xFF && f->list()[0].hits == 1,
              "id: the track byte is wrong");
        CHECK(isGood(g.readSector(5), 0, 5, pattern(0, 5)), "the next sector is good");
        f->clearAll();

        f->add("0/0/6 missing", g.err);
        f->add("0/0/6 data", g.err);
        CHECK(g.readSector(6).empty(), "missing: no sync");
        CHECK(f->list()[0].hits == 1 && f->list()[1].hits == 0, "one hit, and missing comes first");
        g.pulse();
        g.m.clock.advance(kSector * 10);
        (void)g.in(0x20);
        CHECK(f->list()[0].hits == 1, "no hit with the read gate off");
        f->clearAll();

        f->add("0/0/7 write count=1", g.err);
        g.writeFrame(7, g.frame(0, 7, pattern(9, 9)));
        CHECK(g.onDisk(0, 7) == pattern(0, 7) && f->list()[0].hits == 1, "write: the old bytes stay");
        g.writeFrame(7, g.frame(0, 7, pattern(9, 9)));
        CHECK(g.onDisk(0, 7) == pattern(9, 9), "the next write works");

        g.load(0, diskOf());
        CHECK(g.sd->faults("drive0")->empty(), "a new disk brings no faults");
    }

    SECTION("polysd: the [[board.drive]] table");
    {
        Rig g;
        g.load(2, diskOf());  // sets the resolver
        CHECK(!g.sd->loadSubUnit("drive", {{"unit", "1"}, {"faults", "2/0/0 data"}}, g.err),
              "`faults` with no `mount` is refused");
        CHECK(g.sd->loadSubUnit("drive", {{"unit", "1"}, {"mount", "b.pm"}, {"readonly", "true"},
                                          {"faults", "0/0/3 data count=3"}}, g.err),
              "a whole table");
        const auto su = g.sd->subUnits();
        std::string text;
        for (const auto& fld : su[0].fields) text += fld.key + "=" + fld.text + ";";
        CHECK(su.size() == 2 && text == "unit=1;mount=b.pm;readonly=true;faults=0/0/3 data count=3;",
              "CONFIG SAVE writes it back");
    }
}

void stateTests() {
    SECTION("polysd: POC resets the board, and the front-panel RESET does not");
    {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.step(true, 2);
        g.out(0x2B, kWrEn);
        g.pulse();
        g.sd->reset(Reset::Bus);
        CHECK(g.sd->writeGate() && g.vi5() && g.in(0x28) == 1, "RESET changes nothing");
        g.sd->reset(Reset::PowerOn);
        CHECK(!g.sd->writeGate() && !g.vi5(), "POC clears the gate and the request");
        g.m.clock.advance(kSector * 2);
        CHECK(!g.vi5(), "and no disk turns");
        CHECK(g.sd->driveTrack(0) == 2, "the head stays where it is");
        g.start();
        CHECK(isGood(g.readSector(1), 2, 1, pattern(2, 1)), "the setup works again");
    }

    SECTION("polysd: a snapshot in the middle of a read");
    {
        Rig a;
        a.load(0, diskOf());
        a.start();
        a.step(true, 6);
        a.before(2);
        a.ureset();
        a.out(0x2B, kRdEn);
        a.pulse();
        Bytes first(260);
        CHECK(a.take(first, 0, 100) == 100, "the first 100 characters");
        StateWriter w;
        a.sd->serialize(w);

        Rig b;
        b.load(0, diskOf());
        b.m.clock.advance(a.m.clock.now());
        StateReader r(w.data());
        b.sd->deserialize(r);
        CHECK(r.ok(), "the blob is read in full");
        CHECK(b.sd->driveTrack(0) == 6 && b.sd->readGate(), "the head and the gate");
        CHECK(b.take(first, 100, 260) == 260, "the rest");
        CHECK(isGood(first, 6, 2, pattern(6, 2)), "the other machine reads the rest");
        (void)b.in(0x29);
        b.pulse();
        CHECK(b.vi5() && (b.in(0x29) & 0x0F) == 3, "and the pulses go on");
    }

    SECTION("polysd: a snapshot in the middle of a write");
    {
        Rig a;
        a.load(0, diskOf());
        a.start();
        a.before(2);
        a.ureset();
        a.out(0x2B, kWrEn);
        a.pulse();
        const Bytes f = a.frame(0, 2, pattern(9, 9));
        a.send(Bytes(f.begin(), f.begin() + 120));
        StateWriter w;
        a.sd->serialize(w);

        Rig b;
        b.load(0, diskOf());
        b.m.clock.advance(a.m.clock.now());
        StateReader r(w.data());
        b.sd->deserialize(r);
        b.send(Bytes(f.begin() + 120, f.end()));
        b.out(0x2B, kWrDis);
        b.pulse();
        CHECK(b.onDisk(0, 2) == pattern(9, 9) && b.log().empty(), "the sector is whole");
    }

    SECTION("polysd: the disk stops or changes after the data of a write");
    for (bool change : {false, true}) {
        Rig g;
        g.load(0, diskOf());
        g.start();
        g.step(true, 3);
        g.before(2);
        g.ureset();
        g.out(0x2B, kWrEn);
        g.pulse();
        g.send(g.frame(3, 2, pattern(9, 9)));
        g.m.clock.advance(6 * kChar);  // the last characters go out
        if (!change) {
            g.out(0x2B, kMotorOff);
            CHECK(g.onDisk(3, 2) == pattern(9, 9), "the motor stops: the data was on the disk");
            continue;
        }
        (void)g.in(0x20);
        g.load(0, diskOf());
        CHECK(g.sd->driveTrack(0) == 3, "a new disk does not move the head");
        g.out(0x2B, kWrDis);
        g.pulse();
        CHECK(g.disk->bytes() == diskOf(), "the new disk does not get the old sector");
        CHECK(g.sd->unmount("drive0", g.err) && g.sd->driveTrack(0) == 3, "nor does UNMOUNT");
    }
}

// The built-in `poly8813`, or one with Polex and Bootmod in place of the disk ROMs, with a disk in
// drive 1. The screen is read from the RAM of the VTI.
struct System {
    Machine         m;
    NullDisplay     disp;
    MemoryMedia*    disk   = nullptr;
    Board*          vti    = nullptr;
    ScriptedStream* kbd    = nullptr;
    uint16_t        screen = 0x1800;
    std::string     err;

    explicit System(bool bootmod = false) {
        VtiBoard::setDisplay(&disp);
        if (bootmod) {
            screen = 0xF800;
            CHECK(loadMachine(*findMachine("poly88"), m, err), "poly88 loads");
            Board* cpu = m.find("cpu0");
            cpu->loadSubUnit("socket", {{"at", "0400"}, {"mount", "builtin:polex311"}}, err);
            cpu->loadSubUnit("socket", {{"at", "0800"}, {"mount", "builtin:bootmod"}}, err);
            setProperty(*cpu, "memory_disable", "true", err);
            setProperty(*cpu, "phantom", "true", err);
            m.remove("mem0", err);
            Board* ram = m.add("memory", "mem0", err);
            setProperty(*ram, "fill", "zero", err);
            ram->loadSubUnit("region", {{"type", "ram"}, {"at", "0000"}, {"size", "62K"}}, err);
            m.add("polysd", "sd0", err);
        } else {
            CHECK(loadMachine(*findMachine("poly8813"), m, err), "poly8813 loads");
        }
        vti = m.find("vti0");
        vti->connect("keyboard", "scripted", err);
        kbd = dynamic_cast<ScriptedStream*>(vti->unitStream("keyboard"));
        m.power();
    }
    ~System() {
        VtiBoard::setDisplay(nullptr);
        setMediaResolver(openHostMedia);
    }

    void load(Bytes image) {
        setMediaResolver([this, img = std::move(image)](const std::string& p, bool r, std::string&) {
            auto md = std::make_unique<MemoryMedia>(p, img, r);
            disk    = md.get();
            return std::unique_ptr<MediaFile>(std::move(md));
        });
        CHECK(m.find("sd0")->mount("drive0", "test.pm", false, err), "the disk mounts");
    }
    bool pumps = false;  // also pump every board, as the run loop does
    void run(int n) {
        for (int i = 0; i < n; ++i) {
            if ((i & 0xFF) == 0) {
                vti->pump();
                if (pumps) m.pump();
            }
            StepResult s = m.master()->step(m.bus);
            m.clock.advance(s.tStates + m.bus.takeWaitStates());
        }
    }
    std::string row(int n) {
        std::string s;
        for (int i = 0; i < 64; ++i) {
            const uint8_t c = m.bus.peek((uint16_t)(screen + n * 64 + i));
            s += (c & 0x80) && c != 0xFF ? (char)(c & 0x7F) : ' ';
        }
        return s;
    }
    // Runs until `text` starts a row, at most 20 seconds of the machine's time.
    bool shows(const std::string& text) {
        const uint64_t end = m.clock.now() + 20u * 1843200u;
        do {
            for (int n = 0; n < 16; ++n)
                if (row(n).compare(0, text.size(), text) == 0) return true;
            run(5000);
        } while (m.clock.now() < end);
        return false;
    }
    // One key at a time.
    void type(const std::string& s) {
        for (char c : s) {
            kbd->feed(std::string(1, c));
            run(30000);
        }
    }
};

Bytes execDisk() {
    std::ifstream f(std::string(ALTAIR_SOURCE_DIR) + "/tests/media/polymorphic/EXEC961.PM",
                    std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

void bootTests() {
    SECTION("polysd: the v7.5 disk ROMs with no disk, then with the Exec disk");
    {
        System g;
        // 0306 is the code for "no disk or door open" in the System 88 User's Manual.
        CHECK(g.shows("(Error 0306)"), "with no disk, the ROM cannot read the directory");

        const Bytes image = execDisk();
        CHECK(image.size() == kDisk, "EXEC961.PM is a whole disk");
        if (image.size() != kDisk) return;
        g.load(image);
        g.m.reset(Reset::Bus);
        CHECK(g.shows("(Exec 96 11/23/82- Top of RAM is FFFF)"), "a reset boots Exec from the disk");
        CHECK(g.shows("$"), "which prints its prompt");
        CHECK(g.disk->bytes() == image, "and the boot writes nothing");

        g.type("RENAME ARISE.GO WAKE\r");
        CHECK(g.shows("<1<ARISE.GO renamed to <1<WAKE.GO"), "a command that writes the directory");
        // The directory is the first four sectors. The image has the new name, and nothing else moved.
        const Bytes&      now  = g.disk->bytes();
        const std::string dir(now.begin(), now.begin() + 1024);
        CHECK(now.size() == kDisk && dir.find("WAKEGO") != std::string::npos &&
                  dir.find("ARISEGO") == std::string::npos,
              "the new name is in the directory on the disk");
        CHECK(std::equal(now.begin() + 1024, now.end(), image.begin() + 1024),
              "and no sector after the directory changed");

        g.type("LIST\r");
        CHECK(g.shows("    2 WAKE.GO"), "LIST reads it back");
    }

    SECTION("polysd: Exec boots flat out");
    {
        // Issue #1025. The ROM waits 60 line cycles for the motor while each sector pulse
        // counts the motor's timeout down. Flat out, both must come in T-states. Host time
        // is held still, so a line clock on host time would never tick.
        System g;
        g.pumps = true;
        g.m.bus.busClock().setHostNs([] { return uint64_t(1000000000); });
        CHECK(setProperty(*g.m.find("cpu0"), "clock_hz", "0", g.err), "cpu0 runs flat out");
        CHECK(g.m.clock.free(), "the clock is free");
        const Bytes image = execDisk();
        if (image.size() != kDisk) return;
        g.load(image);
        g.m.reset(Reset::Bus);
        CHECK(g.shows("(Exec 96 11/23/82- Top of RAM is FFFF)"), "a reset boots Exec from the disk");
        CHECK(g.shows("$"), "which prints its prompt");
    }

    SECTION("polysd: Bootmod boots from the board too");
    {
        System g(true);
        // MVI A,5A; STA 2000; JMP 0105. Bootmod loads the sector at 0100 and jumps to it.
        Bytes         image(kDisk);
        const uint8_t code[] = {0x3E, 0x5A, 0x32, 0x00, 0x20, 0xC3, 0x05, 0x01};
        std::copy(std::begin(code), std::end(code), image.begin());
        g.load(image);
        CHECK(g.shows(">"), "Polex prints its prompt");
        g.type("BO P\r");
        CHECK(g.shows("Booting Poly SD..."), "BO P finds the controller");
        const uint64_t end = g.m.clock.now() + 20u * 1843200u;
        while (g.m.bus.peek(0x2000) != 0x5A && g.m.clock.now() < end) g.run(5000);
        CHECK(g.m.bus.peek(0x2000) == 0x5A, "and runs sector 0 of track 0");
    }
}

} // namespace

void test_polysd() {
    portTests();
    pulseTests();
    gateTests();
    readTests();
    writeTests();
    faultTests();
    stateTests();
    bootTests();
}
