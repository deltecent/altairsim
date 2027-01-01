// The FujiNet S-100 board's disk controller (src/boards/fujinet-disk.h).
//
// THE ORACLE IS reference/FujiNet S-100.md, section 4. There is no bus, no link and no waiting
// here. The test is the guest and FujiNet, and both clocks are numbers that it passes in.

#include "boards/fujinet-disk.h"
#include "core/statefile.h"
#include "test.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace altair;

namespace {

using Bytes = std::vector<uint8_t>;
using Kind  = FujiDisk::Request::Kind;
using Mount = FujiDisk::Mount;

constexpr int kSector = FujiDisk::kSector;

// What FujiNet holds for one drive.
struct Image {
    int                     tracks  = 77;
    int                     sectors = 32;
    std::map<uint32_t, Bytes> written;
};

uint8_t pattern(int drive, uint32_t block, int at) {
    return static_cast<uint8_t>(drive * 91 + static_cast<int>(block) * 7 + at);
}

Bytes percom(int tracks, int spt, int size) {
    Bytes b(12, 0);
    b[0] = static_cast<uint8_t>(tracks);
    b[2] = static_cast<uint8_t>(spt >> 8);
    b[3] = static_cast<uint8_t>(spt);
    b[6] = static_cast<uint8_t>(size >> 8);
    b[7] = static_cast<uint8_t>(size);
    return b;
}

struct Rig {
    FujiDisk                           disk;
    std::array<std::optional<Image>, 8> images;
    uint64_t                           us = 1'000'000;     // emulated
    uint64_t                           ns = 5'000'000'000;  // host
    uint64_t                           hz = 2'000'000;
    std::vector<std::string>           lost;

    Rig() {
        disk.onLost = [this](int d, int t, int s, const char*) {
            lost.push_back(std::to_string(d) + "/" + std::to_string(t) + "/" + std::to_string(s));
        };
    }
    FujiDisk::Time now() const { return {us * hz / 1'000'000, hz}; }
    uint8_t        in(int reg) { return disk.read(reg, now()); }
    void           out(int reg, uint8_t v) { disk.write(reg, v, now()); }
    // Time that passes on both clocks, with the machine pumped.
    void after(uint64_t dus) {
        us += dus;
        ns += dus * 1000;
        disk.pass(now(), ns);
    }

