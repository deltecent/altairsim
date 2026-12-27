#pragma once
//
// General Instrument AY-3-8910 -- the Programmable Sound Generator (PSG). A CHIP, NOT A
// BOARD (DESIGN.md 7.8). The EDA Color Video & Sound Generator carries one; the next board
// with a PSG gets it for free. Modeled from GI's data sheet and data manual
// (reference/AY-3-8910 Programmable Sound Generator.md).
//
// It knows nothing about S-100 and nothing about ports. The board turns its own decode into
// the chip's three bus functions: latch a register number, write that register, read it.
//
// ---------------------------------------------------------------------------
// TWO SIDES
//
//   THE GUEST'S SIDE is the 16 registers. It is exact at every moment, and it needs no sound.
//
//   THE SOUND is made later, in the board's host turn. write() queues what the guest did, with
//   its T-state. render() runs the generators up to a T-state and makes PCM; skipTo() moves
//   past time that nobody will hear. Both leave the generators in the same state.
//
// TIME. The board gives T-states. The chip has a crystal of its own, so setCpuHz() says how
// fast the T-states run, and everything inside counts whole clocks of the chip's input. The
// samples are the same however the time is cut into render() calls.
//
//   tone       changes level every    8 x TP clocks
//   noise      takes the next bit every 16 x NP clocks
//   envelope   takes the next step every 16 x EP clocks, 16 steps to a cycle
//
// THE OUTPUT is the sum of the three channels, each 0 to 1/3 of full scale. It is never
// negative, because each D/A converter drives from ground up to 1 V. A channel with tone and
// noise both off is a steady level, so the sum can hold a DC level; removing that is the job
// of the circuit after the chip.
//
// WHERE GI IS SILENT, and what is done here:
//
//   - The noise circuit: a 17-bit shift register, fed with bit 0 XOR bit 3, starting at 1. The
//     output is bit 0.
//   - Tone and noise both on: the channel is high when both are high. A source that is off
//     counts as high.
//   - Unused register bits read 0.
//   - Every write to the shape register starts the envelope again, the same value included.
//   - A period of 0 acts as 1, the lowest period that GI gives.
//   - A new period takes effect at once: a count that has already passed it ends on the
//     next tick.
//   - After a reset, register 0 is selected.
// ---------------------------------------------------------------------------

#include <cstdint>
#include <vector>

namespace altair {

class StateWriter;  // core/statefile.h -- SNAPSHOT/RESTORE
class StateReader;

class Ay38910 {
public:
    // GI's register numbers are octal. These are the numbers a program sends.
    enum Reg : uint8_t {
        kNoisePeriod = 0x06,
        kMixer       = 0x07,
        kAmplitudeA  = 0x08,
        kEnvFine     = 0x0B,
        kEnvCoarse   = 0x0C,
        kEnvShape    = 0x0D,
        kPortA       = 0x0E,
        kPortB       = 0x0F,
    };

    // `clockHz` is the CLOCK pin: 1 to 2 MHz on a real part.
    explicit Ay38910(uint32_t clockHz);

    // ---- the pins ----

    // From T-state `t` on, the CPU runs at `cpuHz` T-states per second. The same rate again
    // changes nothing.
    void setCpuHz(uint64_t t, long long cpuHz);

    // LATCH ADDRESS. The high four bits are a chip select, and must be 0. With any other value
    // the chip is not selected, and ignores reads and writes until the next good latch.
    void latch(uint8_t v);

    // WRITE TO PSG at T-state `t`.
    void write(uint64_t t, uint8_t v);

    // READ FROM PSG. Reading changes nothing. FFH when the chip is not selected.
    uint8_t read() const;

    // The levels on the I/O pins of port 0 (A) or 1 (B), driven from outside. They are FFH
    // until this is called: each pin has a pull-up. An input port's register follows them.
    void setPins(int port, uint8_t v);

    // RESET at T-state `t`: every register is 0, and the sound stops.
    void reset(uint64_t t);

    // Power-up: T-state 0, everything as new. The clock rates stay.
    void power();

    // ---- the sound ----

    // Append every sample that completes by T-state `untilT`, at `rate` samples per emulated
    // second. A sample still in progress waits for the next call. Each sample is the average
    // of the output over its time.
    void render(uint64_t untilT, int rate, std::vector<int16_t>& out);

    // Move to T-state `t` and make nothing. The sample in progress is dropped.
    void skipTo(uint64_t t);

    // Will the output change if the guest does nothing more? False for silence, and for a
    // level that only sits there.
    bool sounding() const;

    // ---- lifecycle ----

    // SNAPSHOT/RESTORE: the registers and the state of every generator. The pins from outside
    // are the board's to set again.
    void serialize(StateWriter& w) const;
    void deserialize(StateReader& r);

    // ---- for SHOW and tests ----
    uint8_t  reg(int n) const { return reg_[n & 0x0F]; }
    uint8_t  selected() const { return addr_; }
    uint32_t clockHz() const { return clockHz_; }

private:
    static constexpr uint32_t kTick    = 8;     // clocks in one tick of the counters
    static constexpr uint8_t  kResetEv = 0xFF;  // an Event that is a reset, not a register

    // The chip's clock count at T-state `t`.
    uint64_t clockAt(uint64_t t) const;
    void     queue(uint64_t t, uint8_t reg, uint8_t v);
    void     followPins();

    uint32_t clockHz_;
    long long cpuHz_  = 2000000;
    uint64_t anchorT_ = 0;   // a T-state ...
    uint64_t anchorC_ = 0;   // ... the clocks counted by then ...
    uint64_t anchorR_ = 0;   // ... and the part of one, in units of 1/cpuHz_

    // ---- the guest's side ----
    uint8_t reg_[16] = {};
    uint8_t addr_     = 0;
    bool    selected_ = true;
    uint8_t pins_[2]  = {0xFF, 0xFF};

    // ---- what the guest did, waiting to be heard ----
    struct Event {
        uint64_t c;     // the chip clock at which it happened
        uint8_t  reg;
        uint8_t  v;
    };
    std::vector<Event> events_;
    void apply(const Event& e);
    void applyDue();
    // The clock of the first event, or `limit` when none comes before it.
    uint64_t nextEvent(uint64_t limit) const;

    // ---- the generators ----
    struct Counter {
        uint32_t n = 0;
        // Run `ticks` ticks with this period. Returns how many times the period ended.
        uint64_t run(uint64_t ticks, uint32_t period);
    };
    struct Sound {
        uint8_t  reg[14]  = {};
        uint64_t clk      = 0;      // run up to here
        uint8_t  sub      = 0;      // clocks into the current tick
        bool     half     = false;  // the noise and envelope counters run on every second tick
        Counter  tone[3];
        bool     high[3]  = {};
        Counter  noise;
        uint32_t shift    = 1;
        Counter  env;
        uint8_t  step     = 0;      // 0-15 in the cycle
        bool     up       = false;
        bool     held     = false;
        uint8_t  holdAt   = 0;      // the level when held
    };
    Sound s_;

    void     runTo(uint64_t clock);   // without making samples
    void     tick(uint64_t ticks);
    void     stepEnvelope(uint64_t steps);
    void     startEnvelope();
    uint8_t  envelope() const;
    uint32_t level() const;   // all three channels, 0 to 3 x 65536

    // The sample in progress. One clock is `rate_` units and one sample is clockHz_ units.
    int      rate_  = 0;
    uint64_t phase_ = 0;
    uint64_t sum_   = 0;
    void     hold(uint64_t clocks, std::vector<int16_t>& out);
};

} // namespace altair
