// The FujiNet S-100 board (docs/boards/fujinet-s100.md): the pipe, the boot page, the jump, LOAD,
// and the disk controller and the 2SIO on the bus and on the link.
//
// THE ORACLE IS reference/FujiNet S-100.md, section 2 for the registers and LOAD, section 3 for
// what goes over the link, section 5 for the 2SIO, and sections 1 and 6 for the boot page. The
// accesses are real bus cycles. FujiNet is a stream that the test holds, and the host clock is a
// number that the test moves. The rules of the link, of the disk registers and of the 2SIO's
// channels have their own suites: fujinet_link, fujinet_disk and fujinet_serial.

#include "boards/fujinet.h"
#include "boards/s100-memory.h"
#include "config/toml.h"
#include "core/debuglog.h"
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
#include <functional>
#include <iterator>
#include <map>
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
    bool        up    = true;
    bool        takes = true;  // room for what the board sends
    Bytes       in;   // for the board
    Bytes       got;  // from the board
    LineControl ctl;
    int         opened = 0;

    std::function<void()> onWrite;  // the board sent something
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
        if (f_.onWrite) f_.onWrite();
        return n;
    }
    bool       readable() const override { return !f_.in.empty(); }
    bool       writable() const override { return f_.takes; }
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
    // The line drops, so that the board does not wait for a FujiNet that says nothing.
    ~Rig() {
        far.up = false;
        FujiNetBoard::setResolver(resolveEndpoint);
    }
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
        {"port", "54"}, {"fdc", "on"}, {"sio", "on"}, {"sioport", "1C"}, {"rom", "on"}, {"page", "FE00"}, {"phantom", "on"}, {"jump", "on"},
        {"console", "sio2"}, {"config", "builtin:fuji-loader"}, {"loader", "builtin:fuji-config"}};
    for (const auto& p : r.b->properties())
        if (p.name == "rom" || p.name == "fdc" || p.name == "sio" || p.name == "phantom" || p.name == "jump")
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

// ---- the disk controller ----

constexpr int kSec = FujiDisk::kSector;

// What is between the two ENDs of a frame, with the escapes taken out.
Bytes unslip(const Bytes& inner) {
    Bytes  b(inner.size());
    size_t n = 0;
    for (size_t i = 0; i < inner.size(); ++i)
        b[n++] = inner[i] != 0xDB ? inner[i] : inner[++i] == 0xDC ? 0xC0 : 0xDB;
    return Bytes(b.begin(), b.begin() + static_cast<std::ptrdiff_t>(n));
}

// FujiNet with disks. It answers each request as it comes, and writes down what it was.
struct Slots {
    struct Disk {
        int   tracks  = 77;
        int   sectors = 32;
        Bytes data;
    };
    Far&                     far;
    std::map<int, Disk>      disks;
    std::vector<std::string> seen;  // "R0/33": drive 0, sector number 33
    bool                     quiet   = false;  // it takes requests and says nothing
    bool                     refuses = false;  // it refuses each write
    Bytes                    printed;          // what its printer and its modem got
    Bytes                    dialed;
    size_t                   parsed  = 0;

    explicit Slots(Far& f) : far(f) {
        far.onWrite = [this] { look(); };
    }
    ~Slots() { far.onWrite = nullptr; }
    Slots(const Slots&)            = delete;
    Slots& operator=(const Slots&) = delete;

    static uint8_t pattern(size_t at) { return static_cast<uint8_t>(at * 7 + at / 137 * 3); }

    void insert(int drive, int tracks, int sectors) {
        Disk d{tracks, sectors, Bytes(static_cast<size_t>(tracks * sectors * kSec))};
        for (size_t i = 0; i < d.data.size(); ++i) d.data[i] = pattern(i);
        disks[drive] = std::move(d);
    }
    static Bytes plain(int n) {
        Bytes b(kSec);
        for (size_t i = 0; i < b.size(); ++i) b[i] = pattern(static_cast<size_t>(n * kSec) + i);
        return b;
    }
    Bytes block(int drive, int n) {
        const auto at = disks[drive].data.begin() + n * kSec;
        return Bytes(at, at + kSec);
    }
    int count(const std::string& what) const {
        return static_cast<int>(std::count(seen.begin(), seen.end(), what));
    }
    static void add(Bytes& to, const Bytes& more) {
        Bytes all(to.size() + more.size());
        std::copy(to.begin(), to.end(), all.begin());
        std::copy(more.begin(), more.end(), all.begin() + static_cast<std::ptrdiff_t>(to.size()));
        to = std::move(all);
    }
    void say(const Bytes& frame) { add(far.in, frame); }
    void look() {
        while (true) {
            const auto from  = far.got.begin() + static_cast<std::ptrdiff_t>(std::min(parsed, far.got.size()));
            const auto start = std::find(from, far.got.end(), 0xC0);
            if (start == far.got.end()) return;
            const auto end = std::find(start + 1, far.got.end(), 0xC0);
            if (end == far.got.end()) return;
            parsed = static_cast<size_t>(end + 1 - far.got.begin());
            request(unslip(Bytes(start + 1, end)));
        }
    }
    void request(const Bytes& p) {
        const int dev = p.at(0), cmd = p.at(1), drive = dev - 0x31;
        if (dev == 0x70) {
            seen.push_back("G" + std::to_string(cmd));
            if (!quiet) say(kAck70);
            return;
        }
        if (dev == 0x40 || dev == 0x50) {
            CHECK(cmd == 0x57 && p.at(5) == 0, "a write to the printer or the modem");
            seen.push_back((dev == 0x40 ? "P" : "S") + std::to_string(p.size() - 6));
            if (dev == 0x40 && !quiet) say(fujibus::encode(0x40, refuses ? 0x15 : 0x06));
            if (dev == 0x50 || !refuses) add(dev == 0x40 ? printed : dialed, Bytes(p.begin() + 6, p.end()));
            return;
        }
        int n = 0;
        if (cmd != 0x4E) n = p.at(6) | p.at(7) << 8 | p.at(8) << 16 | p.at(9) << 24;
        seen.push_back((cmd == 0x4E ? "M" : cmd == 0x52 ? "R" : cmd == 0x57 ? "W" : "?") +
                       std::to_string(drive) + (cmd == 0x4E ? "" : "/" + std::to_string(n)));
        if (quiet) return;
        const auto at = disks.find(drive);
        if (at == disks.end() || (cmd == 0x57 && refuses))
            return say(fujibus::encode(static_cast<uint8_t>(dev), 0x15));
        Disk& d = at->second;
        Bytes body;
        if (cmd == 0x4E) {
            body = Bytes{static_cast<uint8_t>(d.tracks == 2048 ? 0 : d.tracks), 0, 0,
                         static_cast<uint8_t>(d.sectors), 0, 0, 0, 137, 0, 0, 0, 0};
        } else if (cmd == 0x52) {
            body = block(drive, n);
        } else {
            CHECK(p.size() == 10 + 137, "a write has 137 bytes");
            std::copy(p.begin() + 10, p.end(), d.data.begin() + n * kSec);
        }
        say(fujibus::encode(static_cast<uint8_t>(dev), 0x06, 0, body));
    }
};

// The board with its disk controller on, and disks at FujiNet.
struct DiskRig : Rig {
    Slots fuji{far};

