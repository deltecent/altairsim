#include "chips/mc6852.h"

#include "core/statefile.h"

#include <algorithm>

namespace altair {

namespace {

// ---- control 1 (reference/Motorola 6852.md 2) ----
constexpr uint8_t kAcShift   = 6;
constexpr uint8_t kRIE       = 0x20;
constexpr uint8_t kTIE       = 0x10;
constexpr uint8_t kClearSync = 0x08;
constexpr uint8_t kStripSync = 0x04;
constexpr uint8_t kTxRs      = 0x02;
constexpr uint8_t kRxRs      = 0x01;

// ---- control 2 ----
constexpr uint8_t kEIE       = 0x80;
constexpr uint8_t kTxSync    = 0x40;
constexpr uint8_t kOneByte   = 0x04;
constexpr uint8_t kPC2       = 0x02;
constexpr uint8_t kPC1       = 0x01;

// ---- control 3 ----
constexpr uint8_t kCTUF      = 0x08;
constexpr uint8_t kClearCts  = 0x04;
constexpr uint8_t kOneSync   = 0x02;
constexpr uint8_t kExternal  = 0x01;

// ---- status ----
constexpr uint8_t kIRQ       = 0x80;
constexpr uint8_t kPE        = 0x40;
constexpr uint8_t kOvrn      = 0x20;
constexpr uint8_t kTUF       = 0x10;
constexpr uint8_t kCTS       = 0x08;
constexpr uint8_t kDCD       = 0x04;
constexpr uint8_t kTDRA      = 0x02;
constexpr uint8_t kRDA       = 0x01;

// ---- the word lengths, by WS3 to WS1 ----
enum class Parity : uint8_t { None, Even, Odd };
struct Word {
    int    bits;
    Parity parity;
};
constexpr Word kWords[8] = {
    {6, Parity::Even}, {6, Parity::Odd}, {7, Parity::None}, {8, Parity::None},
    {7, Parity::Even}, {7, Parity::Odd}, {8, Parity::Even}, {8, Parity::Odd},
};

const Word& wordOf(uint8_t c2) { return kWords[(c2 >> 3) & 7]; }

constexpr uint16_t ones(int bits) { return (uint16_t)((1u << bits) - 1); }

} // namespace

// ---------------------------------------------------------------------------
// The format
// ---------------------------------------------------------------------------
int  Mc6852::dataBits() const { return wordOf(c2_).bits; }
bool Mc6852::hasParity() const { return wordOf(c2_).parity != Parity::None; }
int  Mc6852::frameBits() const { return dataBits() + (hasParity() ? 1 : 0); }

uint8_t Mc6852::parityBit(uint8_t data) const {
    uint8_t odd = 0;  // 1 when the data has an odd number of ones
    for (int i = 0; i < dataBits(); ++i) odd ^= (uint8_t)((data >> i) & 1);
    return wordOf(c2_).parity == Parity::Odd ? (uint8_t)(odd ^ 1) : odd;
}

uint16_t Mc6852::addParity(uint8_t data) const {
    const uint16_t d = (uint16_t)(data & ones(dataBits()));
    return hasParity() ? (uint16_t)(d | (parityBit(data) << dataBits())) : d;
}

// ---------------------------------------------------------------------------
// Reset
// ---------------------------------------------------------------------------
void Mc6852::reset() {
    // Only the bits that the data sheet lists. It says nothing about the others.
    c1_ |= kTxRs | kRxRs;
    c2_ &= (uint8_t)~(kEIE | kPC2 | kPC1);
    c3_ &= (uint8_t)~kExternal;
    clearReceiver();
    clearTransmitter();
}

void Mc6852::dropSync() { synced_ = half_ = false; }

void Mc6852::clearReceiver() {
    dropSync();
    match_ = false;
    rxN_   = 0;
    ovrn_ = ovrnSeen_ = false;
    dcdRose_ = dcdSeen_ = false;
}

void Mc6852::clearTransmitter() {
    txN_     = 0;
    tuf_     = false;
    ctsRose_ = false;
}

// ---------------------------------------------------------------------------
// The pins
// ---------------------------------------------------------------------------
void Mc6852::setDcd(bool high) {
    if (high && !dcd_) {
        dropSync();
        match_ = false;
        if (!(c1_ & kRxRs)) {  // Rx Rs holds the stored event clear
            dcdRose_ = true;
            dcdSeen_ = false;
        }
    }
    dcd_ = high;
}

void Mc6852::setCts(bool high) {
    if (high && !cts_ && !(c1_ & kTxRs)) ctsRose_ = true;
    cts_ = high;
}

bool Mc6852::smDtr() const {
    if (c2_ & kPC2) return false;
    return (c2_ & kPC1) ? match_ : true;
}

// ---------------------------------------------------------------------------
// Status and IRQ
// ---------------------------------------------------------------------------
bool Mc6852::external() const { return (c3_ & kExternal) != 0; }
bool Mc6852::receiverStopped() const { return (c1_ & kRxRs) || dcd_; }

bool Mc6852::synced() const {
    if (receiverStopped() || (c1_ & kClearSync)) return false;
    return external() || synced_;
}

bool Mc6852::rda() const { return rxN_ >= ((c2_ & kOneByte) ? 1 : 2); }

bool Mc6852::tdra() const {
    // With internal sync, Tx Rs and CTS* high hold this bit at 0 whatever the FIFO has.
    if (!external() && ((c1_ & kTxRs) || cts_)) return false;
    return txN_ <= ((c2_ & kOneByte) ? kDepth - 1 : kDepth - 2);
}

bool Mc6852::parityErr() const { return rxN_ > 0 && rxPe_[0]; }

bool Mc6852::irq() const {
    if ((c1_ & kRIE) && rda()) return true;
    if ((c1_ & kTIE) && tdra()) return true;
    // The stored CTS* and DCD* events, and not the pins: a pin that stays high does not
    // raise IRQ again after software has cleared the event.
    return (c2_ & kEIE) && (parityErr() || ovrn_ || tuf_ || ctsRose_ || dcdRose_);
}

uint8_t Mc6852::status() const {
    uint8_t s = 0;
    if (irq()) s |= kIRQ;
    if (parityErr()) s |= kPE;
    if (ovrn_) s |= kOvrn;
    if (tuf_) s |= kTUF;
    if (ctsRose_ || cts_) s |= kCTS;
    if (dcdRose_ || dcd_) s |= kDCD;
    if (tdra()) s |= kTDRA;
    if (rda()) s |= kRDA;
    return s;
}

// ---------------------------------------------------------------------------
// The bus
// ---------------------------------------------------------------------------
uint8_t Mc6852::peek(bool rs) const {
    if (!rs) return status();
    return rxN_ > 0 ? rx_[0] : rxLast_;
}

uint8_t Mc6852::read(bool rs) {
    const uint8_t v = peek(rs);
    if (!rs) {
        // Not a change that the next status read can see. It arms the clear.
        dcdSeen_  = dcdRose_;
        ovrnSeen_ = ovrn_;
        return v;
    }
    if (rxN_ > 0) {
        rxLast_ = v;
        std::copy(rx_.begin() + 1, rx_.end(), rx_.begin());
        std::copy(rxPe_.begin() + 1, rxPe_.end(), rxPe_.begin());
        --rxN_;
    }
    if (dcdSeen_) dcdRose_ = dcdSeen_ = false;
    if (ovrnSeen_) ovrn_ = ovrnSeen_ = false;
    return v;
}

void Mc6852::write(bool rs, uint8_t v) {
    if (!rs) {
        writeControl1(v);
        return;
    }
    switch (c1_ >> kAcShift) {
    case 0: c2_ = v; break;
    case 1: writeControl3(v); break;
    case 2: sync_ = v; break;
    default:
        // A write goes into the input register. If that one is full, its byte is lost.
        if (txN_ < kDepth) ++txN_;
        tx_[(size_t)(txN_ - 1)] = v;
        break;
    }
}

void Mc6852::writeControl1(uint8_t v) {
    const bool txRsRises = (v & kTxRs) && !(c1_ & kTxRs);
    c1_ = v;
    if (v & kRxRs) clearReceiver();
    if (v & kClearSync) dropSync();
    // Once, when the bit goes to 1. The FIFO takes data again one E pulse later, so software
    // can load it and then release the transmitter.
    if (txRsRises) clearTransmitter();
}

void Mc6852::writeControl3(uint8_t v) {
    if (v & kCTUF) tuf_ = false;
    if (v & kClearCts) ctsRose_ = false;
    c3_ = (uint8_t)(v & (kOneSync | kExternal));
}

// ---------------------------------------------------------------------------
// The line
// ---------------------------------------------------------------------------
void Mc6852::receive(uint16_t frame) {
    match_ = false;
    if (receiverStopped()) return;

    // The sync code is at most 8 bits. In the 6-bit and 7-bit parity formats it covers the
    // parity position too, and in the 9-bit formats the parity bit is not looked at.
    const uint16_t mask = ones(std::min(frameBits(), 8));
    match_ = ((frame ^ sync_) & mask) == 0;

    if (c1_ & kClearSync) return;  // the match output works, and the search does not

    if (!external() && !synced_) {
        // The characters that establish sync never reach the FIFO.
        if (!match_) {
            half_ = false;
        } else if ((c3_ & kOneSync) || half_) {
            synced_ = true;
            half_   = false;
        } else {
            half_ = true;
        }
        return;
    }

    if (match_ && (c1_ & kStripSync)) return;

    const uint8_t data = (uint8_t)(frame & ones(dataBits()));
    const bool    pe   = hasParity() && ((frame >> dataBits()) & 1) != parityBit(data);
    if (rxN_ < kDepth) {
        ++rxN_;
    } else {
        ovrn_     = true;   // the new character goes over the one in the input register
        ovrnSeen_ = false;
    }
    rx_[(size_t)(rxN_ - 1)]   = data;
    rxPe_[(size_t)(rxN_ - 1)] = pe;
}

uint16_t Mc6852::transmit() {
    const uint16_t mark = ones(frameBits());
    if ((c1_ & kTxRs) || cts_) return mark;

    if (txN_ > 0) {
        const uint8_t v = tx_[0];
        std::copy(tx_.begin() + 1, tx_.end(), tx_.begin());
        --txN_;
        return addParity(v);
    }

    // Underflow. With Tx Sync = 0 nothing records it.
    if (!(c2_ & kTxSync)) return mark;
    tuf_ = true;
    // The sync code fills the whole character, with no parity bit made for it, except in the
    // 9-bit formats.
    return frameBits() > 8 ? addParity(sync_) : (uint16_t)(sync_ & mark);
}

// ---------------------------------------------------------------------------
// The snapshot
// ---------------------------------------------------------------------------
void Mc6852::serialize(StateWriter& w) const {
    w.u8(c1_);
    w.u8(c2_);
    w.u8(c3_);
    w.u8(sync_);
    w.raw(rx_.data(), rx_.size());
    for (bool b : rxPe_) w.boolean(b);
    w.raw(tx_.data(), tx_.size());
    w.u8((uint8_t)rxN_);
    w.u8((uint8_t)txN_);
    w.u8(rxLast_);
    w.boolean(synced_);
    w.boolean(half_);
    w.boolean(match_);
    w.boolean(dcd_);
    w.boolean(cts_);
    w.boolean(dcdRose_);
    w.boolean(dcdSeen_);
    w.boolean(ctsRose_);
    w.boolean(ovrn_);
    w.boolean(ovrnSeen_);
    w.boolean(tuf_);
}

void Mc6852::deserialize(StateReader& r) {
    c1_   = r.u8();
    c2_   = r.u8();
    c3_   = r.u8();
    sync_ = r.u8();
    r.raw(rx_.data(), rx_.size());
    for (bool& b : rxPe_) b = r.boolean();
    r.raw(tx_.data(), tx_.size());
    rxN_      = std::min<int>(r.u8(), kDepth);  // a damaged file must not index past the end
    txN_      = std::min<int>(r.u8(), kDepth);
    rxLast_   = r.u8();
    synced_   = r.boolean();
    half_     = r.boolean();
    match_    = r.boolean();
    dcd_      = r.boolean();
    cts_      = r.boolean();
    dcdRose_  = r.boolean();
    dcdSeen_  = r.boolean();
    ctsRose_  = r.boolean();
    ovrn_     = r.boolean();
    ovrnSeen_ = r.boolean();
    tuf_      = r.boolean();
}

} // namespace altair
