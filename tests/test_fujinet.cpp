// The FujiNet S-100 board (docs/boards/fujinet-s100.md): the pipe, the boot page, the jump and LOAD.
//
// THE ORACLE IS reference/FujiNet S-100.md, section 2 for the registers and LOAD, section 3 for
// what goes over the link, and sections 1 and 6 for the boot page. The accesses are real bus
// cycles. FujiNet is a stream that the test holds, and the host clock is a number that the test
// moves. The rules of the link have their own suite, fujinet_link.

#include "boards/fujinet.h"
#include "boards/s100-memory.h"
#include "config/toml.h"
#include "core/machine.h"
#include "core/roms.h"
#include "core/statefile.h"
#include "host/endpoint.h"
#include "host/stream.h"
#include "platform/socket.h"
#include "test.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace altair;

namespace {

using Bytes = std::vector<uint8_t>;

constexpr uint64_t kMs = FujiLink::kMs;

constexpr uint8_t kIdle  = 0x2C;  // STATUS with nothing waiting and room to send
constexpr uint8_t kReady = 0x80;
constexpr uint8_t kFull  = 0x01;
constexpr uint8_t kFlush = 0x08;
constexpr uint8_t kRomOff = 0x10;
constexpr uint8_t kLoad   = 0x20;

const Bytes kGetConfig{0xC0, 0x70, 0xC4, 0x06, 0x00, 0x3B, 0x00, 0xC0};
const Bytes kAck70{0xC0, 0x70, 0x06, 0x06, 0x00, 0x7C, 0x00, 0xC0};

// FujiNet, as far as the board can see it. The state is outside the stream, because the board
// owns the stream and drops it on DISCONNECT and on a redial.
struct Far {
    bool        up = true;
    Bytes       in;   // for the board
    Bytes       got;  // from the board
    LineControl ctl;
    int         opened = 0;
};

class FarStream : public ByteStream {
public:
    explicit FarStream(Far& f) : f_(f) {}
    std::string doDescribe() const override { return "far"; }
    size_t      read(uint8_t* b, size_t n) override {
        const size_t k = std::min(n, f_.in.size());
        std::copy_n(f_.in.begin(), k, b);
        f_.in.erase(f_.in.begin(), f_.in.begin() + static_cast<std::ptrdiff_t>(k));
        return k;
    }
    size_t doWrite(const uint8_t* b, size_t n) override {
        Bytes all(f_.got.size() + n);  // full size at once: GCC 15 warns when a vector grows
        std::copy(f_.got.begin(), f_.got.end(), all.begin());
        std::copy_n(b, n, all.begin() + static_cast<std::ptrdiff_t>(f_.got.size()));
        f_.got = std::move(all);
        return n;
    }
    bool       readable() const override { return !f_.in.empty(); }
    bool       writable() const override { return true; }
    LineStatus status() const override {
        LineStatus s;
        s.carrier = f_.up;
        return s;
    }
    void setControl(const LineControl& c) override { f_.ctl = c; }

private:
    Far& f_;
};

// A machine with the board in it, and FujiNet on the line.
struct Rig {
    uint64_t      ns = 1'000 * kMs;
    Far           far;
    Machine       m;
    FujiNetBoard* b = nullptr;
    std::string   err;

    explicit Rig(const std::string& endpoint = "far") {
        FujiNetBoard::setResolver([this](const std::string&, std::string&) {
            ++far.opened;
            return std::make_unique<FarStream>(far);
        });
        b = dynamic_cast<FujiNetBoard*>(m.add("fujinet", "fuji0", err));
        CHECK(b != nullptr, "the registry makes the board");
        b->setHostNs([this] { return ns; });
        m.power();
        if (!endpoint.empty()) CHECK(b->connect("link", endpoint, err), "the link connects");
        b->pump();
    }
    ~Rig() { FujiNetBoard::setResolver(resolveEndpoint); }
    Rig(const Rig&)            = delete;
    Rig& operator=(const Rig&) = delete;