    explicit DiskRig(bool insert = true) {
        if (insert) fuji.insert(0, 77, 32);
        CHECK(setProperty(*b, "fdc", "on", err), "fdc=on");
        pump(60);
        fuji.seen.clear();
        log();
    }
    // Time on both clocks, with turns of the board.
    void later(uint64_t us, int turns = 2) {
        m.clock.advance(us * 2);  // 2 MHz
        ns += us * 1000;
        pump(turns);
    }
    // Select drive 0, and wait until the whole track is in memory.
    void ready() {
        out(0x08, 0);
        (void)in(0x09);
        pump(60);
    }
    // Sector position, one sector time apart, until sector true for `s`.
    bool seek(int s) {
        for (int i = 0; i < 200; ++i) {
            const uint8_t v = in(0x09);
            if (!(v & 1) && ((v >> 1) & 0x1F) == s) return true;
            later(12'500);
        }
        return false;
    }
    Bytes sector() {
        Bytes got(kSec);
        for (auto& x : got) x = in(0x0A);
        return got;
    }
    // Write sector `s`. A whole one goes to FujiNet at its last byte. One byte less, and it waits
    // for the next sector read.
    void put(int s, uint8_t v, int len = kSec) {
        CHECK(seek(s), "the sector to write comes");
        out(0x09, 0x80);
        for (int i = 0; i < len; ++i) out(0x0A, v);
    }
};

void diskPorts() {
    SECTION("fujinet: the disk controller at 08, when `fdc` is on");
    {
        Rig      r;
        Slots    fuji(r.far);
        BusCycle c;
        c.type = Cycle::IoRead;
        c.addr = 0x08;
        fuji.insert(0, 77, 32);
        r.pump(60);
        CHECK(!r.b->decodes(c) && r.b->ioMap().size() == 4, "off: nothing answers at 08");
        CHECK(fuji.seen.empty(), "and FujiNet is not asked for disks");

        CHECK(setProperty(*r.b, "fdc", "on", r.err), "fdc=on");
        int n = 0;
        for (const Cycle t : {Cycle::IoRead, Cycle::IoWrite, Cycle::MemRead})
            for (int p = 0; p < 256; ++p) {
                c.type = t;
                c.addr = static_cast<uint16_t>(p);
                n += r.b->decodes(c);
            }
        CHECK(n == 16, "on: 08-0B and A0-A3, to read and to write");
        c.type = Cycle::IoRead;
        for (int p = 0x08; p < 0x0C; ++p) {
            c.addr = static_cast<uint16_t>(p);
            CHECK(r.b->decodes(c), "08-0B");
        }
        CHECK(r.b->ioMap().size() == 8, "SHOW BUS IO has them all");
        CHECK(r.in(0x0B) == 0x00 && r.in(0x08) == 0xFF && r.in(0x09) == 0xFF, "no drive selected");
        CHECK(r.in(0xA1) == kIdle, "the pipe is where it was");

        CHECK(setProperty(*r.b, "port", "08", r.err), "port=08");
        CHECK(r.in(0x09) == 0xFF && r.in(0x0B) == 0x00, "the controller answers, not the pipe");
        r.out(0x09, kLoad | 1);
        CHECK(r.b->ioMap().size() == 4, "and SHOW BUS IO has it once");
        CHECK(setProperty(*r.b, "fdc", "off", r.err), "fdc=off");
        CHECK(r.in(0x09) == kIdle && r.in(0x0B) == 0xFF, "now the pipe does, and it got no LOAD");
    }
    {
        Rig   r;
        Slots fuji(r.far);
        fuji.insert(0, 77, 32);
        fuji.insert(2, 35, 16);
        CHECK(setProperty(*r.b, "fdc", "on", r.err), "fdc=on");
        r.pump(60);
        CHECK(fuji.seen == (std::vector<std::string>{"M0", "M1", "M2", "M3", "M4", "M5", "M6", "M7"}),
              "every drive is checked once");
        const auto s = r.b->statusLines();
        CHECK(s.size() == 3 && s[1] == "drive 0: 77 tracks of 32 sectors" &&
                  s[2] == "drive 2: 35 tracks of 16 sectors",
              "SHOW has the drives with a disk");
        r.out(0x08, 0);
        CHECK(r.in(0x08) == 0xA5, "drive 0 is ready, on track 0");
        r.out(0x08, 2);
        CHECK(r.in(0x08) == 0xA1, "drive 2 is a minidisk: its head is loaded");
        r.out(0x08, 1);
        CHECK(r.in(0x08) == 0xFF, "drive 1 has no disk");
        r.out(0x08, 0);
        r.m.reset(Reset::Bus);
        CHECK(r.in(0x08) == 0xFF, "RESET deselects the drive");
        r.pump(60);
        CHECK(fuji.seen.size() == 8 && r.b->statusLines().size() == 3, "and the mounts stay");
        r.out(0x08, 0);
        r.m.power();
        CHECK(r.in(0x08) == 0xFF && r.b->statusLines().size() == 1, "POWER forgets them");
        r.pump(60);
        CHECK(fuji.seen.size() == 16 && r.b->statusLines().size() == 3, "and asks again");
        CHECK(setProperty(*r.b, "fdc", "off", r.err) && r.b->statusLines().size() == 1,
              "fdc=off: no drives");
    }
}

void diskFrames() {
    SECTION("fujinet: the requests of the disk controller, byte for byte");
    Rig   r;
    Slots fuji(r.far);
    fuji.quiet = true;
    CHECK(setProperty(*r.b, "fdc", "on", r.err), "fdc=on");
    const auto next = [&r](const Bytes& answer) {
        r.far.got.clear();
        r.far.in = answer;
        r.pump(1);
        const Bytes f = r.far.got;
        return f;
    };
    r.far.got.clear();
    r.pump(1);
    CHECK(r.far.got == (Bytes{0xC0, 0x31, 0x4E, 0x06, 0x00, 0x85, 0x00, 0xC0}),
          "geometry: device 31, command 4E");
    Bytes f = next(fujibus::encode(0x31, 0x06, 0, Bytes{77, 0, 0, 32, 0, 0, 0, 137, 0, 0, 0, 0}));
    CHECK(f == fujibus::encode(0x32, 0x4E), "then drive 1");
    for (int d = 1; d < 8; ++d) f = next(fujibus::encode(static_cast<uint8_t>(0x31 + d), 0x15));
    CHECK(f.empty(), "and after drive 7 nothing");
    CHECK(r.b->rxBytes() == 0, "a mount check is not a byte for the guest");

    r.out(0x08, 0);
    for (int t = 0; t < 9; ++t) {
        r.out(0x09, 0x01);
        r.m.clock.advance(21'000);
    }
    (void)r.in(0x09);
    f = next({});
    CHECK(f == (Bytes{0xC0, 0x31, 0x52, 0x0A, 0x00, 0xB5, 0x07, 0x20, 0x01, 0x00, 0x00, 0xC0}),
          "a read of track 9: sector number 0120, 32 bits, low byte first");
    Bytes data(kSec);
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<uint8_t>(i + 0x80);
    const uint64_t rx = r.b->rxBytes();
    f = next(fujibus::encode(0x31, 0x06, 0, data));
    CHECK(f == fujibus::encode(0x31, 0x52, 7, Bytes{0x21, 0x01, 0, 0}), "then the next sector");
    CHECK(r.b->rxBytes() - rx == 137, "a sector counts as bytes for the guest");
    f = next(fujibus::encode(0x31, 0x15));
    CHECK(r.b->rxBytes() - rx == 137, "a refused one does not");

    // The guest writes sector 0 of the track. The write goes between two reads.
    r.m.clock.advance(21'000);
    (void)r.in(0x09);
    CHECK(r.in(0x09) == 0xC0, "sector 0");
    r.out(0x09, 0x80);
    Bytes w(4 + kSec);
    w[0] = 0x20;
    w[1] = 0x01;
    for (size_t i = 4; i < w.size(); ++i) {
        w[i] = static_cast<uint8_t>(0xBE + i);  // with C0 and DB in it
        r.out(0x0A, w[i]);
    }
    (void)r.in(0x09);
    f = next({});
    CHECK(f == fujibus::encode(0x31, 0x57, 7, w), "a write: the sector number, then 137 bytes");
}

void diskSectors() {
    SECTION("fujinet: a guest reads and writes sectors");
    DiskRig r;
    r.fuji.insert(1, 35, 16);
    r.out(0x08, 0);
    CHECK(r.seek(5) && r.sector() == r.fuji.block(0, 5), "sector 5 of track 0");
    CHECK((r.in(0x08) & 0x80) != 0, "and no more data");
    for (int t = 0; t < 3; ++t) {
        r.out(0x09, 0x01);
        r.later(11'000);
    }
    CHECK(r.seek(31) && r.sector() == r.fuji.block(0, 3 * 32 + 31), "sector 31 of track 3");

    r.put(7, 0xC0, kSec - 1);
    r.later(6'000);
    CHECK(r.fuji.count("W0/103") == 0, "136 bytes of a sector do not go out");
    r.out(0x0A, 0xC0);
    r.pump();
    CHECK(r.fuji.count("W0/103") == 1 && r.fuji.block(0, 103) == Bytes(kSec, 0xC0),
          "FujiNet has the sector after its last byte");
    (void)r.in(0x09);
    r.pump();
    CHECK(r.fuji.count("W0/103") == 1, "once");
    CHECK(r.fuji.block(0, 102)[0] == Slots::pattern(102 * kSec) &&
              r.fuji.block(0, 104)[0] == Slots::pattern(104 * kSec),
          "and its neighbours are as they were");
    CHECK(r.seek(7) && r.sector() == Bytes(kSec, 0xC0), "the guest reads it back");
    CHECK(r.log().empty(), "with nothing to report");
}

void diskMounts() {
    SECTION("fujinet: a mount through the pipe waits for the disk controller");
    DiskRig r;
    r.ready();
    r.put(4, 0x44);
    r.fuji.quiet = true;
    r.put(6, 0x66);
    r.put(8, 0x88);
    (void)r.in(0x09);
    const Bytes mount = fujibus::encode(0x70, 0xF8);
    r.pump();
    r.send(mount);
    r.pump();
    CHECK(r.fuji.seen.back() == "W0/4", "the mount command waits while the write is out");
    r.fuji.quiet = false;
    r.fuji.say(fujibus::encode(0x31, 0x06));
    r.fuji.insert(0, 35, 16);  // what it mounts
    r.pump(60);
    const auto& seen = r.fuji.seen;
    const auto  sent = [&seen](const char* s) { return std::find(seen.begin(), seen.end(), s); };
    CHECK(r.fuji.count("G248") == 1 && sent("W0/6") < sent("G248") && sent("W0/8") < sent("G248"),
          "then it goes out, after every sector that the guest wrote");
    CHECK(r.take() == kAck70, "and the guest has its reply");
    CHECK(r.fuji.count("M0") >= 1 && r.b->statusLines()[1] == "drive 0: 35 tracks of 16 sectors",
          "every mount is checked again: the new disk is seen");
    CHECK(r.seek(9) && r.sector() == r.fuji.block(0, 9), "and read");
}

void diskLost() {
    SECTION("fujinet: a written sector that does not reach the disk is reported");
    {
        DiskRig r;
        r.fuji.refuses = true;
        r.ready();
        r.put(4, 0x44);
        (void)r.in(0x09);
        r.pump(20);
        CHECK(r.fuji.count("W0/4") == 4, "a refused write is tried 3 more times");
        CHECK(r.log() == "fuji0: drive 0: 1 written sector did not reach the disk, from track 0 sector "
                         "4. The cause: FujiNet refused the write\n",
              "then the operator is told");
        CHECK(r.log().empty(), "once");
    }
    {
        DiskRig r;
        r.ready();
        r.fuji.quiet = true;
        for (const int s : {2, 3, 6}) {
            r.put(s, 0x22);
            (void)r.in(0x09);
        }
        r.log();
        r.far.up = false;
        r.pump();
        const std::string l = r.log();
        CHECK(has(l, "drive 0: 3 written sectors did not reach the disk, from track 0 sector 2") &&
                  has(l, "connection"),
              l.c_str());
        CHECK(r.in(0x08) == 0xFF && r.b->statusLines().size() == 1, "no FujiNet, no drives");
        r.fuji.quiet = false;
        r.far.up     = true;
        r.pump(60);
        CHECK(r.in(0x08) == 0xA5, "FujiNet is back, and so is the drive");
        CHECK(r.seek(2) && r.sector() == r.fuji.block(0, 2), "with what the disk has");
    }
    {
        DiskRig r;
        r.fuji.insert(1, 77, 32);
        r.later(1'100'000);
        r.out(0x08, 1);
        r.pump(20);
        r.ready();
        r.fuji.refuses = true;
        r.put(4, 0x44);
        (void)r.in(0x09);
        r.pump(20);
        r.fuji.quiet = true;
        r.put(5, 0x55);
        r.out(0x08, 1);
        CHECK((r.in(0x08) & 0x08) == 0, "drive 1 is ready");
        r.fuji.quiet = false;
        r.fuji.say(fujibus::encode(0x31, 0x15));
        r.fuji.refuses = false;
        (void)r.in(0x09);
        r.pump(60);
        r.fuji.quiet = true;
        r.put(6, 0x66);
        r.out(0x08, 0);
        r.put(7, 0x77);
        r.out(0x08, 0x80);
        r.log();
        r.far.up = false;
        r.pump();
        const std::string l = r.log();
        CHECK(has(l, "drive 0: 1 written sector did") && has(l, "drive 1: 1 written sector did"),
              l.c_str());
    }
    {
        // Two causes in one report: refused, then no connection.
        DiskRig r;
        r.ready();
        r.fuji.refuses = true;
        r.put(4, 0x44);
        (void)r.in(0x09);
        r.pump(20);
        r.fuji.quiet = true;
        r.put(5, 0x55);
        (void)r.in(0x09);
        r.pump();
        r.far.up = false;
        r.pump();
        const std::string l = r.log();
        CHECK(has(l, "refused the write") && has(l, "connection to FujiNet ended"), l.c_str());
    }
}

void diskIdle() {
    SECTION("fujinet: the board forgets the tracks of a drive that is not used");
    DiskRig r;
    r.ready();
    r.fuji.insert(0, 77, 32);
    r.fuji.disks[0].data = Bytes(r.fuji.disks[0].data.size(), 0x99);  // changed at FujiNet
    r.later(1'000'000);
    CHECK(r.seek(3) && r.sector() == Slots::plain(3), "after 1 s the track is still in memory");
    r.pump();
    r.later(1'400'000);
    CHECK(r.seek(3) && r.sector() == Bytes(kSec, 0x99), "after 1.4 s it is read again");
}

void diskGoesHome() {
    SECTION("fujinet: the last write goes to FujiNet before the end");
    const auto home = [](const char* how, const std::function<void(DiskRig&)>& end) {
        DiskRig r;
        r.out(0x08, 0);
        r.put(4, 0x44, kSec - 1);  // the guest does not end it
        Bytes want(kSec, 0x44);
        want.back() = r.fuji.block(0, 4).back();
        const size_t reads = static_cast<size_t>(
            std::count_if(r.fuji.seen.begin(), r.fuji.seen.end(), [](const auto& s) { return s[0] == 'R'; }));
        end(r);
        CHECK(r.fuji.block(0, 4) == want, how);
        const size_t now = static_cast<size_t>(
            std::count_if(r.fuji.seen.begin(), r.fuji.seen.end(), [](const auto& s) { return s[0] == 'R'; }));
        CHECK(now == reads, "with no reads that nobody waits for");
    };
    home("DISCONNECT", [](DiskRig& r) {
        CHECK(r.b->disconnect("link", r.err), "DISCONNECT");
        CHECK(r.b->statusLines().size() == 1 && r.in(0x08) == 0xFF, "and the drives are gone");
    });
    home("CONNECT to another FujiNet", [](DiskRig& r) {
        CHECK(r.b->connect("link", "other", r.err), "CONNECT");
        CHECK(r.b->statusLines().size() == 1, "whose disks are not known yet");
    });
    home("POWER", [](DiskRig& r) { r.m.power(); });
    home("fdc=off", [](DiskRig& r) { CHECK(setProperty(*r.b, "fdc", "off", r.err), "fdc=off"); });
    home("the board is removed, or altairsim ends", [](DiskRig& r) {
        CHECK(r.m.remove("fuji0", r.err), r.err.c_str());
        r.b = nullptr;
    });
    home("RESTORE", [](DiskRig& r) {
        DiskRig     q;
        StateWriter w;
        q.b->serialize(w);
        StateReader rd(w.data());
        r.b->deserialize(rd);
        CHECK(rd.ok(), "RESTORE");
    });
}

void diskSnapshot() {
    SECTION("fujinet: a snapshot carries the sector in use and the unsent ones");
    const auto copy = [](DiskRig& from, DiskRig& to) {
        StateWriter w;
        from.b->serialize(w);
        to.m.clock.advance(from.m.clock.now() - to.m.clock.now());
        StateReader rd(w.data());
        to.b->deserialize(rd);
        CHECK(rd.ok() && rd.remaining() == 0, "it reads back, all of it");
        to.fuji.seen.clear();
    };
    {
        DiskRig r;
        r.out(0x08, 0);
        r.out(0x09, 0x04);
        r.out(0x09, 0x01);
        r.later(11'000);
        CHECK(r.seek(6), "sector 6 of track 1");
        Bytes got(kSec);
        for (size_t i = 0; i < 50; ++i) got[i] = r.in(0x0A);
        const uint8_t status = r.in(0x08);

        DiskRig q;
        copy(r, q);
        CHECK(q.in(0x08) == status, "status");
        for (size_t i = 50; i < got.size(); ++i) got[i] = q.in(0x0A);
        CHECK(got == r.fuji.block(0, 32 + 6), "the rest of the sector is there");
        CHECK(q.seek(8) && q.sector() == q.fuji.block(0, 32 + 8), "and the head is on track 1");
        q.pump(60);
        CHECK(q.fuji.count("R0/38") == 0 && q.fuji.count("M0") == 1,
              "the track is not read again, and the mount is checked");
        q.out(0x09, 0x02);
        CHECK((q.in(0x08) & 0x42) == 0x02, "one step out is track 0");
    }
    {
        // A step that has not ended, and a minidisk.
        DiskRig r(false);
        r.fuji.insert(3, 35, 16);
        r.out(0x08, 3);
        r.later(1'000'000, 60);
        r.out(0x09, 0x01);
        r.later(20'000);
        DiskRig q(false);
        q.fuji.insert(3, 35, 16);
        copy(r, q);
        CHECK((q.in(0x08) & 0x02) != 0, "the head still moves");
        q.later(20'000);
        CHECK((q.in(0x08) & 0x02) != 0, "20 ms later too");
        q.later(11'000);
        CHECK((q.in(0x08) & 0x02) == 0, "and stops 50 ms after the step");
        CHECK(q.seek(15) && q.sector() == q.fuji.block(3, 31), "track 1 of a minidisk");
    }
    {
        // One write is with FujiNet, one waits, and one is not ended.
        DiskRig r;
        r.ready();
        r.fuji.quiet = true;
        for (const int s : {2, 3}) r.put(s, static_cast<uint8_t>(0x20 + s));
        r.put(6, 0x26, kSec - 1);
        CHECK(r.fuji.count("W0/2") == 1 && r.fuji.count("W0/3") == 0, "2 is out, 3 waits");

        DiskRig q;
        copy(r, q);
        q.pump(10);
        CHECK(q.fuji.block(0, 2) == Bytes(kSec, 0x22) && q.fuji.block(0, 3) == Bytes(kSec, 0x23),
              "both are sent after the RESTORE");
        CHECK(q.fuji.count("W0/6") == 0, "6 is still being written");
        q.out(0x0A, 0x26);
        q.pump(10);
        CHECK(q.fuji.block(0, 6) == Bytes(kSec, 0x26), "and goes when it ends");

        // The same into a machine whose connection is not made yet.
        DiskRig p;
        p.far.up = false;
        CHECK(p.b->connect("link", "far", p.err), "CONNECT, with no answer yet");
        copy(r, p);
        p.pump(5);
        CHECK(p.fuji.seen.empty() && p.log().empty(), "the sectors wait");
        p.far.up = true;
        p.pump(20);
        CHECK(p.fuji.block(0, 2) == Bytes(kSec, 0x22) && p.fuji.block(0, 3) == Bytes(kSec, 0x23),
              "and go when FujiNet answers");

        // The same, and then POWER before it is.
        DiskRig e;
        e.far.up = false;
        CHECK(e.b->connect("link", "far", e.err), "CONNECT, with no answer yet");
        copy(r, e);
        e.m.power();
        CHECK(has(e.log(), "3 written sectors did not reach the disk"), "POWER: they are lost, and it says so");

        // And into one with no FujiNet.
        DiskRig n;
        CHECK(n.b->disconnect("link", n.err), "DISCONNECT");
        copy(r, n);
        CHECK(n.in(0x08) == 0xFF, "there is no drive");
        CHECK(has(n.log(), "drive 0: 3 written sectors did not reach the disk"), "and it says so");

        // What is asked for in vain is given up when the board says that nobody answers.
        Rig d("socket:127.0.0.1:1995");
        CHECK(setProperty(*d.b, "fdc", "on", d.err), "fdc=on");
        d.far.up = false;
        CHECK(d.b->connect("link", "socket:127.0.0.1:1995", d.err), "CONNECT");
        d.m.clock.advance(r.m.clock.now() - d.m.clock.now());
        StateWriter w;
        r.b->serialize(w);
        StateReader rd(w.data());
        d.b->deserialize(rd);
        CHECK(d.in(0x08) != 0xFF, "the call has its time to be answered");
        d.after(250);
        CHECK(d.in(0x08) == 0xFF && has(d.log(), "3 written sectors"), "then the drive is gone");
        d.b->deserialize(*std::make_unique<StateReader>(w.data()));
        CHECK(d.in(0x08) == 0xFF, "and a RESTORE does not bring it back");

        StateReader cut(w.data().data(), w.data().size() - 5);
        q.b->deserialize(cut);
        CHECK(!cut.ok(), "a snapshot that is cut short is an error, not a crash");
    }
}

void diskLoadByte() {
    SECTION("fujinet: LOAD gives the sectors per track of drive 0");
    for (const int sectors : {0, 16, 32}) {
        DiskRig r(false);
        r.fuji.insert(1, 35, 16);
        if (sectors) r.fuji.insert(0, sectors == 16 ? 35 : 77, sectors);
        r.later(1'100'000, 60);
        r.out(0x08, 0);  // it was empty at the first check
        r.pump(60);
        r.out(0xA1, kLoad | 1);
        CHECK(bodyOf(r.take()) == stored("fuji-loader", kLoaderInfo,
                                         {0xA0, 0xFF, 0x00, 0x00, static_cast<uint8_t>(sectors)}),
              std::to_string(sectors).c_str());
        if (!sectors) continue;
        r.fuji.disks.erase(0);
        r.later(1'100'000);
        r.out(0x08, 0);
        r.pump(60);
        r.out(0xA1, kLoad | 1);
        CHECK(bodyOf(r.take())[kLoaderInfo + 4] == 0, "0 again when the disk is gone");
    }
}

void diskDebug() {
    SECTION("fujinet: DEBUG=disk prints each request");
    const auto path = std::filesystem::temp_directory_path() / "altairsim-fujinet-debug.txt";
    std::error_code ec;
    std::filesystem::remove(path, ec);
    DiskRig r;
    CHECK(dbg::setSink(dbg::Sink::File, path.string(), r.err), "the File sink opens");
    r.out(0x08, 0);
    (void)r.in(0x09);
    r.pump(1);
    r.pump(1);
    CHECK(r.b->debugChannel() && r.b->debugChannel()->enable("disk", r.err), "DEBUG=disk");
    r.pump(40);
    r.put(2, 1);
    r.fuji.refuses = true;
    (void)r.in(0x09);
    r.pump(20);
    r.ns += 2'000 * kMs;
    r.fuji.quiet = true;
    r.pump();
    r.after(2'100);
    dbg::setSink(dbg::Sink::Stderr, "", r.err);
    std::ifstream     f(path);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    std::filesystem::remove(path, ec);
    CHECK(has(s, "fuji0: read drive=0 track=0 sector=31\n"), s.c_str());
    CHECK(!has(s, "sector=0\n"), "nothing before it was on");
    CHECK(has(s, "fuji0: write drive=0 track=0 sector=2\n") &&
              has(s, "fuji0: write drive=0 track=0 sector=2: refused\n"), s.c_str());
    CHECK(has(s, "fuji0: mount check drive=0\n") &&
              has(s, "fuji0: mount check drive=0: no reply\n"), s.c_str());
}

// ---- the 2SIO ----

Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

// The board with its 2SIO on, and FujiNet's printer and modem.
struct SioRig : Rig {
    Slots fuji{far};

    explicit SioRig(const std::string& endpoint = "far") : Rig(endpoint) {
        CHECK(setProperty(*b, "sio", "on", err), "sio=on");
        log();
    }
    void write(int port, const Bytes& s) {
        for (const uint8_t x : s) out(port, x);
    }
    void print(const std::string& s) { write(0x17, text(s)); }
    void dial(const std::string& s) { write(0x15, text(s)); }
    // Emulated time, with turns of the board.
    void pause(uint64_t ms) {
        m.clock.advance(ms * 2'000);
        pump();
    }
    Bytes hear() {
        Bytes  got(2'048);
        size_t n = 0;
        while (n < got.size() && (in(0x14) & 1)) got[n++] = in(0x15);
        return Bytes(got.begin(), got.begin() + static_cast<std::ptrdiff_t>(n));
    }
};

void serialPorts() {
    SECTION("fujinet: the 2SIO at 14, when `sio` is on");
    Rig        r;
    const auto answers = [&r] {
        std::vector<int> v;
        BusCycle         c;
        for (int p = 0; p < 256; ++p) {
            c.addr = static_cast<uint16_t>(p);
            c.type = Cycle::IoRead;
            const bool in = r.b->decodes(c);
            c.type        = Cycle::IoWrite;
            CHECK(r.b->decodes(c) == in, "a port that it reads is a port that it writes");
            c.type = Cycle::MemRead;
            CHECK(!r.b->decodes(c), "and no memory");
            if (in) v.push_back(p);
        }
        return v;
    };
    const auto set = [&r](const char* name, const char* v) {
        CHECK(setProperty(*r.b, name, v, r.err), name);
    };
    CHECK(answers() == (std::vector<int>{0xA0, 0xA1, 0xA2, 0xA3}), "off: nothing answers at 14");
    CHECK(r.b->ioMap().size() == 4 && r.b->statusLines().size() == 1, "and SHOW does not have it");
    set("sio", "on");
    CHECK(answers() == (std::vector<int>{0x14, 0x15, 0x16, 0x17, 0xA0, 0xA1, 0xA2, 0xA3}), "on: 14-17");
    CHECK(r.in(0x14) == 0x02 && r.in(0x16) == 0x02, "both channels have room, and no byte");
    CHECK(r.in(0x15) == 0x00 && r.in(0x17) == 0x00, "a data read before the first byte is 00");
    CHECK(r.b->ioMap().size() == 8 && r.b->ioMap()[4].lo == 0x14 && r.b->ioMap()[7].hi == 0x17,
          "SHOW BUS IO has them");
    r.out(0x14, 0x35);
    CHECK(r.in(0x14) == 0x82 && r.in(0x16) == 0x02, "14 is the control register of channel A");
    r.out(0x14, 0x03);
    r.out(0x16, 0x35);
    CHECK(r.in(0x14) == 0x02 && r.in(0x16) == 0x82, "and 16 is that of channel B");

    set("sioport", "54");
    CHECK(answers() == (std::vector<int>{0x54, 0x55, 0x56, 0x57, 0xA0, 0xA1, 0xA2, 0xA3}), "it moves to 54");
    CHECK(r.in(0x56) == 0x82, "with its registers");
    CHECK(!setProperty(*r.b, "sioport", "15", r.err) && has(r.err, "multiple of 4"),
          "15 is refused: the switches start at A2");
    CHECK(r.in(0x56) == 0x82, "and it does not move");

    set("sioport", "A0");
    CHECK(answers().size() == 4 && r.b->ioMap().size() == 4, "at the address of the pipe");
    CHECK(r.in(0xA1) == kIdle && r.in(0xA3) == 0xFF, "the pipe answers");
    const auto empty = [&r] { return has(r.b->statusLines().back(), "printer: bytes that wait: 0 "); };
    r.out(0xA3, 'x');
    CHECK(empty(), "and takes the writes");
    set("sioport", "08");
    CHECK(answers().size() == 8 && r.in(0x0A) == 0x82, "08 is free while fdc is off");
    set("fdc", "on");
    CHECK(answers().size() == 8 && r.b->ioMap().size() == 8, "with fdc on");
    CHECK(r.in(0x0A) != 0x82 && r.in(0x0B) == 0x00, "the disk controller answers");
    r.out(0x0B, 'x');
    CHECK(empty(), "and takes the writes");
    set("port", "08");
    CHECK(answers().size() == 4 && r.b->ioMap().size() == 4, "all three at 08: it still does");
    set("fdc", "off");
    CHECK(r.in(0x0B) == 0xFF && r.b->ioMap().size() == 4, "then the pipe");
    r.out(0x0B, 'x');
    CHECK(empty(), "and it takes the writes");
}

void serialFrames() {
    SECTION("fujinet: the packets of the 2SIO, byte for byte");
    SioRig r;
    r.fuji.quiet = true;
    r.print("A\xC0\n");
    r.dial("ATZ\r");
    CHECK(r.far.got.empty(), "a port write does no host I/O");
    r.pump(5);
    CHECK(r.far.got == fujibus::encode(0x40, 0x57, 0, Bytes{'A', 0xC0, '\n'}), "a line: device 40, command 57");
    r.pause(5);
    CHECK(r.fuji.seen.size() == 1, "the modem waits for the printer's reply");
    r.far.got.clear();
    r.fuji.parsed = 0;
    r.far.in = fujibus::encode(0x40, 0x06);
    r.pump(1);
    CHECK(r.far.got == fujibus::encode(0x50, 0x57, 0, text("ATZ\r")),
          "a modem command: device 50, command 57");
    r.fuji.seen.clear();
    r.dial("ATDT");
    r.pause(5);
    r.dial("AT");
    r.pause(4);
    CHECK(r.fuji.seen == std::vector<std::string>{"S4"}, "4 ms after the last byte it can still grow");
    r.pause(1);
    CHECK(r.fuji.seen == (std::vector<std::string>{"S4", "S2"}), "it goes 5 ms after it, with no reply between");
    r.print("no line feed");
    r.pause(49);
    CHECK(r.fuji.seen.size() == 2, "a printer line can grow for longer");
    r.pause(1);
    CHECK(r.fuji.seen.back() == "P12", "it goes after 50 ms");

    r.fuji.say(fujibus::encode(0x40, 0x06));
    r.pump();
    r.fuji.seen.clear();
    r.dial(std::string(200, 'm'));
    r.pump(5);
    CHECK(r.fuji.seen == (std::vector<std::string>{"S64", "S64", "S64"}), "64 bytes in a full one");
    CHECK(r.log().empty(), "and nothing to report");
}

void serialRate() {
    SECTION("fujinet: the pauses of the 2SIO follow the processor's crystal");
    SioRig r;
    r.m.clock.setHz(4'000'000);
    r.dial("AT");
    r.m.clock.advance(19'999);
    r.pump();
    CHECK(r.fuji.seen.empty(), "at 4 MHz, 5 ms is 20000 T-states");
    r.m.clock.advance(1);
    r.pump();
    CHECK(r.fuji.seen.size() == 1, "and then it goes");
}

void serialModem() {
    SECTION("fujinet: modem data goes to channel A");
    SioRig r;
    r.send(kGetConfig);
    r.pump();
    Slots::add(r.far.in, text("CONNECT\r\n"));
    Slots::add(r.far.in, text("hello"));
    CHECK(r.in(0x14) == 0x02, "not before the board has its turn");
    const uint64_t rx = r.b->rxBytes();
    r.pump();
    CHECK(r.in(0x14) == 0x03 && r.in(0x16) == 0x02, "a byte on channel A, and none on B");
    CHECK(r.take() == kAck70, "the reply to the guest's request is in the pipe");
    CHECK(r.hear() == text("CONNECT\r\nhello"), "and the data around it is all there");
    CHECK(r.b->rxBytes() - rx == kAck70.size() + 14, "each byte that the guest takes counts once");
    (void)r.in(0x15);
    CHECK(r.b->rxBytes() - rx == kAck70.size() + 14, "a data read with no byte does not");

    r.far.in = text("not read");
    r.pump();
    CHECK(setProperty(*r.b, "sio", "off", r.err), "sio=off");
    r.far.in = Bytes(3'000, 'z');
    r.pump();
    CHECK(setProperty(*r.b, "sio", "on", r.err), "sio=on");
    CHECK(r.in(0x14) == 0x02, "with the 2SIO off, modem data goes nowhere");
    CHECK(r.log().empty(), "and that is not reported");
}

void serialAndDisk() {
    SECTION("fujinet: the printer and the modem between the sectors");
    DiskRig r;
    CHECK(setProperty(*r.b, "sio", "on", r.err), "sio=on");
    r.out(0x08, 0);
    (void)r.in(0x09);
    r.pump(2);
    for (const char x : std::string("line\n")) r.out(0x17, x);
    for (const char x : std::string("ATH\r")) r.out(0x15, x);
    r.m.clock.advance(10'000);
    r.pump(80);
    std::vector<std::string> want(34);
    for (size_t i = 0; i < 32; ++i) want[i] = r.fuji.seen.at(i);
    CHECK(std::all_of(want.begin(), want.begin() + 32, [](const auto& s) { return s[0] == 'R'; }),
          "the sectors that the guest waits for go first");
    CHECK(r.fuji.seen.at(32) == "P5" && r.fuji.seen.at(33) == "S4", "then the printer, then the modem");
    CHECK(r.seek(5) && r.sector() == r.fuji.block(0, 5), "and the sectors are right");
    CHECK(r.fuji.printed == text("line\n") && r.fuji.dialed == text("ATH\r"), "so are the bytes");
}

void serialLost() {
    SECTION("fujinet: bytes that the 2SIO loses are reported");
    {
        SioRig r;
        r.fuji.refuses = true;
        r.print("12345\n");
        r.pump(5);
        CHECK(r.log() == "fuji0: printer: 6 bytes lost. The cause: FujiNet refused them\n", "refused");
        CHECK(r.fuji.count("P6") == 1, "and it is not tried again");
        r.print("1\n");
        r.pump(5);
        r.print("2\n");
        r.pump(5);
        CHECK(r.log().empty(), "the next line comes after a second");
        r.after(999);
        CHECK(r.log().empty(), "not sooner");
        r.after(1);
        CHECK(r.log() == "fuji0: printer: 4 bytes lost. The cause: FujiNet refused them\n", "with the count since");
        r.after(5'000);
        CHECK(r.log().empty(), "and once");
        r.fuji.refuses = false;
        r.print("ok\n");
        r.pump(5);
        CHECK(r.fuji.printed == text("ok\n") && r.log().empty(), "the next line prints");
    }
    {
        SioRig r;
        r.fuji.quiet = true;
        r.print("\n");
        r.pump();
        r.after(1'999);
        CHECK(r.log().empty(), "FujiNet has 2 s to answer");
        r.after(1);
        CHECK(r.log() == "fuji0: printer: 1 byte lost. The cause: FujiNet did not answer\n", "no reply");
    }
    {
        SioRig r;
        r.fuji.quiet = true;
        r.print("one\n");
        r.pump();
        r.print("two\n");
        r.far.up = false;
        r.pump();
        CHECK(has(r.log(), "printer: 4 bytes lost. The cause: FujiNet did not answer"),
              "the connection ends: the packet that was sent is lost");
        r.fuji.quiet = false;
        r.fuji.printed.clear();
        r.far.up = true;
        r.pump(5);
        CHECK(r.fuji.printed == text("two\n"), "the one that was not is sent when it is back");
    }
    {
        SioRig r;
        r.far.in = Bytes(1'030, 'z');
        r.pump();
        CHECK(r.in(0x14) == 0x23, "more than 1024 bytes: the overrun bit");
        CHECK(r.log() == "fuji0: modem: 6 bytes lost. The cause: the guest did not read them in time\n",
              "and a report");
        CHECK(r.hear() == Bytes(1'024, 'z'), "1024 are kept");
    }
}

void serialWaits() {
    SECTION("fujinet: with no FujiNet, the 2SIO keeps the bytes");
    SioRig r("");
    size_t n = 0;
    Bytes  all(5'000);
    while (n < all.size() && (r.in(0x16) & 2)) {
        all[n] = static_cast<uint8_t>('a' + n % 26);
        r.out(0x17, all[n++]);
        if (n % 100 == 0) r.pause(1);
    }
    CHECK(n == 1'280, "then bit 1 goes to 0, and a guest that prints waits");
    r.pause(1'000);
    r.after(60'000);
    CHECK(r.in(0x16) == 0x00, "for as long as it takes");
    r.dial("AT");
    const auto s = r.b->statusLines();
    CHECK(s.size() == 3 && s[1] == "modem: bytes that wait: 2 for FujiNet, 0 for the guest" &&
              s[2] == "printer: bytes that wait: 1280 for FujiNet",
          "SHOW has the count");
    CHECK(r.b->connect("link", "far", r.err), "CONNECT");
    r.pump(20);
    CHECK(r.fuji.printed == Bytes(all.begin(), all.begin() + 1'280), "FujiNet gets all of it, in order");
    r.dial("Z\r");
    r.pause(5);
    CHECK(r.fuji.dialed == text("ATZ\r") && r.fuji.count("S4") == 1,
          "and CONNECT does not cut a command that is half written");
    CHECK(r.in(0x16) == 0x02 && r.b->statusLines()[2] == "printer: bytes that wait: 0 for FujiNet", "there is room again");

    // A connection that takes nothing. The modem has no reply to wait for.
    r.far.takes = false;
    n           = 0;
    while (n < 5'000 && (r.in(0x14) & 2)) {
        r.out(0x15, 'm');
        if (++n % 64 == 0) r.pump();
    }
    CHECK(n == 1'088 + 64, "one packet goes to the link, and then the queue fills up");
    r.fuji.dialed.clear();
    r.far.takes = true;
    r.pump(40);
    CHECK(r.fuji.dialed == Bytes(1'152, 'm'), "all of it goes when there is room");
}

void serialIdle() {
    SECTION("fujinet: a guest that waits at the 2SIO is seen to wait");
    SioRig     r;
    const auto polls = [&r] { return r.m.lineActivity().emptyPolls; };
    const auto count = [&](const std::function<void()>& f) {
        const uint64_t was = polls();
        f();
        return polls() - was;
    };
    CHECK(count([&] { for (int i = 0; i < 5; ++i) { r.in(0x14); r.in(0x16); } }) == 10,
          "a status read that finds no byte counts, on both channels");
    CHECK(count([&] { r.in(0x15); }) == 0, "a data read does not");
    CHECK(count([&] { for (int i = 0; i < 50; ++i) { r.out(0x17, 'x'); r.in(0x16); } }) == 0,
          "a status read after a data write is work");
    CHECK(count([&] { r.out(0x17, 'x'); r.in(0x14); }) == 1, "on the same channel");
    r.in(0x16);
    CHECK(count([&] { r.out(0x16, 0x15); r.in(0x16); }) == 1, "and a control write is not one");

    r.fuji.quiet = true;
    while (r.in(0x16) & 2) r.out(0x17, 'x');
    CHECK(count([&] { for (int i = 0; i < 5; ++i) r.in(0x16); }) == 0,
          "a guest that waits for room is in the middle of printing");
    r.far.up = false;
    r.pump();
    CHECK(count([&] { for (int i = 0; i < 5; ++i) r.in(0x16); }) == 5, "but with no FujiNet, it waits");
    r.far.up = true;
    r.fuji.quiet = false;
    r.pump(10);
    r.far.in = text("ab");
    r.pump();
    CHECK(count([&] { r.hear(); }) == 1, "a read that finds a byte does not count; the last one does");
}

void serialGoesHome() {
    SECTION("fujinet: the last bytes for the printer and the modem go to FujiNet before the end");
    const auto home = [](const char* how, const std::function<void(SioRig&)>& end) {
        SioRig r;
        r.print("first\nlast");
        r.dial("ATH");
        end(r);
        CHECK(r.fuji.printed == text("first\nlast"), how);
        CHECK(r.fuji.dialed == text("ATH"), "and the modem command");
    };
    home("DISCONNECT", [](SioRig& r) { CHECK(r.b->disconnect("link", r.err), "DISCONNECT"); });
    home("CONNECT to another FujiNet", [](SioRig& r) { CHECK(r.b->connect("link", "other", r.err), "CONNECT"); });
    home("POWER", [](SioRig& r) {
        r.m.power();
        CHECK(r.log().empty(), "with nothing lost");
    });
    home("sio=off", [](SioRig& r) { CHECK(setProperty(*r.b, "sio", "off", r.err), "sio=off"); });
    home("the board is removed, or altairsim ends", [](SioRig& r) {
        CHECK(r.m.remove("fuji0", r.err), r.err.c_str());
        r.b = nullptr;
    });
    home("RESTORE", [](SioRig& r) {
        SioRig      q;
        StateWriter w;
        q.b->serialize(w);
        StateReader rd(w.data());
        r.b->deserialize(rd);
        CHECK(rd.ok(), "RESTORE");
    });
    {
        // A modem command alone, and longer than one packet.
        SioRig r;
        r.dial(std::string(500, 'm'));
        CHECK(r.b->disconnect("link", r.err), "DISCONNECT");
        CHECK(r.fuji.dialed == Bytes(500, 'm'), "all of it");
    }
    {
        // The last packet is with the link, and the connection takes it only later.
        SioRig r;
        r.far.takes = false;
        r.dial("ATH");
        int looks = 0;
        r.b->setHostNs([&r, &looks] {
            if (++looks > 40) r.far.takes = true;
            return r.ns;
        });
        CHECK(r.b->disconnect("link", r.err), "DISCONNECT");
        CHECK(r.fuji.dialed == text("ATH"), "it is waited for");
    }
    {
        // The last reply is waited for, so a refusal at the end is still reported.
        SioRig r;
        r.fuji.refuses = true;
        r.print("x");
        CHECK(r.b->disconnect("link", r.err), "DISCONNECT");
        CHECK(has(r.log(), "printer: 1 byte lost. The cause: FujiNet refused them"), "a refusal at the end");
    }
    {
        SioRig r("");
        r.print("abc");
        r.dial("A");
        CHECK(r.b->disconnect("link", r.err) && r.log().empty(), "with no FujiNet, DISCONNECT loses nothing");
        r.m.power();
        CHECK(r.log() == "fuji0: modem: 1 byte lost. The cause: not sent to FujiNet\n"
                         "fuji0: printer: 3 bytes lost. The cause: not sent to FujiNet\n",
              "POWER does, and it is reported");
        CHECK(r.b->connect("link", "far", r.err), "CONNECT");
        r.pause(100);
        CHECK(r.fuji.seen.empty(), "nothing from before goes out");
    }
}

void serialResets() {
    SECTION("fujinet: RESET does not change the 2SIO, and POWER clears it");
    SioRig r;
    r.far.in = text("abc");
    r.pump();
    (void)r.in(0x15);
    r.out(0x14, 0x95);
    r.print("line");
    r.m.reset(Reset::Bus);
    CHECK(r.in(0x14) == 0x83, "the byte and the enable bit are still there");
    r.pause(50);
    CHECK(r.fuji.printed == text("line"), "and so is the line");
    r.m.power();
    CHECK(r.in(0x14) == 0x02 && r.in(0x15) == 0x00, "POWER: no byte, no enable bit, no last byte");
    CHECK(r.b->statusLines()[0] == "FujiNet: connected", "and the connection stays");

    SioRig q("");
    q.out(0x15, 'x');
    q.m.power();
    const uint64_t was = q.m.lineActivity().emptyPolls;
    (void)q.in(0x14);
    CHECK(q.m.lineActivity().emptyPolls == was + 1, "POWER forgets that the guest wrote");
}

void serialSnapshot() {
    SECTION("fujinet: a snapshot carries the bytes of the 2SIO");
    SioRig r;
    r.fuji.quiet = true;
    r.print("sent\n");
    r.far.in = text("abc");
    r.pump();
    (void)r.in(0x15);
    r.out(0x16, 0x35);
    r.print("next\nhalf");
    r.dial("ATH");
    StateWriter w;
    r.b->serialize(w);
    const auto into = [&w, &r](Rig& to) {
        to.m.clock.advance(r.m.clock.now() - to.m.clock.now());
        StateReader rd(w.data());
        to.b->deserialize(rd);
        CHECK(rd.ok() && rd.remaining() == 0, "it reads back, all of it");
    };
    {
        SioRig q;
        into(q);
        CHECK(q.in(0x14) == 0x03 && q.in(0x16) == 0x82, "both control registers");
        CHECK(q.hear() == text("bc"), "what the guest has not read");
        q.pump(5);
        CHECK(q.fuji.printed == text("next\n") && q.fuji.dialed.empty(),
              "what is not sent goes out. What FujiNet has does not go again");
        q.print("+");
        q.dial("\r");
        q.pause(50);
        CHECK(q.fuji.printed == text("next\nhalf+") && q.fuji.dialed == text("ATH\r"),
              "and what is half written goes on");
        CHECK(q.log().empty(), "with nothing lost");
    }
    {
        SioRig q("");
        q.print("mine");
        into(q);
        CHECK(has(q.log(), "printer: 4 bytes lost. The cause: not sent to FujiNet"),
              "bytes that the machine before the RESTORE could not send are reported");
        CHECK(has(q.b->statusLines()[2], "9 for FujiNet"), "and its own are the snapshot's");
    }
    {
        // Into a board with its switches off.
        Rig   q;
        Slots fuji(q.far);
        q.log();
        into(q);
        CHECK(setProperty(*q.b, "sio", "on", q.err), "sio=on");
        CHECK(q.log().empty(), "with sio=off there is nothing to lose");
        q.m.clock.advance(1'000'000);
        q.pump(5);
        CHECK(fuji.seen.empty() && q.in(0x14) == 0x02, "and it takes nothing");
    }
    {
        DiskRig d;
        d.ready();
        d.put(4, 0x44);
        StateWriter dw;
        d.b->serialize(dw);
        Rig q("");
        q.m.clock.advance(d.m.clock.now() - q.m.clock.now());
        StateReader rd(dw.data());
        q.b->deserialize(rd);
        CHECK(rd.ok(), "a disk with a sector to send, into a board with fdc=off");
        CHECK(q.log().empty(), "it takes nothing either, so it loses nothing");
    }
}

void serialDebug() {
    SECTION("fujinet: DEBUG=sio prints each packet");
    const auto path = std::filesystem::temp_directory_path() / "altairsim-fujinet-sio-debug.txt";
    std::error_code ec;
    std::filesystem::remove(path, ec);
    SioRig r;
    CHECK(dbg::setSink(dbg::Sink::File, path.string(), r.err), "the File sink opens");
    r.print("before\n");
    r.dial("before");
    r.far.in = text("before");
    r.pause(5);
    CHECK(r.b->debugChannel() && r.b->debugChannel()->enable("sio", r.err), "DEBUG=sio");
    r.print("abc\n");
    r.dial("A");
    r.far.in = text("xyz");
    r.pause(5);
    r.pump(5);
    r.fuji.refuses = true;
    r.print("ab\n");
    r.pump(5);
    r.fuji.quiet = true;
    r.print("a\n");
    r.pump();
    r.after(2'000);
    dbg::setSink(dbg::Sink::Stderr, "", r.err);
    std::ifstream     f(path);
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    std::filesystem::remove(path, ec);
    std::string lines;  // without the PC that each one starts with
    for (size_t at = 0; (at = s.find("fuji0: ", at)) != std::string::npos; ++at)
        lines += s.substr(at + 7, s.find('\n', at) - at - 6);
    CHECK(lines == "modem: 3 bytes from FujiNet\nprinter: 4 bytes\nmodem: 1 byte\n"
                   "printer: 3 bytes\nprinter: 3 bytes: refused\n"
                   "printer: 2 bytes\nprinter: 2 bytes: no reply\n",
          s.c_str());
}

// THE WHOLE PATH AGAIN, FROM A DISK. The 8080 runs page+3, the page loads the loader, and the
// loader reads a file from the system tracks of drive 0 into RAM at 0000 and jumps to it.
void bootsDisk() {
    SECTION("fujinet: the 8080 boots drive 0 with the boot page and the loader");
    for (const int sectors : {32, 16}) {
        MemRig r;
        Slots  fuji(r.far);
        const int tracks = sectors == 16 ? 35 : 77;
        fuji.insert(0, tracks, sectors);

        // A sector: the track + 80, the size of the file, 128 bytes, FF, their sum. The even
        // sectors of a track come first in the file, and then the odd ones.
        const int size = 2 * sectors * 128 + 5 * 128;  // into the third track
        Bytes     file(static_cast<size_t>(size));
        for (size_t i = 0; i < file.size(); ++i) file[i] = static_cast<uint8_t>(i * 13 + i / 128 * 5);
        for (int n = 0; n < size / 128; ++n) {
            const int  track = n / sectors, k = n % sectors, half = sectors / 2;
            const int  s  = k < half ? 2 * k : 2 * (k - half) + 1;
            const auto at = fuji.disks[0].data.begin() + (track * sectors + s) * kSec;
            at[0]         = static_cast<uint8_t>(0x80 + track);
            at[1]         = static_cast<uint8_t>(size);
            at[2]         = static_cast<uint8_t>(size >> 8);
            uint8_t sum   = 0;
            for (int i = 0; i < 128; ++i) {
                at[3 + i] = file[static_cast<size_t>(n * 128 + i)];
                sum       = static_cast<uint8_t>(sum + at[3 + i]);
            }
            at[131] = 0xFF;
            at[132] = sum;
        }

        CHECK(r.m.add("8080", "cpu0", r.err) != nullptr, "a processor");
        for (const char* sw : {"fdc", "rom", "phantom"}) r.set(sw, "on");
        CHECK(r.b->connect("link", "far", r.err), "CONNECT");
        r.m.reset(Reset::Bus);
        r.pump(60);
        r.m.cpu()->setPc(0xFF03);
        long steps = 0;
        while (r.m.cpu()->pc() != 0x0000 && steps < 3'000'000) {
            const uint32_t t = r.m.master()->step(r.m.bus).tStates;
            r.m.clock.advance(t);
            r.ns += t * 500;
            if (++steps % 200 == 0) r.b->pump();
        }
        CHECK(r.m.cpu()->pc() == 0x0000, "the loader jumps to 0000");
        Bytes got(file.size());
        for (size_t i = 0; i < got.size(); ++i) got[i] = r.rd(static_cast<int>(i));
        CHECK(got == file, "and the whole file is there");
        CHECK(r.rd(size) == 0x5A, "with nothing after it");
        CHECK(r.in(0x08) == 0xFF, "the drive is not selected any more");
    }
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
    diskPorts();
    diskFrames();
    diskSectors();
    diskMounts();
    diskLost();
    diskIdle();
    diskGoesHome();
    diskSnapshot();
    diskLoadByte();
    diskDebug();
    serialPorts();
    serialFrames();
    serialRate();
    serialModem();
    serialAndDisk();
    serialLost();
    serialWaits();
    serialIdle();
    serialGoesHome();
    serialResets();
    serialSnapshot();
    serialDebug();
    bootsDisk();
    dialsOut();
    realSocket();
}
