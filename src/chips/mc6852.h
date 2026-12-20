#pragma once
//
// Motorola MC6852 synchronous serial data adapter (SSDA) -- a CHIP, NOT A CARD.
//
// Modeled from the data sheet (reference/Motorola 6852.md), and not from the one disk ROM
// that drives it. It knows nothing about S-100: the card decodes the two addresses, says
// what is on the pins, and supplies the bit clocks.
//
// NO BYTESTREAM AND NO CLOCK. The chip has no baud rate generator and no divider: one clock
// cycle is one bit, and the card makes the cycles. The card here is a disk controller, whose
// line is a track and not a serial endpoint. So the card calls receive() once for each
// character time that the receive clock runs, and transmit() once for each character time of
// the transmit clock.
//
// SYNC IS FOUND ON WHOLE CHARACTERS. The real chip compares its shift register with the sync
// code at each BIT, so a match can start in the middle of a character. Here a character is
// the smallest thing on the line, as it is in the Intel8251. A card that reads a line which
// starts at an arbitrary bit must align it before it calls receive().
//
// THE FIFOS SETTLE AT ONCE. On the chip a byte moves one register for each pulse of E, and
// the sheet asks for one E pulse between two accesses. A processor cannot make two bus cycles
// without that pulse, so no guest can see the bytes move.
//
// The Underflow output (pin 6) is not here. The TUF status bit is.

#include <array>
#include <cstdint>

namespace altair {

class StateWriter;
class StateReader;

class Mc6852 {
public:
    Mc6852() { reset(); }

    // ---- the bus. RS is the register select pin ----
    uint8_t read(bool rs);               // 0 status, 1 receive data
    void    write(bool rs, uint8_t v);   // 0 control 1, 1 the register that AC2 and AC1 select
    uint8_t peek(bool rs) const;         // what read() gives, and nothing changes. The debugger

    // ---- the pins. `high` is the LEVEL, and both are active low ----
    void reset();                        // a pulse on RESET*
    void setDcd(bool high);              // high stops the receiver and drops sync
    void setCts(bool high);              // high stops the transmitter
    bool irq() const;                    // true = the IRQ* output is pulled low
    bool smDtr() const;                  // the level of the SM/DTR* output

    // ---- the line, one character at a time ----
    //
    // A character is frameBits() wide, with the least significant bit first on the line. In a
    // parity format the parity bit is the top one, so an 8-bit word with parity needs 9 bits.
    int      frameBits() const;
    void     receive(uint16_t frame);    // the character that the receive clock shifted in
    uint16_t transmit();                 // the next one out. All ones when the transmitter is stopped

    // ---- state in true sense, for the card and for tests ----
    bool synced() const;                 // characters go into the FIFO
    int  rxCount() const { return rxN_; }
    int  txCount() const { return txN_; }

    void serialize(StateWriter& w) const;
    void deserialize(StateReader& r);

private:
    bool rda() const;
    bool tdra() const;
    bool parityErr() const;
    bool external() const;
    bool receiverStopped() const;        // Rx Rs, or DCD* high
    int  dataBits() const;
    bool hasParity() const;
    uint8_t  parityBit(uint8_t data) const;
    uint16_t addParity(uint8_t data) const;
    uint8_t  status() const;
    void     writeControl1(uint8_t v);
    void     writeControl3(uint8_t v);
    void     clearReceiver();
    void     clearTransmitter();
    void     dropSync();

    static constexpr int kDepth = 3;

    uint8_t c1_   = 0;
    uint8_t c2_   = 0;
    uint8_t c3_   = 0;                   // only the two mode bits. The two clear bits do not stay
    uint8_t sync_ = 0;

    // Element 0 is the output end, which the data sheet calls register 3.
    std::array<uint8_t, kDepth> rx_{};
    std::array<bool, kDepth>    rxPe_{};
    std::array<uint8_t, kDepth> tx_{};
    int     rxN_    = 0;
    int     txN_    = 0;
    uint8_t rxLast_ = 0;                 // what a read of an empty FIFO gives

    bool synced_ = false;                // internal sync only. External sync is the DCD* pin
    bool half_   = false;                // two sync characters: the first one has matched
    bool match_  = false;                // the last character was the sync code

    bool dcd_ = false;                   // the pins, true = high
    bool cts_ = false;

    // The stored events. Each raises IRQ until software clears it. DCD* and overrun need a
    // status read that SHOWED the event and then a data read, so a "seen" bit goes with each.
    bool dcdRose_  = false;
    bool dcdSeen_  = false;
    bool ctsRose_  = false;
    bool ovrn_     = false;
    bool ovrnSeen_ = false;
    bool tuf_      = false;
};

} // namespace altair
