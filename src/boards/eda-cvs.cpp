#include "boards/eda-cvs.h"

#include "core/bus.h"
#include "core/statefile.h"
#include "core/value.h"
#include "host/audio.h"
#include "host/display.h"
#include "host/joystick.h"
#include "host/joystick_strap.h"
#include "host/speaker.h"

#include <algorithm>
#include <cstdio>

namespace altair {
namespace {

// The injected host video service (setDisplay), borrowed. Null on the bench.
Display* g_display = nullptr;

// The injected host game-controller service (setJoystick), borrowed. Null on the bench.
Joystick* g_joystick = nullptr;

constexpr double kPi = 3.14159265358979323846;

// One frame is 342 x 262 periods of half the 10.738635 MHz crystal, so 10738635 frames take
// 179208 seconds.
constexpr uint64_t kFrames      = 10738635;
constexpr uint64_t kFramesTicks = 342ull * 262 * 2 * (uint64_t)BusClock::kHz;

// Flat out, a deadline does not time the frame: it only shows that a HLT can end. Never set
// it closer than this, or the last moments of a frame would be a long run of deadlines.
constexpr uint64_t kFreeDeadlineT = 1000;

const char* modeName(const Tms9918& v) {
    if (!(v.reg(1) & 0x40)) return "blank";
    const bool g2 = v.variant() == Tms9918::Variant::Tms9918A && (v.reg(0) & 0x02);
    switch ((v.reg(1) & 0x10 ? 1 : 0) | (v.reg(1) & 0x08 ? 2 : 0) | (g2 ? 4 : 0)) {
    case 0: return "Graphics I";
    case 1: return "Text";
    case 2: return "Multicolor";
    case 4: return "Graphics II";
    default: return "undefined mode";
    }
}

} // namespace

void EdaCvsBoard::setDisplay(Display* d) { g_display = d; }
void EdaCvsBoard::setJoystick(Joystick* j) { g_joystick = j; }

EdaCvsBoard::~EdaCvsBoard() {
    if (clock_) clock_->cancel(wake_);
}

// ---------------------------------------------------------------------------
// Bus. U12 compares A7-A2 with the switch, for an input or an output.
// ---------------------------------------------------------------------------
bool EdaCvsBoard::decodes(const BusCycle& c) const {
    if (!enabled_ || (c.type != Cycle::IoRead && c.type != Cycle::IoWrite)) return false;
    return (c.port() & 0xFC) == base_;
}

uint8_t EdaCvsBoard::read(const BusCycle& c) {
    if (wait_) holdReady(1);
    const bool a0 = c.port() & 1;
    if (!(c.port() & 2)) return a0 ? 0xFF : psg_.read();

    catchUp();
    const uint8_t v = vdp_.read(a0);
    if (a0) {   // the status read dropped the flag
        intChanged();
        armFrame();
    }
    return v;
}

void EdaCvsBoard::write(const BusCycle& c) {
    if (wait_) holdReady(1);
    const bool a0 = c.port() & 1;
    if (c.port() & 2) {
        catchUp();
        vdp_.write(a0, c.data);
        if (a0) {   // register 1 may have moved the interrupt enable
            intChanged();
            armFrame();
        }
        return;
    }
    if (!a0) {
        psg_.latch(c.data);
        return;
    }
    const uint64_t t = now();
    syncClocks(t);
    psg_.write(t, c.data);
    drivePortA();   // port B, or the direction of a port, may have moved
    if (psg_.selected() < Ay38910::kPortA) {
        lastWrite_ = t;
        wrote_     = true;
    }
}

// ---------------------------------------------------------------------------
// The frame.
// ---------------------------------------------------------------------------

// Whole runs of kFrames apart from the rest, so that no product can overflow.
uint64_t EdaCvsBoard::framesAt(uint64_t tick) {
    return tick / kFramesTicks * kFrames + tick % kFramesTicks * kFrames / kFramesTicks;
}

uint64_t EdaCvsBoard::tickOf(uint64_t frame) {
    return frame / kFrames * kFramesTicks +
           (frame % kFrames * kFramesTicks + kFrames - 1) / kFrames;
}

uint64_t EdaCvsBoard::frameNow() const {
    return clock_ && bus_ ? framesAt(bus_->busClock().now(*clock_)) : frame_;
}

// Several frames since the last look are the same as one: nothing has touched the VDP between
// them, so each would set the same flags.
void EdaCvsBoard::catchUp() {
    const uint64_t f = frameNow();
    if (f == frame_) return;
    frame_ = f;
    vdp_.verticalBlank();
    intChanged();
}

void EdaCvsBoard::armFrame() {
    if (!clock_) return;
    const bool coming = enabled_ && bus_ && irq_ != IrqJumper::None && (vdp_.reg(1) & 0x20) &&
                        !vdp_.irq();
    clock_->cancel(wake_);
    wake_ = Clock::kNone;
    if (!coming) return;
    uint64_t t = bus_->busClock().tStateOf(tickOf(frame_ + 1), *clock_);
    if (clock_->free()) t = std::max(t, clock_->now() + kFreeDeadlineT);
    wake_ = clock_->at(t, [this] {
        wake_ = Clock::kNone;
        catchUp();
        armFrame();
    });
}

// ---------------------------------------------------------------------------
// Lifecycle.
// ---------------------------------------------------------------------------
void EdaCvsBoard::power() {
    vdp_ = Tms9918(vdp_.variant());
    psg_.power();
    drivePortA();
    frame_      = frameNow();
    renderedTo_ = lastWrite_ = 0;
    wrote_      = false;
    settled_    = true;
    in_ = out_ = 0;
    intChanged();
    armFrame();
}

void EdaCvsBoard::reset(Reset r) {
    if (r != Reset::PowerOn) return;   // NPOC is the only reset wire on the board
    catchUp();
    vdp_.reset();
    syncClocks(now());
    psg_.reset(now());
    drivePortA();
    intChanged();
    armFrame();
}

void EdaCvsBoard::serialize(StateWriter& w) const {
    Board::serialize(w);
    vdp_.serialize(w);
    psg_.serialize(w);
}

void EdaCvsBoard::deserialize(StateReader& r) {
    Board::deserialize(r);
    vdp_.deserialize(r);
    psg_.deserialize(r);
    frame_ = frameNow();
    syncClocks(now());
    psg_.skipTo(now());
    drivePortA();   // the sticks are the host's, and a snapshot does not carry them
    renderedTo_ = now();
    wrote_      = false;
    settled_    = true;
    intChanged();
    armFrame();
}

void EdaCvsBoard::configChanged() {
    decodeChanged();
    intChanged();
    armFrame();
    readSticks();
    drivePortA();
}

// A new clock counts from its own zero, and holds no deadline of ours.
void EdaCvsBoard::clockAttached() {
    wake_  = Clock::kNone;
    frame_ = frameNow();
    armFrame();
}

// ---------------------------------------------------------------------------
// The host turn.
// ---------------------------------------------------------------------------
void EdaCvsBoard::pump() {
    if (clock_) {
        catchUp();
        // A new processor rate moves the T-state at which the frame ends.
        if (!clock_->free() || wake_ == Clock::kNone) armFrame();
        pumpSound();
    }
    if (joysticks()) {
        if (g_joystick) g_joystick->poll();
        readSticks();
        drivePortA();
    }
    pumpVideo();
}

// ---------------------------------------------------------------------------
// The joysticks on P2. See the header note.
// ---------------------------------------------------------------------------
void EdaCvsBoard::readSticks() {
    const std::string* strap[2] = {&js1_, &js2_};
    for (int i = 0; i < 2; ++i) {
        const StickState s = resolveStick(g_joystick, *strap[i], i);
        uint8_t closed = 0;
        if (s.y < -kStickOn) closed |= 0x01;
        if (s.y > kStickOn) closed |= 0x02;
        if (s.x < -kStickOn) closed |= 0x04;
        if (s.x > kStickOn) closed |= 0x08;
        closed |= (uint8_t)((s.buttons & 0x03) << 4);
        switches_[i] = (uint8_t)(0x3F & ~closed);
    }
}

// Port B's register follows its pins while the port is an input, and they are pulled up. So
// after a reset the circuit sees FF: stick 2, with pin 8 high.
void EdaCvsBoard::drivePortA() {
    if (!joysticks()) {
        psg_.setPins(0, 0xFF);
        return;
    }
    const uint8_t b     = psg_.reg(Ay38910::kPortB);
    const int     n     = (b & 0x40) ? 1 : 0;
    const bool    pin8  = (b & (0x10 << n)) != 0;
    const uint8_t gates = (uint8_t)(((b >> (2 * n)) & 0x03) << 4 | 0x0F);
    psg_.setPins(0, (uint8_t)(0xC0 | ((pin8 ? 0x3F : switches_[n]) & gates)));
}

void EdaCvsBoard::pumpVideo() {
    if (!g_display || !vdp_.dirty() || !g_display->wantsFrame()) return;
    // `this` keys this board's own window; id titles it.
    Surface* s = g_display->acquire(this, id, Tms9918::kWidth, Tms9918::kHeight,
                                    PixelFormat::Indexed8, videoWidth_);
    if (!s) return;
    g_display->setPalette(this, Tms9918::palette());
    vdp_.render(*s);
    vdp_.clearDirty();
    g_display->present(this, s);
}

void EdaCvsBoard::syncClocks(uint64_t t) {
    // A change of the CPU's rate since the last look counts from when it happened.
    if (clock_) psg_.setCpuHz(std::min(clock_->rateChangedAt(), t), clock_->hz());
}

bool EdaCvsBoard::driven() const {
    if (psg_.sounding()) return true;
    // A program can also make sound with its writes alone, and the capacitor needs a moment
    // to settle after the last of them.
    return wrote_ && clock_ && now() - lastWrite_ <= (uint64_t)clock_->hz() / 2;
}

void EdaCvsBoard::pumpSound() {
    const uint64_t t = now();
    syncClocks(t);
    const VoiceSlice slice =
        planSlice(*clock_, renderedTo_, voiceCanPlay(*clock_, true) && driven(), this);
    if (slice.act == VoiceSlice::Act::Wait) return;
    renderedTo_ = t;
    if (slice.act == VoiceSlice::Act::Skip) {
        psg_.skipTo(t);
        settled_ = true;
        return;
    }

    const int rate = Speaker::audio()->rate();
    buf_.assign(slice.cushion, vol_(settled_ ? 0 : out_));
    const size_t first = buf_.size();
    psg_.render(t, rate, buf_);

    // One pole: out[n] = a * (out[n-1] + in[n] - in[n-1]).
    const double a = 1.0 / (1.0 + 2 * kPi * kSpeakerCornerHz / rate);
    for (size_t i = first; i < buf_.size(); ++i) {
        const double x = buf_[i];
        if (settled_) {
            in_      = x;
            out_     = 0;
            settled_ = false;
        }
        out_    = a * (out_ + x - in_);
        in_     = x;
        buf_[i] = vol_(out_);   // the user's volume, then the limiter
    }
    if (!buf_.empty()) Speaker::audio()->push(this, buf_);
}

// ---------------------------------------------------------------------------
// Reflection.
// ---------------------------------------------------------------------------
std::vector<Property> EdaCvsBoard::properties() {
    std::vector<Property> p;
    {
        Property x;
        x.name  = "port";
        x.help  = "Base of the 4-port block (the DIP switch at U11 sets A7-A2): sound at BASE "
                  "and BASE+1, video at BASE+2 and BASE+3. A multiple of 4; default 80";
        x.kind  = Kind::Int;
        x.radix = 16;
        x.min   = 0;
        x.max   = 0xFC;
        x.get   = [this] { return Value::ofInt(base_); };
        x.set   = [this](const Value& v, std::string& err) {
            if (v.i() & 3) {
                err = "the DIP switch sets only A7-A2 -- the base must be a multiple of 4";
                return false;
            }
            base_ = (uint8_t)v.i();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "vdp";
        x.help    = "The video chip in U13: 9918a (default), or 9918, the original, which has no "
                    "Graphics II mode";
        x.kind    = Kind::Enum;
        x.choices = {"9918a", "9918"};
        x.get     = [this] {
            return Value::ofStr(vdp_.variant() == Tms9918::Variant::Tms9918A ? "9918a" : "9918");
        };
        x.set = [this](const Value& v, std::string&) {
            vdp_.setVariant(v.s() == "9918" ? Tms9918::Variant::Tms9918
                                            : Tms9918::Variant::Tms9918A);
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        // J4 has the eight VI positions, and none for pin 73.
        Property x = irqJumperProperty(
            "interrupt",
            "Where the video chip's interrupt goes (J4), about 60 times a second: vi0-vi7, or "
            "none (default)",
            irq_);
        std::erase(x.choices, "int");
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "wait";
        x.help = "One wait state for each access to the board (J5 and J6). Default off";
        x.kind = Kind::Bool;
        x.get  = [this] { return Value::ofBool(wait_); };
        x.set  = [this](const Value& v, std::string&) {
            wait_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    auto joyHelp = [](const char* n, const char* pad) {
        return std::string("The host stick that drives joystick ") + n +
               " of an MSX joystick adapter on P2: auto (gamepad " + pad +
               ", else the keyboard), keyboard, a device index, or none (default). With none "
               "for both, P2 is empty";
    };
    p.push_back(joystickProperty("joystick1", joyHelp("1", "0"), js1_));
    p.push_back(joystickProperty("joystick2", joyHelp("2", "1"), js2_));
    p.push_back(volumeProperty(vol_));
    p.push_back(Display::widthProperty(videoWidth_));
    return p;
}

std::vector<std::string> EdaCvsBoard::statusLines() const {
    char line[128];
    std::vector<std::string> out;
    std::snprintf(line, sizeof line, "video     %s, interrupt %s", modeName(vdp_),
                  (vdp_.reg(1) & 0x20) ? "enabled" : "disabled");
    out.emplace_back(line);
    std::string regs = "vdp regs ";
    for (int i = 0; i < 8; ++i) {
        std::snprintf(line, sizeof line, " %02X", vdp_.reg(i));
        regs += line;
    }
    std::snprintf(line, sizeof line, "   status %02X, address %04X", vdp_.status(),
                  vdp_.address());
    out.push_back(regs + line);
    regs = "psg regs ";
    for (int i = 0; i < 16; ++i) {
        std::snprintf(line, sizeof line, " %02X", psg_.reg(i));
        regs += line;
    }
    out.push_back(regs);
    out.push_back("sound     " + voiceStatus(clock_, driven()));
    if (joysticks() && g_joystick) g_joystick->poll();
    const std::string* strap[2] = {&js1_, &js2_};
    for (int i = 0; i < 2; ++i) {
        if (*strap[i] == "none") continue;
        std::string s = "joystick" + std::to_string(i + 1) + " (" + *strap[i] + ")";
        while (s.size() < 24) s += ' ';
        out.push_back(s + describeStick(g_joystick, *strap[i], i));
    }
    return out;
}

std::vector<MapEntry> EdaCvsBoard::ioMap() const {
    const uint32_t b = base_;
    return {
        {b, b, "read/write", "EDA CVS -- PSG: OUT register number, IN register data"},
        {b + 1, b + 1, "write", "EDA CVS -- PSG register data"},
        {b + 2, b + 2, "read/write", "EDA CVS -- video RAM data"},
        {b + 3, b + 3, "read/write", "EDA CVS -- VDP: OUT registers and address, IN status"},
    };
}

} // namespace altair
