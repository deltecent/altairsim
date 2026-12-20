#pragma once
//
// Intel 8255A programmable peripheral interface -- a CHIP, NOT A CARD.
//
// Modeled from the 8255A data sheet (reference/Intel 8255.md). Three 8-bit ports and a
// control register, addressed by A1 A0. It knows nothing about S-100: the card decodes
// the ports and says what is on the pins.
//
// MODES 0 AND 1. In mode 1 a group moves its bytes with a handshake on port C: STB* loads an
// input latch, ACK* takes an output byte, and INTR asks for service. INTR is a level that
// follows the other signals, so the chip has no flip-flop for it. The card looks at intrA()
// and intrB() after each call.
//
// MODE 2 IS NOT HERE. Its mode word is stored and sets the directions of the ports, but group
// A has no handshake and no status bits. No card with this chip uses it.

#include <cstdint>

namespace altair {

class StateWriter;
class StateReader;

class Intel8255 {
public:
    Intel8255() { reset(); }

    // A1 A0: 0 port A, 1 port B, 2 port C, 3 control. In mode 1 a read of an input port takes
    // the byte: IBF and INTR go low. peek() gives the same byte and changes nothing.
    uint8_t read(uint8_t reg);
    uint8_t peek(uint8_t reg) const;
    void    write(uint8_t reg, uint8_t v);

    // The RESET pin: every port an input in mode 0, every output register and flag cleared.
    void reset();

    // What the outside world holds on the pins of an input port. The card sets these. An
    // output port reads its own latch, because the latch drives the same pins.
    uint8_t pinA = 0xFF;
    uint8_t pinB = 0xFF;
    uint8_t pinC = 0xFF;

    // The same for port C, and the handshake inputs act on it. A card that uses mode 1 sets
    // port C with this and not with `pinC`. Set the data pins first: a low STB* loads them.
    // PC2 is STB* or ACK* of group B. PC4 is STB* of group A, and PC6 is its ACK*.
    void setPinC(uint8_t v);

    // The level on each pin of port C, with the handshake outputs. A read of port C differs
    // from this in mode 1: it gives INTE in the place of STB* and ACK*.
    uint8_t levelC() const { return portC(false); }

    // The interrupt requests, PC3 and PC0. Always false for a group that is not in mode 1.
    bool intrA() const;
    bool intrB() const;

    // ---- state in true sense, for the card and for tests ----
    uint8_t control() const { return control_; }
    uint8_t outA() const { return outA_; }
    uint8_t outB() const { return outB_; }
    uint8_t outC() const { return outC_; }

    // The pins do not travel. They belong to the card, which sets them again.
    void serialize(StateWriter& w) const;
    void deserialize(StateReader& r);

private:
    // The mode 1 half of group A or group B.
    struct Strobed {
        uint8_t latch = 0;      // the input latch
        bool    full  = false;  // IBF for an input, the opposite of OBF* for an output
        bool    inte  = false;
    };

    bool    strobedA() const;
    bool    strobedB() const;
    uint8_t lineA() const;      // the port C bit of STB* or ACK*, which is also the INTE bit
    uint8_t portC(bool status) const;
    void    settle();

    uint8_t control_ = 0x9B;   // the last mode word. Reset gives all four inputs
    uint8_t outA_    = 0;
    uint8_t outB_    = 0;
    uint8_t outC_    = 0;
    Strobed a_, b_;
};

} // namespace altair
