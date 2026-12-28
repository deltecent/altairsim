#pragma once
//
// EDA Color Video & Sound Generator -- a TMS9918A video processor with 16 KB of its own RAM
// and an AY-3-8910 sound generator on one S-100 board (Electronic Design Associates, 1980).
// See reference/EDA_Video_Sound.md and docs/boards/eda-cvs.md.
//
// FOUR PORTS from BASE (the DIP switch at U11 sets A7-A2; default 80), and no memory. A1
// selects the chip: 0 the sound generator (PSG), 1 the video processor (VDP).
//
//            OUT                               IN
//   BASE+0   latch a PSG register number       the selected PSG register
//   BASE+1   the selected PSG register         undefined: the PSG is inactive. FF here
//   BASE+2   video RAM                         video RAM
//   BASE+3   VDP registers and addresses       VDP status
//
// NPOC is the only reset wire on the board. RESET* does not reach it.
//
// THE FRAME comes from the board's own crystal, so it keeps real time, and it is counted from
// the bus's real-time count (core/busclock.h). Nothing on the board can see a frame go by
// except through the VDP's status and its interrupt, and nothing can change the VDP except an
// access from the bus. So the board looks at the count before each access, and a frame that
// has ended since the last look is delivered then: the sprite flags come out the same as at
// the moment itself.
//
// THE INTERRUPT is the one thing that must arrive on its own. A Clock deadline for the end of
// the frame is armed while the VDP's interrupt is enabled, J4 is fitted, and the flag is not
// up yet -- and at no other time, because a deadline that is always queued keeps a machine
// from ever stopping on a HLT (core/debug.cpp). HostTicker is not used: it counts its period
// from the moment it is started, so a program that turns the interrupt off and on more than
// 60 times a second would never see a frame.
//
// THE SOUND is made in pump(), from the PSG's render(), through the capacitor between the
// amplifier and the speaker. It plays only with a crystal (host/speaker.h, planSlice()).
//
// TWO JOYSTICKS can be on P2, the connector for the PSG's I/O ports, through a small add-on
// board with the joystick circuit of the MSX computers. EDA did not make it, so it is there
// only when `joystick1` or `joystick2` is not `none`. Without it P2 is empty, and an input
// port reads FF. See reference/MSX Joystick Interface.md.
//
//   IOA0-3   up, down, left, right of the selected stick; 0 = pressed
//   IOA4-5   triggers A and B of the selected stick; 0 = pressed
//   IOA6-7   not connected
//   IOB0-1   open-collector drivers on triggers A and B of stick 1; 0 pulls the line low
//   IOB2-3   the same for stick 2
//   IOB4-5   pin 8 of stick 1 and stick 2, the common of its switches: 1 = none can be read
//   IOB6     0 selects stick 1, 1 selects stick 2
//
// pump() reads the sticks from the host. The circuit is worked out again after every access
// that can move port B, so a program can select a stick and read it in one host turn.

#include "chips/ay38910.h"
#include "chips/tms9918.h"
#include "core/board.h"
#include "core/clock.h"
#include "host/volume.h"

#include <cstdint>
#include <string>
#include <vector>

namespace altair {

class Display;   // host/display.h -- injected; the board never learns it is SDL
class Joystick;  // host/joystick.h -- the same

class EdaCvsBoard : public Board {
public:
    EdaCvsBoard() = default;
    ~EdaCvsBoard() override;

    std::string type() const override { return "edacvs"; }

    bool    decodes(const BusCycle& c) const override;
    uint8_t read(const BusCycle& c) override;
    void    write(const BusCycle& c) override;

    uint8_t assertsVi() const override { return vdp_.irq() ? viBit(irq_) : 0; }

    void reset(Reset r) override;
    void power() override;
    void pump() override;

    // SNAPSHOT/RESTORE (DESIGN.md 13): both chips. The straps are config, and the place in the
    // frame is real time, which does not travel.
    void serialize(StateWriter& w) const override;
    void deserialize(StateReader& r) override;

    void configChanged() override;
    void clockAttached() override;

    std::vector<Property>    properties() override;
    std::vector<std::string> statusLines() const override;
    std::vector<MapEntry>    ioMap() const override;

    // The host video service, wired once in main.cpp / tests/main.cpp. Borrowed.
    static void setDisplay(Display* d);
    // The host game-controller service, the same.
    static void setJoystick(Joystick* j);

    // A stick counts as pushed past half of its travel.
    static constexpr int kStickOn = 16384;

    // The color clock divided by two, by U15.
    static constexpr uint32_t kPsgHz = 1789772;

    // C33 and C34 (250 uF each, in parallel) and the speaker (8 ohms) make a high-pass filter
    // after the amplifier. This is its corner, 39.8 Hz. From the schematic, PN 1002.
    static constexpr double kSpeakerCornerHz = 1.0 / (2 * 3.14159265358979 * 8 * 500e-6);

    // The number of frames that have ended by tick `tick` of the 2 MHz bus clock, and the
    // first tick at which `frame` frames have. Exact, with no drift.
    static uint64_t framesAt(uint64_t tick);
    static uint64_t tickOf(uint64_t frame);

    // ---- for tests ----
    const Tms9918& vdp() const { return vdp_; }
    const Ay38910& psg() const { return psg_; }

private:
    uint64_t now() const { return clock_ ? clock_->now() : 0; }
    uint64_t frameNow() const;

    // Deliver a frame that has ended since the last look.
    void catchUp();
    // Arm the deadline for the end of the frame, or cancel it. See the header note.
    void armFrame();

    // Tell the PSG the CPU's rate, up to T-state `t`.
    void syncClocks(uint64_t t);
    // Is there anything to hear: a sound that goes on, or a recent write?
    bool driven() const;
    void pumpSound();
    void pumpVideo();

    // Is the joystick add-on on P2?
    bool joysticks() const { return js1_ != "none" || js2_ != "none"; }
    // Take the switches of both sticks from the state the service holds. It does not poll.
    void readSticks();
    // Drive port A's pins from the switches and from port B.
    void drivePortA();

    // ---- straps ----
    uint8_t   base_ = 0x80;             // U11
    IrqJumper irq_  = IrqJumper::None;  // J4
    bool      wait_ = false;            // J5 and J6
    std::string js1_ = "none";          // the host stick behind each connector
    std::string js2_ = "none";          // (host/joystick_strap.h)

    Tms9918 vdp_;
    Ay38910 psg_{kPsgHz};

    // ---- the frame ----
    uint64_t      frame_ = 0;   // the frames delivered, as framesAt() counts them
    Clock::Handle wake_  = Clock::kNone;

    // ---- the joysticks ----
    uint8_t switches_[2] = {0x3F, 0x3F};   // up, down, left, right, A, B; 0 = closed

    // ---- the picture ----
    int videoWidth_ = 0;  // host window width in px, 0 = auto

    // ---- the sound ----
    uint64_t renderedTo_ = 0;
    uint64_t lastWrite_  = 0;       // T-state of the last write to a sound register
    bool     wrote_      = false;   // one since power-on or restore
    bool     settled_    = true;    // the capacitor has charged to the level: no step to come
    double   in_ = 0, out_ = 0;     // the filter's last sample in, and out
    std::vector<int16_t> buf_;
    Volume   vol_;
};

} // namespace altair
