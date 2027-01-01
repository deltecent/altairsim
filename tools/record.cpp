//
// record -- make a video of a guest's picture and sound, with no window and no person.
//
// A TOOL, NOT A FEATURE, as tapetool.cpp is. To record a game while you play it, use the
// screen recorder of your computer. This is for the other case: the same program, from the
// same start, gives the same frames every time it runs.
//
//   record MACHINE START SECONDS OUTDIR [PROGRAM.HEX]
//
//   record sol20 C000 5 out               SOLOS comes up
//   record mine.toml 0100 30 out DEMO.HEX
//
// It writes OUTDIR/video.rgb (raw 24-bit frames, 60 a second) and OUTDIR/sound.wav, and it
// prints the ffmpeg command that makes an .mp4 of the two.
//
// THERE IS NO REAL TIME IN HERE. A frame is due each 1/60 second of the CLOCK's time, and the
// host time that a board can ask for (a cursor's blink, the bus CLOCK) is made from the
// same count. So the speed of the computer changes only how long you wait.
//
// The machine gets no console and no serial line: each unit is connected to `null`, whatever
// its file says. Nothing typed can reach the guest, and no real port opens.

#include "boards/cadzilla.h"
#include "boards/compupro-disk1.h"
#include "boards/compupro-interfacer1.h"
#include "boards/compupro-ss1.h"
#include "boards/cromemco-16fdc.h"
#include "boards/cromemco-d7a.h"
#include "boards/cromemco-dazzler.h"
#include "boards/eda-cvs.h"
#include "boards/farmtek-fdcplus.h"
#include "boards/fujinet.h"
#include "boards/gsio.h"
#include "boards/io4.h"
#include "boards/mits-2sio.h"
#include "boards/mits-884pio.h"
#include "boards/mits-88c700.h"
#include "boards/mits-88lpc.h"
#include "boards/mits-88pio.h"
#include "boards/mits-88sio.h"
#include "boards/mits-88uio.h"
#include "boards/mits-frontpanel.h"
#include "boards/mits-turnkey.h"
#include "boards/pmmi-mm103.h"
#include "boards/polymorphic-cpu.h"
#include "boards/polymorphic-vti.h"
#include "boards/proctech-sol.h"
#include "boards/proctech-vdm1.h"
#include "boards/sd-sbc.h"
#include "boards/sd-vdb8024.h"
#include "boards/vector-bitstreamer.h"
#include "boards/vector-bitstreamer2.h"
#include "boards/vector-fwii.h"
#include "boards/vector-zcb.h"
#include "config/toml.h"
#include "core/hex.h"
#include "core/machine.h"
#include "core/machines.h"
#include "host/audio.h"
#include "host/cardimg.h"
#include "host/display_null.h"
#include "host/endpoint.h"
#include "host/framedump.h"
#include "host/joystick_null.h"
#include "host/media.h"
#include "host/speaker.h"
#include "host/wav.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace altair;

namespace {

constexpr int kFps     = 60;
constexpr int kRate    = 48000;
constexpr int kPerTick = kRate / kFps;  // samples in one frame: exact

// A NullDisplay that remembers which board drew first. That board's picture is the video.
class Screen : public NullDisplay {
public:
    void present(Owner o, Surface* s) override {
        NullDisplay::present(o, s);
        if (!first_) first_ = o;
        else if (o != first_) others_ = true;
    }
    Owner first() const { return first_; }
    bool  others() const { return others_; }

private:
    Owner first_  = nullptr;
    bool  others_ = false;
};

// A sound device that keeps what it is given. One track for each voice, because a board can
// have two speakers, and each pushes the same slice of time.
class Recorder : public Audio {
public:
    int    rate() const override { return kRate; }
    bool   available() const override { return true; }
    size_t queued(Owner) const override { return 1; }  // never dry, so no cushion is added

    void push(Owner o, std::span<const int16_t> s) override {
        auto& t = tracks_[o];
        // A voice that was silent pushed nothing. Its next sound starts at this frame. A
        // voice that goes on is a sample short at most, and must not get a gap.
        if (t.size() + 2 < start_) t.resize(start_, 0);
        t.insert(t.end(), s.begin(), s.end());
    }

    void frame(size_t n) { start_ = n * (size_t)kPerTick; }

