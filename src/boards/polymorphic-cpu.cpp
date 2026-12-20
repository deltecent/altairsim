#include "boards/polymorphic-cpu.h"

#include "core/bus.h"
#include "core/clock.h"
#include "core/hex.h"
#include "core/roms.h"
#include "core/statefile.h"
#include "core/value.h"
#include "host/endpoint.h"
#include "host/stream.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <random>
#include <utility>

namespace altair {

namespace {

EndpointResolver g_resolver;

Clock& deadCard() {
    static Clock stopped;
    return stopped;
}

// The MM5307's output for each rate code, in Hz (ref 4). It is the bit rate at a clock factor
// of 1. Codes D, E and F run too: 4800, 7200 and 9600 at a factor of 16. 0 is off.
constexpr long long kRates[16] = {0,    800,   1200,  1760,  2152,  2400,  4800,   9600,
                                  14400, 19200, 28800, 38400, 57600, 76800, 115200, 153600};

} // namespace

// ---------------------------------------------------------------------------
// The device select.
// ---------------------------------------------------------------------------
PolyCpuBoard::LineSelect::LineSelect() {
    for (auto& l : lines_) l = std::make_unique<NullStream>();
}

void PolyCpuBoard::LineSelect::plug(int i, std::unique_ptr<ByteStream> s) {
    lines_[(size_t)i] = std::move(s);
    lines_[(size_t)i]->setControl(i == sel_ ? ctl_ : LineControl{});
}

void PolyCpuBoard::LineSelect::select(int i) {
    if (i == sel_) return;
    now().setControl({});
    sel_ = i;
    now().setControl(ctl_);
}

void PolyCpuBoard::LineSelect::setControl(const LineControl& c) {
    ctl_ = c;
    now().setControl(c);
}

bool PolyCpuBoard::LineSelect::setParams(const LineParams& p, std::string& err) {
    return now().setParams(p, err);
}

void PolyCpuBoard::LineSelect::pump() {
    for (auto& l : lines_) l->pump();
}

// ---------------------------------------------------------------------------

void PolyCpuBoard::setResolver(EndpointResolver r) { g_resolver = std::move(r); }

PolyCpuBoard::PolyCpuBoard() {
    std::fill(std::begin(prom_), std::end(prom_), (uint8_t)0xFF);
    core().setIntPin([this] { return intRequest(); });

    auto s = std::make_unique<LineSelect>();
    lines_ = s.get();
    u_.connect(std::move(s));
    u_.dsrSrc       = DsrSource::Line;
    u_.clockStopped = true;
}

PolyCpuBoard::~PolyCpuBoard() {
    if (!clock_) return;
    clock_->cancel(wake_);
    ticker_.stop(clock_);
}

int PolyCpuBoard::unitIndex(const std::string& unit) {
    return unit == "cassette" ? kCassette : unit == "printer" ? kPrinter : -1;
}

// ---------------------------------------------------------------------------
// The bus. The acknowledge is always this board's: the encoder drives the 8080's data bus
// whether or not a request is still there (ref 9).
// ---------------------------------------------------------------------------
bool PolyCpuBoard::decodes(const BusCycle& c) const {
    if (!enabled_) return false;
    switch (c.type) {
    case Cycle::IoRead:
    case Cycle::IoWrite:  return onPort(c.port());
    case Cycle::MemRead:  return onMemory(c.addr);
    case Cycle::IntAck:   return true;
    case Cycle::MemWrite: return false;  // snoop() takes the RAM's copy
    }
    return false;
}

bool PolyCpuBoard::assertsPhantom(const BusCycle& c) const {
    return phantom_ && (c.type == Cycle::MemRead || c.type == Cycle::MemWrite) &&
           onMemory(c.addr);
}

bool PolyCpuBoard::peek(uint16_t addr, uint8_t& out) const {
    if (!onMemory(addr)) return false;
    out = onRam(addr) ? ram_[addr & (kRamSize - 1)] : prom_[addr & 0x0FFF];
    return true;
}

uint8_t PolyCpuBoard::read(const BusCycle& c) {
    uint8_t v = 0xFF;
    if (c.type == Cycle::IntAck) return vector();
    if (c.type == Cycle::MemRead) {
        peek(c.addr, v);
        return v;
    }
    // Only the 8251 answers an IN. The pull-ups give FF for the rest (ref 3).
    if ((c.port() & 0x0C) == 0) {
        const Clock& clk = clock_ ? *clock_ : deadCard();
        v = (c.port() & 1) ? u_.readStatus(clk) : u_.readData(clk);
        refresh();
    }
    return v;
}

void PolyCpuBoard::write(const BusCycle& c) {
    if (c.type != Cycle::IoWrite) return;
    const Clock& clk = clock_ ? *clock_ : deadCard();
    switch (c.port() & 0x0C) {
    case 0x00:
        if (c.port() & 1) u_.writeControl(c.data, clk);
        else              u_.writeData(c.data, clk);
        break;
    case 0x04: setLatch(c.data); break;
    case 0x08: tick_ = false; break;
    case 0x0C:
        stepArmed_ = true;
        stepCount_ = 0;
        break;
    }
    refresh();
}

void PolyCpuBoard::snoop(const BusCycle& c) {
    if (c.type == Cycle::MemWrite) {
        if (onRam(c.addr)) ram_[c.addr & (kRamSize - 1)] = c.data;
        return;
    }
    if (!stepArmed_) return;
    if (c.type == Cycle::IntAck) stepArmed_ = false;
    else if (c.type == Cycle::MemRead && (c.status & StM1) && stepCount_ < 2) ++stepCount_;
}

// ---------------------------------------------------------------------------
// The interrupt encoder, a 74148 (ref 9). Nothing here is latched.
// ---------------------------------------------------------------------------
int PolyCpuBoard::intWinner() const {
    if (stepArmed_) return -1;  // the encoder is disabled
    const uint8_t lines = bus_ ? bus_->viLines() : 0;
    for (int n = 7; n >= 0; --n)
        if (lines & (1u << n)) return n;
    return -1;
}

uint8_t PolyCpuBoard::vector() const {
    const int n = intWinner();
    return (uint8_t)(0xC7 | ((n < 0 ? 7 : viRst(n)) << 3));
}

bool PolyCpuBoard::intRequest() const {
    return enabled_ && (stepArmed_ ? stepCount_ == 2 : intWinner() >= 0);
}

// Two sources on this board, each through a jumper. The 8251's gate takes RxRDY, TxRDY and
// SYNDET. TxEMPTY is not in the Rev C gate.
uint8_t PolyCpuBoard::assertsVi() const {
    const Clock& clk = clock_ ? *clock_ : deadCard();
    uint8_t      vi  = tick_ ? viBit(clockIrq_) : 0;
    if ((u_.rxReady() && u_.rxEnabled()) || (u_.txEnabled() && u_.txReady(clk)) ||
        u_.synDet())
        vi |= viBit(serialIrq_);
    return vi;
}

// Pin 55. The ticker runs only while its latch goes somewhere, so that a HLT with no clock
// interrupt can still end the run (hostticker.h).
void PolyCpuBoard::armLineClock() {
    if (!clock_) return;
    if (clockIrq_ == IrqJumper::None) {
        ticker_.stop(clock_);
        return;
    }
    // Through bus_ at each call: a machine file is built on a scratch bus that goes away.
    ticker_.setHostNs([this] { return bus_ ? bus_->busClock().hostNs() : 0; });
    // The disk ROM times the motor and the sectors against this tick, and the disk
    // turns in T-states. Flat out, the tick must too (issue #1025).
    ticker_.followEmulatedWhenFree(true);
    ticker_.start(clock_, lineHz_, 1, [this] {
        tick_ = true;
        intChanged();
    });
}

// ---------------------------------------------------------------------------
// The baud latch, port 4, and the 8251's own time.
// ---------------------------------------------------------------------------
void PolyCpuBoard::setLatch(uint8_t v) {
    const bool wasOn = memoryOn();
    latch_ = v & 0x3F;  // a 74LS174 has six bits
    if (memoryOn() != wasOn) decodeChanged();

    lines_->select((latch_ & 0x10) ? kPrinter : kCassette);
    const long long hz = kRates[latch_ & 0x0F];
    u_.clockStopped = (hz == 0);
    if (hz) {
        u_.txcHz = hz;
        u_.baud  = hz / 16;
        u_.programLine();
    }
}

void PolyCpuBoard::refresh() {
    if (!clock_) return;

    u_.poll(*clock_);
    intChanged();

    clock_->cancel(wake_);
    wake_ = Clock::kNone;
    if (uint64_t next = nextEdge()) wake_ = clock_->at(next, [this] { refresh(); });
}

uint64_t PolyCpuBoard::nextEdge() const {
    uint64_t best     = 0;
    auto     consider = [&](uint64_t when) {
        if (when <= clock_->now()) return;
        if (!best || when < best) best = when;
    };
    if (u_.rxFrameActive()) consider(u_.rxDoneAt());
    else if (u_.rxWaiting()) consider(u_.rxNextAt());
    consider(u_.txFreeAt());  // TxRDY is an interrupt on this board
    return best;
}

// POC reaches the processor, the latch, the 8251 and the single-step circuit (ref 10), from
// the button and from power alike. It does not reach the RAM or the line clock's latch.
void PolyCpuBoard::reset(Reset r) {
    Cpu8080Board::reset(r);
    stepArmed_ = false;
    stepCount_ = 0;
    setLatch(0);
    if (!clock_) return;
    u_.powerOn(*clock_);
    refresh();
}

void PolyCpuBoard::power() {
    loadProm();

    // The RAM chips just powered up. A fixed seed, so a POWER is repeatable.
    std::mt19937 rng(0x88F1u);
    for (uint8_t& b : ram_) b = (uint8_t)(rng() & 0xFF);

    tick_ = false;
    Cpu8080Board::power();
    reset(Reset::PowerOn);
    armLineClock();
}

void PolyCpuBoard::pump() {
    u_.pump();
    ticker_.pump(clock_);
    refresh();
}

// The board moved to another machine's clock (Machine::replaceWith), and the deadline stayed
// behind on the old one. Nothing powers the board after that move.
void PolyCpuBoard::clockAttached() {
    Cpu8080Board::clockAttached();
    armLineClock();
}

void PolyCpuBoard::configChanged() {
    decodeChanged();
    armLineClock();
    refresh();
    intChanged();
}

void PolyCpuBoard::serialize(StateWriter& w) const {
    Cpu8080Board::serialize(w);
    u_.serialize(w);
    w.raw(ram_, kRamSize);
    w.u8(latch_);
    w.boolean(tick_);
    w.boolean(stepArmed_);
    w.u8(stepCount_);
}

void PolyCpuBoard::deserialize(StateReader& r) {
    Cpu8080Board::deserialize(r);
    u_.deserialize(r);
    r.raw(ram_, kRamSize);
    setLatch(r.u8());
    tick_      = r.boolean();
    stepArmed_ = r.boolean();
    stepCount_ = r.u8();
    decodeChanged();
    armLineClock();
    refresh();
}

// ---------------------------------------------------------------------------
// Reflection
// ---------------------------------------------------------------------------
std::vector<Property> PolyCpuBoard::properties() {
    std::vector<Property> p = Cpu8080Board::properties();
    {
        Property x;
        x.name    = "base";
        x.help    = "Address of the 4K of on-board memory (pad J, R or S). The 16 ports are at its "
                    "high byte. The processor still starts at 0000";
        x.kind    = Kind::Enum;
        x.choices = {"0000", "8000", "E000"};
        x.get     = [this] {
            return Value::ofStr(base_ == 0 ? "0000" : base_ == 0x8000 ? "8000" : "E000");
        };
        x.set = [this](const Value& v, std::string&) {
            base_ = (uint16_t)std::stoul(v.s(), nullptr, 16);
            loadProm();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "line_hz";
        x.help    = "The AC line frequency, which is the rate of the line clock";
        x.kind    = Kind::Enum;
        x.choices = {"50", "60"};
        x.get     = [this] { return Value::ofStr(std::to_string(lineHz_)); };
        x.set     = [this](const Value& v, std::string&) {
            lineHz_ = std::stoi(v.s());
            return true;
        };
        p.push_back(std::move(x));
    }

    // Neither source can reach pin 73: the encoder drives the 8080 directly.
    auto vi = [](Property x, std::vector<std::string> choices) {
        x.choices  = std::move(choices);
        auto inner = x.set;
        x.set      = [inner, name = x.name](const Value& v, std::string& err) {
            if (v.s() == "int") {
                err = name + " goes to a VI line: this board does not connect pin 73";
                return false;
            }
            return inner(v, err);
        };
        return x;
    };
    p.push_back(vi(irqJumperProperty("clock_interrupt",
                                     "Where the line clock goes (pad A): none or vi0 to vi7. "
                                     "PolyMorphic software needs vi1",
                                     clockIrq_),
                   {"none", "vi0", "vi1", "vi2", "vi3", "vi4", "vi5", "vi6", "vi7"}));
    {
        Property x = vi(irqJumperProperty("serial_interrupt",
                                          "Jumper K: the 8251 interrupts on vi3, or not at all. "
                                          "Monitors 3.0 and 4.0 need vi3",
                                          serialIrq_),
                        {"none", "vi3"});
        auto inner = x.set;
        x.set      = [inner](const Value& v, std::string& err) {
            if (v.s() != "none" && v.s() != "vi3" && v.s() != "int") {
                err = "jumper K goes to vi3 only: serial_interrupt is none or vi3";
                return false;
            }
            return inner(v, err);
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "memory_disable";
        x.help = "Trace HH is cut and pad H is connected: a 1 in bit 5 of port 4 removes the "
                 "on-board memory until the bit is 0 again. The ports stay";
        x.kind = Kind::Bool;
        x.get  = [this] { return Value::ofBool(memDisable_); };
        x.set  = [this](const Value& v, std::string&) {
            memDisable_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "phantom";
        x.help = "A wire from pad J to bus pin 67: the board pulls PHANTOM* for each access to "
                 "its own memory, so a write does not change the memory board under it";
        x.kind = Kind::Bool;
        x.get  = [this] { return Value::ofBool(phantom_); };
        x.set  = [this](const Value& v, std::string&) {
            phantom_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    return p;
}

std::vector<UnitDef> PolyCpuBoard::units() const {
    std::vector<UnitDef> out = Cpu8080Board::units();
    out.push_back({"cassette", UnitKind::Serial, lines_->line(kCassette).describe()});
    out.push_back({"printer", UnitKind::Serial, lines_->line(kPrinter).describe()});
    return out;
}

std::vector<Property> PolyCpuBoard::boardUnitProperties(const std::string& unit) {
    const int i = unitIndex(unit);
    if (i < 0) return {};
    Property x;
    x.name = "connect";
    x.help = i == kCassette ? "The endpoint in place of the cassette interface (CONNECT sets this)"
                            : "The endpoint on the printer line (CONNECT sets this)";
    x.kind = Kind::Str;
    x.get  = [this, i] { return Value::ofStr(lines_->line(i).describe()); };
    x.set  = [this, unit](const Value& v, std::string& err) { return connect(unit, v.s(), err); };
    return {x};
}

std::vector<MapEntry> PolyCpuBoard::ioMap() const {
    const uint32_t b = basePort();
    return {
        {b, b, "read/write", "8251 -- receive/transmit data"},
        {b + 1, b + 1, "read/write", "8251 -- status / mode+command"},
        {b + 2, b + 3, "read/write", "8251 again: A1 is not decoded"},
        {b + 4, b + 7, "write", "baud rate, device select and memory disable"},
        {b + 8, b + 0xB, "write", "clears the line clock interrupt"},
        {b + 0xC, b + 0xF, "write", "arms single step"},
    };
}

std::vector<MapEntry> PolyCpuBoard::memMap() const {
    std::vector<MapEntry> m;
    for (uint32_t n = 0; n < 3; ++n) {
        const uint32_t at   = base_ + n * kSocketSize;
        std::string    what = "empty ROM socket, reads FF";
        for (const auto& s : sockets_)
            if (s.at == at && !s.mount.empty()) what = "on-board ROM socket (" + s.mount + ")";
        m.push_back({at, at + kSocketSize - 1, "read", what});
    }
    const uint32_t ram = (uint32_t)base_ + kRamAt;
    m.push_back({ram, ram + kRamSize - 1, "read/write",
                 "on-board 512 bytes of RAM; a write also reaches any board under it"});
    m.push_back({ram + kRamSize, ram + 2 * kRamSize - 1, "read/write", "the same RAM again"});
    return m;
}

// ---------------------------------------------------------------------------
// The two lines.
// ---------------------------------------------------------------------------
ByteStream* PolyCpuBoard::unitStream(const std::string& unit) {
    const int i = unitIndex(unit);
    return i < 0 ? nullptr : &lines_->line(i);
}

bool PolyCpuBoard::connectStream(const std::string& unit, std::unique_ptr<ByteStream> s,
                                 std::string& err) {
    const int i = unitIndex(unit);
    if (i < 0) {
        err = "polycpu has no unit '" + unit + "' to connect -- it has 'cassette' and 'printer'";
        return false;
    }
    lines_->plug(i, std::move(s));
    if (!u_.clockStopped) u_.programLine();
    refresh();
    return true;
}

bool PolyCpuBoard::connect(const std::string& unit, const std::string& ep, std::string& err) {
    if (unitIndex(unit) >= 0 && !g_resolver) {
        err = "no endpoint resolver installed";
        return false;
    }
    std::unique_ptr<ByteStream> s;
    if (unitIndex(unit) >= 0) {
        std::vector<std::string> paths;
        s = openEndpoint(
            g_resolver, ep, [this](const std::string& p) { return resolvePath(p); }, err, &paths);
        if (!s) {
            for (const std::string& p : paths) err += pathNote(p);
            return false;
        }
    }
    return connectStream(unit, std::move(s), err);
}

bool PolyCpuBoard::disconnect(const std::string& unit, std::string& err) {
    return connectStream(unit, std::make_unique<NullStream>(), err);
}

std::vector<std::string> PolyCpuBoard::drainLog() {
    std::vector<std::string> out = u_.drainLog();
    for (int i : {kCassette, kPrinter})
        for (auto& s : lines_->line(i).drainLog()) out.push_back(std::move(s));
    for (auto& s : log_) out.push_back(std::move(s));
    log_.clear();
    return out;
}

// ---------------------------------------------------------------------------
// The three ROM sockets. Each holds 1K, and an empty one reads FF.
// ---------------------------------------------------------------------------
void PolyCpuBoard::loadProm() {
    std::fill(std::begin(prom_), std::end(prom_), (uint8_t)0xFF);
    decodeChanged();

    for (const auto& sock : sockets_) {
        if (sock.mount.empty()) continue;
        char buf[200];
        if ((sock.at & 0xF000) != base_) {
            std::snprintf(buf, sizeof buf, "%s: %s: %04X is not a socket with base = %04X",
                          id.c_str(), sock.mount.c_str(), sock.at, base_);
            log_.push_back(buf);
            continue;
        }

        Image       img;
        std::string err;
        if (sock.mount.rfind("builtin:", 0) == 0) {
            std::string       name = sock.mount.substr(8);
            const BuiltinRom* rom  = findRom(name);
            if (!rom) {
                log_.push_back(id + ": no built-in ROM named '" + name + "'. SHOW ROMS lists them.");
                continue;
            }
            if (!decodeRom(*rom, sock.at, img, err)) {
                log_.push_back(id + ": " + err);
                continue;
            }
        } else {
            const std::string path = resolvePath(sock.mount);
            std::ifstream     f(path, std::ios::binary);
            if (!f) {
                log_.push_back(id + ": cannot open '" + path + "'" + pathNote(sock.mount));
                continue;
            }
            std::vector<uint8_t> raw((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());
            const bool ok = looksLikeHex(raw)    ? loadHex(raw, img, err)
                            : looksLikeSrec(raw) ? loadSrec(raw, img, err)
                                                 : (loadBin(raw, sock.at, img), true);
            if (!ok) {
                log_.push_back(id + ": " + sock.mount + ": " + err);
                continue;
            }
        }

        unsigned inside = 0, outside = 0;
        for (const auto& [a, b] : img.bytes) {
            if (a >= sock.at && a < (uint32_t)sock.at + kSocketSize) {
                prom_[a & 0x0FFF] = b;
                ++inside;
            } else {
                ++outside;
            }
        }
        if (inside == 0) {
            log_.push_back(id + ": " + sock.mount + ": no bytes for this socket");
        } else if (outside) {
            std::snprintf(buf, sizeof buf,
                          "%s: %s: %u byte(s) outside the 1K socket at %04X were not loaded",
                          id.c_str(), sock.mount.c_str(), outside, sock.at);
            log_.push_back(buf);
        }
    }
}

std::vector<Property> PolyCpuBoard::subUnitProperties(const std::string& table) const {
    if (table != "socket") return {};
    Property at;
    at.name  = "at";
    at.help  = "Where the ROM sits: BASE, BASE+400 or BASE+800";
    at.kind  = Kind::Int;
    at.radix = 16;
    Property mount;
    mount.name = "mount";
    mount.help = "What is in the socket: builtin:<name> or a HEX/BIN path, up to 1K. Relative to "
                 "THIS FILE.";
    mount.kind = Kind::Str;
    return {at, mount};
}

bool PolyCpuBoard::addSubUnit(const std::string& table, const KeyValues& kv, std::string& err) {
    if (table != "socket") {
        err = type() + " has no [[board." + table + "]] table";
        return false;
    }
    Socket sock{0, {}};
    bool   haveAt = false;
    for (const auto& [k, v] : kv) {
        if (k == "at") {
            long long n = 0;
            if (!parseNumber(v, n, err, 16)) return false;
            if (n < base_ || n >= base_ + kPromSize || (n & (kSocketSize - 1))) {
                char buf[120];
                std::snprintf(buf, sizeof buf,
                              "[[board.socket]] at is %04X, %04X or %04X with base = %04X", base_,
                              base_ + 0x400, base_ + 0x800, base_);
                err = buf;
                return false;
            }
            sock.at = (uint16_t)n;
            haveAt  = true;
        } else if (k == "mount") {
            sock.mount = v;
        }
    }
    if (!haveAt) {
        err = "[[board.socket]] needs an `at`";
        return false;
    }
    for (const auto& s : sockets_)
        if (s.at == sock.at) {
            err = "[[board.socket]] two sockets have the same `at`";
            return false;
        }
    sockets_.push_back(std::move(sock));
    loadProm();
    return true;
}

std::vector<Board::SubUnit> PolyCpuBoard::subUnits() const {
    std::vector<SubUnit> out;
    for (const auto& sock : sockets_) {
        if (sock.mount.empty()) continue;
        char at[8];
        std::snprintf(at, sizeof at, "%04X", sock.at);
        SubUnit su;
        su.table = "socket";
        su.fields.push_back({"at", at, false});
        su.fields.push_back({"mount", sock.mount, true});
        out.push_back(std::move(su));
    }
    return out;
}

} // namespace altair
