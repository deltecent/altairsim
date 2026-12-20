#include "chips/intel8255.h"

#include "core/statefile.h"

namespace altair {

namespace {

// ---- the mode word (reference/Intel 8255.md 3): a 1 makes the port an input ----
constexpr uint8_t kModeSet = 0x80;
constexpr uint8_t kModeA   = 0x60;  // 00 mode 0, 01 mode 1, 1X mode 2
constexpr uint8_t kModeA1  = 0x20;
constexpr uint8_t kInA     = 0x10;
constexpr uint8_t kInCHi   = 0x08;
constexpr uint8_t kModeB1  = 0x04;
constexpr uint8_t kInB     = 0x02;
constexpr uint8_t kInCLo   = 0x01;

// All four inputs, in mode 0.
constexpr uint8_t kAllInputs = kModeSet | kInA | kInCHi | kInB | kInCLo;

// ---- port C in mode 1 (reference/Intel 8255.md 6 and 7) ----
constexpr uint8_t kIntrB = 0x01;
constexpr uint8_t kFullB = 0x02;  // IBF B or OBF* B
constexpr uint8_t kLineB = 0x04;  // STB* B or ACK* B
constexpr uint8_t kIntrA = 0x08;
constexpr uint8_t kStbA  = 0x10;
constexpr uint8_t kIbfA  = 0x20;
constexpr uint8_t kAckA  = 0x40;
constexpr uint8_t kObfA  = 0x80;

void put(uint8_t& v, uint8_t bit, bool on) {
    v = on ? (uint8_t)(v | bit) : (uint8_t)(v & ~bit);
}

} // namespace

void Intel8255::reset() {
    control_ = kAllInputs;
    outA_ = outB_ = outC_ = 0;
    a_ = b_ = Strobed{};
}

bool Intel8255::strobedA() const { return (control_ & kModeA) == kModeA1; }
bool Intel8255::strobedB() const { return (control_ & kModeB1) != 0; }

uint8_t Intel8255::lineA() const { return (control_ & kInA) ? kStbA : kAckA; }

// An input is ready when its latch is full, an output when its buffer is empty.
bool Intel8255::intrA() const {
    return strobedA() && a_.inte && (pinC & lineA()) && a_.full == ((control_ & kInA) != 0);
}

bool Intel8255::intrB() const {
    return strobedB() && b_.inte && (pinC & kLineB) && b_.full == ((control_ & kInB) != 0);
}

// The handshake inputs are levels. While STB* is low the latch is open and IBF stays high.
// While ACK* is low OBF* stays high.
void Intel8255::settle() {
    if (strobedA() && !(pinC & lineA())) {
        a_.full = (control_ & kInA) != 0;
        if (a_.full) a_.latch = pinA;
    }
    if (strobedB() && !(pinC & kLineB)) {
        b_.full = (control_ & kInB) != 0;
        if (b_.full) b_.latch = pinB;
    }
}

void Intel8255::setPinC(uint8_t v) {
    settle();  // a strobe that ends now closes the latch on the data of this moment
    pinC = v;
    settle();
}

uint8_t Intel8255::portC(bool status) const {
    uint8_t hi = (control_ & kInCHi) ? pinC : outC_;
    uint8_t lo = (control_ & kInCLo) ? pinC : outC_;
    uint8_t v  = (uint8_t)((hi & 0xF0) | (lo & 0x0F));

    if (strobedA()) {
        const bool in = (control_ & kInA) != 0;
        put(v, kIntrA, intrA());
        put(v, in ? kIbfA : kObfA, a_.full == in);
        put(v, lineA(), status ? a_.inte : (pinC & lineA()) != 0);
    }
    if (strobedB()) {
        const bool in = (control_ & kInB) != 0;
        put(v, kIntrB, intrB());
        put(v, kFullB, b_.full == in);
        put(v, kLineB, status ? b_.inte : (pinC & kLineB) != 0);
    }
    return v;
}

uint8_t Intel8255::peek(uint8_t reg) const {
    switch (reg & 3) {
    case 0:
        if (!(control_ & kInA)) return outA_;
        return strobedA() && (pinC & kStbA) ? a_.latch : pinA;
    case 1:
        if (!(control_ & kInB)) return outB_;
        return strobedB() && (pinC & kLineB) ? b_.latch : pinB;
    case 2: return portC(true);
    default: return 0xFF;  // not readable: the data bus stays 3-state
    }
}

uint8_t Intel8255::read(uint8_t reg) {
    const uint8_t v = peek(reg);
    if ((reg & 3) == 0 && strobedA() && (control_ & kInA)) a_.full = false;
    if ((reg & 3) == 1 && strobedB() && (control_ & kInB)) b_.full = false;
    settle();
    return v;
}

void Intel8255::write(uint8_t reg, uint8_t v) {
    switch (reg & 3) {
    case 0:
        outA_ = v;
        if (strobedA() && !(control_ & kInA)) a_.full = true;
        break;
    case 1:
        outB_ = v;
        if (strobedB() && !(control_ & kInB)) b_.full = true;
        break;
    case 2:
        // With group A in mode 1, only a bit set or reset reaches the free lines of C upper.
        outC_ = strobedA() ? (uint8_t)((outC_ & 0xF0) | (v & 0x0F)) : v;
        break;
    default:
        if (v & kModeSet) {
            control_ = v;
            outA_ = outB_ = outC_ = 0;  // a mode set resets all the output registers
            a_ = b_ = Strobed{};        // and the status flip-flops
        } else {
            const uint8_t bit = (uint8_t)(1u << ((v >> 1) & 7));
            const bool    on  = (v & 1) != 0;
            if (strobedA() && bit == lineA()) a_.inte = on;
            else if (strobedB() && bit == kLineB) b_.inte = on;
            else put(outC_, bit, on);
        }
        break;
    }
    settle();
}

void Intel8255::serialize(StateWriter& w) const {
    w.u8(control_);
    w.u8(outA_);
    w.u8(outB_);
    w.u8(outC_);
    for (const Strobed* g : {&a_, &b_}) {
        w.u8(g->latch);
        w.boolean(g->full);
        w.boolean(g->inte);
    }
}

void Intel8255::deserialize(StateReader& r) {
    control_ = r.u8();
    outA_    = r.u8();
    outB_    = r.u8();
    outC_    = r.u8();
    for (Strobed* g : {&a_, &b_}) {
        g->latch = r.u8();
        g->full  = r.boolean();
        g->inte  = r.boolean();
    }
}

} // namespace altair