    AudioBuffer mix(size_t frames) const {
        AudioBuffer out;
        out.rate = (uint32_t)kRate;
        out.s.assign(frames * (size_t)kPerTick, 0.0f);
        for (const auto& [owner, t] : tracks_)
            for (size_t i = 0; i < std::min(t.size(), out.s.size()); ++i)
                out.s[i] += (float)t[i] / 32768.0f;
        for (float& v : out.s) v = std::clamp(v, -1.0f, 1.0f);
        return out;
    }

private:
    std::map<Owner, std::vector<int16_t>> tracks_;
    size_t                                start_ = 0;
};

// The wiring main.cpp does, with these services in place of a window and a sound device.
// A new board with a serial line, a picture or a joystick needs its line here too.
void wire(Display* d, Joystick* j, Audio* a) {
    auto null = [](const std::string&, std::string& err) { return resolveEndpoint("null", err); };
    Sio2Board::setResolver(null);
    TurnkeyBoard::setResolver(null);
    SerialBoardBase::setResolver(null);
    SbcBoard::setResolver(null);
    Bitstreamer2Board::setResolver(null);
    ZcbBoard::setResolver(null);
    BitstreamerBoard::setResolver(null);
    UioBoard::setResolver(null);
    C700Board::setResolver(null);
    LpcBoard::setResolver(null);
    PioBoard::setResolver(null);
    Pio4Board::setResolver(null);
    SolBoard::setResolver(null);
    Vdb8024Board::setResolver(null);
    FwiiBoard::setResolver(null);
    PolyCpuBoard::setResolver(null);
    VtiBoard::setResolver(null);
    PmmiBoard::setResolver(null);
    StrapSerialBoard::setResolver(null);
    InterfacerOneBoard::setResolver(null);
    Io4Board::setResolver(null);
    CromemcoFdcBoard::setResolver(null);
    CompuProDisk1Board::setResolver(null);
    FrontPanelBoard::setResolver(null);
    Ss1Board::setResolver(null);
    FdcPlusBoard::setResolver(null);
    FujiNetBoard::setResolver(null);

    VdmBoard::setDisplay(d);
    DazzlerBoard::setDisplay(d);
    Vdb8024Board::setDisplay(d);
    FwiiBoard::setDisplay(d);
    VtiBoard::setDisplay(d);
    CadzillaBoard::setDisplay(d);
    EdaCvsBoard::setDisplay(d);

    D7aBoard::setJoystick(j);
    EdaCvsBoard::setJoystick(j);
    Speaker::setAudio(a);
    setMediaResolver(openHostMedia);
}

int usage() {
    std::fprintf(stderr,
                 "usage: record MACHINE START SECONDS OUTDIR [PROGRAM.HEX]\n"
                 "\n"
                 "  MACHINE      a built-in machine, or a machine file\n"
                 "  START        the address where the processor starts, in hex\n"
                 "  SECONDS      how much of the guest's time to record\n"
                 "  OUTDIR       gets video.rgb and sound.wav\n"
                 "  PROGRAM.HEX  an Intel HEX file to load first\n"
                 "\n"
                 "The machine's `startup` commands are not run. Its serial lines and its\n"
                 "keyboard are connected to nothing, so a guest that waits for a key waits\n"
                 "to the end. A machine with no crystal runs at 2 MHz.\n");
    return 2;
}

int fail(const std::string& why) {
    std::fprintf(stderr, "record: %s\n", why.c_str());
    return 1;
}

bool load(const std::string& path, Machine& m, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        err = "cannot open '" + path + "'";
        return false;
    }
    const std::vector<uint8_t> text{std::istreambuf_iterator<char>(f),
                                    std::istreambuf_iterator<char>()};
    Image img;
    if (!loadHex(text, img, err)) {
        err = path + ": " + err;
        return false;
    }
    for (const auto& [at, byte] : img.bytes) {
        m.bus.memWrite((uint16_t)at, byte);
        if (m.bus.peek((uint16_t)at) == byte) continue;
        char b[64];
        std::snprintf(b, sizeof b, ": no RAM at %04X", (unsigned)(at & 0xFFFF));
        err = path + b;
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 5 || argc > 6) return usage();
    const std::string machine = argv[1];
    char*             end     = nullptr;
    const long        pc      = std::strtol(argv[2], &end, 16);
    if (end == argv[2] || *end || pc < 0 || pc > 0xFFFF) return usage();
    const double seconds = std::strtod(argv[3], &end);
    if (end == argv[3] || *end || !(seconds > 0) || seconds > 86400) return usage();
    const size_t                frames = (size_t)std::max(1L, std::lround(seconds * kFps));
    const std::filesystem::path dir    = argv[4];

    // Before the Machine, so that they outlive the boards that hold them.
    Screen       screen;
    NullJoystick stick;
    Recorder     sound;
    wire(&screen, &stick, &sound);

