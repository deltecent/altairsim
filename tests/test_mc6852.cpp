// The Motorola MC6852 SSDA (reference/Motorola 6852.md).
//
// The chip alone, with no board. The test is the board: it makes the character times and holds
// the pins.

#include "chips/mc6852.h"
#include "core/statefile.h"
#include "test.h"

#include <cstdint>

using namespace altair;

namespace {

// ---- status ----
constexpr uint8_t kIRQ  = 0x80;
constexpr uint8_t kPE   = 0x40;
constexpr uint8_t kOvrn = 0x20;
constexpr uint8_t kTUF  = 0x10;
constexpr uint8_t kCTS  = 0x08;
constexpr uint8_t kDCD  = 0x04;
constexpr uint8_t kTDRA = 0x02;
constexpr uint8_t kRDA  = 0x01;

// ---- control 2 ----
constexpr uint8_t k8N      = 0x18;
constexpr uint8_t kOneByte = 0x04;
constexpr uint8_t kTxSync  = 0x40;
constexpr uint8_t kEIE     = 0x80;

// ---- control 3 ----
constexpr uint8_t kOneSync  = 0x02;
constexpr uint8_t kExternal = 0x01;

constexpr uint8_t kSync = 0xE6;
constexpr uint8_t kData = 0xC0;  // control 1: the transmit FIFO is selected, nothing is in reset

uint8_t status(Mc6852& c) { return c.read(false); }
uint8_t data(Mc6852& c) { return c.read(true); }
void    ctl1(Mc6852& c, uint8_t v) { c.write(false, v); }
void    put(Mc6852& c, uint8_t v) { c.write(true, v); }

// Program the three registers with both sections in reset, then write control 1 = `run`.
void setup(Mc6852& c, uint8_t c2, uint8_t c3, uint8_t run = kData) {
    ctl1(c, 0x03);
    put(c, c2);
    ctl1(c, 0x43);
    put(c, c3);
    ctl1(c, 0x83);
    put(c, kSync);
    ctl1(c, run);
}

// The writes that DISK75 makes: its setup, then the reset it does before each sector.
void disk75Setup(Mc6852& c) {
    ctl1(c, 0x0B);
    put(c, 0x18);
    ctl1(c, 0x40);
    put(c, 0x0C);
    ctl1(c, 0x80);
    put(c, kSync);
    ctl1(c, 0xC0);
}
void disk75Reset(Mc6852& c) {
    ctl1(c, 0xCB);
    ctl1(c, 0xC0);
}

} // namespace

