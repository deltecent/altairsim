// The FujiNet S-100 board's link to FujiNet (src/boards/fujinet-link.h).
//
// THE ORACLE IS reference/FujiNet S-100.md, section 3: the frame, its three test vectors, and the
// link rules. There is no socket and no waiting here. The test is the far end, and the time is a
// number that it passes in.

#include "boards/fujinet-link.h"
#include "test.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

using namespace altair;

namespace {

using Bytes = std::vector<uint8_t>;
using Turn  = FujiLink::Turn;

constexpr uint64_t kMs = FujiLink::kMs;

// The test vectors of the reference file.
const Bytes kGetConfig{0xC0, 0x70, 0xC4, 0x06, 0x00, 0x3B, 0x00, 0xC0};
const Bytes kAck70{0xC0, 0x70, 0x06, 0x06, 0x00, 0x7C, 0x00, 0xC0};
const Bytes kNak70{0xC0, 0x70, 0x15, 0x06, 0x00, 0x8B, 0x00, 0xC0};

// A decode of a whole frame, as decode() wants only what is between the ENDs.
std::optional<fujibus::Packet> decodeFrame(const Bytes& f) {
    return fujibus::decode(std::span<const uint8_t>(f).subspan(1, f.size() - 2));
}

// A link, and everything that came out of it.
struct Rig {
    FujiLink link;
    Bytes    modem;
    uint64_t now = 1'000 * kMs;

