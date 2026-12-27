#include "chips/ay38910.h"

#include "core/statefile.h"

#include <algorithm>

namespace altair {

namespace {

// The bits that each register has (the register array in GI's Fig. 3).
constexpr uint8_t kRegMask[16] = {0xFF, 0x0F, 0xFF, 0x0F, 0xFF, 0x0F, 0x1F, 0xFF,
                                  0x1F, 0x1F, 0x1F, 0xFF, 0xFF, 0x0F, 0xFF, 0xFF};

// The D/A converter: 3 dB a step, 65536 = full scale, and level 0 is zero.
constexpr uint32_t kFull       = 65536;
constexpr uint32_t kLevel[16] = {0,    512,  724,   1024,  1448,  2048,  2896,  4096,
                                 5793, 8192, 11585, 16384, 23170, 32768, 46341, kFull};

// The shape register.
constexpr uint8_t kHold = 1, kAlternate = 2, kAttack = 4, kContinue = 8;

// The states of a 17-bit shift register before it repeats.
constexpr uint32_t kNoiseLength = (1u << 17) - 1;

} // namespace

Ay38910::Ay38910(uint32_t clockHz) : clockHz_(clockHz ? clockHz : 1) { followPins(); }

// ---- time ----------------------------------------------------------------------------

uint64_t Ay38910::clockAt(uint64_t t) const {
    if (t <= anchorT_) return anchorC_;
    const uint64_t dt = t - anchorT_, hz = (uint64_t)cpuHz_;
    // Whole seconds apart from the rest, so that no product can overflow.
    return anchorC_ + dt / hz * clockHz_ + (dt % hz * clockHz_ + anchorR_) / hz;
}

void Ay38910::setCpuHz(uint64_t t, long long cpuHz) {
    if (cpuHz <= 0 || cpuHz == cpuHz_) return;
    const uint64_t at = std::max(t, anchorT_);
    const uint64_t dt = at - anchorT_, hz = (uint64_t)cpuHz_;
    const uint64_t c    = clockAt(at);
    const uint64_t part = (dt % hz * clockHz_ + anchorR_) % hz;
    // The part of a clock keeps its size in the new units.
    anchorR_ = part * (uint64_t)cpuHz / hz;
    anchorC_ = c;
    anchorT_ = at;
    cpuHz_   = cpuHz;
}

// ---- the guest's side ----------------------------------------------------------------

void Ay38910::latch(uint8_t v) {
    selected_ = (v & 0xF0) == 0;
    if (selected_) addr_ = v;
}

uint8_t Ay38910::read() const { return selected_ ? reg_[addr_] : 0xFF; }

void Ay38910::write(uint64_t t, uint8_t v) {
    if (!selected_) return;
    reg_[addr_] = v & kRegMask[addr_];
    // Undoes a write to a port that is an input, and loads a port that has just become one.
    followPins();
    if (addr_ < kPortA) queue(t, addr_, reg_[addr_]);
}

void Ay38910::followPins() {
    if (!(reg_[kMixer] & 0x40)) reg_[kPortA] = pins_[0];
    if (!(reg_[kMixer] & 0x80)) reg_[kPortB] = pins_[1];
}

void Ay38910::setPins(int port, uint8_t v) {
    pins_[port & 1] = v;
    followPins();
}

void Ay38910::reset(uint64_t t) {
    std::fill(std::begin(reg_), std::end(reg_), (uint8_t)0);
    addr_     = 0;
    selected_ = true;
    followPins();
    queue(t, kResetEv, 0);
}

void Ay38910::power() {
    const uint8_t   a = pins_[0], b = pins_[1];
    const long long hz = cpuHz_;
    *this  = Ay38910(clockHz_);
    cpuHz_ = hz;
    setPins(0, a);
    setPins(1, b);
}

// ---- what the guest did --------------------------------------------------------------

void Ay38910::queue(uint64_t t, uint8_t reg, uint8_t v) {
    uint64_t c = std::max(clockAt(t), s_.clk);
    if (!events_.empty()) c = std::max(c, events_.back().c);
    events_.push_back({c, reg, v});
}

void Ay38910::apply(const Event& e) {
    if (e.reg == kResetEv) {
        const uint64_t clk = s_.clk;
        s_     = Sound{};
        s_.clk = clk;
        return;
    }
    s_.reg[e.reg] = e.v;
    if (e.reg == kEnvShape) startEnvelope();
}

void Ay38910::applyDue() {
    size_t n = 0;
    while (n < events_.size() && events_[n].c <= s_.clk) apply(events_[n++]);
    events_.erase(events_.begin(), events_.begin() + (std::ptrdiff_t)n);
}

uint64_t Ay38910::nextEvent(uint64_t limit) const {
    return events_.empty() ? limit : std::min(limit, events_.front().c);
}

// ---- the generators ------------------------------------------------------------------

uint64_t Ay38910::Counter::run(uint64_t ticks, uint32_t period) {
    if (!period) period = 1;
    // A count that a new, shorter period has overtaken ends on the next tick.
    const uint64_t first = n < period ? period - n : 1;
    if (ticks < first) {
        n += (uint32_t)ticks;
        return 0;
    }
    ticks -= first;
    n = (uint32_t)(ticks % period);
    return 1 + ticks / period;
}

void Ay38910::startEnvelope() {
    s_.env  = {};
    s_.step = 0;
    s_.up   = (s_.reg[kEnvShape] & kAttack) != 0;
    s_.held = false;
}

void Ay38910::stepEnvelope(uint64_t steps) {
    // A shape that repeats does so within two cycles, and one that holds does so within one.
    if (steps > 64) steps = 32 + steps % 32;
    const uint8_t shape = s_.reg[kEnvShape];
    for (; steps && !s_.held; --steps) {
        if (++s_.step < 16) continue;
        s_.step = 0;
        if (!(shape & kContinue)) {
            s_.held   = true;
            s_.holdAt = 0;
        } else if (shape & kHold) {
            // Hold alone keeps the last count. With Alternate, the counter first goes back to
            // the count it started from.
            s_.held   = true;
            s_.holdAt = s_.up != ((shape & kAlternate) != 0) ? 15 : 0;
        } else if (shape & kAlternate) {
            s_.up = !s_.up;
        }
    }
}

uint8_t Ay38910::envelope() const {
    if (s_.held) return s_.holdAt;
    return s_.up ? s_.step : (uint8_t)(15 - s_.step);
}

void Ay38910::tick(uint64_t ticks) {
    for (int i = 0; i < 3; ++i) {
        const uint32_t tp = (uint32_t)(s_.reg[2 * i + 1] << 8 | s_.reg[2 * i]);
        if (s_.tone[i].run(ticks, tp) & 1) s_.high[i] = !s_.high[i];
    }
    const uint64_t slow = (ticks + (s_.half ? 1 : 0)) / 2;
    if (ticks & 1) s_.half = !s_.half;
    if (!slow) return;

    uint64_t shifts = s_.noise.run(slow, s_.reg[kNoisePeriod]) % kNoiseLength;
    for (; shifts; --shifts)
        s_.shift = s_.shift >> 1 | ((s_.shift ^ s_.shift >> 3) & 1) << 16;

    const uint32_t ep = (uint32_t)(s_.reg[kEnvCoarse] << 8 | s_.reg[kEnvFine]);
    stepEnvelope(s_.env.run(slow, ep));
}

uint32_t Ay38910::level() const {
    uint32_t sum = 0;
    for (int i = 0; i < 3; ++i) {
        const bool toneOff  = (s_.reg[kMixer] >> i & 1) != 0;
        const bool noiseOff = (s_.reg[kMixer] >> (i + 3) & 1) != 0;
        if (!(s_.high[i] || toneOff) || !((s_.shift & 1) || noiseOff)) continue;
        const uint8_t a = s_.reg[kAmplitudeA + i];
        sum += kLevel[(a & 0x10) ? envelope() : (a & 0x0F)];
    }
    return sum;
}

// ---- the sound -----------------------------------------------------------------------

bool Ay38910::sounding() const {
    Ay38910 c = *this;   // with the writes that are not heard yet
    if (!c.events_.empty()) c.runTo(c.events_.back().c);
    const Sound& s = c.s_;
    for (int i = 0; i < 3; ++i) {
        const uint8_t a   = s.reg[kAmplitudeA + i];
        const bool    env = (a & 0x10) != 0;
        if (env && !s.held) return true;
        const bool on = (s.reg[kMixer] & (0x09 << i)) != (0x09 << i);   // tone or noise
        if (on && (env ? s.holdAt : (a & 0x0F))) return true;
    }
    return false;
}

void Ay38910::hold(uint64_t clocks, std::vector<int16_t>& out) {
    const uint64_t lv = level();
    uint64_t units = clocks * (uint64_t)rate_;
    while (units) {
        const uint64_t part = std::min(units, clockHz_ - phase_);
        sum_   += lv * part;
        phase_ += part;
        units  -= part;
        if (phase_ < clockHz_) continue;
        const uint64_t full = uint64_t{3} * kFull * clockHz_;
        out.push_back((int16_t)((sum_ * 32767 + full / 2) / full));
        phase_ = 0;
        sum_   = 0;
    }
}

void Ay38910::render(uint64_t untilT, int rate, std::vector<int16_t>& out) {
    if (rate <= 0) return;
    if (rate != rate_) {
        rate_  = rate;
        phase_ = sum_ = 0;
    }
    const uint64_t until = clockAt(untilT);
    applyDue();
    while (s_.clk < until) {
        const uint64_t next = nextEvent(std::min(until, s_.clk + (kTick - s_.sub)));
        const uint64_t dt   = next - s_.clk;
        hold(dt, out);
        s_.clk = next;
        s_.sub = (uint8_t)(s_.sub + dt);
        if (s_.sub == kTick) {
            s_.sub = 0;
            tick(1);
        }
        applyDue();
    }
}

void Ay38910::runTo(uint64_t clock) {
    applyDue();
    while (s_.clk < clock) {
        const uint64_t next = nextEvent(clock);
        const uint64_t n    = s_.sub + (next - s_.clk);
        s_.clk = next;
        s_.sub = (uint8_t)(n % kTick);
        if (n >= kTick) tick(n / kTick);
        applyDue();
    }
}

void Ay38910::skipTo(uint64_t t) {
    phase_ = sum_ = 0;
    runTo(clockAt(t));
}

// ---- lifecycle -----------------------------------------------------------------------

void Ay38910::serialize(StateWriter& w) const {
    // Writes that are not heard yet take effect in the saved sound, so none need saving.
    Ay38910 c = *this;
    if (!c.events_.empty()) c.runTo(c.events_.back().c);

    w.raw(reg_, sizeof reg_);
    w.u8(addr_);
    w.boolean(selected_);
    w.u64((uint64_t)cpuHz_);
    w.u64(anchorT_);
    w.u64(anchorC_);
    w.u64(anchorR_);

    const Sound& s = c.s_;
    w.raw(s.reg, sizeof s.reg);
    w.u64(s.clk);
    w.u8(s.sub);
    w.boolean(s.half);
    for (int i = 0; i < 3; ++i) {
        w.u32(s.tone[i].n);
        w.boolean(s.high[i]);
    }
    w.u32(s.noise.n);
    w.u32(s.shift);
    w.u32(s.env.n);
    w.u8(s.step);
    w.boolean(s.up);
    w.boolean(s.held);
    w.u8(s.holdAt);
}

void Ay38910::deserialize(StateReader& r) {
    r.raw(reg_, sizeof reg_);
    for (int i = 0; i < 16; ++i) reg_[i] &= kRegMask[i];
    addr_     = r.u8() & 0x0F;
    selected_ = r.boolean();
    cpuHz_    = (long long)(r.u64() & 0x7FFFFFFFFFFFFFFFull);
    if (!cpuHz_) cpuHz_ = 1;
    anchorT_ = r.u64();
    anchorC_ = r.u64();
    anchorR_ = r.u64() % (uint64_t)cpuHz_;

    events_.clear();
    phase_ = sum_ = 0;
    Sound s;
    r.raw(s.reg, sizeof s.reg);
    for (int i = 0; i < 14; ++i) s.reg[i] &= kRegMask[i];
    s.clk  = r.u64();
    s.sub  = r.u8() % kTick;
    s.half = r.boolean();
    for (int i = 0; i < 3; ++i) {
        s.tone[i].n = r.u32();
        s.high[i]   = r.boolean();
    }
    s.noise.n = r.u32();
    s.shift   = r.u32() & kNoiseLength;
    if (!s.shift) s.shift = 1;  // a register of zeros would never make noise again
    s.env.n  = r.u32();
    s.step   = r.u8() & 0x0F;
    s.up     = r.boolean();
    s.held   = r.boolean();
    s.holdAt = r.u8() & 0x0F;
    s_       = s;
    followPins();
}

} // namespace altair