void test_mc6852() {
    SECTION("mc6852: RESET* holds both sections until software releases them");
    {
        Mc6852 c;
        CHECK(status(c) == 0, "no status bit is set, and TDRA is 0");
        CHECK(c.smDtr(), "SM/DTR* is high");
        c.receive(kSync);
        c.receive(kSync);
        c.receive(0x11);
        c.receive(0x22);
        CHECK(!c.synced() && c.rxCount() == 0, "the receiver does nothing");

        setup(c, k8N | kOneByte | kEIE | 0x02, kOneSync | kExternal);
        CHECK(status(c) == kTDRA, "running, with an empty transmit FIFO");
        CHECK(!c.smDtr(), "PC2 = 1 makes SM/DTR* low");
        c.receive(0x33);
        put(c, 0x44);
        c.reset();
        CHECK(status(c) == 0, "a second RESET* stops both again");
        CHECK(c.rxCount() == 0 && c.txCount() == 0, "and clears both FIFOs");
        CHECK(c.smDtr(), "PC1 and PC2 are 0");
        ctl1(c, kData);
        c.receive(0x33);
        CHECK(c.rxCount() == 0, "internal sync is selected, so a character needs a sync code");
        c.setCts(true);
        CHECK(!c.irq(), "EIE is 0");
    }

    SECTION("mc6852: AC2 and AC1 select the register for a write");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kOneSync);
        put(c, 0x5A);
        CHECK(c.txCount() == 1 && c.transmit() == 0x5A, "11 is the transmit FIFO");
        ctl1(c, 0x80);
        put(c, 0x77);
        CHECK(c.txCount() == 0, "10 is the sync code, and not data");
        c.receive(kSync);
        CHECK(!c.synced(), "the old sync code no longer matches");
        c.receive(0x77);
        CHECK(c.synced(), "the new one does");
        ctl1(c, 0x00);
        put(c, 0x10);
        CHECK(c.frameBits() == 7, "00 is control 2");
    }

    SECTION("mc6852: the eight word formats");
    {
        // 0x5B: four ones in 6 bits and five in 7 and 8 bits.
        const struct { uint8_t ws; int bits; uint16_t frame; uint8_t back; } f[] = {
            {0, 7, 0x1B, 0x1B},  // 6 + even: 01 1011 has four ones, parity 0
            {1, 7, 0x5B, 0x1B},  // 6 + odd
            {2, 7, 0x5B, 0x5B},  // 7
            {3, 8, 0x5B, 0x5B},  // 8
            {4, 8, 0xDB, 0x5B},  // 7 + even: 101 1011 has five ones, parity 1
            {5, 8, 0x5B, 0x5B},  // 7 + odd
            {6, 9, 0x15B, 0x5B}, // 8 + even
            {7, 9, 0x05B, 0x5B}, // 8 + odd
        };
        for (const auto& t : f) {
            Mc6852 c;
            setup(c, (uint8_t)((t.ws << 3) | kOneByte), kExternal);
            CHECK(c.frameBits() == t.bits, "the width, with the parity bit");
            put(c, 0x5B);
            const uint16_t out = c.transmit();
            CHECK(out == t.frame, "the character on the line");
            c.receive(out);
            CHECK(!(status(c) & kPE), "the receiver agrees with the parity");
            CHECK(data(c) == t.back, "unused bits and the parity bit read as 0");
        }
    }

    SECTION("mc6852: one sync character");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kOneSync);
        c.receive(0x00);
        CHECK(!c.synced(), "nothing before the sync code");
        c.receive(kSync);
        CHECK(c.synced(), "one match is enough");
        CHECK(!(status(c) & kRDA), "and the sync code is not data");
        c.receive(0x12);
        CHECK(data(c) == 0x12, "the next character is");
    }

    SECTION("mc6852: two sync characters, in a row");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, 0);
        c.receive(kSync);
        c.receive(0x00);
        c.receive(kSync);
        CHECK(!c.synced(), "a character between them starts the search again");
        c.receive(kSync);
        CHECK(c.synced() && c.rxCount() == 0, "two in a row make sync");
        c.receive(kSync);
        CHECK(data(c) == kSync, "a third one is data");
    }

    SECTION("mc6852: the sync code can change between the two matches");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, 0, 0x80);
        c.receive(kSync);
        put(c, 0x19);
        c.receive(0x19);
        CHECK(c.synced(), "a 16-bit pattern");
    }

    SECTION("mc6852: what ends sync");
    {
        const char* what[] = {"Clear Sync", "Rx Rs", "DCD* high"};
        for (int n = 0; n < 3; ++n) {
            Mc6852 c;
            setup(c, k8N | kOneByte, kOneSync);
            c.receive(kSync);
            c.receive(0x12);
            if (n == 0) ctl1(c, kData | 0x08);
            if (n == 1) ctl1(c, kData | 0x01);
            if (n == 2) c.setDcd(true);
            CHECK(!c.synced(), what[n]);
            CHECK(c.rxCount() == (n == 1 ? 0 : 1), "only Rx Rs clears the FIFO");
            c.receive(kSync);
            CHECK(!c.synced(), "the search is off as long as the level stays");
            ctl1(c, kData);
            c.setDcd(false);
            CHECK(!c.synced(), "the end of the level does not bring sync back");
            c.receive(kSync);
            CHECK(c.synced(), "a new sync code does");
        }
    }

    SECTION("mc6852: external sync follows DCD*");
    {
        Mc6852 c;
        c.setDcd(true);
        setup(c, k8N | kOneByte, kExternal);
        c.receive(0x11);
        CHECK(c.rxCount() == 0, "high: the receiver is stopped");
        c.setDcd(false);
        c.receive(0x22);
        CHECK(data(c) == 0x22, "low: the first character is data, with no sync code");
        ctl1(c, kData | 0x08);
        c.receive(0x33);
        CHECK(c.rxCount() == 0, "Clear Sync inhibits this mode too");
    }

    SECTION("mc6852: Strip Sync");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kOneSync, kData | 0x04);
        c.receive(kSync);
        c.receive(kSync);
        c.receive(0x12);
        c.receive(kSync);
        c.receive(0x34);
        CHECK(c.rxCount() == 2, "each sync code is removed");
        CHECK(data(c) == 0x12 && data(c) == 0x34, "and the data stays in order");
    }

    SECTION("mc6852: the sync match output");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte | 0x01, kOneSync, kData | 0x08);
        CHECK(!c.smDtr(), "low with no match");
        c.receive(kSync);
        CHECK(c.smDtr(), "high on a match, even with Clear Sync = 1");
        c.receive(0x00);
        CHECK(!c.smDtr(), "low after the next character");
        ctl1(c, 0x00);
        put(c, k8N | 0x03);
        c.receive(kSync);
        CHECK(!c.smDtr(), "PC2 = 1 turns it off");
    }

    SECTION("mc6852: RDA and TDRA, one byte and two bytes");
    {
        for (int one = 0; one < 2; ++one) {
            Mc6852 c;
            setup(c, (uint8_t)(k8N | (one ? kOneByte : 0)), kExternal);
            for (int n = 0; n <= 3; ++n) {
                CHECK(((status(c) & kRDA) != 0) == (n >= (one ? 1 : 2)), "RDA for n characters");
                CHECK(((status(c) & kTDRA) != 0) == (n <= (one ? 2 : 1)), "TDRA for n characters");
                c.receive(0x10);
                put(c, 0x10);
            }
        }
    }

    SECTION("mc6852: overrun loses the newest byte in the FIFO");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte | kEIE, kExternal);
        for (uint8_t v = 1; v <= 3; ++v) c.receive(v);
        CHECK(!(status(c) & kOvrn), "three characters fit");
        c.receive(4);
        CHECK(c.irq(), "the fourth raises IRQ");
        CHECK(data(c) == 1, "a read with no status read first");
        CHECK(status(c) & kOvrn, "does not clear the overrun");
        CHECK(data(c) == 2, "a read after the status read");
        CHECK(!(status(c) & (kOvrn | kIRQ)), "does");
        CHECK(data(c) == 4, "the fourth went over the third");
        CHECK(data(c) == 4 && c.rxCount() == 0, "an empty FIFO gives the last byte again");
    }

    SECTION("mc6852: an overrun after the status read is not lost");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kExternal);
        for (uint8_t v = 1; v <= 4; ++v) c.receive(v);
        status(c);
        c.receive(5);
        data(c);
        CHECK(status(c) & kOvrn, "software has not seen the second one");
    }

    SECTION("mc6852: a parity error belongs to one character");
    {
        Mc6852 c;
        setup(c, 0x30 | kOneByte | kEIE, kExternal);  // 8 + even
        c.receive(0x001);                             // parity must be 1
        c.receive(0x101);
        CHECK((status(c) & (kPE | kIRQ)) == (kPE | kIRQ), "PE raises IRQ");
        data(c);
        CHECK(!(status(c) & (kPE | kIRQ)), "the next character is good");
    }

    SECTION("mc6852: parity is not checked on a sync code that is removed");
    {
        Mc6852 c;
        setup(c, 0x30 | kOneByte, kOneSync, kData | 0x04);
        c.receive(kSync);          // E6 has five ones, so even parity must be 1
        CHECK(c.synced(), "the sync search does not look at the parity bit");
        c.receive(kSync);
        CHECK(c.rxCount() == 0 && !(status(c) & kPE), "nor does Strip Sync");
    }

    SECTION("mc6852: DCD* high is stored until a status read and a data read");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte | kEIE, kExternal);
        c.receive(0x12);
        c.setDcd(true);
        c.setDcd(false);
        CHECK(c.irq(), "a pulse raises IRQ");
        CHECK(data(c) == 0x12, "the FIFO keeps its data");
        CHECK(status(c) & kDCD, "the data read alone does not clear it");
        data(c);
        CHECK(!(status(c) & (kDCD | kIRQ)), "the pair does");

        c.setDcd(true);
        status(c);
        data(c);
        CHECK((status(c) & (kDCD | kIRQ)) == kDCD, "the bit follows a pin that stays high, with no IRQ");
        c.setDcd(false);
        CHECK(!(status(c) & kDCD), "and goes to 0 with it");
    }

    SECTION("mc6852: CTS* high stops the transmitter and keeps its FIFO");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte | kEIE, kOneSync);
        put(c, 0x12);
        c.setCts(true);
        CHECK((status(c) & (kCTS | kTDRA | kIRQ)) == (kCTS | kIRQ), "stored, with TDRA held at 0");
        CHECK(c.transmit() == 0xFF && c.txCount() == 1, "the line is all ones");
        ctl1(c, 0x40);
        put(c, kOneSync | 0x04);
        CHECK((status(c) & (kCTS | kIRQ)) == kCTS, "Clear CTS* ends the IRQ, and the bit follows the pin");
        c.setCts(false);
        CHECK((status(c) & (kCTS | kTDRA)) == kTDRA, "low: the transmitter runs");
        CHECK(c.transmit() == 0x12, "and sends the byte that waited");

        setup(c, k8N | kOneByte, kExternal);
        c.setCts(true);
        CHECK(status(c) & kTDRA, "external sync: CTS* does not change TDRA");
    }

    SECTION("mc6852: Tx Rs clears the FIFO, and then lets software load it");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kOneSync);
        put(c, 0x99);
        ctl1(c, kData | 0x02);
        CHECK(c.txCount() == 0, "cleared");
        for (uint8_t v = 1; v <= 3; ++v) put(c, v);
        CHECK(!(status(c) & kTDRA), "TDRA is 0");
        CHECK(c.transmit() == 0xFF, "and nothing is sent");
        ctl1(c, kData);
        for (uint8_t v = 1; v <= 3; ++v) CHECK(c.transmit() == v, "the three bytes go after the release");
    }

    SECTION("mc6852: underflow");
    {
        Mc6852 c;
        setup(c, k8N | kEIE, kOneSync);
        CHECK(c.transmit() == 0xFF, "Tx Sync = 0 sends all ones");
        CHECK(!(status(c) & (kTUF | kIRQ)), "and records nothing");

        setup(c, k8N | kEIE | kTxSync, kOneSync);
        CHECK(c.transmit() == kSync, "Tx Sync = 1 sends the sync code");
        CHECK((status(c) & (kTUF | kIRQ)) == (kTUF | kIRQ), "and sets TUF");
        put(c, 0x12);
        CHECK(c.transmit() == 0x12 && (status(c) & kTUF), "TUF stays");
        ctl1(c, 0x40);
        put(c, kOneSync | 0x08);
        CHECK(!(status(c) & (kTUF | kIRQ)), "until CTUF");
    }

    SECTION("mc6852: the parity of an underflow sync code");
    {
        Mc6852 c;
        setup(c, 0x20 | kTxSync, kOneSync);  // 7 + even
        CHECK(c.transmit() == kSync, "8-bit formats: the code fills the character");
        setup(c, 0x30 | kTxSync, kOneSync);  // 8 + even
        CHECK(c.transmit() == (0x100 | kSync), "9-bit formats: parity is added");
    }

    SECTION("mc6852: RIE and TIE");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kExternal);
        c.receive(0x12);
        CHECK(!c.irq(), "both off");
        ctl1(c, kData | 0x20);
        CHECK(c.irq() && (status(c) & kIRQ), "RIE with RDA");
        data(c);
        CHECK(!c.irq(), "the read of the data ends it");
        ctl1(c, kData | 0x10);
        CHECK(c.irq(), "TIE with TDRA");
        for (int n = 0; n < 3; ++n) put(c, 0);
        CHECK(!c.irq(), "a full FIFO ends it");
    }

    SECTION("mc6852: peek changes nothing");
    {
        Mc6852 c;
        setup(c, k8N | kOneByte, kExternal);
        for (uint8_t v = 1; v <= 4; ++v) c.receive(v);
        CHECK(c.peek(false) & kOvrn, "it shows the status");
        CHECK(c.peek(true) == 1 && c.rxCount() == 3, "and the data");
        data(c);
        CHECK(c.peek(false) & kOvrn, "a peek at the status does not arm the clear");
    }

    SECTION("mc6852: DISK75 reads 8 bytes");
    {
        Mc6852 c;
        c.setDcd(true);
        c.setCts(true);
        disk75Setup(c);
        disk75Reset(c);
        CHECK(!(status(c) & kRDA), "nothing before the read gate");
        c.setDcd(false);
        for (int n = 0; n < 10; ++n) c.receive(0x00);
        c.receive(kSync);
        c.receive(kSync);
        bool ok = true, odd = false;
        for (uint8_t n = 0; n < 8; n = (uint8_t)(n + 2)) {
            c.receive((uint8_t)(0xA0 + n));
            odd = odd || (status(c) & kRDA);
            c.receive((uint8_t)(0xA1 + n));
            ok = ok && (status(c) & kRDA);
            ok = ok && data(c) == 0xA0 + n;
            ok = ok && data(c) == 0xA1 + n;
        }
        CHECK(ok, "four pairs, each after one status read");
        CHECK(!odd, "RDA waits for the second byte of a pair");
        CHECK(!c.irq(), "the ROM polls, and no IRQ is enabled");
    }

    SECTION("mc6852: DISK75 writes 8 bytes");
    {
        Mc6852 c;
        c.setDcd(true);
        c.setCts(true);
        disk75Setup(c);
        disk75Reset(c);
        CHECK(!(status(c) & kTDRA), "TXWAIT waits for the write gate");
        c.setCts(false);
        uint8_t next = 0xB0;
        bool    ok   = true;
        for (uint8_t want = 0xB0; want < 0xB8; ++want) {
            while (next < 0xB8 && (status(c) & kTDRA)) {
                put(c, next++);
                put(c, next++);
            }
            ok = ok && c.transmit() == want;
        }
        CHECK(ok, "the bytes go out in order with no gap");
        CHECK(c.transmit() == 0xFF && !(status(c) & kTUF), "then all ones, with no TUF");
    }

    SECTION("mc6852: the snapshot");
    {
        Mc6852 a;
        setup(a, 0x30 | kOneByte | kEIE | kTxSync, 0);
        a.transmit();          // TUF
        a.receive(kSync);      // half of the sync pattern
        put(a, 0x21);
        put(a, 0x22);
        a.setCts(true);
        a.setCts(false);
        StateWriter w;
        a.serialize(w);

        Mc6852 b;
        StateReader r(w.data());
        b.deserialize(r);
        CHECK(r.ok() && r.remaining() == 0, "it reads what it wrote");
        CHECK(b.peek(false) == a.peek(false), "the status is the same");
        CHECK((b.peek(false) & (kTUF | kCTS)) == (kTUF | kCTS), "with the stored events");
        b.receive(kSync);
        CHECK(b.synced(), "the sync search continues");
        CHECK((b.transmit() & 0xFF) == 0x21 && (b.transmit() & 0xFF) == 0x22, "the FIFO is there");

        // The receive side: data, a parity error, an overrun that software has seen, DCD*.
        Mc6852 d;
        setup(d, 0x30 | kOneByte, kExternal);
        d.receive(0x001);
        for (int n = 0; n < 3; ++n) d.receive(0x003);  // two ones: good even parity
        d.setDcd(true);
        status(d);
        StateWriter w2;
        d.serialize(w2);
        Mc6852 e;
        StateReader r2(w2.data());
        e.deserialize(r2);
        CHECK((e.peek(false) & (kPE | kOvrn | kDCD | kRDA)) == (kPE | kOvrn | kDCD | kRDA), "all four bits");
        CHECK(data(e) == 0x01, "the first byte");
        CHECK(!(status(e) & (kPE | kOvrn)), "the status read before the snapshot counts");
        e.setDcd(false);
        CHECK(!(status(e) & kDCD), "for DCD* too");
    }
}