    Rig() {
        link.onModem = [this](uint8_t b) {
            Bytes all(modem.size() + 1, b);  // full size at once: GCC 15 warns when a vector grows
            std::copy(modem.begin(), modem.end(), all.begin());
            modem = std::move(all);
        };
        link.setConnected(true);
    }
    void guest(const Bytes& b) {
        for (const uint8_t x : b) link.guestByte(x);
    }
    void far(const Bytes& b) { link.receive(b, now); }
    void after(uint64_t ms) {
        now += ms * kMs;
        link.poll(now);
    }
    // What the link sends now.
    Bytes sent() {
        link.poll(now);
        Bytes        b(8192);
        const size_t n = link.output(b);
        link.sent(n);
        b.resize(n);
        return b;
    }
    Bytes reply() {
        Bytes b(8192);
        b.resize(link.guestReply(b));
        return b;
    }
};

void codec() {
    SECTION("fujinet_link: the frame");
    CHECK(fujibus::encode(0x70, 0xC4) == kGetConfig, "the request vector is built byte for byte");
    CHECK(fujibus::encode(0x70, fujibus::kAck) == kAck70, "the ACK vector");
    CHECK(fujibus::encode(0x70, fujibus::kNak) == kNak70, "the NAK vector");

    const auto p = decodeFrame(kGetConfig);
    CHECK(p && p->device == 0x70 && p->command == 0xC4 && p->payload.empty(),
          "the request vector decodes");

    // Both special bytes, in the payload.
    const Bytes data{0x01, 0xC0, 0xDB, 0xDC, 0xDD, 0xFF};
    const Bytes f = fujibus::encode(0x31, 0x06, 0, data);
    CHECK(std::count(f.begin(), f.end(), uint8_t{0xC0}) == 2, "a C0h in the data is escaped");
    const auto q = decodeFrame(f);
    CHECK(q && q->payload == data, "and the data comes back the same");

    // Descriptors: 4 values of 8 bits, then one of 32 bits, then two of 16 bits. 12 bytes in all.
    Bytes body(2 + 12 + 3, 0x11);
    body[0]                              = 0x87;
    body[1]                              = 0x06;
    body[14] = 0xA1; body[15] = 0xA2; body[16] = 0xA3;
    const auto d = decodeFrame(fujibus::encode(0x31, 0x57, 0x84, body));
    CHECK(d && d->payload == (Bytes{0xA1, 0xA2, 0xA3}), "the payload starts after the parameters");
    CHECK(!decodeFrame(fujibus::encode(0x31, 0x57, 0x07, Bytes{1, 2, 3})),
          "a 32-bit value with 3 bytes is refused");
    CHECK(!decodeFrame(fujibus::encode(0x31, 0x57, 0x80)), "a missing descriptor is refused");
    CHECK(!!decodeFrame(fujibus::encode(0x31, 0x57, 0x80, [] { Bytes b(15, 0x80); b[14] = 0; return b; }())),
          "16 descriptors are taken");
    CHECK(!decodeFrame(fujibus::encode(0x31, 0x57, 0x80, [] { Bytes b(16, 0x80); b[15] = 0; return b; }())),
          "17 are not");

    Bytes bad = kGetConfig;
    bad[5] ^= 0x01;
    CHECK(!decodeFrame(bad), "a wrong checksum is refused");
    // Length 7 in a packet of 6 bytes, with the checksum made right for it.
    CHECK(!decodeFrame({0xC0, 0x70, 0xC4, 0x07, 0x00, 0x3C, 0x00, 0xC0}), "a wrong length is refused");
    CHECK(!decodeFrame({0xC0, 0x70, 0xC4, 0x05, 0x00, 0x3A, 0xC0}), "5 bytes are not a packet");
    CHECK(!!decodeFrame({0xC0, 0x70, 0xC4, 0xDB, 0x41, 0x06, 0x00, 0x3B, 0x00, 0xC0}),
          "an escape with another second byte is dropped, both bytes");
}

void guestSide() {
    SECTION("fujinet_link: a guest request and its reply");
    {
        Rig r;
        r.guest({0x00, 0x55});  // noise
        r.guest(Bytes(kGetConfig.begin(), kGetConfig.end() - 1));
        CHECK(r.sent().empty(), "nothing goes out before the frame is complete");
        r.guest({0xC0});
        CHECK(!r.link.guestReady(), "a complete frame waits to be sent");
        CHECK(!r.link.guestByte(0xC0), "and a byte given now is not taken");
        CHECK(r.sent() == kGetConfig, "then the frame goes out whole, without the noise");
        CHECK(r.link.busy() && r.link.guestReady(), "the link waits for the reply");

        r.guest(kGetConfig);
        CHECK(r.sent().empty(), "a second request waits for the first reply");
        for (const uint8_t b : kAck70) r.far({b});  // one byte in each read
        CHECK(!r.link.busy(), "the reply can come one byte at a time");
        CHECK(r.sent().empty(), "the second request waits until the guest has the reply");

        Bytes half(3);
        CHECK(r.link.guestReply(half) == 3, "the reply can be taken in parts");
        CHECK(r.sent().empty(), "and it still waits");
        Bytes rest = r.reply();
        CHECK(half == Bytes(kAck70.begin(), kAck70.begin() + 3) &&
                  rest == Bytes(kAck70.begin() + 3, kAck70.end()),
              "the guest gets the reply as FujiNet framed it");
        CHECK(r.sent() == kGetConfig, "now the second request goes out");
        r.far(kNak70);
        CHECK(r.reply() == kNak70, "a NAK reaches the guest too");
        CHECK(r.modem.empty(), "no frame byte became modem data");
    }
    {
        Rig   r;
        Bytes bad = kGetConfig;
        bad[5] ^= 0x01;
        r.guest(bad);
        CHECK(r.sent().empty() && !r.link.busy(), "a guest frame with a wrong checksum is dropped");
        r.guest({0xC0});
        r.guest(kGetConfig);
        CHECK(r.sent() == kGetConfig, "two C0h in a row count as one");
    }
    {
        // 6 + 2296 bytes and two ENDs: 2304, the limit. Then one more.
        Rig         r;
        const Bytes most = fujibus::encode(0x70, 0x01, 0, Bytes(2296, 0x22));
        CHECK(most.size() == fujibus::kFrameMax, "the longest frame is 2304 bytes");
        r.guest(most);
        CHECK(r.sent() == most, "and it is sent");
        r.far(kAck70);
        r.reply();
        r.guest(fujibus::encode(0x70, 0x01, 0, Bytes(2297, 0x22)));
        CHECK(r.sent().empty(), "a longer one is dropped");
    }
    {
        Rig         r;
        const Bytes tx = fujibus::encode(fujibus::kDevSerial, 0x57, 0, Bytes{'A', 'T'});
        r.guest(tx);
        CHECK(r.sent() == tx && !r.link.busy(), "a request to the modem does not wait for a reply");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.link.poll(r.now);
        Bytes part(3);
        CHECK(r.link.output(part) == 3, "the output can be taken in parts");
        r.link.sent(2);
        CHECK(r.sent() == Bytes(kGetConfig.begin() + 2, kGetConfig.end()),
              "and what the socket did not take is offered again");
    }
}

void timeouts() {
    SECTION("fujinet_link: a timeout, and the late reply");
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.guest(kGetConfig);
        r.after(29'999);
        CHECK(r.sent().empty(), "30 s for a guest request");
        r.after(1);
        CHECK(r.sent().empty() && r.link.busy(), "then the link waits for the late reply");
        r.after(1'000);
        r.far(kAck70);
        CHECK(r.reply().empty(), "the late reply does not reach the guest");
        CHECK(r.sent() == kGetConfig, "and the next request goes out at once");
        r.far(kNak70);
        CHECK(r.reply() == kNak70, "which gets its own reply");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.guest(kGetConfig);
        r.after(30'000);
        r.after(1'999);
        CHECK(r.sent().empty(), "2 s for the late reply");
        r.after(1);
        CHECK(r.sent() == kGetConfig, "and then the link stops waiting for it");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.far(fujibus::encode(0x71, fujibus::kAck));
        CHECK(r.link.busy() && r.reply().empty(), "a reply from another device is dropped");
        r.far(kAck70);
        CHECK(r.reply() == kAck70, "and the right one is still taken");
        r.far(kAck70);
        CHECK(r.reply().empty() && r.modem.empty(), "a reply that nobody waits for is dropped");
    }

    SECTION("fujinet_link: FLUSH");
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.link.guestFlush();
        r.guest(kGetConfig);
        CHECK(r.sent().empty(), "after FLUSH, the link still waits for the first reply");
        r.far(kAck70);
        CHECK(r.reply().empty(), "which is dropped");
        CHECK(r.sent() == kGetConfig, "then the next request goes out");
        r.far(kNak70);
        CHECK(r.reply() == kNak70, "and FLUSH does not reach its reply");
    }
    {
        Rig r;
        r.guest(Bytes(kGetConfig.begin(), kGetConfig.begin() + 4));
        r.link.guestFlush();
        r.guest(kGetConfig);
        CHECK(r.sent() == kGetConfig, "FLUSH drops a partly written frame");
        r.far(kAck70);
        r.link.guestFlush();
        CHECK(r.reply().empty(), "and an unread reply");
        r.guest(kGetConfig);
        r.link.guestFlush();
        CHECK(r.sent().empty(), "and a complete frame that was not sent");
    }
}

void modemBytes() {
    SECTION("fujinet_link: modem data between frames");
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.far({'H', 'I'});
        r.far(kAck70);
        r.far({'!'});
        CHECK(r.modem == (Bytes{'H', 'I', '!'}), "bytes around a reply are modem data");
        CHECK(r.reply() == kAck70, "and the reply is not changed");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.far({0xC0, 'x', 'y'});
        r.far(kAck70);
        CHECK(r.modem == (Bytes{0xC0, 'x', 'y'}), "a C0h that starts no frame is modem data");
        CHECK(r.reply() == kAck70, "and the next C0h starts the reply");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.far({0xC0});
        r.far(kAck70);
        CHECK(r.modem == Bytes{0xC0} && r.reply() == kAck70, "of two C0h, the first is modem data");
    }
    {
        Rig r;
        r.far({0xC0, 'z'});
        r.after(49);
        CHECK(r.modem.empty(), "with nothing outstanding, a lone C0h is held");
        r.after(1);
        CHECK(r.modem == (Bytes{0xC0, 'z'}), "for 50 ms");
        r.far({'q'});
        CHECK(r.modem == (Bytes{0xC0, 'z', 'q'}), "and the link is out of the frame");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.far(Bytes(kAck70.begin(), kAck70.begin() + 4));
        r.after(5'000);
        r.far(Bytes(kAck70.begin() + 4, kAck70.end()));
        CHECK(r.reply() == kAck70 && r.modem.empty(), "a reply that is due can stop for longer");
    }
    {
        Rig   r;
        Bytes big(2306, 'm');
        big[0] = 0xC0;
        r.far(big);
        CHECK(r.modem == big, "2305 bytes after a C0h are too long for a frame");
    }
}

void farRequests() {
    SECTION("fujinet_link: a request from FujiNet to the board");
    Rig r;
    r.guest(kGetConfig);
    r.sent();
    r.far(fujibus::encode(fujibus::kDevBoard, 0x01));
    CHECK(r.sent() == fujibus::encode(fujibus::kDevBoard, fujibus::kNak), "is answered with a NAK");
    r.far(kAck70);
    CHECK(r.reply() == kAck70, "and the guest's request goes on");
}

void connection() {
    SECTION("fujinet_link: the connection");
    {
        Rig r;
        r.link.setConnected(false);
        r.guest(kGetConfig);
        CHECK(r.sent().empty() && r.link.guestReady(), "with no connection, the frame is dropped");
        r.link.setConnected(true);
        CHECK(r.sent().empty(), "and it does not go out later");
    }
    {
        Rig r;
        r.guest(kGetConfig);
        r.sent();
        r.far({0xC0, 0x70});
        r.link.setConnected(false);
        r.link.setConnected(true);
        CHECK(!r.link.busy(), "a lost connection drops the request in progress");
        r.guest(kGetConfig);
        CHECK(r.sent() == kGetConfig, "the next request does not wait for the old one");
        r.far(kAck70);
        CHECK(r.reply() == kAck70 && r.modem.empty(), "and half of an old frame is gone");
    }
}

void boardSide() {
    SECTION("fujinet_link: the board's own request");
    Rig   r;
    int   calls = 0;
    bool  timedOut = false;
    Bytes got;
    const auto done = [&](const fujibus::Packet* p) {
        ++calls;
        timedOut = p == nullptr;
        if (p) got = p->payload;
    };
    const Bytes block{0x05, 0x00, 0x00, 0x00};
    const Bytes read = fujibus::encode(0x31, 0x52, 0x07, block);

    r.guest(kGetConfig);
    CHECK(r.link.boardRequest(0x31, 0x52, 0x07, block, done), "is taken");
    CHECK(!r.link.boardRequest(0x31, 0x52, 0x07, block, done), "one at a time");
    CHECK(r.sent() == read, "it goes before the guest's");
    r.far(fujibus::encode(0x31, fujibus::kAck, 0, Bytes{0xAA, 0xBB}));
    CHECK(calls == 1 && got == (Bytes{0xAA, 0xBB}), "its reply goes to the board");
    CHECK(r.reply().empty(), "and not to the guest");
    CHECK(r.sent() == kGetConfig, "then the guest's request goes out");
    r.far(kAck70);
    r.reply();

    r.link.boardRequest(0x31, 0x52, 0x07, block, done);
    r.sent();
    r.after(1'999);
    CHECK(calls == 1, "2 s for the board's own request");
    r.after(1);
    CHECK(calls == 2 && timedOut, "then it fails");
    r.far(fujibus::encode(0x31, fujibus::kAck));
    CHECK(calls == 2 && !r.link.busy(), "and its late reply is dropped");

    r.link.boardRequest(0x31, 0x52, 0x07, block, done);
    r.sent();
    r.link.guestFlush();
    r.far(fujibus::encode(0x31, fujibus::kAck));
    CHECK(calls == 3 && !timedOut, "a guest FLUSH does not touch it");

    r.link.boardRequest(0x31, 0x52, 0x07, block, done);
    r.link.setConnected(false);
    CHECK(calls == 4 && timedOut, "a lost connection fails it");
    CHECK(!r.link.boardRequest(0x31, 0x52, 0x07, block, done), "with no connection it is refused");
}

// The disks use the link from onFree, one request each time that they are asked.
void turns() {
    SECTION("fujinet_link: the guest and the disks take turns");
    Rig         r;
    int         reads = 0, checks = 0, asked = 0;
    const Bytes read  = fujibus::encode(0x31, 0x52);
    const Bytes check = fujibus::encode(0x31, 0x4E);
    r.link.onFree = [&](Turn turn) {
        if (turn == Turn::Serial) return;
        ++asked;
        const bool idle = turn == Turn::Check;
        int&       n    = idle ? checks : reads;
        if (n == 0) return;
        --n;
        r.link.boardRequest(0x31, idle ? 0x4E : 0x52, 0, {}, [](const fujibus::Packet*) {});
    };
    const auto diskReply = [&] { r.far(fujibus::encode(0x31, fujibus::kAck)); };

    reads = 3;
    r.guest(kGetConfig);
    CHECK(r.sent() == kGetConfig, "the guest goes first when it did not have the last turn");
    CHECK(asked == 0, "and the disks are not asked");
    r.far(kAck70);
    r.reply();
    r.guest(kGetConfig);
    CHECK(r.sent() == read, "then a disk");
    r.guest(kGetConfig);
    CHECK(r.sent().empty(), "one request at a time");
    diskReply();
    CHECK(r.sent() == kGetConfig, "then the guest");
    r.far(kAck70);
    CHECK(r.sent() == read, "a disk goes while the guest has not read its reply");
    diskReply();
    CHECK(r.sent() == read, "and again, when the guest has nothing to send");
    diskReply();
    r.reply();

    checks = 1;
    r.guest(kGetConfig);
    CHECK(r.sent() == kGetConfig && checks == 1, "a mount check waits for the guest");
    r.far(kAck70);
    r.reply();
    r.guest(kGetConfig);
    CHECK(r.sent() == kGetConfig && checks == 1, "also when the guest had the last turn");
    r.far(kAck70);
    CHECK(r.sent() == check, "and goes when nobody else has work");
    diskReply();
    r.reply();

    // The guest had the last turn, and then nobody had work: the turns start again.
    r.guest(kGetConfig);
    r.sent();
    r.far(kAck70);
    r.reply();
    r.link.poll(r.now);
    reads = 1;
    r.guest(kGetConfig);
    CHECK(r.sent() == kGetConfig, "after a pause the guest goes first again");
    r.far(kAck70);
    CHECK(r.sent() == read, "and then the disk");
    diskReply();
    r.reply();

    r.link.setConnected(false);
    asked = 0;
    r.link.poll(r.now);
    CHECK(asked == 0, "with no connection the disks are not asked");
}

// The printer sends a request and waits for its reply. The modem sends packets and gets no reply.
void serialTurn() {
    SECTION("fujinet_link: the printer and the modem");
    const Bytes text{'H', 'I', 0xC0, 0xDB, '\n'};
    const Bytes modem   = fujibus::encode(0x50, 0x57, 0, text);
    const Bytes printer = fujibus::encode(0x40, 0x57, 0, text);
    const Bytes read    = fujibus::encode(0x31, 0x52);
    const Bytes check   = fujibus::encode(0x31, 0x4E);
    {
        Rig               r;
        int               reads = 0, checks = 0, prints = 0, sends = 0;
        std::vector<Turn> asked;
        const auto        none = [](const fujibus::Packet*) {};
        r.link.onFree          = [&](Turn turn) {
            std::vector<Turn> all(asked.size() + 1, turn);
            std::copy(asked.begin(), asked.end(), all.begin());
            asked = std::move(all);
            if (turn == Turn::Disk && reads > 0) {
                --reads;
                r.link.boardRequest(0x31, 0x52, 0, {}, none);
            }
            if (turn == Turn::Serial) {
                for (; sends > 0; --sends) r.link.boardSend(0x50, 0x57, text);
                if (prints > 0) {
                    --prints;
                    r.link.boardRequest(0x40, 0x57, 0, text, none);
                }
            }
            if (turn == Turn::Check && checks > 0) {
                --checks;
                r.link.boardRequest(0x31, 0x4E, 0, {}, none);
            }
        };
        const auto ack = [&](uint8_t device) { r.far(fujibus::encode(device, fujibus::kAck)); };

        r.link.poll(r.now);
        CHECK(asked == (std::vector<Turn>{Turn::Disk, Turn::Serial, Turn::Check}),
              "the order: a sector, the 2SIO, a mount check");

        reads = checks = prints = 1;
        r.guest(kGetConfig);
        CHECK(r.sent() == kGetConfig, "all have work, and the guest goes first");
        r.far(kAck70);
        r.reply();
        r.guest(kGetConfig);
        CHECK(r.sent() == read, "then the disk");
        ack(0x31);
        CHECK(r.sent() == kGetConfig, "then the guest again, before the printer");
        r.far(kAck70);
        r.reply();
        CHECK(r.sent() == printer, "then the printer, with its special bytes escaped");
        CHECK(r.link.busy() && r.sent().empty(), "which waits for its reply");
        ack(0x40);
        CHECK(r.sent() == check, "and last the mount check");
        ack(0x31);

        sends  = 2;
        checks = 1;
        Bytes three(2 * modem.size() + check.size());
        std::copy(check.begin(), check.end(),
                  std::copy(modem.begin(), modem.end(),
                            std::copy(modem.begin(), modem.end(), three.begin())));
        CHECK(r.sent() == three, "two modem packets go in one turn, and the next one follows at once");
        ack(0x31);
        CHECK(!r.link.busy(), "nobody waits for the modem");

        // The modem does not count as a turn: the guest goes first after it.
        sends = 1;
        CHECK(r.sent() == modem, "a modem packet alone");
        reads = 1;
        r.guest(kGetConfig);
        CHECK(r.sent() == kGetConfig, "and then the guest, before the disk");
    }
    {
        Rig r;
        CHECK(r.link.boardSend(0x50, 0x57, text), "a free link takes a modem packet");
        CHECK(!r.link.busy(), "and is still free");
        CHECK(r.sent() == modem, "it goes out");
        r.guest(kGetConfig);
        r.sent();
        CHECK(!r.link.boardSend(0x50, 0x57, text), "a link that waits for a reply refuses it");
        CHECK(r.sent().empty(), "and nothing goes out");
        r.after(30'000);
        CHECK(!r.link.boardSend(0x50, 0x57, text), "also while the late reply can come");
        r.after(2'000);
        CHECK(r.link.boardSend(0x50, 0x57, text), "then it is taken again");
        r.link.setConnected(false);
        CHECK(!r.link.boardSend(0x50, 0x57, text), "with no connection it is refused");
        r.link.setConnected(true);
        CHECK(r.sent().empty(), "and it does not go out later");
    }
}

void mounts() {
    SECTION("fujinet_link: a command that can change a mount");
    int       held  = 0;
    const int kMask = 0x100;
    for (int c = 0; c < kMask; ++c) {
        Rig  r;
        bool clean      = false;
        r.link.mayMount = [&] { return clean; };
        const Bytes f   = fujibus::encode(0x70, static_cast<uint8_t>(c));
        r.guest(f);
        if (!r.sent().empty()) continue;
        ++held;
        CHECK(fujibus::changesMount(static_cast<uint8_t>(c)), "only a mount command waits");
        clean = true;
        CHECK(r.sent() == f, "and goes when every sector is written");
    }
    CHECK(held == 10, "ten commands wait");
    for (const int c : {0xF8, 0xE9, 0xD7, 0xE7, 0xD8, 0xF1, 0xE2, 0xE6, 0xD6, 0xD9})
        CHECK(fujibus::changesMount(static_cast<uint8_t>(c)), "each of the ten");

    Rig  r;
    bool clean = true;
    int  told  = 0;
    r.link.mayMount = [&] { return clean; };
    r.link.onMount  = [&] { ++told; };
    const Bytes mount = fujibus::encode(0x70, 0xF8);
    const Bytes other = fujibus::encode(0x71, 0xF8);

    clean = false;
    r.guest(other);
    CHECK(r.sent() == other, "the same number to another device does not wait");
    r.far(fujibus::encode(0x71, fujibus::kAck));
    CHECK(told == 0, "and changes no mount");
    r.reply();

    // The written sectors go out while the command waits, in every turn.
    int writes    = 2;
    r.link.onFree = [&](Turn turn) {
        if (turn != Turn::Disk || writes == 0) return;
        r.link.boardRequest(0x31, 0x57, 0, {}, [&](const fujibus::Packet*) {
            if (--writes == 0) clean = true;
        });
    };
    r.guest(mount);
    CHECK(r.sent() == fujibus::encode(0x31, 0x57), "the first sector");
    r.far(fujibus::encode(0x31, fujibus::kAck));
    CHECK(r.sent() == fujibus::encode(0x31, 0x57), "the second sector");
    r.far(fujibus::encode(0x31, fujibus::kAck));
    CHECK(r.sent() == mount, "then the mount");
    CHECK(told == 0, "nothing has changed before the reply");
    r.far(kAck70);
    CHECK(told == 1, "the reply tells the disks");
    CHECK(r.reply() == kAck70, "and goes to the guest");

    r.guest(mount);
    r.sent();
    r.far(fujibus::encode(0x70, fujibus::kNak));
    CHECK(told == 2, "a NAK does too");
    r.reply();

    r.guest(mount);
    r.sent();
    r.link.guestFlush();
    r.far(kAck70);
    CHECK(told == 3 && r.reply().empty(), "and a reply that a FLUSH drops");

    r.guest(kGetConfig);
    r.sent();
    r.far(kAck70);
    CHECK(told == 3, "another command to the same device does not");
    r.reply();

    clean = false;
    r.guest(mount);
    CHECK(r.sent().empty() && !r.link.guestReady(), "it waits");
    r.link.setConnected(false);
    r.link.poll(r.now);
    CHECK(r.link.guestReady(), "and a lost connection drops it");
}

}  // namespace

void test_fujinet_link() {
    codec();
    guestSide();
    timeouts();
    modemBytes();
    farRequests();
    connection();
    boardSide();
    turns();
    serialTurn();
    mounts();
}