    uint8_t in(int port) { return m.bus.ioRead(static_cast<uint8_t>(port)); }
    void    out(int port, int v) {
        m.bus.ioWrite(static_cast<uint8_t>(port), static_cast<uint8_t>(v));
    }
    void send(const Bytes& f) {
        for (const uint8_t x : f) out(0xA0, x);
    }
    Bytes take() {
        Bytes  got(0x12000);
        size_t n = 0;
        while (n < got.size() && (in(0xA1) & kReady)) got[n++] = in(0xA0);
        got.resize(n);
        return got;
    }
    // Turns of the board, with no time between them.
    void pump(int n = 3) {
        while (n-- > 0) b->pump();
    }
    void after(uint64_t ms) {
        ns += ms * kMs;
        pump();
    }
    std::string log() {
        std::string s;
        for (const auto& l : b->drainLog()) s += l + "\n";
        return s;
    }
};

bool has(const std::string& s, const std::string& what) {
    return s.find(what) != std::string::npos;
}

void ports() {
    SECTION("fujinet: four ports at A0, moved by `port`");
    Rig r;
    CHECK(r.in(0xA1) == kIdle, "STATUS is 2C: the signature, nothing waiting, room to send");
    CHECK(r.in(0xA3) == 0xFF, "+3 reads FF");
    CHECK(r.in(0xA0) == 0x00, "GETC before the first byte reads 00");

    BusCycle c;
    c.type = Cycle::IoRead;
    int n  = 0;
    for (int p = 0; p < 256; ++p) {
        c.addr = static_cast<uint16_t>(p);
        n += r.b->decodes(c);
    }
    CHECK(n == 4, "it answers at four ports and no more");
    c.type = Cycle::MemRead;
    c.addr = 0xA0A1;
    CHECK(!r.b->decodes(c), "and not at a memory address");

    CHECK(setProperty(*r.b, "port", "54", r.err), "port=54");
    CHECK(r.in(0x55) == kIdle && r.in(0x57) == 0xFF, "the ports moved to 54");
    c.type = Cycle::IoRead;
    c.addr = 0xA1;
    CHECK(!r.b->decodes(c), "and left A0");
    CHECK(!setProperty(*r.b, "port", "56", r.err) && has(r.err, "multiple of 4"),
          "56 is refused: the switches start at A2");
    CHECK(r.in(0x55) == kIdle, "and the ports did not move");
}

void request() {
    SECTION("fujinet: a request goes out and the reply comes back");
    Rig r;
    CHECK(r.far.ctl.dtr && r.far.ctl.rts, "the board raises DTR and RTS");
    r.send(kGetConfig);
    CHECK(r.far.got.empty(), "a port write does no host I/O");
    r.pump();
    CHECK(r.far.got == kGetConfig, "FujiNet gets the frame, byte for byte");
    CHECK(r.in(0xA1) == kIdle, "nothing waits before the reply");

    r.far.in = kAck70;
    CHECK(r.in(0xA1) == kIdle, "the reply is not at GETC before the board has its turn");
    const uint64_t rx = r.b->rxBytes();
    r.pump();
    CHECK(r.in(0xA1) == (kIdle | kReady), "STATUS bit 7: a byte waits");
    CHECK(r.take() == kAck70, "the guest reads the frame, byte for byte");
    CHECK(r.b->rxBytes() - rx == kAck70.size(), "and each byte is counted once");
    CHECK(r.in(0xA1) == kIdle, "bit 7 is low after the last one");
    CHECK(r.in(0xA0) == 0xC0 && r.in(0xA0) == 0xC0, "an empty GETC repeats the last byte");
    CHECK(r.b->rxBytes() - rx == kAck70.size(), "which is not a byte received");
    CHECK(r.in(0xA1) == kIdle, "and changes nothing");
}

void ignored() {
    SECTION("fujinet: writes with no effect");
    Rig r;
    r.far.in = kAck70;  // nobody asked, so it is dropped
    r.send(kGetConfig);
    r.pump();
    r.far.in = kAck70;
    r.pump();
    r.out(0xA2, 0xC0);
    r.out(0xA3, 0xC0);
    for (int v = 0; v < 256; ++v)
        if (v != kFlush && (v & 0xF8) != kLoad) r.out(0xA1, v);
    r.pump();
    CHECK(r.take() == kAck70, "no CONTROL value but 08 and 20-27 empties the pipe");
    CHECK(r.far.got == kGetConfig, "and nothing more went to FujiNet");
}

void full() {
    SECTION("fujinet: transmit full");
    Rig r;
    r.send(kGetConfig);
    r.pump();           // outstanding
    r.send(kGetConfig);  // complete, and waits for the link
    r.far.got.clear();

    // Entries wait in the queue now. A frame that is all noise after its first END.
    const int limit = static_cast<int>(FujiNetBoard::kQueue);
    for (int i = 0; i < limit - 2; ++i) r.out(0xA0, 0x11);
    CHECK(r.in(0xA1) == kIdle, "two free entries: not full");
    r.out(0xA0, 0x11);
    CHECK(r.in(0xA1) == (kIdle | kFull), "one free entry: STATUS bit 0");
    r.out(0xA0, 0xC0);  // the last entry: this END starts a frame
    r.send(kGetConfig);  // lost
    CHECK(r.in(0xA1) == (kIdle | kFull), "full, and a write to it is lost");

    r.far.in = kAck70;
    r.pump();
    CHECK(r.far.got == kGetConfig, "the reply frees the link, and the frame that waited goes out");
    CHECK(r.in(0xA1) == (kIdle | kReady), "the queue drained");
    r.far.got.clear();
    r.far.in = kAck70;
    r.pump();
    r.send(Bytes(kGetConfig.begin() + 1, kGetConfig.end()));
    r.pump();
    CHECK(r.far.got == kGetConfig, "the byte in the last entry was kept, and the lost ones were not");
}

void flush() {
    SECTION("fujinet: FLUSH");
    {
        Rig r;
        r.send(kGetConfig);
        r.pump();
        r.far.in = kAck70;
        r.pump();
        r.out(0xA1, kFlush);
        CHECK(r.in(0xA1) == kIdle, "GETC is empty at once");
        CHECK(r.in(0xA0) == 0x00, "and gives the last byte that the guest read, not one it did not");
    }
    {
        Rig r;
        r.send(Bytes(kGetConfig.begin(), kGetConfig.begin() + 4));
        r.out(0xA1, kFlush);
        r.send(kGetConfig);
        r.pump();
        CHECK(r.far.got == kGetConfig, "it drops half a frame, and the next one is whole");

        r.out(0xA1, kFlush);
        r.far.in = kAck70;
        r.pump();
        CHECK(r.in(0xA1) == kIdle, "the reply to a request from before it is dropped");
        r.send(kGetConfig);
        r.pump();
        r.far.in = kAck70;
        r.pump();
        CHECK(r.take() == kAck70, "and the next request works");
    }
    {
        // It keeps its place among the bytes: a request that waits in front of it still goes out.
        Rig r;
        r.send(kGetConfig);
        r.pump();
        const Bytes second = fujibus::encode(0x70, 0xE8);
        const Bytes third  = fujibus::encode(0x70, 0xF2);
        r.send(second);
        r.out(0xA1, kFlush);
        r.send(third);
        r.far.got.clear();
        r.far.in = kAck70;
        r.pump();
        CHECK(r.far.got == second, "the frame before the FLUSH is sent");
        CHECK(r.in(0xA1) == kIdle, "a reply from before the FLUSH does not reach the guest");
        r.far.got.clear();
        r.far.in = kAck70;
        r.pump();
        CHECK(r.in(0xA1) == kIdle, "and neither does the reply to that frame");
        CHECK(r.far.got == third, "the frame after the FLUSH goes next");
        r.far.in = kAck70;
        r.pump();
        CHECK(r.take() == kAck70, "and its reply is the one that the guest gets");
    }
}

void timing() {
    SECTION("fujinet: TICK and the timeout are host time");
    Rig           r;
    const uint8_t t = r.in(0xA2);
    CHECK(r.in(0xA2) == t, "no host time, no count");
    r.m.clock.advance(50'000'000);
    CHECK(r.in(0xA2) == t, "emulated time does not move it");
    r.ns += 1 * kMs;
    CHECK(r.in(0xA2) == static_cast<uint8_t>(t + 1), "one count for each millisecond");
    r.ns += 255 * kMs;
    CHECK(r.in(0xA2) == t, "8 bits: it wraps after 256");
    r.ns += 7 * kMs;
    r.m.reset(Reset::Bus);
    CHECK(r.in(0xA2) == static_cast<uint8_t>(t + 7), "RESET does not clear it");
    r.m.power();
    CHECK(r.in(0xA2) == 0, "POWER does");

    // The link's own timeout, seen from the guest's side: 30 s, then 2 s for a late reply.
    r.send(kGetConfig);
    r.pump();
    r.send(kGetConfig);
    r.far.got.clear();
    r.after(31'000);
    CHECK(r.far.got.empty(), "31 s: the link still waits for a late reply");
    r.after(2'000);
    CHECK(r.far.got == kGetConfig, "then the next request goes out");
}

void idle() {
    SECTION("fujinet: a guest that waits is seen to wait");
    Rig  r;
    auto polls = [&r] { return r.m.lineActivity().emptyPolls; };
    r.in(0xA1);
    uint64_t was = polls();
    for (int i = 0; i < 10; ++i) r.in(0xA1);
    CHECK(polls() - was == 10, "each STATUS read with no byte counts");
    was = polls();
    for (const uint8_t x : kGetConfig) {
        r.out(0xA0, x);
        r.in(0xA1);
    }
    CHECK(polls() == was, "a STATUS read between two PUTCs is work, not waiting");
    r.pump();
    r.far.in = kAck70;
    r.pump();
    was = polls();
    r.take();
    CHECK(polls() - was == 1, "a read that finds a byte does not count; the last one, empty, does");
    CHECK(r.m.lineActivity().txBytes == kGetConfig.size(), "and the bytes sent are counted");
}

void resets() {
    SECTION("fujinet: RESET and POWER empty the pipe and keep the connection");
    for (const bool power : {false, true}) {
        Rig r;
        r.send(kGetConfig);
        r.pump();
        r.far.in = kAck70;
        r.pump();
        r.send(kGetConfig);
        r.send(Bytes(kGetConfig.begin(), kGetConfig.begin() + 3));
        r.far.got.clear();
        if (power) r.m.power();
        else r.m.reset(Reset::Bus);
        CHECK(r.in(0xA1) == kIdle, "GETC is empty");
        r.pump();
        CHECK(r.far.got.empty(), "a request that was not sent is gone");
        CHECK(r.far.opened == 1 && r.b->statusLines()[0] == "FujiNet: connected",
              "the connection stays");
        r.send(kGetConfig);
        r.pump();
        CHECK(r.far.got == kGetConfig, "and the next request goes out");
    }
}

void snapshot() {
    SECTION("fujinet: a snapshot carries the queues, the last byte and TICK");
    Rig r;
    r.send(kGetConfig);
    r.pump();
    r.far.in = kAck70;
    r.pump();
    (void)r.in(0xA0);  // C0, and 7 bytes still wait
    (void)r.in(0xA0);  // 70
    r.send(kGetConfig);  // it goes out
    r.pump();
    r.send(kGetConfig);           // it waits in the link, and does not travel
    r.out(0xA1, 0x00);
    const Bytes queued = fujibus::encode(0x70, 0xE8);
    r.send(queued);               // it waits in the queue, and does
    r.ns += 77 * kMs;
    const uint8_t t = r.in(0xA2);
    StateWriter   w;
    r.b->serialize(w);

    Rig q;
    q.ns = 5 * kMs;
    q.far.got.clear();
    StateReader rd(w.data());
    q.b->deserialize(rd);
    CHECK(rd.ok() && rd.remaining() == 0, "it reads back, all of it");
    CHECK(q.in(0xA2) == t, "TICK goes on from the same count");
    CHECK(q.take() == Bytes(kAck70.begin() + 2, kAck70.end()), "the unread reply is there");
    q.pump();
    CHECK(q.far.got == queued, "and so is the frame in the queue");

    StateWriter w2;
    r.b->serialize(w2);
    StateReader cut(w2.data().data(), w2.data().size() - 5);
    q.b->deserialize(cut);
    CHECK(!cut.ok(), "a snapshot that is cut short is an error, not a crash");
}

void connection() {
    SECTION("fujinet: the connection");
    {
        Rig r("");
        CHECK(r.b->statusLines()[0] == "FujiNet: not connected", "nothing plugged in");
        const Bytes noise(300, 0x11);
        for (int i = 0; i < 40; ++i) {
            r.send(kGetConfig);
            r.send(noise);
            r.pump();
        }
        CHECK(r.in(0xA1) == kIdle, "requests are dropped, and the pipe does not fill up");
        CHECK(!r.b->connect("tty", "far", r.err) && has(r.err, "'link'"),
              "another unit name is refused, and the error gives the right one");
        CHECK(r.b->connect("link", "far", r.err), "CONNECT");
        r.pump();
        CHECK(r.far.got.empty(), "nothing from before is sent");
        CHECK(r.b->units()[0].state == "far", "SHOW has the endpoint");
        CHECK(r.b->disconnect("link", r.err) && r.b->units()[0].state == "null", "DISCONNECT");
        r.after(60'000);
        CHECK(r.far.opened == 1, "and the board does not call again");
    }
    {
        Rig r("socket:127.0.0.1:1995");
        CHECK(has(r.log(), "fuji0: connected to FujiNet at socket:127.0.0.1:1995"), "it says so");
        r.send(kGetConfig);
        r.pump();
        r.far.up = false;
        r.far.in = kAck70;
        r.pump();
        CHECK(r.take() == kAck70, "a reply that came before the end still counts");
        CHECK(has(r.log(), "is lost"), "the loss is reported");
        CHECK(r.b->statusLines()[0] == "FujiNet: no answer", "and SHOW has it");
        CHECK(r.far.opened == 1, "it does not call again at once");

        // 250 ms, then twice as long each time, up to 4 s.
        const uint64_t waits[] = {250, 500, 1000, 2000, 4000, 4000, 4000};
        int            n       = 1;
        for (const uint64_t w : waits) {
            r.after(w - 1);
            CHECK(r.far.opened == n, "not before its time");
            r.after(1);
            CHECK(r.far.opened == ++n, "then it calls");
        }
        CHECK(r.log().empty(), "with no message for each call");

        r.far.up = true;
        r.pump();
        CHECK(has(r.log(), "connected to FujiNet"), "FujiNet is back");
        r.far.got.clear();
        r.send(kGetConfig);
        r.pump();
        CHECK(r.far.got == kGetConfig, "and the next request goes out");
    }
    {
        Rig r("");
        r.far.up = false;
        CHECK(r.b->connect("link", "socket:127.0.0.1:1995", r.err), "nobody is there yet");
        r.pump();
        CHECK(r.log().empty(), "the first call has its time to be answered");
        r.after(250);
        CHECK(has(r.log(), "no answer from FujiNet at socket:127.0.0.1:1995"), "then it says so");
        r.after(10'000);
        CHECK(r.log().empty(), "once");
    }
    {
        // The machine stood still, at the monitor prompt, for longer than the first wait.
        Rig r("");
        CHECK(r.b->connect("link", "socket:127.0.0.1:1995", r.err), "CONNECT");
        r.after(60'000);
        CHECK(r.far.opened == 1, "an answered call is not dropped");
        CHECK(!has(r.log(), "no answer"), "and is not reported as one that was not");
    }
    {
        Rig r("socket:1995");
        r.far.up = false;
        r.pump();  // the loss is seen here, and a wait would start here
        r.after(60'000);
        r.after(60'000);
        CHECK(r.far.opened == 1, "a port that listens is left alone: the caller comes back to it");
    }
}

void config() {
    SECTION("fujinet: CONFIG SAVE and load");
    Rig r("");
    CHECK(setProperty(*r.b, "port", "0x54", r.err), "port=54");
    CHECK(setProperty(*r.b, "connect", "socket:127.0.0.1:1995", r.err), "connect=");
    CHECK(r.b->properties()[1].get().s() == "socket:127.0.0.1:1995",
          "the property gives back the endpoint as it was typed");
}

// The board over 64K of RAM that holds 5A everywhere, with every decode checked against the boards.
struct MemRig : Rig {
    MemoryBoard* ram = nullptr;

    explicit MemRig(const char* honors = "read") : Rig("") {
        ram = dynamic_cast<MemoryBoard*>(m.add("memory", "mem0", err));
        CHECK(ram != nullptr, "RAM");
        Region g;
        g.kind = RegionKind::Ram;
        g.at   = 0x0000;
        g.size = 0x10000;
        CHECK(setProperty(*ram, "honors_phantom", honors, err) && ram->addRegion(g, err), "64K");
        m.bus.setVerify(true);
        m.power();
        for (int a = 0; a < 0x10000; ++a) m.bus.memWrite(static_cast<uint16_t>(a), 0x5A);
        m.bus.clearLog();
    }
    void set(const char* name, const char* v) {
        CHECK(setProperty(*b, name, v, err), (std::string(name) + "=" + v).c_str());
    }
    uint8_t rd(int a) { return m.bus.memRead(static_cast<uint16_t>(a)); }
    Bytes   page(int at) {
        Bytes p(256);
        for (int i = 0; i < 256; ++i) p[static_cast<size_t>(i)] = rd(at + i);
        return p;
    }
    bool pageIsRam(int at) { return page(at) == Bytes(256, 0x5A); }
};

// THE PAGE, MOVED, WORKED OUT FROM ITS OWN CODE. It is 8080 code to 0084 and zeros after that. A
// jump inside it has the page in its last byte, and an IN or OUT has one of the pipe's ports.
Bytes movedPage(int page, int pipe, int& pages, int& pipes) {
    Image       img;
    std::string err;
    const auto* rom = findRom("fuji-bootpage");
    CHECK(rom && decodeRom(*rom, 0, img, err), "the image is built in");
    Bytes p(256);
    for (const auto& [a, v] : img.bytes) p.at(a) = v;
    pages = pipes = 0;
    for (size_t i = 0; i < 0x84;) {
        const uint8_t op = p[i];
        if (op == 0xC3 || (op & 0xC7) == 0xC2) {  // JMP, Jcc
            CHECK(p[i + 2] == 0xFF, "a jump stays in the page");
            p[i + 2] = static_cast<uint8_t>(page >> 8);
            ++pages;
            i += 3;
        } else if (op == 0xD3 || op == 0xDB) {  // OUT, IN
            CHECK((p[i + 1] & 0xFC) == 0xA0, "a port of the pipe");
            p[i + 1] = static_cast<uint8_t>(p[i + 1] - 0xA0 + pipe);
            ++pipes;
            i += 2;
        } else {
            i += (op & 0xC7) == 0x06 || (op & 0xC7) == 0xC6 ? 2 : 1;  // an immediate byte, or none
        }
    }
    return p;
}

void bootPage() {
    SECTION("fujinet: the boot page");
    MemRig r;
    CHECK(r.pageIsRam(0xFF00), "the switches are off: RAM answers");
    CHECK(r.b->memMap().empty() && !r.b->wantsSnoop(), "and the board is not in the memory map");

    r.set("rom", "on");
    r.set("phantom", "on");
    int pages = 0, pipes = 0;
    CHECK(r.page(0xFF00) == movedPage(0xFF00, 0xA0, pages, pipes), "page FF, pipe A0: as stored");
    CHECK(pages == 18 && pipes == 23, "18 bytes hold the page and 23 a port");
    CHECK(r.pageIsRam(0xFE00) && r.pageIsRam(0x0000), "256 bytes and no more");
    CHECK(r.m.bus.drain().empty(), "with PHANTOM* one board answers");
    const auto map = r.b->memMap();
    CHECK(map.size() == 1 && map[0].lo == 0xFF00 && map[0].hi == 0xFFFF, "SHOW BUS has it");

    r.m.bus.memWrite(0xFF10, 0x77);
    CHECK(!r.m.bus.lastUnclaimed() && !r.m.bus.lastContended(), "one board takes a write: the RAM");
    CHECK(r.ram->storeAt(0xFF10) == 0x77, "the byte lands under the page");
    CHECK(r.rd(0xFF10) != 0x77, "and the page still answers");
    r.m.bus.memWrite(0xFF10, 0x5A);

    r.set("page", "C000");
    r.set("port", "54");
    CHECK(r.page(0xC000) == movedPage(0xC000, 0x54, pages, pipes), "moved to C000, pipe 54");
    CHECK(r.pageIsRam(0xFF00), "and FF00 is RAM again");
    r.set("page", "0");
    r.set("port", "FC");
    CHECK(r.page(0x0000) == movedPage(0x0000, 0xFC, pages, pipes), "page 0, pipe FC");
    r.set("port", "A0");
    r.set("page", "FF00");
    CHECK(r.page(0xFF00) == movedPage(0xFF00, 0xA0, pages, pipes), "and back");
    CHECK(!setProperty(*r.b, "page", "FE80", r.err) && has(r.err, "multiple of 100"),
          "FE80 is refused: the switches start at A8");

    uint8_t v = 0;
    CHECK(r.b->peek(0xFF00, v) && v == 0xC3, "peek gives the page's byte");
    CHECK(!r.b->peek(0xFE00, v), "and nothing outside it");
    r.b->setEnabled(false);
    CHECK(r.pageIsRam(0xFF00) && !r.b->peek(0xFF00, v), "a disabled board has no page");
}

void phantom() {
    SECTION("fujinet: PHANTOM* is a switch");
    {
        MemRig r;
        r.set("rom", "on");
        (void)r.rd(0xFF00);
        CHECK(r.m.bus.lastContended() && !r.m.bus.drain().empty(),
              "off, over RAM: two boards drive, and the bus says so");
        r.set("phantom", "on");
        CHECK(r.rd(0xFF00) == 0xC3 && !r.m.bus.lastContended(), "on: the RAM is off the bus");
        BusCycle c;
        c.addr = 0xFF00;
        c.type = Cycle::MemRead;
        CHECK(r.b->assertsPhantom(c), "it goes with a read of the page");
        c.type = Cycle::MemWrite;
        CHECK(!r.b->assertsPhantom(c), "and not with a write");
        c.type = Cycle::MemRead;
        c.addr = 0xFE00;
        CHECK(!r.b->assertsPhantom(c), "or a read next to it");
    }
    {
        // RAM that leaves the bus for any PHANTOM*. A write still reaches it: the board does not
        // pull the line for one.
        MemRig r("all");
        r.set("rom", "on");
        r.set("phantom", "on");
        r.m.bus.memWrite(0xFF20, 0x33);
        CHECK(r.ram->storeAt(0xFF20) == 0x33, "honors_phantom=all: the write lands too");
    }
}

void romOff() {
    SECTION("fujinet: ROMOFF, until RESET*");
    for (const bool power : {false, true}) {
        MemRig r;
        r.set("rom", "on");
        r.set("phantom", "on");
        CHECK(r.rd(0xFF00) == 0xC3, "the page");
        r.out(0xA1, kRomOff);
        CHECK(r.pageIsRam(0xFF00), "the next read gets RAM");
        CHECK(r.b->statusLines().size() == 2 && has(r.b->statusLines()[1], "until RESET"),
              "SHOW says why the page is gone");
        r.set("page", "FE00");
        CHECK(r.pageIsRam(0xFE00), "moving the switches does not bring it back");
        r.set("page", "FF00");
        r.out(0xA1, kFlush);
        CHECK(r.pageIsRam(0xFF00), "and FLUSH does not");
        if (power) r.m.power();
        else r.m.reset(Reset::Bus);
        CHECK(r.rd(0xFF00) == 0xC3, power ? "POWER does" : "RESET does");
    }
    MemRig r;
    r.set("rom", "on");
    r.set("phantom", "on");
    r.send(kGetConfig);
    r.out(0xA1, kRomOff);
    CHECK(r.b->connect("link", "far", r.err), "CONNECT");
    r.pump();
    r.send(kGetConfig);
    r.out(0xA1, kRomOff);
    r.pump();
    CHECK(r.far.got == kGetConfig, "it leaves the pipe alone");
}

void jump() {
    SECTION("fujinet: the power-on jump");
    MemRig r;
    r.set("phantom", "on");
    r.set("jump", "on");
    CHECK(r.pageIsRam(0x0000) && !r.b->wantsSnoop(), "the switch alone does nothing");

    // At any address, and with the boot page off.
    r.m.reset(Reset::Bus);
    CHECK(r.b->wantsSnoop(), "RESET arms it");
    uint8_t v = 0;
    for (int i = 0; i < 5; ++i) CHECK(r.b->peek(0x1234, v) && v == 0xC3, "a peek does not count");
    CHECK(has(r.b->statusLines().back(), "power-on jump"), "SHOW says that it waits");
    r.m.bus.memWrite(0x4000, 0x5A);
    CHECK(!r.m.bus.lastContended() && !r.m.bus.lastUnclaimed(), "RAM takes a write");
    (void)r.in(0xA1);
    CHECK(r.rd(0x4321) == 0xC3, "read 1, at 4321; a write and an IN did not count");
    CHECK(r.rd(0x8000) == 0x00, "read 2, at 8000");
    CHECK(r.rd(0x0007) == 0xFF, "read 3, at 0007: the page");
    CHECK(r.rd(0x0000) == 0x5A && r.rd(0x0001) == 0x5A, "read 4 gets RAM");
    CHECK(!r.b->wantsSnoop(), "the board stops watching the bus");
    CHECK(r.m.bus.drain().empty(), "one board answered each time");

    // Over the page itself, and to a page that moved.
    r.set("rom", "on");
    r.set("page", "D000");
    r.m.power();
    CHECK(r.rd(0xD003) == 0xC3 && r.rd(0xD003) == 0x00 && r.rd(0xD003) == 0xD0,
          "POWER arms it, for page D0, and it comes before the page");
    CHECK(r.rd(0xD000) == 0xC3 && r.rd(0xD001) == 0x06, "then the page answers");

    for (int a = 0; a < 3; ++a) r.m.bus.memWrite(static_cast<uint16_t>(a), 0x5A);  // POWER lost it
    r.m.reset(Reset::Bus);
    (void)r.rd(0);
    r.m.reset(Reset::Bus);
    CHECK(r.rd(0) == 0xC3 && r.rd(1) == 0x00 && r.rd(2) == 0xD0, "RESET in the middle starts again");
    r.m.reset(Reset::Bus);
    r.set("jump", "off");
    CHECK(r.rd(0) == 0x5A && !r.b->wantsSnoop(), "the switch turned off takes it back");
    r.m.reset(Reset::Bus);
    CHECK(r.rd(0) == 0x5A, "and RESET does not arm it");

    // The processor takes it: RESET, then one instruction.
    r.set("jump", "on");
    CHECK(r.m.add("8080", "cpu0", r.err) != nullptr, "a processor");
    r.m.power();
    CHECK(r.m.cpu()->pc() == 0x0000, "RESET: PC = 0");
    r.m.master()->step(r.m.bus);
    CHECK(r.m.cpu()->pc() == 0xD000, "one instruction later it is in the boot page");
}

void bootSnapshot() {
    SECTION("fujinet: a snapshot carries ROMOFF and the count of the jump");
    MemRig r;
    for (const char* sw : {"rom", "phantom", "jump"}) r.set(sw, "on");
    r.m.reset(Reset::Bus);
    (void)r.rd(0);
    StateWriter mid;
    r.b->serialize(mid);
    for (int i = 0; i < 2; ++i) (void)r.rd(0);
    r.out(0xA1, kRomOff);
    StateWriter off;
    r.b->serialize(off);

    MemRig q;
    for (const char* sw : {"rom", "phantom", "jump"}) q.set(sw, "on");
    (void)q.rd(0xFF00);  // the bus has its tables made: RESTORE must say that they changed
    StateReader a(mid.data());
    q.b->deserialize(a);
    CHECK(a.ok() && a.remaining() == 0, "it reads back, all of it");
    CHECK(q.rd(0) == 0x00 && q.rd(0) == 0xFF && q.rd(0) == 0x5A, "two reads of the jump are left");
    CHECK(q.rd(0xFF00) == 0xC3, "and the page is on");
    StateReader b(off.data());
    q.b->deserialize(b);
    CHECK(b.ok() && q.pageIsRam(0xFF00), "ROMOFF travels");
}

// The image as roms/ has it, with the switches put in after FNS1 at `info`.
Bytes stored(const char* name, size_t info, const Bytes& sw) {
    Image       img;
    std::string err;
    const auto* rom = findRom(name);
    CHECK(rom && decodeRom(*rom, 0, img, err), "the image is built in");
    Bytes p(img.bytes.size());
    for (const auto& [a, v] : img.bytes) p.at(a) = v;
    CHECK(std::string(p.begin() + static_cast<std::ptrdiff_t>(info) - 4,
                      p.begin() + static_cast<std::ptrdiff_t>(info)) == "FNS1",
          "FNS1 is where the test thinks it is");
    std::copy(sw.begin(), sw.end(), p.begin() + static_cast<std::ptrdiff_t>(info));
    return p;
}

constexpr size_t kConfigInfo = 18158 + 4, kLoaderInfo = 3 + 4;

Bytes headOf(const Bytes& s) { return Bytes(s.begin(), s.begin() + 10); }
Bytes bodyOf(const Bytes& s) { return Bytes(s.begin() + 10, s.end()); }

// A file for `config` or `loader`, gone again at the end.
struct TempFile {
    std::filesystem::path path;
    TempFile(const char* name, const Bytes& b)
        : path(std::filesystem::temp_directory_path() / name) {
        std::ofstream f(path, std::ios::binary);
        for (const uint8_t x : b) f.put(static_cast<char>(x));
    }
    ~TempFile() {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
    TempFile(const TempFile&)            = delete;
    TempFile& operator=(const TempFile&) = delete;
    std::string str() const { return path.string(); }
};

void load() {
    SECTION("fujinet: LOAD sends an image, with no FujiNet and no turn of the board");
    Rig r("");
    r.out(0xA1, kLoad);
    Bytes got = r.take();
    CHECK(got.size() == 10 + 19660, "ten header bytes and 19,660 of CONFIG");
    CHECK(headOf(got) == (Bytes{0xCC, 0x4C, 0x00, 0x01, 0x00, 0x01, 0xA0, 0xFF, 0x00, 0x00}),
          "length 4CCC, load and entry 0100, pipe A0, page FF, 2SIO, no flags");
    CHECK(bodyOf(got) == stored("fuji-config", kConfigInfo, {0xA0, 0xFF, 0x00, 0x00, 0x00}),
          "the image, with the switches after FNS1 and nothing else changed");
    CHECK(r.in(0xA1) == kIdle, "and then nothing");

    r.out(0xA1, kLoad | 1);
    got = r.take();
    CHECK(got.size() == 10 + 514, "the loader is 514 bytes");
    CHECK(headOf(got) == (Bytes{0x02, 0x02, 0x00, 0x4C, 0x00, 0x4C, 0xA0, 0xFF, 0x00, 0x00}),
          "load and entry 4C00");
    CHECK(bodyOf(got) == stored("fuji-loader", kLoaderInfo, {0xA0, 0xFF, 0x00, 0x00, 0x00}),
          "the image");

    // The switches.
    const std::pair<const char*, uint8_t> consoles[] = {{"2sio", 0}, {"88sio", 1}, {"sio2", 2}};
    CHECK(setProperty(*r.b, "port", "54", r.err) && setProperty(*r.b, "page", "C000", r.err) &&
              setProperty(*r.b, "phantom", "on", r.err),
          "port=54 page=C000 phantom=on");
    for (const auto& [name, code] : consoles) {
        CHECK(setProperty(*r.b, "console", name, r.err), name);
        r.out(0x55, kLoad | 1);
        Bytes s(10 + 514);
        for (auto& x : s) x = r.in(0x54);
        CHECK(headOf(s) == (Bytes{0x02, 0x02, 0x00, 0x4C, 0x00, 0x4C, 0x54, 0xC0, code, 0x01}),
              "the header has the switches");
        CHECK(bodyOf(s) == stored("fuji-loader", kLoaderInfo, {0x54, 0xC0, code, 0x01, 0x00}),
              "and so has the image");
        CHECK(r.in(0x55) == kIdle, "all of it was read");
    }
    CHECK(!setProperty(*r.b, "console", "bdos", r.err), "there is no other console");

    for (int n = 2; n < 8; ++n) {
        r.out(0x55, kLoad | n);
        Bytes s(10);
        for (auto& x : s) x = r.in(0x54);
        CHECK(s == (Bytes{0, 0, 0, 0, 0, 0, 0x54, 0xC0, 0x02, 0x81}), "no such image: flag 80");
        CHECK(r.in(0x55) == kIdle, "and no bytes after the header");
    }
}

void loadOrder() {
    SECTION("fujinet: LOAD in the pipe");
    const Bytes head{0x02, 0x02, 0x00, 0x4C, 0x00, 0x4C, 0xA0, 0xFF, 0x00, 0x00};
    {
        // It empties GETC at once, and waits behind the bytes that were written before it.
        Rig r;
        r.send(kGetConfig);
        r.pump();
        const Bytes second = fujibus::encode(0x70, 0xE8);
        r.send(second);
        r.far.in = kAck70;
        r.far.got.clear();
        r.out(0xA1, kLoad | 1);
        CHECK(r.in(0xA1) == kIdle, "a frame waits for the link, and the LOAD waits behind it");
        r.pump();
        CHECK(r.far.got == second, "the frame before the LOAD is sent");
        const Bytes got = r.take();
        CHECK(got.size() == 10 + 514 && headOf(got) == head,
              "then the image, and no reply from before it");
        r.far.in = kAck70;
        r.pump();
        CHECK(r.in(0xA1) == kIdle, "the reply to that frame is dropped, as after a FLUSH");
    }
    {
        Rig r;
        r.send(kGetConfig);
        r.pump();
        r.far.in = kAck70;
        r.pump();
        r.send(Bytes(kGetConfig.begin(), kGetConfig.begin() + 4));
        r.out(0xA1, kLoad | 1);
        CHECK(r.in(0xA0) == head[0], "an unread reply is gone: the next byte is the header's");
        r.out(0xA1, kFlush);
        r.send(kGetConfig);
        r.far.got.clear();
        r.pump();
        CHECK(r.far.got == kGetConfig, "and half a frame from before it is gone too");
    }
    {
        // A request sent while an image is on its way.
        Rig r;
        r.out(0xA1, kLoad);
        for (int i = 0; i < 100; ++i) (void)r.in(0xA0);
        r.send(kGetConfig);
        r.pump();
        CHECK(r.far.got == kGetConfig, "a request goes out during a LOAD");
        r.far.in = kAck70;
        r.pump();
        Bytes got(10 + 19660 - 100);
        for (auto& x : got) {
            x = r.in(0xA0);
            r.b->pump();
        }
        const Bytes want = stored("fuji-config", kConfigInfo, {0xA0, 0xFF, 0x00, 0x00, 0x00});
        CHECK(std::equal(got.begin(), got.end(), want.begin() + 90), "the image is whole");
        CHECK(r.take() == kAck70, "and the reply comes after it");
    }
    for (const char* how : {"FLUSH", "LOAD", "RESET", "POWER"}) {
        Rig r("");
        r.out(0xA1, kLoad);
        for (int i = 0; i < 5000; ++i) (void)r.in(0xA0);
        const std::string h = how;
        if (h == "FLUSH") r.out(0xA1, kFlush);
        else if (h == "LOAD") r.out(0xA1, kLoad | 1);
        else if (h == "RESET") r.m.reset(Reset::Bus);
        else r.m.power();
        const Bytes got = r.take();
        if (h == "LOAD")
            CHECK(got.size() == 10 + 514 && headOf(got) == head, "LOAD: the new image, from the start");
        else CHECK(got.empty(), (h + " stops it").c_str());
    }
    {
        // Stopped at once, also when the mark itself has to wait for the link.
        Rig r;
        r.out(0xA1, kLoad);
        (void)r.in(0xA0);
        r.send(kGetConfig);
        r.pump();
        r.send(kGetConfig);
        r.out(0xA1, kFlush);
        (void)r.in(0xA0);
        CHECK(r.in(0xA1) == kIdle, "the old image does not go on behind a FLUSH that waits");
    }
    for (const bool flushed : {true, false}) {
        Rig r;
        r.out(0xA1, kLoad);
        (void)r.in(0xA0);
        if (flushed) r.out(0xA1, kFlush);
        else r.m.reset(Reset::Bus);
        r.send(kGetConfig);
        r.pump();
        r.far.in = kAck70;
        r.pump();
        CHECK(r.take() == kAck70, flushed ? "after a FLUSH, the next reply has no image behind it"
                                          : "and neither has the next one after a RESET");
    }
}

void loadFile() {
    SECTION("fujinet: `config` and `loader` name a file");
    Rig   r("");
    Bytes mine(300);
    for (size_t i = 0; i < mine.size(); ++i) mine[i] = static_cast<uint8_t>(i * 7);
    const auto put = [&mine](size_t at) {
        for (size_t i = 0; i < 4; ++i) mine[at + i] = static_cast<uint8_t>("FNS1"[i]);
    };
    put(100);
    put(200);
    put(296);
    {
        TempFile f("altairsim-fujinet-1.bin", mine);
        CHECK(setProperty(*r.b, "config", f.str(), r.err), r.err.c_str());
        r.out(0xA1, kLoad);
        Bytes want = mine;
        for (size_t i = 0; i < 5; ++i) want[104 + i] = Bytes{0xA0, 0xFF, 0, 0, 0}[i];
        const Bytes got = r.take();
        CHECK(got.size() == 310 && headOf(got) == (Bytes{0x2C, 1, 0, 1, 0, 1, 0xA0, 0xFF, 0, 0}),
              "its length, at 0100");
        CHECK(bodyOf(got) == want, "only the first FNS1 gets the switches");
        for (const auto& p : r.b->properties())
            if (p.name == "config") CHECK(p.get().s() == f.str(), "SHOW has the name as typed");
    }
    {
        // FNS1 with no room for five bytes after it is not a place for the switches.
        Bytes tail(20);
        for (size_t i = 0; i < 4; ++i) tail[12 + i] = static_cast<uint8_t>("FNS1"[i]);
        TempFile f("altairsim-fujinet-2.bin", tail);
        CHECK(setProperty(*r.b, "loader", f.str(), r.err), r.err.c_str());
        r.out(0xA1, kLoad | 1);
        CHECK(bodyOf(r.take()) == tail, "a mark at the end: the image is sent as it is");
    }
    const auto refused = [&r](const std::string& v, const char* why) {
        CHECK(!setProperty(*r.b, "loader", v, r.err) && has(r.err, why), (v + ": " + r.err).c_str());
    };
    TempFile hex("altairsim-fujinet-3.hex", {':', '0', '0', '0', '0', '0', '0', '0', '1', 'F', 'F'});
    TempFile none("altairsim-fujinet-4.bin", {});
    TempFile fits("altairsim-fujinet-5.bin", Bytes(0x10000 - 0x4C00, 0x11));
    TempFile big("altairsim-fujinet-6.bin", Bytes(0x10000 - 0x4C00 + 1, 0x11));
    CHECK(setProperty(*r.b, "loader", fits.str(), r.err), "up to FFFF");
    refused(big.str(), "too long");
    refused(hex.str(), "binary file");
    refused(none.str(), "no bytes");
    refused("altairsim-no-such-file.bin", "cannot open");
    refused("builtin:no-such-rom", "SHOW ROMS");
    refused("builtin:dbl", "binary file");
    r.out(0xA1, kLoad | 1);
    CHECK(r.take().size() == 10 + 0x10000 - 0x4C00, "a refused file leaves the old one in place");

    r.b->setConfigDir(std::filesystem::temp_directory_path().string());
    CHECK(setProperty(*r.b, "loader", "altairsim-fujinet-5.bin", r.err),
          "a name is relative to the machine file");
}

void loadSnapshot() {
    SECTION("fujinet: a snapshot in the middle of a LOAD");
    Rig r("");
    r.out(0xA1, kLoad);
    for (int i = 0; i < 7000; ++i) (void)r.in(0xA0);
    StateWriter w;
    r.b->serialize(w);
    const Bytes rest = r.take();
    CHECK(rest.size() == 10 + 19660 - 7000, "the rest of the image");

    Rig         q("");
    StateReader rd(w.data());
    q.b->deserialize(rd);
    CHECK(rd.ok() && rd.remaining() == 0, "it reads back, all of it");
    CHECK(q.take() == rest, "the other board sends the same rest");

    StateWriter idle;
    r.b->serialize(idle);
    q.out(0xA1, kLoad);
    StateReader rd2(idle.data());
    q.b->deserialize(rd2);
    CHECK(q.in(0xA1) == kIdle && q.take().empty(), "RESTORE of a board at rest stops a LOAD");

    // A LOAD that waits behind a frame.
    Rig a;
    a.send(kGetConfig);
    a.pump();
    a.send(kGetConfig);
    a.out(0xA1, kLoad | 1);
    StateWriter w3;
    a.b->serialize(w3);
    Rig         z;
    StateReader rd3(w3.data());
    z.b->deserialize(rd3);
    z.pump();
    CHECK(z.take().size() == 10 + 514, "a LOAD in the queue travels");
    z.send(kGetConfig);
    z.pump();
    z.far.in = kAck70;
    z.pump();
    CHECK(z.take() == kAck70, "and once it is done, replies arrive again");
}

// THE WHOLE PATH. The 8080 runs the boot page from RESET, and the page puts the image in RAM.
void bootsConfig() {
    SECTION("fujinet: the 8080 runs the boot page, and CONFIG is in RAM");
    struct Case { const char* page; const char* port; int entry; const char* rom; size_t info; int at; };
    const Case cases[] = {{"FF00", "A0", 0, "fuji-config", kConfigInfo, 0x0100},
                          {"D000", "54", 3, "fuji-loader", kLoaderInfo, 0x4C00}};
    for (const Case& c : cases) {
        MemRig r;
        CHECK(r.m.add("8080", "cpu0", r.err) != nullptr, "a processor");
        r.set("port", c.port);
        r.set("page", c.page);
        r.set("rom", "on");
        r.set("phantom", "on");
        if (c.entry == 0) r.set("jump", "on");
        r.m.reset(Reset::Bus);
        const int page = std::stoi(c.page, nullptr, 16), pipe = std::stoi(c.port, nullptr, 16);
        if (c.entry != 0) r.m.cpu()->setPc(static_cast<uint16_t>(page + c.entry));
        long steps = 0;
        while (r.m.cpu()->pc() != c.at && steps < 2'000'000) {
            r.m.master()->step(r.m.bus);
            ++steps;
        }
        CHECK(r.m.cpu()->pc() == c.at, "the page jumps to the entry address");
        const Bytes want = stored(c.rom, c.info, {static_cast<uint8_t>(pipe),
                                                  static_cast<uint8_t>(page >> 8), 0, 1, 0});
        Bytes got(want.size());
        for (size_t i = 0; i < got.size(); ++i) got[i] = r.rd(c.at + static_cast<int>(i));
        CHECK(got == want, "and every byte of the image is there");
        CHECK(r.rd(c.at + static_cast<int>(want.size())) == 0x5A && r.rd(c.at - 1) == 0x5A,
              "with nothing written around it");
    }
}

void saveAndLoad() {
    SECTION("fujinet: CONFIG SAVE writes the switches and a load sets them");
    Rig r("");
    const std::pair<const char*, const char*> set[] = {
        {"port", "54"}, {"rom", "on"}, {"page", "FE00"}, {"phantom", "on"}, {"jump", "on"},
        {"console", "sio2"}, {"config", "builtin:fuji-loader"}, {"loader", "builtin:fuji-config"}};
    for (const auto& p : r.b->properties())
        if (p.name == "rom" || p.name == "phantom" || p.name == "jump")
            CHECK(!p.get().b(), (p.name + " is off at first").c_str());
    for (const auto& [name, v] : set) CHECK(setProperty(*r.b, name, v, r.err), name);
    const std::string text = saveTomlText(r.m);

    Machine m;
    CHECK(loadTomlText(text, "saved", m, r.err), r.err.c_str());
    auto* b = dynamic_cast<FujiNetBoard*>(m.find("fuji0"));
    CHECK(b != nullptr, "the board is back");
    if (!b) return;
    const auto was = r.b->properties(), now = b->properties();
    bool       same = was.size() == now.size();
    for (size_t i = 0; same && i < was.size(); ++i)
        same = was[i].get().text(was[i].radix) == now[i].get().text(now[i].radix);
    CHECK(same, "with every setting");
}

void dialsOut() {
    SECTION("endpointDialsOut: which endpoints make a call");
    CHECK(endpointDialsOut("socket:127.0.0.1:1995"), "HOST:PORT");
    CHECK(endpointDialsOut("SOCKET:host:23"), "in any case");
    CHECK(endpointDialsOut("telnet:host:23"), "telnet: too");
    CHECK(!endpointDialsOut("socket:1995"), "a port alone listens");
    CHECK(!endpointDialsOut("telnet:2323?banner=off"), "with an option too");
    CHECK(!endpointDialsOut("serial:/dev/a:b"), "a serial port is not a call");
    CHECK(!endpointDialsOut("null") && !endpointDialsOut(""), "and neither is null");
    CHECK(!endpointDialsOut("socket:host:23|cap.log"), "a tap: opening it again loses the log");
}

// Through the real resolver and the real socket code, once: refused, answered, dropped, answered.
void realSocket() {
    SECTION("fujinet: over a real socket");
    std::string err;
    auto        l = platform::listenTcp(0, err);
    CHECK(l != nullptr, "a port to listen on");
    if (!l) return;

    Machine m;
    auto*   b  = dynamic_cast<FujiNetBoard*>(m.add("fujinet", "fuji0", err));
    uint64_t ns = 0;
    b->setHostNs([&ns] { return ns; });
    CHECK(b->connect("link", "socket:127.0.0.1:" + std::to_string(l->port()), err), "CONNECT");

    std::unique_ptr<platform::TcpConn> c;
    const auto until = [&](auto done) {
        for (int i = 0; i < 1000; ++i) {
            if (done()) return true;  // asked once a turn: a condition here can read the socket
            ns += kMs;
            b->pump();
            if (!c) c = l->accept();
            if (c) c->poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    };
    const auto connected = [&] { return c && b->statusLines()[0] == "FujiNet: connected"; };
    for (int turn = 0; turn < 2; ++turn) {
        CHECK(until(connected), turn ? "it calls again and is answered" : "the call is answered");
        if (!c) return;
        for (const uint8_t x : kGetConfig) m.bus.ioWrite(0xA0, x);
        Bytes  got(kGetConfig.size());
        size_t n = 0;
        CHECK(until([&] {
                  n += c->read(got.data() + n, got.size() - n);
                  return n == got.size();
              }) && got == kGetConfig,
              "the request arrives");
        CHECK(c->write(kAck70.data(), kAck70.size()) == kAck70.size(), "the reply is sent");
        CHECK(until([&] { return (m.bus.ioRead(0xA1) & 0x80) != 0; }), "and arrives");
        while (m.bus.ioRead(0xA1) & 0x80) (void)m.bus.ioRead(0xA0);
        c->close();
        c.reset();
        if (turn == 0)
            CHECK(until([&] { return c || b->statusLines()[0] == "FujiNet: no answer"; }),
                  "the loss is seen");
    }
}

}  // namespace

void test_fujinet() {
    ports();
    request();
    ignored();
    full();
    flush();
    timing();
    idle();
    resets();
    snapshot();
    connection();
    config();
    bootPage();
    phantom();
    romOff();
    jump();
    bootSnapshot();
    load();
    loadOrder();
    loadFile();
    loadSnapshot();
    bootsConfig();
    saveAndLoad();
    dialsOut();
    realSocket();
}
