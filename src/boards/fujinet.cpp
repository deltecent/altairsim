#include "boards/fujinet.h"

#include "core/bus.h"
#include "core/statefile.h"
#include "core/value.h"
#include "host/endpoint.h"
#include "host/stream.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <span>
#include <utility>

namespace altair {

namespace {

FujiNetBoard::EndpointResolver g_resolver;

uint64_t steadyNs() {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

// STATUS. Bits 6-1 never change: that pattern is how software finds the board.
constexpr uint8_t kSignature = 0x2C;
constexpr uint8_t kRxReady   = 0x80;
constexpr uint8_t kTxFull    = 0x01;

constexpr uint8_t kCtlFlush = 0x08;

}  // namespace

void FujiNetBoard::setResolver(EndpointResolver r) { g_resolver = std::move(r); }

FujiNetBoard::FujiNetBoard() : stream_(std::make_unique<NullStream>()) {
    tickZero_ = hostNs();
}

// Out of line: ByteStream is complete here.
FujiNetBoard::~FujiNetBoard() = default;

uint64_t FujiNetBoard::hostNs() const { return hostNs_ ? hostNs_() : steadyNs(); }

void FujiNetBoard::setHostNs(std::function<uint64_t()> f) {
    hostNs_   = std::move(f);
    tickZero_ = hostNs();
}

// ---- the bus ----

bool FujiNetBoard::decodes(const BusCycle& c) const {
    if (!enabled_) return false;
    if (c.type != Cycle::IoRead && c.type != Cycle::IoWrite) return false;
    return (c.port() & 0xFC) == port_;
}

uint8_t FujiNetBoard::read(const BusCycle& c) {
    switch (c.port() & 3) {
    case 0: return getc();
    case 1: return status();
    case 2: return tick();
    default: return 0xFF;
    }
}

void FujiNetBoard::write(const BusCycle& c) {
    switch (c.port() & 3) {
    case 0: putc(c.data); break;
    case 1: control(c.data); break;
    default: break;
    }
}

uint8_t FujiNetBoard::getc() {
    if (!toGuest_.empty()) {
        last_ = toGuest_.front();
        toGuest_.pop_front();
        ++rxBytes_;
    }
    return last_;
}

uint8_t FujiNetBoard::status() {
    uint8_t v = kSignature;
    if (!toGuest_.empty()) v |= kRxReady;
    if (kQueue - toFuji_.size() < 2) v |= kTxFull;

    // A guest that sends reads STATUS before each PUTC, to see that there is room. That is work,
    // not waiting, so only a read with no PUTC since the last one counts.
    if (toGuest_.empty() && !wrote_) ++emptyPolls_;
    wrote_ = false;
    return v;
}

// TICK IS REAL TIME, NOT EMULATED TIME. The board has its own crystal, and guest software times
// FujiNet's replies with this counter. FujiNet answers in real time, so on a machine that runs
// flat out a counter in emulated time would give up long before the reply. It is worked out when
// it is read: there is no deadline in the Clock to keep a halted machine running.
uint8_t FujiNetBoard::tick() const {
    return static_cast<uint8_t>((hostNs() - tickZero_) / FujiLink::kMs);
}

void FujiNetBoard::putc(uint8_t b) {
    wrote_ = true;
    if (toFuji_.size() < kQueue) toFuji_.push_back(b);
    feed();
}

void FujiNetBoard::control(uint8_t v) {
    if (v != kCtlFlush) return;
    toGuest_.clear();
    if (toFuji_.size() < kQueue) {
        toFuji_.push_back(kFlush);
        ++flushes_;
    }
    feed();
}

void FujiNetBoard::feed() {
    while (!toFuji_.empty() && link_.guestReady()) {
        const Entry e = toFuji_.front();
        toFuji_.pop_front();
        if (e == kFlush) {
            --flushes_;
            link_.guestFlush();
        } else {
            link_.guestByte(static_cast<uint8_t>(e));
        }
    }
}

void FujiNetBoard::takeReply() {
    std::array<uint8_t, fujibus::kFrameMax> buf{};

    // The guest has asked for a FLUSH that is still in the queue, behind a frame that waits for
    // the link. A reply that comes now is older than the FLUSH.
    if (flushes_ > 0) {
        while (link_.guestReply(buf) > 0) {}
        return;
    }
    const size_t room = std::min(buf.size(), kQueue - toGuest_.size());
    const size_t n    = link_.guestReply(std::span<uint8_t>(buf).first(room));
    toGuest_.insert(toGuest_.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n));
}

void FujiNetBoard::emptyPipe() {
    toFuji_.clear();
    flushes_ = 0;
    toGuest_.clear();
    link_.guestFlush();
}

// RESET* AND POC* EMPTY THE PIPE. The connection to FujiNet stays: the ESP32-S3 is not on the bus
// and does not see either signal.
void FujiNetBoard::reset(Reset) { emptyPipe(); }

void FujiNetBoard::power() {
    emptyPipe();
    last_     = 0x00;
    tickZero_ = hostNs();
}

// ---- the host ----

void FujiNetBoard::pump() {
    const uint64_t now = hostNs();
    if (!plugged()) {
        // There is nobody to ask. The link drops the guest's requests, so the queue never fills
        // up and a guest that waits for room does not wait forever.
        link_.poll(now);
        feed();
        return;
    }
    stream_->pump();

    // Look at the connection first, but tell the link that it is gone only after what arrived
    // before the end has been read.
    const bool up = stream_->status().carrier || stream_->realWire();
    if (up && !link_.connected()) {
        link_.setConnected(true);
        backoff_  = kRedialMin;
        saidDown_ = false;
        log_.push_back("connected to FujiNet at " + connectSpec_);
    }

    std::array<uint8_t, 512> buf{};
    while (const size_t n = stream_->read(buf.data(), buf.size()))
        link_.receive(std::span<const uint8_t>(buf).first(n), now);

    if (!up && link_.connected()) {
        link_.setConnected(false);
        backoff_  = kRedialMin;
        nextDial_ = now + backoff_;
        saidDown_ = true;
        log_.push_back("the connection to FujiNet at " + connectSpec_ + " is lost");
    }

    // One turn can finish a request and start the next: the reply goes to the guest, and that
    // makes room for a frame that waits. A frame that goes out lets more of the queue in.
    feed();
    takeReply();
    link_.poll(now);
    feed();

    while (stream_->writable()) {
        const size_t n = link_.output(buf);
        if (n == 0) break;
        const size_t took = stream_->write(buf.data(), n);
        link_.sent(took);
        if (took < n) break;
    }
    stream_->flush();

    // Last, because a call that was answered while the machine stood still is seen above.
    if (!up) redial(now);
}

// `fujinet-pc` is started, stopped and restarted by itself, and a socket: endpoint calls only
// once. So the board calls again while nobody answers, with a wait that grows.
void FujiNetBoard::redial(uint64_t now) {
    if (!dials_ || now < nextDial_) return;

    std::string err;
    auto        s = openEndpoint(
        g_resolver, connectSpec_, [this](const std::string& p) { return resolvePath(p); }, err);
    if (!saidDown_) {
        log_.push_back("no answer from FujiNet at " + connectSpec_ +
                       (s ? "" : " (" + err + ")") + ". The board calls again until it answers");
        saidDown_ = true;
    }
    if (s) stream_ = std::move(s);
    backoff_  = std::min(backoff_ * 2, kRedialMax);
    nextDial_ = now + backoff_;
}

bool FujiNetBoard::applyEndpoint(const std::string& endpoint, std::string& err) {
    if (!g_resolver) {
        err = "no endpoint resolver installed";
        return false;
    }
    std::vector<std::string> paths;
    auto s = openEndpoint(
        g_resolver, endpoint, [this](const std::string& p) { return resolvePath(p); }, err, &paths);
    if (!s) {
        for (const std::string& p : paths) err += pathNote(p);
        return false;
    }
    link_.setConnected(false);
    stream_ = std::move(s);
    // Ready to talk, on an endpoint that has the pins to say it.
    LineControl ctl;
    ctl.rts = ctl.dtr = true;
    stream_->setControl(ctl);
    connectSpec_ = lowerAscii(endpoint) == "null" ? "null" : endpoint;
    dials_       = endpointDialsOut(endpoint);
    saidDown_    = false;
    backoff_     = kRedialMin;
    nextDial_    = hostNs() + backoff_;
    return true;
}

bool FujiNetBoard::connect(const std::string& unit, const std::string& ep, std::string& err) {
    if (unit != "link") {
        err = "fujinet has no unit '" + unit + "' -- it has one, and it is called 'link'";
        return false;
    }
    return applyEndpoint(ep, err);
}

bool FujiNetBoard::disconnect(const std::string& unit, std::string& err) {
    if (unit != "link") {
        err = "fujinet has no unit '" + unit + "' -- it has one, and it is called 'link'";
        return false;
    }
    link_.setConnected(false);
    stream_      = std::make_unique<NullStream>();
    connectSpec_ = "null";
    dials_       = false;
    return true;
}

ByteStream* FujiNetBoard::unitStream(const std::string& unit) {
    return unit == "link" ? stream_.get() : nullptr;
}

// ---- what the operator sees ----

std::vector<Property> FujiNetBoard::properties() {
    std::vector<Property> p;
    {
        Property x;
        x.name  = "port";
        x.help  = "PIPE PORT switches: the first of the four pipe ports. A multiple of 4";
        x.kind  = Kind::Int;
        x.radix = 16;
        x.min   = 0;
        x.max   = 0xFC;
        x.get   = [this] { return Value::ofInt(port_); };
        x.set   = [this](const Value& v, std::string& err) {
            if (v.i() & 3) {
                err = "the PIPE PORT switches set A2-A7, so the pipe starts at a multiple of 4 "
                      "(A0, A4, ...)";
                return false;
            }
            port_ = static_cast<uint16_t>(v.i());
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "connect";
        x.help = "Where FujiNet is, for example socket:127.0.0.1:1995 (CONNECT sets this)";
        x.kind = Kind::Str;
        x.get  = [this] { return Value::ofStr(connectSpec_); };
        x.set  = [this](const Value& v, std::string& err) { return applyEndpoint(v.s(), err); };
        p.push_back(std::move(x));
    }
    return p;
}

std::vector<std::string> FujiNetBoard::statusLines() const {
    if (!plugged()) return {"FujiNet: not connected"};
    return {link_.connected() ? "FujiNet: connected" : "FujiNet: no answer"};
}

std::vector<UnitDef> FujiNetBoard::units() const {
    UnitDef u;
    u.name           = "link";
    u.kind           = UnitKind::Serial;
    u.state          = connectSpec_;
    u.consoleCapable = false;  // it carries packets, not text
    return {u};
}

std::vector<MapEntry> FujiNetBoard::ioMap() const {
    const auto at = [this](int n) { return static_cast<uint16_t>(port_ + n); };
    return {
        {at(0), at(0), "read/write", "FujiNet pipe data: GETC / PUTC"},
        {at(1), at(1), "read/write", "FujiNet pipe STATUS / CONTROL"},
        {at(2), at(2), "read", "FujiNet pipe TICK: 1 kHz counter"},
        {at(3), at(3), "read", "FujiNet pipe, not used: reads FF"},
    };
}

std::vector<std::string> FujiNetBoard::drainLog() {
    std::vector<std::string> out;
    for (auto& l : log_) out.push_back(id + ": " + std::move(l));
    log_.clear();
    return out;
}

// ---- SNAPSHOT and RESTORE ----
//
// The queues and the counter travel. A request that is with FujiNet does not, and neither does a
// frame that the guest has only half written: the guest times out and asks again.

void FujiNetBoard::serialize(StateWriter& w) const {
    Board::serialize(w);
    w.u16(static_cast<uint16_t>(toFuji_.size()));
    for (const Entry e : toFuji_) w.u16(e);
    w.u16(static_cast<uint16_t>(toGuest_.size()));
    for (const uint8_t b : toGuest_) w.u8(b);
    w.u8(last_);
    w.u8(tick());
}

void FujiNetBoard::deserialize(StateReader& r) {
    Board::deserialize(r);
    emptyPipe();
    for (size_t n = r.u16(); n > 0 && r.ok(); --n) {
        const Entry e = r.u16();
        toFuji_.push_back(e);
        if (e == kFlush) ++flushes_;
    }
    for (size_t n = r.u16(); n > 0 && r.ok(); --n) toGuest_.push_back(r.u8());
    last_     = r.u8();
    tickZero_ = hostNs() - r.u8() * FujiLink::kMs;
}

}  // namespace altair
