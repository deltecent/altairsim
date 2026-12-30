// The FujiNet S-100 board's 2SIO (src/boards/fujinet-serial.h).
//
// THE ORACLE IS reference/FujiNet S-100.md, section 5. There is no bus, no link and no waiting
// here. The test is the guest and FujiNet, and the time is a number that it passes in.

#include "boards/fujinet-serial.h"
#include "core/statefile.h"
#include "test.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

using namespace altair;

namespace {

using Bytes = std::vector<uint8_t>;

constexpr auto Modem   = FujiSerial::Modem;
constexpr auto Printer = FujiSerial::Printer;

// The ports, from the first one.
constexpr int kModemCtl = 0, kModemData = 1, kPrintCtl = 2, kPrintData = 3;

Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }

struct Rig {
    FujiSerial sio;
    uint64_t   t  = 1'000'000;
    uint64_t   hz = 2'000'000;

    void    out(int reg, uint8_t v) { sio.write(reg, v, {t, hz}); }
    uint8_t in(int reg) { return sio.read(reg); }
    void    put(int reg, const Bytes& b) {
        for (const uint8_t v : b) out(reg, v);
    }
    void put(int reg, size_t n, uint8_t v) {
        for (; n > 0; --n) out(reg, v);
    }
    void far(size_t n, uint8_t first = 0) {
        for (size_t i = 0; i < n; ++i) sio.receive(static_cast<uint8_t>(first + i));
    }
    void  us(uint64_t n) { t += n * hz / 1'000'000; }
    Bytes next(FujiSerial::Channel c) { return sio.next(c, {t, hz}); }
};

void statusBits() {
    SECTION("fujinet_serial: the status register");
    Rig r;
    CHECK(r.in(kModemCtl) == 0x02 && r.in(kPrintCtl) == 0x02,
          "after power-on: room to send, no byte, carrier and CTS are 0");
    r.sio.receive(0x41);
    CHECK(r.in(kModemCtl) == 0x03, "a byte from the modem");
    CHECK(r.in(kPrintCtl) == 0x02, "is not on the printer's channel");
    CHECK(r.in(kModemCtl) == 0x03, "a status read changes nothing");
    CHECK(r.sio.unread(Modem) == 1 && r.sio.unread(Printer) == 0, "one byte is unread");
    CHECK(r.in(kModemData) == 0x41, "the guest reads it");
    CHECK(r.in(kModemCtl) == 0x02, "and then there is none");
    CHECK(r.in(kModemData) == 0x41, "an empty channel gives its last byte again");
    CHECK(r.in(kPrintData) == 0x00, "and 00 when it never had one");

    r.far(3, 0xBF);
    CHECK(r.in(kModemData) == 0xBF && r.in(kModemData) == 0xC0 && r.in(kModemData) == 0xC1,
          "the bytes come in order");
    CHECK(r.sio.unread(Modem) == 0, "and all are read");
}