    Machine     m;
    std::string err;
    if (looksLikeFile(machine)) {
        if (!loadToml(machine, m, err)) return fail(err);
    } else {
        const BuiltinMachine* b = findMachine(machine);
        if (!b) return fail("no built-in machine '" + machine + "'");
        if (!loadMachine(*b, m, err)) return fail(err);
    }
    if (!m.cpu()) return fail("the machine has no processor");

    // No crystal means no fixed relation between the guest's time and a second, and a board
    // makes no sound then (DESIGN.md 7.4).
    if (m.clock.free()) {
        for (const auto& b : m.boards())
            if (dynamic_cast<CpuCard*>(b.get()) &&
                !setProperty(*b, "clock_hz", "2000000", err))
                return fail(err);
    }

    uint64_t frame = 0;
    m.bus.busClock().setHostNs([&frame] { return frame * 1000000000ull / kFps; });

    if (argc == 6 && !load(argv[5], m, err)) return fail(err);
    m.cpu()->setPc((uint16_t)pc);

    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::string videoPath = (dir / "video.rgb").string();
    const std::string soundPath = (dir / "sound.wav").string();
    std::ofstream     video(videoPath, std::ios::binary | std::ios::trunc);
    if (!video) return fail("cannot write '" + videoPath + "'");

    int    w = 0, h = 0;
    size_t waiting = 0;  // frames before the first picture: black, once its size is known
    bool   halted  = false;
    double due     = (double)m.clock.now();
    for (; frame < frames; ++frame) {
        // The rate is read each time, because a guest can change it (SIMCLK).
        due += (double)m.clock.hz() / kFps;
        while (!halted && (double)m.clock.now() < due) {
            // No instruction takes more than 23 T-states, so this many cannot pass `due`
            // by more than one.
            const uint64_t left = (uint64_t)(due - (double)m.clock.now());
            halted = m.debug.run(left / 23 + 1).why == StopReason::Halted;
        }
        screen.setHostSeconds((double)frame / kFps);
        sound.frame((size_t)frame);
        m.pump();

        const Display::Owner o = screen.first();
        if (!o) {
            ++waiting;
            continue;
        }
        const Surface* s = screen.surface(o);
        if (!w) {
            w = s->width();
            h = s->height();
            const std::vector<char> black((size_t)w * (size_t)h * 3, 0);
            for (; waiting; --waiting) video.write(black.data(), (std::streamsize)black.size());
        }
        if (s->width() != w || s->height() != h)
            return fail("the picture changed from " + std::to_string(w) + "x" +
                        std::to_string(h) + " to " + std::to_string(s->width()) + "x" +
                        std::to_string(s->height()) + " at frame " + std::to_string(frame) +
                        ". A video has one size.");
        const std::vector<uint8_t> rgb = frameRgb(*s, screen.palette(o));
        video.write(reinterpret_cast<const char*>(rgb.data()), (std::streamsize)rgb.size());
    }
    video.close();
    if (!w) return fail("no board drew a picture");
    if (!video) return fail("cannot write all of '" + videoPath + "'");

    const AudioBuffer          pcm = sound.mix(frames);
    const std::vector<uint8_t> wav = buildWav(pcm);
    std::ofstream              af(soundPath, std::ios::binary | std::ios::trunc);
    af.write(reinterpret_cast<const char*>(wav.data()), (std::streamsize)wav.size());
    af.close();
    if (!af) return fail("cannot write '" + soundPath + "'");

    const bool silent = std::all_of(pcm.s.begin(), pcm.s.end(), [](float v) { return v == 0; });
    std::printf("%zu frames, %dx%d, %s\n", frames, w, h, silent ? "no sound" : "with sound");
    if (halted) std::printf("The processor halted before the end.\n");
    if (screen.others()) std::printf("More than one board drew. This is the first one.\n");
    // Each pixel doubled: it stays sharp, and H.264 needs an even width and height. The color
    // matrix is named, because a player that must guess it can show the wrong colors. The
    // filter is in quotes, because zsh takes a bare `*` as a file pattern.
    std::printf("\nffmpeg -f rawvideo -pixel_format rgb24 -video_size %dx%d -framerate %d "
                "-i \"%s\" -i \"%s\" "
                "-vf \"scale=iw*2:ih*2:flags=neighbor:out_color_matrix=bt709\" "
                "-pix_fmt yuv420p -colorspace bt709 \"%s\"\n",
                w, h, kFps, videoPath.c_str(), soundPath.c_str(),
                (dir / "video.mp4").string().c_str());
    return 0;
}
