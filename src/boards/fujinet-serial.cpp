#include "boards/fujinet-serial.h"

#include "core/statefile.h"

#include <algorithm>
#include <utility>

namespace altair {

namespace {

// The control register.
constexpr uint8_t kMasterReset = 0x03;
constexpr uint8_t kRxIrq       = 0x80;
constexpr uint8_t kTxMask      = 0x60;
constexpr uint8_t kTxIrq       = 0x20;

}  // namespace

FujiSerial::FujiSerial() {
    line(Modem).packet    = 64;
    line(Modem).pauseMs   = 5;
    line(Printer).packet  = 256;
    line(Printer).pauseMs = 50;
    line(Printer).lines   = true;
}

uint8_t FujiSerial::Line::status() const {
    uint8_t v = 0;
    if (!rx.empty()) v |= kReceived;
    if (room()) v |= kRoom;
    if (overrun) v |= kOverrun;
    const bool rxIrq = (control & kRxIrq) && (v & (kReceived | kOverrun));
    const bool txIrq = (control & kTxMask) == kTxIrq && (v & kRoom);
    if (rxIrq || txIrq) v |= kIrq;
    return v;
}

void FujiSerial::Line::close() {
    if (open == 0) return;
    complete.push_back(static_cast<uint16_t>(open));
    open = 0;
}

uint8_t FujiSerial::read(int reg) {
    Line& l = line((static_cast<unsigned>(reg) >> 1) & 1u);
    if ((reg & 1) == 0) return l.status();
    l.overrun = false;
    if (!l.rx.empty()) {
        l.last = l.rx.front();
        l.rx.pop_front();
    }
    return l.last;
}

void FujiSerial::write(int reg, uint8_t v, Time now) {
    Line& l = line((static_cast<unsigned>(reg) >> 1) & 1u);
    if ((reg & 1) == 0) {
        l.control = (v & kMasterReset) == kMasterReset ? 0 : v;
        return;
    }
    if (!l.room()) return;  // the guest did not look at the status
    if (l.paused(now)) l.close();
    l.tx.push_back(v);
    ++l.open;
    l.lastT = now.t;
    if (l.open == l.packet || (l.lines && v == '\n')) l.close();
}

// THE MODEM CANNOT BE TOLD TO WAIT. Its bytes come through the link that the disks use, so a
// guest that does not read them would stop its own disks.
void FujiSerial::receive(uint8_t b) {
    Line& l = line(Modem);
    if (l.rx.size() < kQueue) {
        l.rx.push_back(b);
        return;
    }
    l.overrun = true;
    ++lost_;
}

size_t FujiSerial::takeLost() { return std::exchange(lost_, 0); }

std::vector<uint8_t> FujiSerial::next(Channel c, Time now) {
    Line& l = line(c);
    if (l.paused(now)) l.close();
    if (l.complete.empty()) return {};
    const auto end = l.tx.begin() + l.complete.front();
    std::vector<uint8_t> packet(l.tx.begin(), end);
    l.tx.erase(l.tx.begin(), end);
    l.complete.pop_front();
    return packet;
}

void FujiSerial::finish() {
    for (Line& l : lines_) l.close();
}

// ---- SNAPSHOT and RESTORE ----

void FujiSerial::serialize(StateWriter& w) const {
    for (const Line& l : lines_) {
        w.u8(l.control);
        w.u8(l.last);
        w.boolean(l.overrun);
        w.u16(static_cast<uint16_t>(l.rx.size()));
        for (const uint8_t b : l.rx) w.u8(b);
        w.u16(static_cast<uint16_t>(l.complete.size()));
        for (const uint16_t n : l.complete) w.u16(n);
        w.u16(static_cast<uint16_t>(l.open));
        for (const uint8_t b : l.tx) w.u8(b);
        w.u64(l.lastT);
    }
}

void FujiSerial::deserialize(StateReader& r) {
    lost_ = 0;
    for (Line& l : lines_) {
        l.rx.clear();
        l.tx.clear();
        l.complete.clear();
        l.control = r.u8();
        l.last    = r.u8();
        l.overrun = r.boolean();
        for (size_t n = std::min<size_t>(r.u16(), kQueue); n > 0 && r.ok(); --n)
            l.rx.push_back(r.u8());
        // A packet has at least one byte and at most a full one, and all of them fit.
        bool   good  = true;
        size_t bytes = 0;
        for (size_t n = r.u16(); n > 0 && r.ok() && good; --n) {
            l.complete.push_back(r.u16());
            bytes += l.complete.back();
            good = l.complete.back() > 0 && l.complete.back() <= l.packet;
        }
        l.open = r.u16();
        bytes += l.open;
        good = good && l.open < l.packet && bytes <= kQueue + l.packet;
        for (; bytes > 0 && r.ok() && good; --bytes) l.tx.push_back(r.u8());
        l.lastT = r.u64();
        if (!good || !r.ok()) {
            l.tx.clear();
            l.complete.clear();
            l.open = 0;
        }
    }
}

}  // namespace altair
