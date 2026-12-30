// The FujiNet S-100 board (docs/boards/fujinet-s100.md): the pipe.
//
// THE ORACLE IS reference/FujiNet S-100.md, section 2 for the registers and section 3 for what
// goes over the link. The accesses are real bus cycles. FujiNet is a stream that the test holds,
// and the host clock is a number that the test moves. The rules of the link have their own suite,
// fujinet_link.

#include "boards/fujinet.h"
#include "core/machine.h"
#include "core/statefile.h"
#include "host/endpoint.h"
#include "host/stream.h"
#include "platform/socket.h"
#include "test.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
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
        Bytes  got(8192);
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
        if (v != kFlush) r.out(0xA1, v);
    r.pump();
    CHECK(r.take() == kAck70, "no CONTROL value but 08 empties the pipe");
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
    dialsOut();
    realSocket();
}
