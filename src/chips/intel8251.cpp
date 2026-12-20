#include "chips/intel8251.h"

#include "core/clock.h"
#include "core/statefile.h"

#include <bit>
#include <utility>

namespace altair {

namespace {

// ---- COMMAND word bits (control write, when NOT expecting a mode word) ----
// D0 (TxEN) and D4 (ER) are not named here: TxEN does not gate the status TxRDY bit
// (which means "buffer empty"; see txReady), and ER resets PE/OE/FE, which we never
// set.
constexpr uint8_t kDTR  = 0x02;  // /DTR output (1 = asserted low)
constexpr uint8_t kRxE  = 0x04;  // receive enable
constexpr uint8_t kSBRK = 0x08;  // send break
constexpr uint8_t kRTS  = 0x20;  // /RTS output (1 = asserted low)
constexpr uint8_t kIR   = 0x40;  // internal reset -> back to expecting a mode word
constexpr uint8_t kEH   = 0x80;  // enter hunt mode (synchronous mode only)

// ---- MODE word bits that only synchronous mode has ----
constexpr uint8_t kSingleSync   = 0x40;
constexpr uint8_t kExternalSync = 0x80;

// ---- STATUS byte bits ----
constexpr uint8_t kTxRDY   = 0x01;
constexpr uint8_t kRxRDY   = 0x02;
constexpr uint8_t kTxEMPTY = 0x04;
// D3 PE, D4 OE, D5 FE report line noise. There is no line to have noise on -- a
// ByteStream delivers the byte that was sent or nothing -- so they are always zero,
// the same stance the Mc6850 and Uart1602 take (and for the same reason: inventing a
// framing error means inventing a noise probability, DESIGN.md 0.1). If a real serial-port endpoint ever lands, those become real events and
// come from the place that knows -- not from here.
constexpr uint8_t kSYNDET = 0x40;
constexpr uint8_t kDSR    = 0x80;

// The parity bit a real 8251 would append: even parity makes the total number of 1s
// even, odd parity makes it odd. Only reached when the guest programs parity on (the
// SD monitor does not), but modeled correctly so the DSR line is right if it does.
bool parityBit(uint8_t data, int nbits, LineParity p) {
    int ones = std::popcount((unsigned)(data & ((1u << nbits) - 1)));
    bool even = (ones & 1) != 0;         // true if an odd count -> even-parity bit is 1
    return p == LineParity::Even ? even : !even;
}

} // namespace

// ---------------------------------------------------------------------------
// The MODE word, decoded. Async layout [S2 S1 | EP PEN | L2 L1 | B2 B1]. In synchronous
// mode B2 B1 are 00, and the top two bits are [external sync | single SYNC character].
// ---------------------------------------------------------------------------
int Intel8251::dataBits() const { return 5 + ((mode_ >> 2) & 0x03); }

LineParity Intel8251::parity() const {
    if (!(mode_ & 0x10)) return LineParity::None;         // PEN
    return (mode_ & 0x20) ? LineParity::Even : LineParity::Odd;  // EP
}

int Intel8251::stopBits() const {
    // 00 invalid, 01 = 1, 10 = 1.5, 11 = 2. The bit-count rounds 1.5 up to 2; the
    // stop bits are all mark, so this only affects how long a character occupies the
    // line, never the DSR line model.
    switch ((mode_ >> 6) & 0x03) {
    case 0x02:
    case 0x03: return 2;
    default:   return 1;
    }
}

int Intel8251::bitsPerChar() const {
    const int bits = dataBits() + (parity() == LineParity::None ? 0 : 1);
    return synchronous() ? bits : 1 + bits + stopBits();  // no start or stop bits in sync
}

// The B2 B1 field. Synchronous mode (00) takes one bit from each clock, as a factor of 1 does.
int Intel8251::clockFactor() const {
    switch (mode_ & 0x03) {
    case 0x00:
    case 0x01: return 1;
    case 0x03: return 64;
    default:   return 16;
    }
}

LineParams Intel8251::params() const {
    LineParams p;
    p.baud     = txcHz > 0 ? baud * 16 / clockFactor() : baud;
    p.dataBits = dataBits();
    p.stopBits = stopBits();
    p.parity   = parity();
    return p;
}

uint64_t Intel8251::bitTStates(const Clock& clk) const {
    if (txcHz > 0) return clk.tStatesPer(txcHz) * (uint64_t)clockFactor();
    return baud > 0 ? clk.tStatesPer(baud) : 0;
}

uint64_t Intel8251::charTStates(const Clock& clk) const {
    return bitTStates(clk) * (uint64_t)bitsPerChar();
}

// PUSH THE CARD'S STRAP AND THE GUEST'S FRAME AT THE WIRE. Ignored by every endpoint
// but a real serial port. If the host refuses (a cable that cannot do the rate), say
// so once and go on running at the strap -- the strap is what the guest can measure.
//
// A host serial port has no synchronous mode, so in that mode it keeps the frame it had.
void Intel8251::programLine() {
    if (synchronous()) return;
    std::string err;
    if (stream_->setParams(params(), err)) return;
    log_.push_back(name_ + ": " + err);
}

void Intel8251::connect(std::unique_ptr<ByteStream> s) {
    stream_ = std::move(s);   // the line is taken as it is -- no transform chain (the
    programLine();            // console owns that, DESIGN.md 7.2)
    driveControl();
}

void Intel8251::disconnect() { connect(std::make_unique<NullStream>()); }

std::vector<std::string> Intel8251::drainLog() {
    auto out = std::move(log_);
    log_.clear();
    return out;
}

void Intel8251::driveControl() {
    LineControl c;
    c.rts = (command_ & kRTS) != 0;
    c.dtr = (command_ & kDTR) != 0;   // the 8251 HAS a DTR pin, unlike the 6850
    c.brk = (command_ & kSBRK) != 0;
    stream_->setControl(c);
}

// ---------------------------------------------------------------------------
// D7, THE DSR BIT, WHEN THE CARD HAS STRAPPED RxD TO IT.
//
// The receive frame is on the line for one character-time after it starts. During it,
// D7 mirrors the serial line: the 8251's /DSR pin is active-low and the SBC's RxD
// idles marking (high), so a start bit (space, low) ASSERTS /DSR -> D7 = 1, and a mark
// bit -> D7 = 0. The bits are LSB-first, so the monitor timing the first low run after
// a CR (0x0D, bit0 = 1) measures exactly the start bit. Everything here is in emulated
// T-states, so the monitor's IN-loop crosses the bit boundaries correctly even flat
// out. See reference/Intel 8251 USART.md and the board reference.
// ---------------------------------------------------------------------------
bool Intel8251::dsrBit(const Clock& clk) const {
    if (dsrSrc == DsrSource::Line) return stream_->status().dsr;
    if (dsrSrc != DsrSource::FollowRxD) return false;
    if (!rxActive_) return false;                     // idle: line marking, /DSR negated
    uint64_t bit = bitTStates(clk);
    if (bit == 0) return false;

    uint64_t i = (clk.now() - rxStart_) / bit + (synchronous() ? 1 : 0);
    if (i == 0) return true;                          // start bit: space -> D7 = 1

    int nd = dataBits();
    if ((int)i <= nd) {                               // data bit i-1, LSB-first
        bool line = ((rxPending_ >> (i - 1)) & 1) != 0;
        return !line;                                 // mark(1)->0, space(0)->1
    }
    if (parity() != LineParity::None && (int)i == nd + 1) {
        return !parityBit(rxPending_, nd, parity());
    }
    return false;                                     // stop bit(s): mark -> D7 = 0
}

// ---------------------------------------------------------------------------
// Advance the receiver. A frame is clocked in over a whole character-time; only when
// it finishes does RxRDY rise and the byte become readable.
//
// It does NOT synthesize overrun. A new frame starts only when the register is free
// (!rxRdy_), so a byte the guest has not read waits in the flow-controlled stream
// rather than being lost -- the same decision, and the same reasoning, as Mc6850::poll.
// ---------------------------------------------------------------------------
void Intel8251::poll(const Clock& clk) {
    uint64_t now = clk.now();

    if (txHeld_ && !clockStopped) {
        txHeld_ = false;
        writeData(txHeldByte_, clk);
    }

    // A frame that has finished arriving lands in the receive register.
    if (rxActive_ && now >= rxDoneAt_) {
        rxActive_ = false;
        if (hunt_) {
            if (hunted(rxPending_)) synDet_ = true;  // and the SYNC character is dropped too
        } else {
            rxData_ = rxPending_;
            rxRdy_  = true;
        }
        rxNextAt_ = rxDoneAt_;   // the next character cannot begin before this one ended
    }

    // ...and if the register is free and a byte is waiting on the line, start its frame.
    if (!clockStopped && !rxActive_ && !rxRdy_ && now >= rxNextAt_ && (command_ & kRxE) &&
        stream_->readable()) {
        uint8_t b = 0;
        if (stream_->read(&b, 1) == 1) {
            rxPending_ = b;
            rxStart_   = now;
            rxDoneAt_  = now + charTStates(clk);
            rxActive_  = true;
            ++rxCount_;  // a byte crossed the wire -- the run loop's proof this line is live
        }
    }
}

// HUNT MODE. Characters are compared with the SYNC characters and dropped, until one matches,
// or two in a row for double sync. With external sync only the SYNDET pin ends the hunt.
bool Intel8251::hunted(uint8_t b) {
    if (mode_ & kExternalSync) return false;
    const uint8_t mask  = (uint8_t)((1u << dataBits()) - 1);
    const auto    match = [&](uint8_t sync) { return ((b ^ sync) & mask) == 0; };
    if (!(mode_ & kSingleSync) && !(syncHalf_ && match(sync_[1]))) {
        syncHalf_ = match(sync_[0]);
        return false;
    }
    if (!match(sync_[1])) return false;
    hunt_ = syncHalf_ = false;
    return true;
}

bool Intel8251::rxWaiting() const {
    return !clockStopped && !rxActive_ && !rxRdy_ && (command_ & kRxE) && stream_->readable();
}

bool Intel8251::txReady(const Clock& clk) const {
    // Buffer-empty, and the far end has somewhere to put the byte. The status TxRDY is
    // the "holding register free" meaning the monitor's transmit poll (IN 7D / AND 1)
    // waits on; it is not gated by TxEN here.
    return !txHeld_ && tx_.holdEmpty(clk.now()) && stream_->writable();
}

// TxEMPTY: the shift register has finished too -- the last character has left the wire.
bool Intel8251::txEmpty(const Clock& clk) const {
    return !txHeld_ && tx_.lineIdle(clk.now());
}

uint8_t Intel8251::statusByte(const Clock& clk) const {
    uint8_t s = 0;
    if (txReady(clk)) s |= kTxRDY;
    if (rxRdy_)       s |= kRxRDY;
    if (txEmpty(clk)) s |= kTxEMPTY;
    if (synDet_)      s |= kSYNDET;
    if (dsrBit(clk))  s |= kDSR;
    return s;
}

uint8_t Intel8251::readStatus(const Clock& clk) {
    poll(clk);
    if (!rxRdy_) ++emptyPolls_;  // the guest asked and there was no byte: it is waiting
    const uint8_t s = statusByte(clk);
    synDet_ = false;  // the read resets SYNDET
    return s;
}

uint8_t Intel8251::readData(const Clock& clk) {
    poll(clk);
    rxRdy_ = false;   // reading the data register clears RxRDY
    return rxData_;
}

void Intel8251::writeData(uint8_t v, const Clock& clk) {
    if (clockStopped) {
        txHeld_     = true;
        txHeldByte_ = v;
        return;
    }
    stream_->write(&v, 1);
    stream_->flush();
    // Into the holding register, and on to the shift register as soon as that is free.
    // TxRDY is a deadline, not a flag: it falls only while a byte waits behind another.
    tx_.load(clk.now(), charTStates(clk), 0);  // no transfer delay given (twostagetx.h)
}

// ---------------------------------------------------------------------------
// THE WRITE-TARGET STATE MACHINE. One control address, disambiguated by state:
// the first control write after a reset is the MODE word; one or two SYNC characters follow
// it in synchronous mode; every write after that is a COMMAND word; a COMMAND with the
// internal-reset bit rewinds to expecting a MODE.
//
// A SYNC character is data here, so a 40 in that place resets nothing. That is why a driver
// that does not know the chip's state writes fillers before its internal reset.
// ---------------------------------------------------------------------------
void Intel8251::writeControl(uint8_t v, const Clock& clk) {
    (void)clk;
    switch (next_) {
    case Next::Mode:
        mode_ = v;
        next_ = synchronous() ? Next::Sync1 : Next::Command;
        programLine();   // the MODE word IS the frame on the wire
        return;
    case Next::Sync1:
        sync_[0] = sync_[1] = v;
        next_ = (mode_ & kSingleSync) ? Next::Command : Next::Sync2;
        return;
    case Next::Sync2:
        sync_[1] = v;
        next_    = Next::Command;
        return;
    case Next::Command: break;
    }

    command_ = v;
    if (v & kIR) {  // internal reset: the next control write is a MODE
        next_ = Next::Mode;
        hunt_ = syncHalf_ = synDet_ = false;
    } else if ((v & kEH) && synchronous()) {
        hunt_     = true;
        syncHalf_ = false;
    }
    // ER (v & kER) clears PE/OE/FE -- we model none, so there is nothing to clear.
    // TxEN/RxE latch in command_ and gate tx/rx.
    driveControl();                   // RTS/DTR/BREAK are pins; drive them now
}

// POWER-ON. A known-good state, expecting a mode word, endpoint still connected. The
// 8251's RESET pin is not modeled as a card-driven bus reset (the monitor always
// reprograms the chip) -- see the board's reset().
void Intel8251::powerOn(const Clock& clk) {
    next_       = Next::Mode;
    sync_[0] = sync_[1] = 0;
    hunt_ = syncHalf_ = synDet_ = false;
    mode_       = 0x4E;   // a sane default frame (8N1 x16) until the guest programs one
    command_    = 0;
    rxData_ = rxPending_ = 0;
    rxRdy_ = rxActive_ = false;
    rxStart_ = rxDoneAt_ = 0;
    tx_.reset(clk.now());
    txHeld_ = false;
    rxNextAt_ = clk.now();
    driveControl();       // control_ is 0: RTS/DTR negated, no break
    programLine();
}

// ---------------------------------------------------------------------------
// Reflection -- the unit properties the board presents under its serial unit.
// ---------------------------------------------------------------------------
std::vector<Property> Intel8251::properties(const EndpointResolver& resolve) {
    std::vector<Property> p;
    {
        Property x;
        x.name  = "baud";
        x.help  = "Line rate. On the SBC the CTC generates it; here it paces the receive "
                  "line and sizes the auto-baud bit. No free-running setting (min 50)";
        x.kind  = Kind::Int;
        x.radix = 10;
        x.min   = 50;
        x.max   = 76800;
        x.unit  = "baud";
        x.get   = [this] { return Value::ofInt(baud); };
        x.set   = [this](const Value& v, std::string&) {
            baud = v.i();
            programLine();
            return true;
        };
        p.push_back(std::move(x));
    }
    // NOTE: the /DSR source is NOT a property here. On a real card /DSR is either a
    // modem line or -- on the SBC-200 -- a JUMPER strapping RxD to it. That jumper is a
    // fact about the CARD, so the owning board owns the knob (SbcBoard's `rxd2dsr`) and
    // sets dsrSrc; the chip only implements the pin (dsrBit()). This mirrors the 6850's
    // dcd/cts PinStraps, which the board sets and the chip honors.
    p.push_back(irqJumperProperty(
        "interrupt", "Where this port's IRQ is jumpered: none | int | vi0..vi7 "
                     "(decoded; not yet honored)",
        jumper));
    {
        Property x;
        x.name = "connect";
        x.help = "The endpoint on the other end of the line (CONNECT sets this)";
        x.kind = Kind::Str;
        x.get  = [this] { return Value::ofStr(stream_->describe()); };
        x.set  = [this, resolve](const Value& v, std::string& err) {
            if (!resolve) {
                err = "no endpoint resolver installed";
                return false;
            }
            auto s = resolve(v.s(), err);
            if (!s) return false;
            connect(std::move(s));
            return true;
        };
        p.push_back(std::move(x));
    }
    return p;
}

void Intel8251::serialize(StateWriter& w) const {
    w.u8((uint8_t)next_);
    w.u8(mode_);
    w.u8(command_);
    w.u8(rxData_);
    w.boolean(rxRdy_);
    w.u8(rxPending_);
    w.boolean(rxActive_);
    w.u64(rxStart_);
    w.u64(rxDoneAt_);
    w.u64(rxNextAt_);
    w.u64(rxCount_);
    tx_.serialize(w);
    w.boolean(txHeld_);
    w.u8(txHeldByte_);
    w.u8(sync_[0]);
    w.u8(sync_[1]);
    w.boolean(hunt_);
    w.boolean(syncHalf_);
    w.boolean(synDet_);
}

void Intel8251::deserialize(StateReader& r) {
    next_       = (Next)(r.u8() & 0x03);
    mode_       = r.u8();
    command_    = r.u8();
    rxData_     = r.u8();
    rxRdy_      = r.boolean();
    rxPending_  = r.u8();
    rxActive_   = r.boolean();
    rxStart_    = r.u64();
    rxDoneAt_   = r.u64();
    rxNextAt_   = r.u64();
    rxCount_    = r.u64();
    tx_.deserialize(r);
    txHeld_     = r.boolean();
    txHeldByte_ = r.u8();
    sync_[0]    = r.u8();
    sync_[1]    = r.u8();
    hunt_       = r.boolean();
    syncHalf_   = r.boolean();
    synDet_     = r.boolean();
}

} // namespace altair