void control() {
    SECTION("fujinet_serial: the control register");
    Rig        r;
    const auto irq = [&r](int reg) { return (r.in(reg) & 0x80) != 0; };
    r.out(kModemCtl, 0x15);
    CHECK(r.in(kModemCtl) == 0x02, "8N1 with no enable bit: the flag is 0");
    r.out(kModemCtl, 0x35);
    CHECK(irq(kModemCtl), "transmit enabled (01) and room: the flag is 1");
    CHECK(!irq(kPrintCtl), "on its own channel only");
    r.out(kModemCtl, 0x55);
    CHECK(!irq(kModemCtl), "10 does not enable it");
    r.out(kModemCtl, 0x75);
    CHECK(!irq(kModemCtl), "nor does 11");
    r.out(kModemCtl, 0x95);
    CHECK(!irq(kModemCtl), "receive enabled and no byte");
    r.sio.receive(1);
    CHECK(r.in(kModemCtl) == 0x83, "receive enabled and a byte: the flag is 1");
    r.out(kModemCtl, 0x15);
    CHECK(r.in(kModemCtl) == 0x03, "not enabled, with the same byte");

    r.out(kPrintCtl, 0x35);
    r.put(kPrintData, 1280, 'x');
    CHECK(r.in(kPrintCtl) == 0x00, "transmit enabled and no room: the flag is 0");

    // A master reset, with bytes in both directions.
    r.out(kModemCtl, 0xB5);
    r.put(kModemData, text("AT"));
    r.out(kModemCtl, 0x03);
    CHECK(r.in(kModemCtl) == 0x03, "a master reset clears the enable bits and keeps the byte");
    r.out(kModemCtl, 0xB7);
    CHECK(r.in(kModemCtl) == 0x03, "it is bits 0 and 1 alone, and the other bits are not kept");
    r.us(5'000);
    CHECK(r.next(Modem) == text("AT"), "what was written still goes to the modem");
    CHECK(r.in(kModemData) == 1, "what came is still there");
}

void overrun() {
    SECTION("fujinet_serial: more from the modem than the guest reads");
    Rig r;
    r.far(1024);
    CHECK(r.sio.unread(Modem) == 1024 && r.in(kModemCtl) == 0x03, "1024 bytes wait, none is lost");
    CHECK(r.sio.takeLost() == 0, "and none is counted");
    r.sio.receive(0xEE);
    CHECK(r.sio.unread(Modem) == 1024 && r.in(kModemCtl) == 0x23, "one more is lost: overrun");
    r.sio.receive(0xEE);
    CHECK(r.sio.takeLost() == 2 && r.sio.takeLost() == 0, "the operator's count, once");
    CHECK(r.in(kModemCtl) == 0x23, "the guest still sees the overrun");
    CHECK(r.in(kModemData) == 0, "the oldest byte is not the lost one");
    CHECK(r.in(kModemCtl) == 0x03, "a data read clears the overrun");
    r.sio.receive(0x77);
    CHECK(r.in(kModemCtl) == 0x03, "and there is room for one again");
    bool same = true;
    for (int i = 1; i < 1024; ++i) same = same && r.in(kModemData) == static_cast<uint8_t>(i);
    CHECK(same && r.in(kModemData) == 0x77 && r.sio.unread(Modem) == 0, "all the others are there");

    r.out(kModemCtl, 0x95);
    r.far(1025);
    CHECK(r.in(kModemCtl) == 0xA3, "the overrun bit and the interrupt flag together");
    r.out(kModemCtl, 0x03);
    CHECK(r.in(kModemCtl) == 0x23, "a master reset does not clear the overrun");
}

void full() {
    SECTION("fujinet_serial: room to send");
    struct Case {
        FujiSerial::Channel c;
        int                 ctl, data;
        size_t              packet;
    };
    for (const Case k : {Case{Modem, kModemCtl, kModemData, 64}, Case{Printer, kPrintCtl, kPrintData, 256}}) {
        Rig          r;
        const size_t most = 1024 + k.packet;
        for (size_t i = 0; i + 1 < most; ++i) r.out(k.data, static_cast<uint8_t>(i * 7 | 0x80));
        CHECK(r.in(k.ctl) == 0x02, "one less than full: room");
        r.out(k.data, 0xFE);
        CHECK(r.in(k.ctl) == 0x00, "1024 and one packet: full");
        CHECK(r.sio.waiting(k.c) == most, "all of them wait");
        r.out(k.data, 0xDD);
        CHECK(r.sio.waiting(k.c) == most, "a byte written then is lost");
        CHECK(r.in(k.ctl) == 0x00 && r.sio.takeLost() == 0, "with no error, as on a 6850");

        size_t at = 0;
        bool   ok = true;
        while (r.sio.waiting(k.c) > 0 && ok) {
            const Bytes p = r.next(k.c);
            ok            = p.size() == k.packet;
            for (const uint8_t v : p) {
                ok = ok && v == (at + 1 == most ? 0xFE : static_cast<uint8_t>(at * 7 | 0x80));
                ++at;
            }
            ok = ok && r.in(k.ctl) == 0x02;
        }
        CHECK(ok && at == most, "full packets come out, in order, and each one makes room");
        CHECK(r.next(k.c).empty(), "and then there is nothing");
    }
}

void packets() {
    SECTION("fujinet_serial: where a modem packet ends");
    {
        Rig r;
        r.put(kModemData, 63, 'a');
        CHECK(r.next(Modem).empty(), "63 bytes are not a packet yet");
        r.out(kModemData, 'b');
        const Bytes p = r.next(Modem);
        CHECK(p.size() == 64 && p.back() == 'b', "64 are");
        r.put(kModemData, 65, 'c');
        CHECK(r.next(Modem).size() == 64 && r.next(Modem).empty(), "the 65th starts the next one");
        r.us(5'000);
        CHECK(r.next(Modem) == text("c"), "which ends after the pause");
    }
    {
        Rig r;
        r.put(kModemData, text("ATD\r\n"));
        CHECK(r.next(Modem).empty(), "a line feed does not end it");
        r.t += 9'999;
        CHECK(r.next(Modem).empty(), "one T-state less than 5 ms");
        r.t += 1;
        CHECK(r.next(Modem) == text("ATD\r\n"), "5 ms after the last byte it goes");
        CHECK(r.next(Modem).empty() && r.sio.waiting(Modem) == 0, "once");
    }
    {
        // The pause is from the LAST byte, and it is looked for when a byte is written.
        Rig r;
        for (const uint8_t v : text("ATH")) {
            r.t += 9'999;
            r.out(kModemData, v);
        }
        r.t += 10'000;
        r.put(kModemData, text("ATZ"));
        CHECK(r.next(Modem) == text("ATH"), "two commands with a pause between them");
        CHECK(r.next(Modem).empty(), "are not joined, though nobody looked in the pause");
        r.us(5'000);
        CHECK(r.next(Modem) == text("ATZ"), "and the second one follows");
    }
    {
        Rig         r;
        const Bytes special{0xC0, 0xDB, 0xDC, 0xDD, 0x00, 0xFF};
        r.put(kModemData, special);
        r.us(5'000);
        CHECK(r.next(Modem) == special, "every value goes as it is");
    }

    SECTION("fujinet_serial: where a printer packet ends");
    {
        Rig r;
        r.put(kPrintData, text("HELLO\r"));
        CHECK(r.next(Printer).empty(), "a carriage return does not end it");
        r.out(kPrintData, '\n');
        r.put(kPrintData, text("\nWORLD"));
        CHECK(r.next(Printer) == text("HELLO\r\n"), "a line feed does");
        CHECK(r.next(Printer) == text("\n"), "an empty line is a packet too");
        r.t += 99'999;
        CHECK(r.next(Printer).empty(), "one T-state less than 50 ms");
        r.t += 1;
        CHECK(r.next(Printer) == text("WORLD"), "50 ms after the last byte it goes");
    }
    {
        Rig r;
        r.put(kPrintData, 255, 'a');
        CHECK(r.next(Printer).empty(), "255 bytes are not a packet yet");
        r.out(kPrintData, '\n');
        CHECK(r.next(Printer).size() == 256, "256 are");
        r.us(50'000);
        CHECK(r.next(Printer).empty(), "with one end, not two");
        r.put(kPrintData, 257, 'b');
        CHECK(r.next(Printer).size() == 256 && r.next(Printer).empty(), "the 257th starts the next");
    }
    {
        Rig r;
        r.put(kPrintData, text("A"));
        r.us(50'000);
        r.put(kPrintData, text("B"));
        CHECK(r.next(Printer) == text("A") && r.next(Printer).empty(), "a pause between two bytes");
    }

    SECTION("fujinet_serial: the pause is emulated time");
    {
        Rig r;
        r.hz = 4'000'000;
        r.put(kModemData, text("AT"));
        r.t += 19'999;
        CHECK(r.next(Modem).empty(), "at 4 MHz, 5 ms is 20000 T-states");
        r.t += 1;
        CHECK(r.next(Modem) == text("AT"), "and no more");
        r.put(kModemData, text("AT"));
        r.t += 10'000;
        CHECK(r.next(Modem).empty(), "not yet at 4 MHz");
        r.hz = 2'000'000;
        CHECK(r.next(Modem) == text("AT"), "the rate changed in the middle: the new one counts");
    }

    SECTION("fujinet_serial: the two channels");
    {
        Rig r;
        for (int i = 0; i < 3; ++i) {
            r.out(kModemData, static_cast<uint8_t>('0' + i));
            r.out(kPrintData, static_cast<uint8_t>('a' + i));
        }
        CHECK(r.sio.waiting(Modem) == 3 && r.sio.waiting(Printer) == 3, "three bytes each");
        r.us(5'000);
        CHECK(r.next(Printer).empty(), "the printer waits longer");
        CHECK(r.next(Modem) == text("012"), "the modem's bytes");
        r.us(45'000);
        CHECK(r.next(Printer) == text("abc"), "the printer's bytes");
        r.put(kPrintData, 1280, 'x');
        CHECK(r.in(kPrintCtl) == 0x00 && r.in(kModemCtl) == 0x02, "one is full and the other is not");
    }

    SECTION("fujinet_serial: the machine is going away");
    {
        Rig r;
        r.sio.finish();
        CHECK(r.next(Modem).empty() && r.next(Printer).empty(), "nothing was written: no packet");
        r.put(kModemData, text("ATH"));
        r.put(kPrintData, text("ONE\nTWO"));
        r.sio.finish();
        CHECK(r.next(Modem) == text("ATH"), "the modem's packet ends at once");
        CHECK(r.next(Printer) == text("ONE\n") && r.next(Printer) == text("TWO"),
              "and the last line with no line feed");
        CHECK(r.next(Printer).empty(), "and that is all");
    }
}

Bytes saved(const FujiSerial& s) {
    StateWriter w;
    s.serialize(w);
    return w.data();
}

void snapshots() {
    SECTION("fujinet_serial: a snapshot");
    Rig r;
    r.out(kModemCtl, 0x95);
    r.out(kPrintCtl, 0x35);
    r.sio.receive(0x5A);
    r.in(kModemData);  // the last byte
    r.far(1025, 3);    // full, with an overrun
    r.put(kModemData, 70, 'm');
    r.put(kPrintData, text("LINE 1\nLINE 2\nLINE"));
    const Bytes a = saved(r.sio);
    {
        Rig q;
        q.put(kModemData, text("old"));
        q.put(kPrintData, text("old\nold"));
        q.far(1030);
        StateReader rd(a);
        q.sio.deserialize(rd);
        CHECK(rd.ok() && rd.remaining() == 0 && saved(q.sio) == a, "the state comes back the same");
        CHECK(q.sio.takeLost() == 0, "what was lost before is not this machine's");
        CHECK(q.in(kModemCtl) == 0xA3 && q.in(kPrintCtl) == 0x82, "both status registers");
        bool same = true;
        for (int i = 0; i < 1024; ++i) same = same && q.in(kModemData) == static_cast<uint8_t>(3 + i);
        CHECK(same && q.sio.unread(Modem) == 0, "every byte from the modem");
        CHECK(q.next(Modem) == Bytes(64, 'm') && q.next(Modem).empty(), "the complete modem packet");
        CHECK(q.next(Printer) == text("LINE 1\n") && q.next(Printer) == text("LINE 2\n") &&
                  q.next(Printer).empty(),
              "the complete lines");
        q.t += 9'999;
        CHECK(q.next(Modem).empty(), "the pause goes on from where it was");
        q.t += 1;
        CHECK(q.next(Modem) == Bytes(6, 'm'), "to its end");
        q.put(kPrintData, text(" 3\n"));
        CHECK(q.next(Printer) == text("LINE 3\n"), "and a line can be completed");
    }
    {
        Rig q, e;
        e.sio.receive(0x5A);
        e.in(kModemData);
        const Bytes b = saved(e.sio);
        StateReader rd(b);
        q.sio.deserialize(rd);
        CHECK(q.in(kModemData) == 0x5A, "an empty channel still gives its last byte");
    }

    SECTION("fujinet_serial: a snapshot that is not right");
    {
        // Cut short anywhere: the bytes and the packets must still agree.
        size_t wrong = 0;
        for (size_t n = 0; n < a.size(); n += n < 1000 ? 97 : 1) {
            Bytes b(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(n));
            Rig   q;
            StateReader rd(b);
            q.sio.deserialize(rd);
            if (rd.ok()) ++wrong;
            q.sio.finish();
            for (const auto c : {Modem, Printer}) {
                for (int i = 0; i < 20; ++i) q.next(c);
                if (q.sio.waiting(c) != 0) ++wrong;
            }
        }
        CHECK(wrong == 0, "a short one is seen, and leaves no byte that never goes");

        // Lengths that agree with the bytes, and are more than the board has. Only the modem's
        // channel has something, and the printer's is empty.
        const auto restored = [](const std::vector<uint16_t>& complete, uint16_t open) {
            StateWriter w;
            for (const bool modem : {true, false}) {
                w.u8(0);
                w.u8(0);
                w.boolean(false);
                w.u16(0);
                w.u16(static_cast<uint16_t>(modem ? complete.size() : 0));
                size_t bytes = modem ? open : 0;
                if (modem)
                    for (const uint16_t n : complete) w.u16(n), bytes += n;
                w.u16(modem ? open : uint16_t{0});
                for (; bytes > 0; --bytes) w.u8('z');
                w.u64(0);
            }
            const Bytes b = w.data();
            Rig         q;
            StateReader rd(b);
            q.sio.deserialize(rd);
            return q.sio.waiting(Modem);
        };
        CHECK(restored({64, 3}, 63) == 130, "the longest packets are taken");
        CHECK(restored({64, 65}, 0) == 0, "a complete packet of 65 bytes is not");
        CHECK(restored({64}, 64) == 0, "nor is a full one that is not complete");
        CHECK(restored(std::vector<uint16_t>(17, 64), 0) == 1088, "a full queue is taken");
        CHECK(restored(std::vector<uint16_t>(17, 64), 1) == 0, "one byte more is not");

        // Any byte changed. The 1024 bytes of the modem are only data.
        size_t tried = 0, sane = 0;
        for (size_t at = 0; at < a.size(); at = at == 8 ? 1029 : at + 1) {
            for (const uint8_t v : {0x00, 0x01, 0x40, 0xFF}) {
                Bytes b = a;
                b[at]   = v;
                Rig         q;
                StateReader rd(b);
                q.sio.deserialize(rd);
                bool ok = q.sio.unread(Modem) <= 1024 && q.sio.unread(Printer) <= 1024 &&
                          q.sio.waiting(Modem) <= 1088 && q.sio.waiting(Printer) <= 1280;
                q.sio.finish();
                for (const auto c : {Modem, Printer}) {
                    const size_t most = c == Modem ? 64 : 256;
                    while (ok && q.sio.waiting(c) > 0) {
                        const size_t n = q.next(c).size();
                        ok             = n > 0 && n <= most;
                    }
                }
                ++tried;
                if (ok) ++sane;
            }
        }
        CHECK(tried > 400 && sane == tried, "a wrong byte makes no packet that is empty or too long");
    }
}

}  // namespace

void test_fujinet_serial() {
    statusBits();
    control();
    overrun();
    full();
    packets();
    snapshots();
}
