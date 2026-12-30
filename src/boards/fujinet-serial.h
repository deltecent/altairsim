#pragma once
//
// The FujiNet S-100 board's 2SIO (reference/FujiNet S-100.md, section 5).
//
// To the guest it is an 88-2SIO: two 6850s, four ports. Channel A is FujiNet's modem and channel B
// is its printer. IT IS NOT AN Mc6850 (chips/mc6850.h), because the board has none: a processor
// answers for it, and a guest can see the difference. There is no baud rate and no word format,
// nothing holds the transmitter after power-on, and a master reset loses no byte.
//
// WHAT THE GUEST WRITES GOES TO FUJINET IN PACKETS, and where a packet ends matters: FujiNet's
// modem takes each packet as one whole command. A packet ends when it is full, at a line feed for
// the printer, or when the guest pauses.
//
// THE PAUSE IS EMULATED TIME, and it is looked for when the next byte is written. On the real
// board a crystal times it, but that runs beside a processor at its own fixed speed. Host time
// would cut one command in two when a machine with a crystal set sleeps between two slices, and
// it would join two commands that a machine with no speed limit sends one after the other.
//
// FujiSerial knows nothing about the bus, the link or a socket.

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace altair {

class StateWriter;  // core/statefile.h
class StateReader;

class FujiSerial {
public:
    enum Channel : unsigned { Modem, Printer };
    static constexpr size_t kChannels = 2;

    static constexpr size_t kQueue = 1024;  // bytes, each direction

    // Status bits. Carrier (04) and CTS (08) are always 0.
    static constexpr uint8_t kReceived = 0x01;
    static constexpr uint8_t kRoom     = 0x02;
    static constexpr uint8_t kOverrun  = 0x20;
    static constexpr uint8_t kIrq      = 0x80;  // the flag only: no interrupt reaches the bus

    // Emulated time: T-states, and how many make a second. The rate can change in a run.
    struct Time {
        uint64_t t  = 0;
        uint64_t hz = 2'000'000;
    };

    FujiSerial();

    // ---- the guest: `reg` is the port, 0 to 3 ----

    uint8_t read(int reg);
    void    write(int reg, uint8_t v, Time now);

    // ---- FujiNet ----

    // A byte from the modem. When 1024 wait, it is lost and the guest sees an overrun.
    void receive(uint8_t b);

    // The bytes lost that way since the last call.
    size_t takeLost();

    // Take the oldest complete packet, or nothing (empty).
    std::vector<uint8_t> next(Channel c, Time now);

    // The packets that are being filled are complete now. The machine is going away.
    void finish();

    size_t unread(Channel c) const { return line(c).rx.size(); }    // for the guest
    size_t waiting(Channel c) const { return line(c).tx.size(); }  // for FujiNet

    void serialize(StateWriter& w) const;
    void deserialize(StateReader& r);

private:
    struct Line {
        size_t   packet  = 0;      // the most bytes in one
        uint64_t pauseMs = 0;      // ends one
        bool     lines   = false;  // so does a line feed

        uint8_t             control = 0;
        uint8_t             last    = 0;  // what an empty channel gives
        bool                overrun = false;
        std::deque<uint8_t> rx;

        std::deque<uint8_t>  tx;         // all packets, one after the other
        std::deque<uint16_t> complete;   // the length of each complete one
        size_t               open  = 0;  // bytes in the one that is being filled
        uint64_t             lastT = 0;  // when its last byte was written

        // The queue, and beside it the packet that is being filled.
        bool room() const { return tx.size() < kQueue + packet; }
        bool paused(Time now) const { return now.t - lastT >= pauseMs * now.hz / 1000; }
        void close();
        uint8_t status() const;
    };

    Line&       line(unsigned c) { return lines_[c]; }
    const Line& line(unsigned c) const { return lines_[c]; }

    std::array<Line, kChannels> lines_;
    size_t                      lost_ = 0;
};

}  // namespace altair