    Bytes block(int drive, uint32_t n) const {
        const auto& w = images[static_cast<size_t>(drive)]->written;
        if (const auto it = w.find(n); it != w.end()) return it->second;
        Bytes b(kSector);
        for (int i = 0; i < kSector; ++i) b[static_cast<size_t>(i)] = pattern(drive, n, i);
        return b;
    }
    void answer(const FujiDisk::Request& r) {
        auto& im = images[static_cast<size_t>(r.drive)];
        if (!im) return disk.reply(false, {}, ns);
        if (r.kind == Kind::Geometry)
            return disk.reply(true, percom(im->tracks == 2048 ? 0 : im->tracks, im->sectors, kSector), ns);
        if (r.kind == Kind::Read) return disk.reply(true, block(r.drive, r.block), ns);
        im->written[r.block] = Bytes(r.data.begin(), r.data.end());
        disk.reply(true, {}, ns);
    }
    // FujiNet answers at most `most` requests. Returns how many there were.
    int serve(int most = 5000, bool checks = true) {
        int n = 0;
        while (n < most) {
            const auto r = disk.next(checks, ns);
            if (!r) break;
            answer(*r);
            ++n;
        }
        return n;
    }
    // Read the sector port, one sector time apart, until sector true for `s`.
    bool seek(int s) {
        for (int i = 0; i < 200; ++i) {
            const uint8_t v = in(1);
            if (!(v & 1) && ((v >> 1) & 0x1F) == s) return true;
            serve();
            us += 12'500;
        }
        return false;
    }
    Bytes sector() {
        Bytes b(kSector);
        for (auto& x : b) x = in(2);
        return b;
    }
    void put(int n, uint8_t v) {
        for (int i = 0; i < n; ++i) out(2, v);
    }
    // Sector `n` of drive 0 when the guest wrote only its first `len` bytes.
    Bytes part(uint32_t n, int len, uint8_t v) const {
        Bytes b(kSector);
        for (int i = 0; i < kSector; ++i) b[static_cast<size_t>(i)] = i < len ? v : pattern(0, n, i);
        return b;
    }
    void step(int n, uint8_t cmd = 0x01) {
        for (int i = 0; i < n; ++i) {
            out(1, cmd);
            us += 50'000;
        }
    }
};

// Drive 0 is an 8-inch disk or a minidisk, and its mount is known.
Rig mounted(int tracks = 77, int sectors = 32) {
    Rig r;
    r.images[0] = Image{tracks, sectors, {}};
    r.serve();
    r.disk.onLost = nullptr;  // it points at the Rig that this one was made from
    return r;
}
void watch(Rig& r) {
    r.disk.onLost = [&r](int d, int t, int s, const char*) {
        r.lost.push_back(std::to_string(d) + "/" + std::to_string(t) + "/" + std::to_string(s));
    };
}

void selecting() {
    SECTION("fujinet_disk: select");
    {
        Rig r = mounted();
        CHECK(r.in(0) == 0xFF && r.in(1) == 0xFF, "nothing is selected at the start");
        r.out(1, 0x04);
        CHECK(r.in(0) == 0xFF, "a command with no drive does nothing");
        r.out(0, 0);
        CHECK(r.in(0) == 0xA5, "8-inch: ready, on track 0, head up, interrupts read as off");
        CHECK(r.in(1) == 0xFF, "no sector yet");
        CHECK(r.in(3) == 0x00, "+3 reads 00");
        r.out(1, 0x04);
        CHECK(r.in(0) == 0xA1, "head load");
        r.out(1, 0x08);
        CHECK(r.in(0) == 0xA5, "head unload");
        r.out(1, 0x04);
        r.out(0, 0);
        CHECK(r.in(0) == 0xA5, "a select unloads the head");
        r.out(1, 0x30);
        CHECK(r.in(0) == 0xA5, "the interrupt commands cannot be seen");
        r.out(0, 0x80);
        CHECK(r.in(0) == 0xFF && r.in(1) == 0xFF, "bit 7 deselects");
        r.out(0, 0x08);
        CHECK(r.in(0) == 0xA5 && r.disk.selected() == 0, "the drive is three bits");
        r.out(0, 1);
        CHECK(r.in(0) == 0xFF && r.in(1) == 0xFF, "a drive with no disk");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        CHECK(r.in(0) == 0xA1, "a minidisk has its head loaded");
        r.out(1, 0x08);
        CHECK(r.in(0) == 0xA1, "and cannot unload it");
    }

    SECTION("fujinet_disk: a disk that arrives, and one that goes away");
    {
        Rig r;
        r.images[2] = Image{};
        r.out(0, 2);
        CHECK(r.in(0) == 0xFF, "the mount is not known yet");
        CHECK(r.disk.waiting(), "the guest waits for FujiNet");
        r.serve();
        CHECK(r.in(0) == 0xA5, "the drive becomes ready while it is selected");
        CHECK(!r.disk.waiting(), "nothing to wait for");
        r.images[2].reset();
        r.ns += FujiDisk::kCheckNs;
        r.out(0, 2);
        CHECK(r.in(0) == 0xA5, "ready until the check is answered");
        r.serve();
        CHECK(r.in(0) == 0xFF && r.in(1) == 0xFF, "then not ready");
        CHECK(!r.disk.waiting(), "no disk is an answer");
        r.images[2] = Image{};
        r.ns += FujiDisk::kCheckNs;
        CHECK(r.serve() == 0, "a drive known to be empty is not checked again");
        r.out(0, 2);
        CHECK(r.serve() == 1 && r.in(0) == 0xA5, "a select checks it");
    }
}

void stepping() {
    SECTION("fujinet_disk: step");
    // The step time, to the microsecond.
    const auto takes = [](Rig& r, uint8_t cmd, uint64_t us) {
        r.out(1, cmd);
        const bool begins = (r.in(0) & 0x06) == 0x06;
        r.us += us - 1;
        const bool holds = (r.in(0) & 0x06) == 0x06;
        r.us += 1;
        return begins && holds && (r.in(0) & 0x06) == 0x00;
    };
    {
        Rig r = mounted(2048);
        r.out(0, 0);
        r.out(1, 0x04);
        CHECK(takes(r, 0x01, 10'500), "8-inch: 10.5 ms, then the head is loaded again");
        CHECK(r.in(0) == 0xE1, "track 1 is not track 0");
        CHECK(takes(r, 0x03, 10'500) && r.in(0) == 0xA1, "out wins over in, back to track 0");
        CHECK(takes(r, 0x02, 10'500) && r.disk.drive(0).track == 0, "track 0 is the end");
        CHECK(r.in(0) == 0xA1, "and still reads as track 0");
        r.step(75);
        CHECK(takes(r, 0x01, 10'500) && r.disk.drive(0).track == 76, "75 to 76 is slow");
        CHECK(takes(r, 0x01, 260) && r.disk.drive(0).track == 77, "76 to 77 is fast");
        CHECK(takes(r, 0x02, 260) && r.disk.drive(0).track == 76, "77 to 76 is fast");
        CHECK(takes(r, 0x02, 10'500), "76 to 75 is slow");
        r.step(4100);
        CHECK(r.disk.drive(0).track == 4095, "the track number stops at 4095");
        r.hz = 4'000'000;
        r.disk.pass(r.now(), r.ns);
        CHECK(takes(r, 0x02, 260), "the step time does not depend on the processor");
        r.out(1, 0x08);
        r.out(1, 0x01);
        r.us += 10'500;
        CHECK((r.in(0) & 0x06) == 0x04, "a head that is up stays up after a step");
        r.out(1, 0x01);
        r.out(0, 0);
        r.us += 1;
        CHECK((r.in(0) & 0x02) == 0, "a select ends the step");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        CHECK(takes(r, 0x01, 50'000), "minidisk: 50 ms");
        r.step(80);
        CHECK(takes(r, 0x01, 50'000), "also above track 76");
    }
    {
        Rig r = mounted();
        r.images[1] = Image{};
        r.ns += FujiDisk::kCheckNs;
        r.out(0, 1);
        r.serve();
        r.out(0, 0);
        r.step(5);
        r.out(0, 1);
        CHECK((r.in(0) & 0x40) == 0, "drive 1 is on track 0");
        r.step(2);
        r.out(0, 0);
        CHECK((r.in(0) & 0x40) != 0 && r.disk.drive(0).track == 5 && r.disk.drive(1).track == 2,
              "each drive has its own track");
    }
}

void reading() {
    SECTION("fujinet_disk: read");
    {
        Rig r = mounted();
        r.out(0, 0);
        r.out(1, 0x04);
        CHECK(!r.disk.next(true, r.ns), "a select and a head load ask for nothing");
        CHECK(r.in(1) == 0xFF, "the read that asks for the track");
        r.us += 5'208;
        CHECK(r.in(1) == 0xFF && r.disk.waiting(), "no sector before its data");
        const auto q = r.disk.next(true, r.ns);
        CHECK(q && q->kind == Kind::Read && q->drive == 0 && q->block == 0, "sector 0 first");
        CHECK(!r.disk.next(true, r.ns), "one request at a time");
        r.answer(*q);
        CHECK(r.in(1) == 0xFF, "this read finds sector 0, and the guest gets the old value");
        CHECK((r.in(0) & 0x80) != 0, "no data before sector true is read");
        CHECK(r.in(1) == 0xC0, "sector true for sector 0");
        CHECK((r.in(0) & 0x80) == 0, "read data is ready");
        CHECK(r.in(1) == 0xC1, "sector true is there for one read only");
        CHECK(r.in(1) == 0xC1, "and does not come back");
        CHECK(r.sector() == r.block(0, 0), "the data");
        r.us += 5'208;
        r.in(1);
        CHECK(r.in(1) == 0xC1, "sector 1 is not here: the slow network");
        r.serve(1);
        r.in(1);
        CHECK(r.in(1) == 0xC2, "now it is");
        CHECK(r.serve() == 30, "the rest of the track comes without another access");
        CHECK(!r.disk.waiting(), "and then the guest waits for nothing");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        r.serve();
        r.out(0, 0);  // the sector time starts at the select
        r.us += 5'207;
        r.in(1);
        CHECK(r.in(1) == 0xFF, "one sector time after the select, not before");
        r.us += 1;
        r.in(1);
        CHECK(r.in(1) == 0xC0, "8-inch: 5208 us");
        r.us += 5'207;
        r.in(1);
        CHECK(r.in(1) == 0xC1, "not before the next one");
        r.us += 1;
        r.in(1);
        CHECK(r.in(1) == 0xC2, "sector 1");
        r.us += 5'208;
        r.in(0);
        r.out(0, 0);
        r.in(1);
        CHECK(r.in(1) == 0xFF, "a select starts the sector time again");
        r.us += 5'208;
        r.in(1);
        CHECK(r.in(1) == 0xC0, "at sector 0");
        r.us += 5'208;
        r.in(1);
        r.in(1);
        r.us += 5'208 * 10;
        r.in(1);
        CHECK(r.in(1) == 0xC4, "late reads miss no sector");
        r.in(1);
        CHECK(r.in(1) == 0xC5, "and do not get two at once");
        CHECK(r.seek(31) && r.seek(0), "0 follows 31");
        CHECK(r.sector() == r.block(0, 0), "with its data");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        r.in(1);
        CHECK(r.serve() == 16, "a minidisk track has 16 sectors");
        r.out(0, 0);
        r.us += 12'499;
        r.in(1);
        CHECK(r.in(1) == 0xFF, "a minidisk is slower");
        r.us += 1;
        r.in(1);
        CHECK(r.in(1) == 0xC0, "minidisk: 12500 us");
        CHECK(r.seek(15), "sector 15");
        CHECK(r.in(1) == 0xC0, "then 0");  // seek() let its time pass
        r.step(3);
        CHECK(r.seek(2) && r.sector() == r.block(0, 3 * 16 + 2), "block = track x 16 + sector");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        CHECK(r.seek(4), "sector 4");
        for (int i = 0; i < 136; ++i) r.in(2);
        CHECK((r.in(0) & 0x80) == 0, "ready up to the 137th byte");
        r.in(2);
        CHECK((r.in(0) & 0x80) != 0, "not after it");
        CHECK(r.in(2) == r.block(0, 5)[0], "more reads go on into the next sector");
        CHECK(r.seek(31), "sector 31");
        r.sector();
        CHECK(r.in(2) == 0x00, "after the last sector there is nothing");
        r.out(1, 0x04);
        CHECK(r.in(1) == 0xFF, "an 8-inch head command clears the sector position");
        CHECK(r.seek(3), "sector 3");
        r.out(1, 0x01);
        CHECK(r.in(1) == 0xFF, "so does a step");
        CHECK(r.seek(3) && r.sector() == r.block(0, 35), "track 1");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        CHECK(r.seek(3), "minidisk sector 3");
        r.out(1, 0x04);
        CHECK(r.in(1) == 0xC8, "a minidisk head command leaves the sector position");
        r.out(1, 0x01);
        CHECK(r.in(1) == 0xFF, "a minidisk step clears it");
    }
    {
        Rig r = mounted(2048);
        r.out(0, 0);
        r.step(2047);
        CHECK(r.seek(9) && r.sector() == r.block(0, 2047 * 32 + 9), "8 MB: the last track");
        r.step(1);
        r.in(1);
        r.us += 5'208;
        CHECK(r.serve() == 0 && r.in(1) == 0xFF && !r.disk.waiting(), "past the end: nothing");
    }
}

void writing() {
    SECTION("fujinet_disk: write");
    {
        Rig r = mounted();
        watch(r);
        r.out(0, 0);
        CHECK(r.seek(6), "sector 6");
        r.serve();
        r.put(3, 0x11);
        CHECK((r.in(0) & 1) == 1, "write is off");
        r.out(1, 0x80);
        CHECK((r.in(0) & 1) == 0, "ready for write data");
        r.put(136, 0x5A);
        CHECK(!r.disk.dirty() && !r.disk.next(true, r.ns), "136 bytes are not sent");
        r.put(1, 0xA5);
        CHECK(r.disk.dirty(), "the 137th byte makes the sector whole");
        r.put(20, 0xEE);
        CHECK((r.in(0) & 1) == 0, "still ready for write data");
        const auto q = r.disk.next(false, r.ns);
        CHECK(q && q->kind == Kind::Write && q->block == 6, "the write goes out");
        CHECK(r.disk.dirty(), "it is not with FujiNet until the answer");
        r.answer(*q);
        CHECK(!r.disk.dirty() && !r.disk.next(false, r.ns), "then it is");
        r.in(1);
        CHECK((r.in(0) & 1) == 1, "the next sector read ends the write");
        CHECK(!r.disk.dirty() && !r.disk.next(false, r.ns), "the sector is sent once");
        Bytes want(kSector, 0x5A);
        want.back() = 0xA5;
        CHECK(r.block(0, 6) == want, "137 bytes, and the rest were dropped");
        r.us += 5'208;
        CHECK(r.seek(7) && r.sector() == r.block(0, 7), "sector 7 is not touched");
        CHECK(r.seek(6) && r.sector() == want, "the guest reads it back");
        CHECK(r.lost.empty(), "nothing was lost");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        CHECK(r.seek(2), "sector 2");
        r.out(1, 0x80);
        r.put(10, 0x77);
        r.in(1);
        r.serve();
        CHECK(r.block(0, 2) == r.part(2, 10, 0x77), "a short write keeps the rest of the sector");
        CHECK(r.seek(3), "sector 3");
        r.out(1, 0x80);
        r.in(1);
        CHECK(!r.disk.dirty() && (r.in(0) & 1) == 1, "write enable with no data writes nothing");

        CHECK(r.seek(4), "sector 4");
        r.out(1, 0x80);
        r.put(136, 0x44);
        r.out(1, 0x01);
        CHECK(r.disk.dirty(), "a step ends a write");
        r.serve();
        CHECK(r.block(0, 4) == r.part(4, 136, 0x44), "on the old track");
        CHECK(r.seek(4), "track 1, sector 4");
        r.out(1, 0x01);
        r.out(1, 0x80);
        r.put(5, 0x45);
        r.in(1);
        CHECK(!r.disk.dirty(), "after a step no sector is under the head");
        r.step(1, 0x02);
        CHECK(r.seek(5), "track 1, sector 5");
        r.out(1, 0x80);
        r.put(136, 0x55);
        r.out(0, 0x80);
        r.serve();
        CHECK(r.block(0, 32 + 5) == r.part(32 + 5, 136, 0x55), "a select ends a write");
        r.out(0, 0);
        CHECK(r.seek(8), "sector 8");
        r.out(1, 0x80);
        r.put(136, 0x66);
        r.disk.reset(r.now());
        CHECK(r.in(0) == 0xFF && r.disk.selected() < 0, "RESET* deselects");
        CHECK(r.disk.dirty() && r.disk.drive(0).track == 1, "ends a write, and the head stays");
        CHECK(r.serve() == 1 && r.block(0, 32 + 8) == r.part(32 + 8, 136, 0x66), "tracks stay too");
        r.out(0, 0);
        CHECK(r.in(0) == 0xE5, "and the mount");
        CHECK(r.seek(9), "sector 9");
        r.out(1, 0x80);
        r.put(136, 0x99);
        r.disk.finishWrite();
        CHECK(r.disk.dirty(), "the end of the machine ends a write");
        r.step(1);
        r.in(1);
        r.disk.finishWrite();
        const auto last = r.disk.next(false, r.ns);
        CHECK(last && last->kind == Kind::Write, "and nothing is read any more");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        CHECK(r.seek(0), "sector 0");
        r.serve();
        r.out(1, 0x80);
        r.put(137, 0x01);
        r.step(1);
        r.in(1);
        const auto a = r.disk.next(false, r.ns);
        CHECK(a && a->kind == Kind::Read && a->track == 1, "reads go before writes");
        r.answer(*a);
        CHECK(r.serve() == 32 && r.block(0, 0) == Bytes(kSector, 0x01), "then the write");
    }
}

void memory() {
    SECTION("fujinet_disk: tracks in memory");
    {
        Rig r = mounted();
        r.images[1] = Image{};
        r.ns += FujiDisk::kCheckNs;
        r.out(0, 1);
        r.serve();
        CHECK(r.seek(1) && r.sector() == r.block(1, 1), "drive 1");
        r.out(0, 0);
        CHECK(r.seek(1) && r.sector() == r.block(0, 1), "drive 0, the same track");
        r.serve();
        r.out(0, 1);
        r.in(1);
        r.ns += FujiDisk::kCheckNs;
        const auto q = r.disk.next(true, r.ns);
        CHECK(q && q->kind == Kind::Geometry, "drive 1 is still in memory");
    }
    {
        // 24 tracks fit. The 25th takes the place of the one not used for the longest time.
        Rig r = mounted();
        r.out(0, 0);
        const auto fetched = [&r] {
            r.in(1);
            return r.serve(5000, false);
        };
        for (int t = 0; t < 24; ++t) {
            if (t) r.step(1);
            fetched();
        }
        r.step(23, 0x02);
        CHECK(fetched() == 0, "track 0 is still there");
        r.step(24);
        CHECK(fetched() == 32, "track 24 is new");
        r.step(24, 0x02);
        CHECK(fetched() == 0, "track 0 was used last, and stays");
        r.step(1);
        CHECK(fetched() == 32, "track 1 made room");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        for (int t = 0; t < 24; ++t) {
            if (t) r.step(1);
            r.in(1);
        }
        r.step(1);
        r.in(1);
        CHECK(!r.disk.waiting() && r.in(1) == 0xFF, "24 tracks wait: no room for another");
        const auto q = r.disk.next(false, r.ns);
        CHECK(q && q->track == 23, "the newest goes first");
        r.answer(*q);
        CHECK(r.serve(31, false) == 31, "to its end");
        const auto o = r.disk.next(false, r.ns);
        CHECK(o && o->track == 22, "then the one before it");
        r.answer(*o);
        r.in(1);
        CHECK(r.disk.waiting(), "then there is room");
        const auto n = r.disk.next(false, r.ns);
        CHECK(n && n->track == 24, "for track 24");
    }
    {
        // A sector that waits to be sent keeps its track in memory.
        Rig r = mounted();
        r.out(0, 0);
        CHECK(r.seek(0), "sector 0");
        r.serve();
        r.out(1, 0x80);
        r.put(137, 0x42);
        for (int t = 1; t < 30; ++t) {
            r.step(1);
            r.in(1);
            for (int i = 0; i < 32; ++i) {
                const auto q = r.disk.next(false, r.ns);
                if (q) r.answer(*q);
            }
        }
        r.serve();
        CHECK(r.block(0, 0) == Bytes(kSector, 0x42), "it was not overwritten");
    }
}

void failing() {
    SECTION("fujinet_disk: a read that fails");
    {
        Rig r = mounted();
        r.out(0, 0);
        r.serve();
        r.ns += FujiDisk::kCheckNs;
        r.serve();
        r.ns += FujiDisk::kCheckNs;
        r.in(1);
        CHECK(r.disk.waiting(), "a new read");
        (void)r.disk.next(true, r.ns);
        r.disk.reply(false, {}, r.ns);
        CHECK(!r.disk.waiting(), "FujiNet answered, so this is not waiting");
        const auto c = r.disk.next(true, r.ns);
        CHECK(c && c->kind == Kind::Geometry && c->drive == 0, "the mount is checked");
        r.answer(*c);
        r.ns += FujiDisk::kRetryNs - 1;
        CHECK(!r.disk.next(true, r.ns), "nothing for 200 ms");
        r.ns += 1;
        const auto q = r.disk.next(true, r.ns);
        CHECK(q && q->kind == Kind::Read && q->block == 0, "then the same sector again");
        r.disk.reply(true, Bytes(136), r.ns);
        CHECK(!r.disk.next(false, r.ns), "a short sector is a failure too");
        r.ns += FujiDisk::kRetryNs;
        r.serve(1, false);
        CHECK(r.disk.waiting(), "a good read, and the guest waits for the next one");
        CHECK(r.serve() >= 31 && r.seek(0) && r.sector() == r.block(0, 0), "it works again");
    }

    SECTION("fujinet_disk: a write that fails");
    {
        Rig r = mounted();
        watch(r);
        r.out(0, 0);
        const auto one = [&r](int s) {
            r.seek(s);
            r.serve();
            r.out(1, 0x80);
            r.put(137, 0x33);
            r.in(1);
        };
        const auto refuse = [&r](int most) {
            int n = 0;
            while (n < most) {
                const auto q = r.disk.next(false, r.ns);
                if (!q) break;
                r.disk.reply(false, {}, r.ns);
                ++n;
            }
            return n;
        };
        one(3);
        CHECK(refuse(3) == 3 && r.disk.dirty() && r.lost.empty(), "three failures: still tried");
        CHECK(r.serve(1) == 1 && !r.disk.dirty(), "the fourth try is good");
        one(4);
        CHECK(refuse(50) == 4 && !r.disk.dirty(), "four failures: it gives up");
        CHECK(r.lost == std::vector<std::string>{"0/0/4"}, "and the operator hears which one");
        one(5);
        CHECK(refuse(50) == 4, "the next sector gets its own four");
    }

    SECTION("fujinet_disk: a write to a disk that went away");
    // The guest writes a sector while a mount check is out. The answer to the check is `p`.
    const auto during = [](const Bytes& p, bool good) {
        Rig r = mounted();
        watch(r);
        r.out(0, 0);
        r.seek(3);
        r.serve(5000, false);
        r.out(1, 0x80);
        r.ns += FujiDisk::kCheckNs;
        const auto q = r.disk.next(true, r.ns);
        r.put(137, 0x33);
        r.in(1);
        CHECK(q && q->kind == Kind::Geometry && r.disk.dirty(), "a sector waits");
        r.disk.reply(good, p, r.ns);
        CHECK(!r.disk.next(false, r.ns) && !r.disk.dirty(), "it is not sent");
        CHECK(r.lost == std::vector<std::string>{"0/0/3"}, "it is reported");
    };
    during({}, false);                        // no disk
    during(percom(35, 16, kSector), true);    // a minidisk
    {
        Rig r = mounted();
        watch(r);
        r.out(0, 0);
        r.seek(3);
        r.serve();
        r.out(1, 0x80);
        r.put(5, 0x33);
        r.images[0].reset();
        r.ns += FujiDisk::kCheckNs;
        r.disk.forget();
        CHECK(r.lost == std::vector<std::string>{"0/0/3"}, "in the middle of a write");
        CHECK((r.in(0) & 1) == 0, "write enable stays");
        r.put(5, 0x33);
        r.in(1);
        CHECK((r.in(0) & 1) == 1 && !r.disk.dirty() && r.lost.size() == 1, "until a sector read");
    }
}

void idling() {
    SECTION("fujinet_disk: idle tracks are forgotten");
    // How long until the board asks FujiNet for something, in ms.
    const auto forgets = [](Rig& r) {
        r.serve();
        r.ns += FujiDisk::kCheckNs;
        r.serve();
        r.after(0);  // the wait ends here
        for (int ms = 0; ms < 8000; ms += 100) {
            if (r.disk.next(true, r.ns)) return ms;
            r.after(100'000);
        }
        return -1;
    };
    {
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        r.after(0);
        CHECK(forgets(r) == 1300, "8-inch, head up: 1.3 s");
        r.disk.reply(true, percom(77, 32, kSector), r.ns);
        CHECK(r.in(0) == 0xA5, "the drive stays selected");
        for (int i = 0; i < 40; ++i) r.after(100'000);
        CHECK(!r.disk.next(true, r.ns), "once, until the next activity");
        r.in(1);
        CHECK(r.serve(5000, false) == 32, "the track is read again");
    }
    {
        Rig r = mounted();
        r.images[1] = Image{};
        r.ns += FujiDisk::kCheckNs;
        r.out(0, 1);
        r.serve();
        r.in(1);
        r.serve();
        r.out(0, 0);
        r.after(0);
        for (int i = 0; i < 20; ++i) r.after(100'000);
        r.out(0, 1);
        r.in(1);
        CHECK(r.serve(5000, false) == 0, "only the tracks of the drive that is selected");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        r.out(1, 0x04);
        r.in(1);
        r.after(0);
        CHECK(forgets(r) == -1, "8-inch, head loaded: never");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        r.serve();
        r.after(0);
        r.ns += 60'000'000'000;
        r.disk.pass(r.now(), r.ns);
        r.in(1);
        CHECK(r.serve(5000, false) == 0, "not while the machine is stopped");
        r.after(0);
        r.us += 60'000'000;
        r.disk.pass(r.now(), r.ns);
        r.in(1);
        CHECK(r.serve(5000, false) == 0, "nor when only emulated time passed");
    }
    {
        // What the guest wrote is sent even when its track is idle.
        Rig r = mounted();
        watch(r);
        r.out(0, 0);
        r.seek(3);
        r.serve();
        r.out(1, 0x80);
        r.put(137, 0x33);
        r.in(1);
        r.after(0);
        for (int i = 0; i < 20; ++i) r.after(100'000);
        CHECK(r.disk.dirty() && r.lost.empty(), "a sector that waits is kept");
        r.serve();
        CHECK(r.block(0, 3) == Bytes(kSector, 0x33), "and sent");
        r.seek(3);
        r.out(1, 0x80);
        r.put(136, 0x44);
        r.after(0);
        for (int i = 0; i < 20; ++i) r.after(100'000);
        CHECK(!r.disk.dirty() && r.lost == std::vector<std::string>{"0/0/3"},
              "a sector written in part is lost, and reported");
        r.lost.clear();
        // As a BIOS does it: load the head, write, unload the head.
        r.out(1, 0x04);
        r.seek(4);
        r.out(1, 0x80);
        r.put(137, 0x55);
        r.out(1, 0x08);
        r.after(0);
        for (int i = 0; i < 20; ++i) r.after(100'000);
        CHECK(r.disk.dirty() && r.lost.empty(), "a whole one is kept, with no sector read after it");
        r.serve();
        CHECK(r.block(0, 4) == Bytes(kSector, 0x55), "and sent");
    }

    SECTION("fujinet_disk: the minidisk's motor");
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        r.in(1);
        r.after(0);
        CHECK(forgets(r) == 1600, "tracks: 1.6 s");
        r.disk.reply(true, percom(35, 16, kSector), r.ns);
    }
    {
        // The guest stops for 3 s in the middle of a sector. The motor runs for 6.4 s.
        Rig r = mounted(35, 16);
        watch(r);
        r.out(0, 0);
        r.seek(3);
        r.serve();
        r.out(1, 0x84);
        r.put(100, 0x33);
        for (int i = 0; i < 30; ++i) r.after(100'000);
        r.put(37, 0x33);
        CHECK(r.disk.dirty() && r.lost.empty(), "1.6 s does not pass in the middle of a sector");
        r.serve();
        CHECK(r.block(0, 3) == Bytes(kSector, 0x33), "the sector arrives whole");
        r.after(0);
        r.in(1);
        CHECK(r.serve(5000, false) == 16, "the tracks are forgotten after it");
    }
    {
        Rig r = mounted(35, 16);
        watch(r);
        r.out(0, 0);
        r.seek(3);
        r.serve();
        r.out(1, 0x84);
        r.put(136, 0x33);
        for (int i = 0; i < 65; ++i) r.after(100'000);
        CHECK(r.disk.selected() < 0, "the motor does not wait for the end of a sector");
        CHECK(!r.disk.dirty() && r.lost == std::vector<std::string>{"0/0/3"}, "that sector is lost");
        r.lost.clear();
        r.out(0, 0);
        r.seek(3);
        r.out(1, 0x84);
        r.put(137, 0x44);
        for (int i = 0; i < 65; ++i) r.after(100'000);
        CHECK(r.disk.selected() < 0 && r.disk.dirty() && r.lost.empty(), "a whole one is kept");
        r.serve();
        CHECK(r.block(0, 3) == Bytes(kSector, 0x44), "and sent");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        r.us += 6'399'999;
        CHECK(r.in(0) == 0xA1, "the motor runs");
        r.us += 1;
        CHECK(r.in(0) == 0xFF && r.in(1) == 0xFF && r.disk.selected() < 0, "6.4 s: it is off");
        r.out(0, 0);
        r.us += 6'000'000;
        r.out(1, 0x04);
        r.us += 6'000'000;
        CHECK(r.in(0) == 0xA1, "a head load keeps it on");
        r.in(1);
        r.serve();
        r.us += 400'000;
        r.in(1);
        CHECK(r.in(0) == 0xFF, "a sector read does not");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        r.in(1);
        for (int i = 0; i < 100; ++i) {
            r.us += 1'000'000;
            r.in(1);
        }
        CHECK(r.in(0) == 0xA1, "it does not stop while the board waits for FujiNet");
        r.serve();
        r.in(1);
        CHECK(r.in(1) == 0xC0, "the slow sector arrives");
        r.us += 6'400'000;
        r.in(0);
        r.us += 6'400'000;
        CHECK(r.in(0) == 0xFF, "after that it counts again");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        r.in(1);
        r.in(0);
        r.us += 10'000'000;
        r.serve();  // the answer comes, and only then does the guest look
        CHECK(r.in(0) == 0xA1, "the whole wait is left out of the count");
    }
    {
        Rig r = mounted(35, 16);
        r.out(0, 0);
        r.in(1);
        (void)r.disk.next(false, r.ns);
        r.disk.reply(false, {}, r.ns);
        r.in(0);
        r.us += 6'400'000;
        CHECK(r.in(0) == 0xFF, "a sector that FujiNet refuses does not keep it on");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        r.us += 60'000'000;
        CHECK(r.in(0) == 0xA5, "an 8-inch drive has no such timer");
    }
}

void checking() {
    SECTION("fujinet_disk: mount checks");
    {
        Rig r;
        CHECK(!r.disk.next(false, r.ns), "only when the link has nothing else to do");
        int seen = 0;
        while (const auto q = r.disk.next(true, r.ns)) {
            seen += q->kind == Kind::Geometry && q->drive == seen;
            r.disk.reply(false, {}, r.ns);
        }
        CHECK(seen == 8, "every drive once at the start");
        r.out(0, 3);
        r.ns += FujiDisk::kCheckNs - 1;
        CHECK(!r.disk.next(true, r.ns), "at most one a second");
        r.ns += 1;
        const auto q = r.disk.next(true, r.ns);
        CHECK(q && q->drive == 3, "then the drive that was selected");
        r.disk.reply(false, {}, r.ns);
        r.disk.forget();
        CHECK(r.serve() == 8, "a mount command checks all of them at once");
    }
    {
        const auto with = [](const Bytes& p, bool good = true) {
            FujiDisk d;
            (void)d.next(true, 0);
            d.reply(good, p, 0);
            return d.drive(0);
        };
        auto d = with(percom(77, 32, 137));
        CHECK(d.mount == Mount::Disk && d.tracks == 77 && d.sectors == 32 && !d.mini(), "8-inch");
        d = with(percom(35, 16, 137));
        CHECK(d.mount == Mount::Disk && d.tracks == 35 && d.mini(), "minidisk");
        CHECK(with(percom(0, 32, 137)).tracks == 2048, "0 tracks means 2048");
        CHECK(with(percom(77, 26, 137)).mount == Mount::None, "26 sectors");
        CHECK(with(percom(77, 0x2000, 137)).mount == Mount::None, "the count is high byte first");
        CHECK(with(percom(77, 32, 128)).mount == Mount::None, "128-byte sectors");
        CHECK(with(percom(77, 32, 0x8900)).mount == Mount::None, "the size is high byte first");
        CHECK(with(percom(77, 32, 137), false).mount == Mount::None, "NAK");
        const Bytes p = percom(77, 32, 137);
        CHECK(with(Bytes(p.begin(), p.begin() + 8)).mount == Mount::Disk, "8 bytes are enough");
        CHECK(with(Bytes(p.begin(), p.begin() + 7)).mount == Mount::None, "7 are not");
    }

    SECTION("fujinet_disk: another disk");
    {
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        r.disk.forget();
        CHECK(!r.disk.next(false, r.ns), "a track that was not read yet is forgotten too");
        r.in(1);
        (void)r.disk.next(false, r.ns);
        r.disk.reply(false, {}, r.ns);
        r.disk.forget();
        r.in(1);
        CHECK(r.disk.next(false, r.ns).has_value(), "and so is the wait after a failure");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        const auto q = r.disk.next(false, r.ns);
        r.disk.forget();
        r.answer(*q);
        CHECK(r.serve(5000, false) == 0, "what was asked for before does not go on");
        r.in(1);
        const auto n = r.disk.next(false, r.ns);
        CHECK(n && n->block == 0, "and the sector that came late is not used");
        r.answer(*n);
        r.serve();
        r.images[0]->written[0] = Bytes(kSector, 0x12);
        CHECK(r.seek(0) && r.sector() != r.block(0, 0), "the old disk, from memory");
        r.disk.forget();
        CHECK(r.seek(0) && r.sector() == r.block(0, 0), "the new disk, after a mount");
    }
    {
        // The check finds a minidisk where an 8-inch disk was.
        Rig r = mounted();
        r.out(0, 0);
        r.seek(3);
        r.serve();
        r.images[0] = Image{35, 16, {}};
        r.images[0]->written[3] = Bytes(kSector, 0x21);
        r.ns += FujiDisk::kCheckNs;
        r.out(0, 0);
        r.serve();
        CHECK(r.in(0) == 0xA1, "the drive is a minidisk now");
        CHECK(r.seek(3) && r.sector() == r.block(0, 3), "and its tracks are read again");
    }
    {
        Rig r = mounted();
        r.out(0, 0);
        r.ns += FujiDisk::kCheckNs;
        const auto q = r.disk.next(true, r.ns);
        r.in(1);
        CHECK(q && q->kind == Kind::Geometry, "the check is out when the guest asks for a track");
        r.disk.reply(true, percom(35, 16, kSector), r.ns);
        CHECK(!r.disk.next(false, r.ns), "the old track is not read from the new disk");
    }
    {
        // The disk goes away and comes back. What is left of the track is read when it is used.
        Rig r = mounted();
        r.out(0, 0);
        r.ns += FujiDisk::kCheckNs;
        auto q = r.disk.next(true, r.ns);
        r.in(1);
        CHECK(q && q->kind == Kind::Geometry, "the check is out again");
        r.disk.reply(false, {}, r.ns);
        CHECK(!r.disk.next(false, r.ns), "no disk, no read");
        r.ns += FujiDisk::kCheckNs;
        r.out(0, 0);
        CHECK(r.serve() == 1, "the check finds it");
        r.in(1);
        CHECK(r.serve(5000, false) == 32, "and the next sector read asks for the track");
    }

    SECTION("fujinet_disk: the connection");
    {
        Rig r = mounted();
        watch(r);
        r.out(0, 0);
        for (const int s : {3, 5}) {
            r.seek(s);
            r.serve();
            r.out(1, 0x80);
            r.put(137, 0x33);
            r.in(1);
            if (s == 3) r.us += 5'208;
            if (s == 3) (void)r.disk.next(false, r.ns);
        }
        r.disk.linkChanged();
        CHECK(!r.disk.dirty() && r.lost.size() == 2, "what was not sent is lost, and reported");
        CHECK(r.in(0) == 0xFF && r.disk.waiting(), "no mount is known");
        r.disk.reply(true, {}, r.ns);
        CHECK(r.serve() == 8, "all of them are checked, with nothing left from before");
        CHECK(r.in(0) == 0xA5, "the drive is ready again");
        r.in(1);
        CHECK(r.serve(5000, false) == 32, "and its track is read again");
    }
    {
        // A read that was out when the connection was lost does not take its slot with it.
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        (void)r.disk.next(false, r.ns);
        r.disk.linkChanged();
        r.serve();
        for (int t = 0; t < 24; ++t) {
            if (t) r.step(1);
            r.in(1);
            r.serve();
        }
        r.step(23, 0x02);
        r.in(1);
        CHECK(r.serve(5000, false) == 0, "24 tracks still fit");
    }
}

Bytes saved(const FujiDisk& d) {
    StateWriter w;
    d.serialize(w);
    return w.data();
}

void snapshots() {
    SECTION("fujinet_disk: a snapshot at any moment, and the guest sees no difference");
    {
        // One guest works on two drives. After each step the state goes into another controller,
        // which has work of its own to forget, and both must then do the same.
        Rig r = mounted();
        r.images[1] = Image{35, 16, {}};
        r.after(1'100'000);
        r.out(0, 1);
        r.serve();
        int same = 0, steps = 0;
        const auto check = [&] {
            const Bytes a = saved(r.disk);
            Rig         q = mounted();
            for (uint32_t n = 0; n < 32; ++n) q.images[0]->written[n] = Bytes(kSector, 0xEE);
            q.out(0, 0);
            q.in(1);
            q.serve();
            q.step(1);
            q.in(1);
            (void)q.disk.next(true, q.ns);
            StateReader rd(a);
            q.disk.deserialize(rd);
            const bool all = rd.ok() && rd.remaining() == 0 && saved(q.disk) == a;
            q.images = r.images;
            q.us     = r.us;
            q.ns     = r.ns;
            Rig p    = r;  // the first one goes on too, as a copy
            bool eq  = true;
            const auto both = [&](int reg) { eq = eq && p.in(reg) == q.in(reg); };
            for (int i = 0; i < 80; ++i) both(2), both(0);
            both(1);  // a track that was only asked for is asked for again
            for (int i = 0; i < 12; ++i) {
                p.serve();
                q.serve();
                for (const int reg : {0, 1, 2, 2, 0}) both(reg);
                p.after(3'100);
                q.after(3'100);
            }
            ++steps;
            same += all && eq;
        };
        for (const uint8_t drive : {0, 1}) {
            r.out(0, drive);
            check();
            r.out(1, 0x04);
            check();
            r.out(1, 0x01);
            check();
            r.after(4'000);
            check();
            r.after(50'000);
            check();
            r.in(1);
            check();
            r.after(1'000);
            check();
            CHECK(r.seek(3), "sector 3");
            check();
            for (int i = 0; i < 60; ++i) r.in(2);
            check();
            r.after(5'000);
            r.in(0);
            check();
            CHECK(r.seek(5), "sector 5");
            r.out(1, 0x80);
            check();
            r.put(70, 0x5C);
            check();
            r.put(67, 0x5D);
            r.after(20'000);
            check();
            r.in(1);
            check();
            r.after(200'000);
            check();
        }
        CHECK(same == steps && steps == 30, (std::to_string(same) + " of " + std::to_string(steps)).c_str());
    }
    {
        // Unsent sectors on a track that the head has left, one of them already with FujiNet.
        Rig r = mounted();
        r.out(0, 0);
        r.in(1);
        r.serve();
        for (int s = 0; s < 10; ++s) {  // FujiNet gets no turn here
            r.us += 6'000;
            r.in(1);
            CHECK(r.in(1) == 0xC0 + 2 * s, "the next sector");
            if (s != 4 && s != 9) continue;
            r.out(1, 0x80);
            r.put(137, static_cast<uint8_t>(0x40 + s));
        }
        r.step(1);
        r.in(1);
        const auto out = r.disk.next(false, r.ns);
        CHECK(out && out->kind == Kind::Read, "track 1 is read first");
        for (int i = 0; i < 32; ++i) {
            r.disk.reply(true, r.block(0, 32), r.ns);
            const auto n = r.disk.next(false, r.ns);
            if (n && n->kind == Kind::Write) break;
        }
        Rig         q = mounted();
        const Bytes a = saved(r.disk);
        StateReader ra(a);
        q.disk.deserialize(ra);
        CHECK(q.disk.dirty(), "there is something to send");
        q.serve();
        CHECK(q.block(0, 4) == Bytes(kSector, 0x44) && q.block(0, 9) == Bytes(kSector, 0x49),
              "both sectors are sent");
        CHECK(!q.disk.dirty(), "and then nothing is left");
    }
    {
        // Old tracks, which wait only for their sectors to be sent.
        Rig r = mounted();
        r.out(0, 0);
        CHECK(r.seek(4), "sector 4");
        r.serve();
        r.out(1, 0x80);
        r.put(137, 0x44);
        r.in(1);
        r.disk.forget();
        const Bytes a = saved(r.disk);
        Rig         q = mounted();
        StateReader ra(a);
        q.disk.deserialize(ra);
        CHECK(saved(q.disk) == a, "an old track is still an old one");
    }

    SECTION("fujinet_disk: a snapshot that is not right");
    {
        Rig r = mounted();
        r.out(0, 0);
        CHECK(r.seek(3), "sector 3");
        const Bytes good = saved(r.disk);
        const auto  with = [&good](size_t at, uint8_t v, size_t extra = 0) {
            Bytes b(good.size() + extra);
            std::copy(good.begin(), good.end(), b.begin());
            b[at] = v;
            Rig         q = mounted();
            StateReader rd(b);
            q.disk.deserialize(rd);
            return q;
        };
        constexpr size_t kSel = 3, kSectors0 = 50, kCount = 95;
        CHECK(good[kSel] == 0 && good[kSectors0] == 32 && good[kCount] == 1, "the places are right");
        CHECK(with(kSel, 100).disk.selected() == -1, "a drive that does not exist is no drive");
        CHECK(with(kSectors0, 7).disk.drive(0).mount == Mount::Unknown, "7 sectors: ask FujiNet again");
        with(kCount, 255, 200'000).serve();  // more tracks than there are: the rest is not read
        int alive = 0;
        for (size_t at = 0; at < 112; ++at) {
            Rig q = with(at, 0xFF);
            for (int i = 0; i < 40; ++i) {
                q.serve(40);
                for (const int reg : {0, 1, 2}) q.in(reg);
                q.after(6'000);
            }
            q.out(1, 0x80);
            q.put(140, 1);
            q.out(0, 0);
            ++alive;
        }
        CHECK(alive == 112, "no byte of it can do harm");
        // A write straight after the restore: no sector read sets the pointer to 0 first.
        constexpr size_t kPointer = 6;
        for (const size_t at : {kPointer, kPointer + 1}) {
            Rig q = with(at, 0xFF);
            q.out(1, 0x80);
            const Bytes before = saved(q.disk);
            q.put(kSector, 0x5A);
            CHECK(saved(q.disk) == before, "a pointer past the end of the sector writes nothing");
        }
    }
}

}  // namespace

void test_fujinet_disk() {
    selecting();
    stepping();
    reading();
    writing();
    memory();
    failing();
    idling();
    checking();
    snapshots();
}
