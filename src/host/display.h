#pragma once
//
// Display -- the host video service a graphics board draws into (DESIGN.md 7.4).
//
// THE BOARD NEVER CALLS SDL. A VDM-1 or a Dazzler renders its picture into a
// Surface (an indexed-color pixel buffer) and hands it to present(); what turns
// that into a window, and how it scales, is the host's business and lives behind
// this interface. So the board compiles and RUNS with no graphics library at all
// -- against a NullDisplay (display_null.h) it renders into memory and a test
// reads the pixels back, which is exactly how a headless CI build proves the card.
//
// This is the display analogue of host/stream.h's ByteStream: the seam that keeps
// a board pure. A board's read()/write() are pure computation over state; anything
// that has to reach the outside world happens through an injected service, at a
// known point in emulated time (Board::pump(), DESIGN.md 7.1) -- never from inside
// a bus cycle, and never by owning the host's frame rate (DESIGN.md 7.4 #1: the
// SDL event loop does not own the main loop; the display is pumped once per slice).
//
// KEYSTROKES DO NOT GO INTO A BOARD FROM HERE. A display is output only. The
// VDM-1's keyboard is a SEPARATE parallel board, and a Dazzler game's joystick is an
// input port -- both take their bytes from a ByteStream/endpoint (host/endpoint.h),
// never from the window directly. But a windowed host DOES capture keystrokes when
// its window has focus, and those must reach the guest the same way the terminal's
// do: through the one Console (host/console.h), which is the recorded input queue
// (DESIGN.md 7.4). So a Display has an optional KEY SINK -- a callback the
// composition root points at Console::inject -- and the SDL window drains its key
// events into it. The board still reads only its ByteStream; window and terminal
// keys merge in the Console before any board sees them, so RECORD/REPLAY is intact.

#include "core/value.h"

#include <cctype>
#include <chrono>
#include <cstdint>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace altair {

// CLIPBOARD TEXT AS KEYSTROKES (paste into a window). The host clipboard is UTF-8 with the
// host's line ends; the guest is a 7-bit machine whose Return key sends CR. So: CR LF, LF and
// CR each become one CR; TAB stays; printable ASCII stays; any other control byte is dropped;
// each non-ASCII character (one UTF-8 sequence) becomes one '?', so a curly quote is seen and
// not silently lost. A trailing line end is kept: a pasted command line runs, as typed.
inline std::string pasteKeys(const std::string& utf8) {
    std::string out;
    out.reserve(utf8.size());
    for (size_t i = 0; i < utf8.size(); ++i) {
        const unsigned char c = (unsigned char)utf8[i];
        if (c == '\r') {
            out += '\r';
            if (i + 1 < utf8.size() && utf8[i + 1] == '\n') ++i;
        } else if (c == '\n') {
            out += '\r';
        } else if (c == '\t' || (c >= 0x20 && c < 0x7F)) {
            out += (char)c;
        } else if (c >= 0xC0) {
            out += '?';  // the lead byte of a UTF-8 sequence; its continuation bytes follow
        }               // 0x80-0xBF (continuation), DEL and other controls: dropped
    }
    return out;
}

// One palette entry. Alpha is carried for the host's benefit (a real color TV has
// none); a board leaves it 255. The Dazzler builds 16 of these from its RGBI
// nibble; the VDM-1 uses two (background, foreground).
struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

// How a Surface stores its pixels.
//
//   Indexed8   -- one byte per pixel, an index into the palette set with
//                 setPalette(). This is what BOTH period boards want: the Dazzler
//                 is natively a palette machine (a 4-bit nibble per element) and
//                 the VDM-1 is two colors. The host resolves index->Color when it
//                 uploads the frame, so normal/reverse video and a Dazzler color
//                 change are a setPalette() away, with no re-render.
//   Rgb32      -- four bytes per pixel, R,G,B,A, the color itself; the palette is not
//                 used. For a board whose color logic has more inputs than one 8-bit
//                 index: CADzilla's Bt453 takes P7..0 AND an overlay select OL1..0, so the
//                 board runs the RAMDAC itself (Bt453::lookup) and hands the host colors,
//                 rather than teaching the host the part's rules.
enum class PixelFormat {
    Indexed8,
    Rgb32,
};

// Bytes one pixel of `fmt` takes in a Surface.
constexpr int bytesPerPixel(PixelFormat fmt) { return fmt == PixelFormat::Rgb32 ? 4 : 1; }

// A drawable buffer the board fills and present()s. Concrete and owns its pixels --
// a board does not allocate host memory, it asks the Display to acquire() one and
// then writes into pixels(). The Display may hand back the SAME Surface every
// frame (it does: acquire() is idempotent for a given owner + w,h,format), so a board
// must treat the contents as undefined and paint the whole frame each pump().
class Surface {
public:
    Surface(int w, int h, PixelFormat fmt)
        : w_(w), h_(h), fmt_(fmt), pixels_((size_t)w * (size_t)h * (size_t)bytesPerPixel(fmt), 0) {}

    int width() const { return w_; }
    int height() const { return h_; }
    PixelFormat format() const { return fmt_; }

    // Bytes per row. Both formats are tightly packed, so pitch == width x bytesPerPixel;
    // kept explicit so a host that wants row alignment does not force every board's inner
    // loop to change.
    int pitch() const { return w_ * bytesPerPixel(fmt_); }

    // The pixel bytes, row-major, top-left origin. Mutable for the board to paint;
    // const for the host to upload.
    std::span<uint8_t> pixels() { return pixels_; }
    std::span<const uint8_t> pixels() const { return pixels_; }

    // One pixel, bounds-checked to a no-op off the edge -- a glyph or a sprite that
    // runs past the margin clips instead of corrupting the next row. Indexed8 only: an
    // Rgb32 board writes pixels() itself (a no-op here, never a byte of a color).
    void put(int x, int y, uint8_t index) {
        if (fmt_ != PixelFormat::Indexed8) return;
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
        pixels_[(size_t)y * (size_t)w_ + (size_t)x] = index;
    }

    // Indexed8: every pixel `index`. Rgb32: every pixel opaque black (there is no index).
    void clear(uint8_t index = 0) {
        if (fmt_ == PixelFormat::Rgb32) {
            for (size_t i = 0; i < pixels_.size(); ++i) pixels_[i] = (i & 3) == 3 ? 255 : 0;
            return;
        }
        for (auto& p : pixels_) p = index;
    }

private:
    int w_, h_;
    PixelFormat fmt_;
    std::vector<uint8_t> pixels_;
};

class Display {
public:
    virtual ~Display() = default;

    // WHO IS DRAWING. Every board-facing call carries the drawing board's identity --
    // its `this`, as an opaque handle the Display never dereferences -- because a host
    // opens ONE WINDOW PER BOARD (issue #234) and the handle is which window. Two video
    // boards of the same resolution (two VDM-1s at 512x208) would otherwise land on one
    // Surface; the owner is what tells them apart. The board is the natural key: it already
    // owns its `width`, and it is the thing whose picture the window shows. A `terminal:`
    // window or any future drawer keys the same way, with no per-type base class.
    using Owner = const void*;

    // Get the buffer to draw this frame's picture into, at the board's logical
    // resolution, for the given owner's window. The Display owns it; the board must not
    // delete it and must not keep the pointer past the next acquire() (the host may resize
    // or reuse it). Called once per pump() by the board -- cheap on the steady state, since
    // the dimensions do not change frame to frame. `targetWidthPx` is the owner's window
    // WIDTH (0 = auto, ~half the screen); it lives on the board (Display::widthProperty) and
    // is handed down here because the window it sizes belongs to this owner. See windowWidth.
    //
    // `label` NAMES THE WINDOW after the board whose picture it shows -- its id (`vdm0`,
    // `daz0`), so a machine with two video boards puts two differently-titled windows on
    // screen and the operator can tell them apart. The board is the honest source of its own
    // name; the machine name (setTitle) still frames it. Stable frame to frame, so the host
    // caches it and retitles only on a change.
    virtual Surface* acquire(Owner owner, const std::string& label, int w, int h,
                             PixelFormat fmt, int targetWidthPx) = 0;

    // Show the owner's frame. On a windowed host this uploads the Surface to that board's
    // window texture and scales it (nearest-neighbor, integer where it fits) so low-res
    // pixels stay crisp; on a NullDisplay it does nothing. present() is also where the host
    // pumps its own event queue on the main thread (DESIGN.md 7.4 #2) -- but it never blocks
    // on vsync, because emulated time, not the monitor, owns the clock.
    virtual void present(Owner owner, Surface* s) = 0;

    // The palette the owner's Indexed8 Surface resolves against (an Rgb32 one uses none).
    // Up to 256 entries; a board
    // sets only as many as it uses (2 for the VDM-1, 16 for the Dazzler). Entries a board
    // never sets stay black. Cheap enough to call every frame or only on a change -- the host
    // caches it per window.
    virtual void setPalette(Owner owner, std::span<const Color> colors) = 0;

    // The keyboard sink (see the header note). A windowed host delivers focus
    // keystrokes here as ASCII, with the OWNER of the window they were typed in (null when
    // the host cannot tell). The composition root sends a terminal window's keys down that
    // terminal's line and every other window's to Console::inject (src/main.cpp). Left null
    // on a headless host -- a NullDisplay never captures a key, so it never calls it.
    using KeySink = std::function<void(Owner, const uint8_t*, size_t)>;
    void setKeySink(KeySink s) { keySink_ = std::move(s); }

    // KEYS WITH NO ASCII CODE. A host keyboard has arrows and a Home key; ASCII has
    // no character for either, so a windowed host has to be told what byte to send
    // and the answer is the guest's, not the terminal's. The Sol-20 also has three
    // more no-ASCII keys that a modern keyboard has nothing to borrow for at all --
    // MODE SELECT, CLEAR and LOAD -- so a windowed host reaches those through function
    // keys (F1/F2/F3 in the SDL back end); issue #59.
    //
    // The defaults are the Processor Technology codes (reference/Sol-20.md, Table
    // 7-4), because the machines with a window are the ones with a VDM in them: a
    // Sol-20's own keyboard sends these, and SOLOS's display driver masks the top
    // bit, so the same byte drives CUTER and a bare VDM-1 the same way. A guest that
    // wants something else -- or nothing, which is what `0` means -- can be given it
    // here rather than by editing the host. That knob is not exposed to the operator
    // yet; see the mapping design in issue #59.
    //
    // THE TABLE LIVES HERE, NOT IN THE SDL BACK END. The window's job is to say
    // WHICH key was pressed; deciding what that key is worth in bytes is the same
    // kind of call as RETURN sending 0D, and belongs where it can be read, tested
    // and overridden without a graphics library.
    enum class SpecialKey { Up, Down, Left, Right, Home, Mode, Clear, Load, Count_ };

    uint8_t specialKey(SpecialKey k) const { return special_[(size_t)k]; }
    void    setSpecialKey(SpecialKey k, uint8_t code) { special_[(size_t)k] = code; }

    // A built-in terminal encodes arrows in its OWN dialect (VT100 ESC[A, VT52 ESCA,
    // ADM-3A ^K), so it needs to learn which key was pressed, not the byte the table above
    // would pick. When this sink is set it takes precedence over that table (see
    // emitSpecialKey); the composition root sends it to the terminal whose window it was
    // pressed in, and falls back to the byte-table Console injection for any other window
    // (src/main.cpp).
    using SpecialKeySink = std::function<void(Owner, SpecialKey)>;
    void setSpecialKeySink(SpecialKeySink s) { specialKeySink_ = std::move(s); }

    // THE MOUSE AND COPY, for selecting text in a terminal window. The back end knows windows
    // and pixels; the terminal knows cells and text. So the back end says only where the left
    // button went, in the PICTURE's own pixels (the Surface the owner drew: bezel removed,
    // scaling and the crt stretch undone), and which window asked to copy. The composition
    // root sends both to the terminal whose window it was (src/main.cpp), as it does keys.
    struct Pointer {
        enum class Kind { Down, Drag, Up } kind = Kind::Down;
        int x = 0, y = 0;  // picture pixels; may lie outside the picture during a drag
    };
    using PointerSink = std::function<void(Owner, const Pointer&)>;
    void setPointerSink(PointerSink s) { pointerSink_ = std::move(s); }
    void emitPointer(Owner from, const Pointer& p) {
        if (pointerSink_) pointerSink_(from, p);
    }
    using CopySink = std::function<void(Owner)>;
    void setCopySink(CopySink s) { copySink_ = std::move(s); }
    void emitCopy(Owner from) {
        if (copySink_) copySink_(from);
    }
    // Put text on the host clipboard. Nothing to do without a window system.
    virtual void setClipboardText(const std::string&) {}

    // IS THE HOST READY FOR ANOTHER FRAME? A board asks BEFORE it paints, because
    // painting is the expensive half: a VDM-1 frame is 106,496 pixels cleared and
    // 106,496 glyph bits walked, and the run loop pumps every 2000 instructions. Left
    // unchecked that is ~106 pixel operations per emulated instruction, which measured
    // as a 94x slowdown on any machine with a video card in it -- the card, not the
    // CPU, was the emulator's speed limit.
    //
    // THE FRAME RATE IS THE HOST'S BUSINESS, NOT THE BOARD'S. A real VDM-1 scanned at
    // the monitor's rate no matter what the 8080 was doing, and the guest could not
    // observe the difference -- nothing on the S-100 side reads back a pixel. So this
    // is a pure host-side economy: it changes what is DRAWN, never what is COMPUTED,
    // and the status bits a guest CAN time (D0's one-shot, D1's scan-advance) come off
    // the Clock and are untouched by it.
    //
    // DEFAULT IS UNLIMITED, AND THAT IS DELIBERATE. Wall-clock rate limiting is
    // nondeterministic, so a test must be able to opt out and get "paint every time I
    // ask". tests/main.cpp leaves the limit at 0; src/main.cpp sets 60. The board's
    // own change detection is the deterministic half and is always on.
    void setFrameLimitHz(double hz) { frameMinPeriod_ = hz > 0 ? 1.0 / hz : 0.0; }

    bool wantsFrame() {
        if (frameMinPeriod_ <= 0.0) return true;  // unlimited -- tests, and headless
        auto now = std::chrono::steady_clock::now();
        std::chrono::duration<double> since = now - lastFrame_;
        if (since.count() < frameMinPeriod_) return false;
        lastFrame_ = now;
        return true;
    }

    // SECONDS OF WALL TIME, monotonic, zero at the first call. FOR A BOARD'S OWN
    // OSCILLATOR, AND FOR NOTHING ELSE.
    //
    // Emulated time is the Clock's, and a board must never take a duration a guest
    // can OBSERVE from anywhere else (DESIGN.md 7.5). But some of the metal on a
    // video card is not on the CPU's crystal and never was: the VDM-1's cursor blink
    // runs off its own oscillator at about 1 Hz (reference/Processor Technology
    // VDM-1.md), asynchronous to the 8080, and nothing on the S-100 side can read its
    // phase back. Driving it from the Clock made it a function of how fast the HOST
    // retires instructions -- so at `clock_hz = 0` the cursor strobed, which is not
    // what the card does and not something a guest could have caused.
    //
    // It lives HERE, behind the injected service, for the same reason wantsFrame()
    // does: the board stays pure, a headless host answers deterministically, and a
    // test can say what time it is instead of racing one (display_null.h).
    virtual double hostSeconds() {
        auto now = std::chrono::steady_clock::now();
        if (!epochSet_) { epoch_ = now; epochSet_ = true; }
        return std::chrono::duration<double>(now - epoch_).count();
    }

    // IS THERE A REAL WINDOW BEHIND THIS SERVICE? A board never asks -- it draws into a
    // Surface either way, and a NullDisplay is a full, valid Display (that is the whole
    // point of the seam). But an ENDPOINT can: a `terminal:` line is only useful if a
    // person can see it and type at it, so it refuses at CONNECT when the injected display
    // is headless (a no-SDL build, or a test's NullDisplay) rather than opening a serial
    // line into the void. The default is false -- only the SDL back end, with a window on
    // the screen, answers true.
    virtual bool isWindowed() const { return false; }

    // IS A WINDOW ON THE SCREEN RIGHT NOW? Not the same question as isWindowed(): that one
    // asks whether this host CAN open a window, this one whether a board has drawn one that
    // is still up. The --mcp server asks it to decide whether it must wake between requests
    // to service the window (mcp/server.cpp) -- a session with no window open sleeps on its
    // request queue as it always did. The base, and NullDisplay, never have one.
    virtual bool hasWindow() const { return false; }

    // MUST THE HOST'S EVENT LOOP BE TURNED, WITH NOTHING RUNNING? While a window is up, yes
    // (hasWindow). And for a short time after one is destroyed: on macOS a destroyed window
    // stays on the screen, and its cursor spins, until the event loop runs again, so the
    // --mcp server keeps pumping until the host says it is done. The base: hasWindow().
    virtual bool needsService() const { return hasWindow(); }

    // WHAT MACHINE THIS WINDOW BELONGS TO. A windowed host puts it in the title bar; a
    // headless one drops it on the floor.
    //
    // THE BOARD DOES NOT SAY THIS, AND THAT IS THE WHOLE POINT. The same VDM-1 is the
    // screen of a bare `vdm1`, of `cuter`, and of a Sol-20 -- so a title the board chose
    // could only ever say "VDM-1", which is what it used to say, and which is wrong on
    // the machine most likely to have a window open. The machine's name is the machine's
    // to publish.
    //
    // PUBLISHED, NOT WIRED. Nothing here holds a pointer to a Machine: CONFIG LOAD
    // replaces the machine wholesale (machine.h, replaceWith), so a borrowed name would
    // go stale exactly when the window is still open and still showing the old one. The
    // run loop pushes the current name each time it starts the guest instead, which is
    // the one moment the answer is both known and settled -- the same shape as a board
    // republishing its clock rate on re-attach (core/board.h) rather than being fixed up.
    //
    // May be called before there is a window; a host that has not opened one yet is
    // expected to remember it and use it when it does.
    virtual void setTitle(const std::string&) {}

    // RUNNING, OR STOPPED AT THE MONITOR? A windowed host says so in the title bar,
    // because a stopped guest keeps its last frame on screen (the window is not closed
    // when the guest stops -- see closeWindow/takeQuitRequest) and a frozen picture with
    // no word for it reads as a machine that hung. The run loop calls setRunning(true) as
    // it starts the guest and setRunning(false) when it hands the operator back the
    // monitor, next to setTitle() and yieldFocus() -- the same run/stop boundaries.
    //
    // Composes with setTitle(): the host holds both the machine name and this flag and
    // rebuilds "AltairSim -- <name> -- simulator stopped" from them. Base does nothing,
    // so headless builds and tests never notice.
    virtual void setRunning(bool) {}

    // TAKE WHATEVER THE OPERATOR HAS DONE TO THE WINDOW SINCE LAST TIME: keys pressed,
    // the close box clicked. Keystrokes go to the key sink, a close request is
    // remembered for takeQuitRequest(), and the host's own event queue is emptied,
    // which is also what keeps a window from being declared unresponsive.
    //
    // SEPARATE FROM present() ON PURPOSE, AND THAT SEPARATION IS THE POINT. Draining
    // input used to live inside present(), which a board reaches only after passing
    // frameChanged() and wantsFrame() -- so keys arrived at the rate FRAMES were
    // produced. At a static prompt the only thing producing frames was the VDM-1's
    // ~1 Hz cursor blink, which measured as ~200 ms of typing lag (2026-07-19); with a
    // non-blinking cursor it was a deadlock, because no frame meant no key meant
    // nothing changed meant still no frame. Reading the operator is not drawing, it
    // costs nothing when there is nothing to read, and it must not be behind a gate
    // that asks whether the picture would look different.
    //
    // The run loop calls it once a slice, for every host, alongside the console's own
    // poll. The base does nothing and NullDisplay inherits that, so headless builds and
    // tests are unaffected.
    virtual void pollEvents() {}

    // HAS THE OPERATOR ASKED TO CLOSE THE WINDOW SINCE WE LAST ASKED? A windowed
    // host sets this from its own event queue; the run loop asks once a slice and
    // stops the guest, which is the same place ATTN lands you (DESIGN.md 7.4).
    //
    // CONSUMING, exactly like Console::takeAttn(): asking clears it, so one click
    // stops one run and cannot stop the next one too. And it is the DISPLAY that is
    // asked, not the display that stops the machine -- the seam runs one way, and a
    // board's pump() must never be able to halt the backplane it is sitting in.
    //
    // A headless host never fires it, so the base answers no and NullDisplay
    // inherits that: a test and a no-SDL build see this as if it did not exist.
    virtual bool takeQuitRequest() { return false; }

    // CLOSE FOR REAL WHATEVER THE OPERATOR CLICKED SHUT -- tear those windows down so they
    // are gone from the screen.
    //
    // The counterpart to takeQuitRequest()'s deliberate NON-closing. A close box clicked
    // while the guest RUNS stops the guest and keeps the window (you may want to look at
    // the last frame, and RUN resumes into it); a close box clicked while the machine is
    // STOPPED at the monitor prompt means the operator is done with THAT window, so the
    // monitor's idle hook calls this and only the windows whose close box was clicked go --
    // a machine with two video boards keeps the other picture up. A windowed host destroys
    // those windows here, and they stay shut until the next run (reopenClosed), even if their
    // board draws again. The base does nothing, so headless builds and tests never notice.
    virtual void closeWindow() {}

    // CLOSE EVERY WINDOW, unconditionally -- the whole machine is going away. CONFIG LOAD
    // replaces the backplane wholesale (machine.h, replaceWith), so every board that owned a
    // window is about to be destroyed and its Owner handle may be reused by the allocator for
    // a board of the new machine. The monitor calls this on the replace so no stale handle can
    // alias a live one; the new machine's video boards reopen their windows on their first
    // frame. The base does nothing, so headless builds and tests never notice.
    virtual void closeAllWindows() {}

    // CLOSE EVERY WINDOW UNTIL THE NEXT RUN (the monitor's DISPLAY CLOSE). Unlike
    // closeAllWindows() the boards stay, and so do their window slots, marked shut: a board
    // that draws again (a terminal's cursor blink) does not open its window at once. The next
    // run opens them again (reopenClosed). The base does nothing.
    virtual void closeUntilRun() {}

    // THE GUEST IS ABOUT TO RUN: open again the windows closed until now, by a close box at
    // the stopped prompt (closeWindow) or by DISPLAY CLOSE (closeUntilRun). setRunning(true)
    // does this for the monitor's RUN; the --mcp server, which never calls setRunning, calls
    // this at each run, start and step. The base does nothing.
    virtual void reopenClosed() {}

    // THE GUEST HAS STOPPED AND THE OPERATOR IS WANTED AT THE MONITOR PROMPT. A
    // windowed host that currently holds the keyboard gives it back; everyone else
    // does nothing.
    //
    // This is the counterpart to the window being an input device. Clicking it to type
    // at a Sol-20 makes us the active application -- it has to, or the keyboard could
    // not reach the guest at all -- and then the guest stops and the monitor writes its
    // prompt to a terminal that cannot be typed into, behind a window that is still
    // open because stopping the guest was never the same as closing the window
    // (display_sdl.h, takeQuitRequest). Reported on macOS, 2026-07-19.
    //
    // FOCUS ONLY. The window is not closed, hidden or moved: the machine is still
    // powered, the last frame is still worth looking at, and RUN resumes into it.
    //
    // EVERY STOP, WHATEVER focusPolicy() SAYS. That setting is about the window as it
    // opens; at a stop the next thing to type is a monitor command (issue #766).
    //
    // The run loop calls it wherever it hands the terminal back, on every host. The
    // base does nothing, so headless builds and tests never notice. The SDL host works
    // on macOS, Windows and X11; on Wayland one program cannot give the keyboard to
    // another's window, so it does nothing there (platform/foreground.h).
    virtual void yieldFocus() {}

    // ---- WHICH WINDOW THE OPERATOR IS EXPECTED TO BE TYPING IN ----
    //
    // Off by default: the terminal keeps the keyboard and the video window opens behind
    // whatever you were doing. That is right for the machine you drive from the altairsim>
    // prompt, which is most of them -- a window that grabs focus the moment a board
    // draws a frame takes the keyboard out of a sentence you were in the middle of.
    //
    // On, the video window is the terminal: it comes to the front and takes the
    // keyboard when it opens. That is right for a Sol-20, where the window IS the
    // machine's console and the host terminal is the back door.
    //
    // WHEN IT OPENS, AND NOT AFTER. A stop gives the keyboard back to the terminal
    // whatever this says (yieldFocus): the window is frozen until RUN, and the next
    // thing to type is a monitor command.
    //
    // ONE SETTING FOR THE WHOLE SESSION, hence static. It is not per-board -- a board
    // has no opinion about window managers, and a machine with two video boards still
    // has one operator with one keyboard. It is not per-instance either, because it
    // must be answerable BEFORE any window exists: the window opens lazily on the
    // first frame, long after a machine file has said what it wants (config/toml.cpp,
    // [display]).
    //
    // Read at the moment it matters rather than cached -- when a window is created.
    // So setting it mid-session takes effect from there on; it
    // does not retitle or re-focus a window that is already open, because the setting
    // says what should happen NEXT, not what should have happened.
    static bool focusPolicy() { return focusPolicy_; }
    static void setFocusPolicy(bool on) { focusPolicy_ = on; }

    // ---- HOW WIDE A BOARD'S WINDOW OPENS, in pixels; height follows the frame's aspect ----
    //
    // This is NOT a knob here -- it is the `targetWidthPx` argument to acquire(), because a
    // window's width belongs to the board whose picture it sizes, and now that each board has
    // its OWN window (issue #234) two video boards each open at their own width. The value
    // lives on the board (Display::widthProperty, bound to the board's int slot) and rides
    // down with every frame the board draws. This note only records what the number means.
    //
    // 0 means AUTO: the back end opens the window about half the usable screen WIDTH, so a
    // 64x64 Dazzler frame and a 512-wide VDM-1 frame land near the same size instead of one
    // being a sixth of the other. A positive value is a target width the board asked for
    // (still brought down if it would not fit the display).
    //
    // The height is not a separate knob -- it comes off the width, because the picture is
    // presented at a WHOLE-number multiple of the board's own pixels, chosen as the largest
    // that fits the target width. Whole multiples are the point: nearest-neighbor scaling
    // keeps a 1970s pixel a crisp square, and a fractional scale would blur it. Around it is a
    // thin, even bezel on all four sides (kBorder). See SdlDisplay::ensureWindow().

    // ---- IS THE VIDEO WINDOW A CONSOLE KEYBOARD, OR A DISPLAY-ONLY SURFACE? ----
    //
    // A Sol-20's window IS the machine's console: its keystrokes are the guest's, merged
    // with the terminal's on the one Console (the note at the top of this header). A
    // Dazzler is DIFFERENT -- it is a display with no keyboard of its own, and the input
    // device beside it is a JOYSTICK (the D+7A, host/joystick.h), read separately. So a
    // Dazzler game's window must NOT pour keystrokes into the console: they are the
    // joystick's (and would otherwise land at the CP/M or altairsim> prompt).
    //
    // `true` (default) -- the window feeds the Console, like a Sol-20/VDM.
    // `false` -- DISPLAY-ONLY: the back end drops window keystrokes (the joystick reads the
    //            keyboard itself), and maps ATTN (Ctrl-E) to the same guest-stop the close
    //            box does, so the window still hands you back the monitor.
    //
    // Static and session-wide for the same reasons focusPolicy_ is: one operator, and it
    // must answer before any window exists (a machine file sets it in [display]). Read at
    // the moment it matters -- as each keystroke arrives.
    static bool keyboardToConsole() { return keyboardToConsole_; }
    static void setKeyboardToConsole(bool on) { keyboardToConsole_ = on; }

    // A WINDOW THAT IS ALWAYS A KEYBOARD. `keyboard = none` is about a VIDEO board's window.
    // A built-in terminal's window is a keyboard by nature -- the keys typed there are the
    // ones its line sends -- so its drawer claims the keyboard for its own window, and
    // `none` does not reach it (issue #767). keysToGuest() is the per-window answer the back
    // end asks as each keystroke arrives. The drawer releases its claim when it goes, so a
    // later drawer that lands on the same address starts without one.
    void claimKeyboard(Owner o) { keyOwners_.insert(o); }
    void releaseKeyboard(Owner o) { keyOwners_.erase(o); }
    bool keysToGuest(Owner o) const { return keyboardToConsole_ || keyOwners_.count(o) != 0; }

    // ---- CRT PRESENTATION: paint the window like the original monitor, or crisp? ----
    //
    // Off (default) -- today's look: the board's pixels drawn as crisp squares at a whole-number
    // scale, nearest-neighbor. On -- a period tube: the short, wide raster (VDM-1 512x208, a
    // VDB 640x240) stretched VERTICALLY to a ~4:3 tube face with non-square pixels, and a
    // scan-line gap between raster rows. The two go together -- the gaps are what make the
    // stretch read as a raster instead of a blur -- so one knob turns on both.
    //
    // Purely how the host PAINTS an existing frame: no board sees it, and the board still hands
    // down its native-resolution surface. All of it lives in the SDL back end (display_sdl.cpp).
    // Static and session-wide for the same reasons focusPolicy_ is: one operator, one look for
    // all of a machine's windows, and it must answer before any window exists (a machine file
    // sets it in [display]). Read live at each present(), so SET DISPLAY crt=on/off re-fits any
    // open window.
    static bool crt() { return crt_; }
    static void setCrt(bool on) { crt_ = on; }

    // focus, keyboard and crt back to their defaults, for a load (config/toml.h).
    static void resetSettings() {
        focusPolicy_       = kDefaultFocusPolicy;
        keyboardToConsole_ = kDefaultKeyboardToConsole;
        crt_               = kDefaultCrt;
    }

    // Declared through the same Property layer as a board's or the console's, so
    // `SET DISPLAY focus=on`, `SHOW DISPLAY`, `[display]` in a machine file and
    // CONFIG SAVE all pick it up with no code anywhere else. Static for the same
    // reason the policy is: this answers even in a build with no video at all, so a
    // machine file that asks for it is not a machine file that fails to load.
    static std::vector<Property> properties();

    // A video board's window-WIDTH knob, bound to the board's own int slot (0 = auto).
    // Each video board pushes one of these into its own properties() so `SET vdm1 width=`,
    // `[vdm1] width=` and SHOW/CONFIG SAVE all work with no per-board parsing -- and so the
    // width lives where the operator looks for it (on the board whose picture it sizes),
    // not on [display]. The board hands the stored value to acquire() as targetWidthPx when
    // it draws, so it sizes that board's own window. 'auto' opens ~half the screen wide, a
    // number is pixels.
    static Property widthProperty(int& slot);

protected:
    // A subclass that captures keystrokes calls this to hand them off, naming the window
    // they were typed in; a no-op when no sink is wired.
    void emitKeys(Owner from, const uint8_t* p, size_t n) {
        if (keySink_ && n) keySink_(from, p, n);
    }

    // One of the no-ASCII keys, resolved through the table above. A code of `0` is
    // "this key sends nothing", so it is dropped rather than injected as a NUL --
    // which on a Sol would be MODE SELECT, and a key that quietly did that would be
    // worse than a key that does nothing.
    void emitSpecialKey(Owner from, SpecialKey k) {
        if (specialKeySink_) { specialKeySink_(from, k); return; }
        uint8_t c = specialKey(k);
        if (c) emitKeys(from, &c, 1);
    }

private:
    KeySink        keySink_;
    SpecialKeySink specialKeySink_;
    PointerSink    pointerSink_;
    CopySink       copySink_;

    // The owners whose windows are always a keyboard; see claimKeyboard().
    std::set<Owner> keyOwners_;

    // Sol-20 Table 7-4: up 97, down 9A, left 81, right 93, HOME CURSOR 8E, MODE SELECT 80,
    // CLEAR 8B, LOAD 8C. The last three have no key on a modern keyboard and no ASCII code,
    // so a windowed host reaches them through function keys (see display_sdl.cpp); issue #59.
    uint8_t special_[(size_t)SpecialKey::Count_] = {0x97, 0x9A, 0x81, 0x93, 0x8E,
                                                    0x80, 0x8B, 0x8C};

    // Minimum seconds between accepted frames; 0 = no limit. See wantsFrame().
    double frameMinPeriod_ = 0.0;
    std::chrono::steady_clock::time_point lastFrame_{};

    // Where hostSeconds() counts from -- fixed at its first call rather than at
    // construction, so the number stays small and a board that never asks pays
    // nothing.
    std::chrono::steady_clock::time_point epoch_{};
    bool epochSet_ = false;

    // The session's focus preference; see focusPolicy(). Inline so the seam stays
    // header-only for everyone who only draws into it.
    static constexpr bool kDefaultFocusPolicy = false;
    static inline bool    focusPolicy_        = kDefaultFocusPolicy;

    // Whether the video window's keys go to the console; see keyboardToConsole().
    static constexpr bool kDefaultKeyboardToConsole = true;
    static inline bool    keyboardToConsole_        = kDefaultKeyboardToConsole;

    // The session's CRT-look preference; see crt(). Off is today's crisp integer scaling.
    static constexpr bool kDefaultCrt = false;
    static inline bool    crt_        = kDefaultCrt;
};

// The `display` settings object -- three properties today (`focus`, `keyboard` and `crt`), the
// same shape as the console's so another one costs nothing.
inline std::vector<Property> Display::properties() {
    std::vector<Property> p;
    {
        Property x;
        x.name = "focus";
        x.help = "Whether a window comes to the front and takes the keyboard when it opens. "
                 "Off: it opens behind the console. Either way, the console gets the "
                 "keyboard back each time the guest stops (not on Wayland)";
        x.kind = Kind::Bool;
        x.get  = [] { return Value::ofBool(focusPolicy_); };
        x.set  = [](const Value& v, std::string&) {
            focusPolicy_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name    = "keyboard";
        x.help    = "Where keys typed in a window go: 'console' (to the guest, like a Sol-20) "
                    "or 'none' (display-only, like a Dazzler -- keys drive a joystick and "
                    "Ctrl-E stops the guest). A terminal window always sends its keys to its unit";
        x.kind    = Kind::Enum;
        x.choices = {"console", "none"};
        x.get     = [] { return Value::ofStr(keyboardToConsole_ ? "console" : "none"); };
        x.set     = [](const Value& v, std::string&) {
            keyboardToConsole_ = (v.s() == "console");
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "crt";
        x.help = "Paint each window like the original monitor: the raster stretched to a "
                 "~4:3 tube face with scan lines between the rows. Off (default) is today's "
                 "crisp integer scaling. Takes effect live on an open window";
        x.kind = Kind::Bool;
        x.get  = [] { return Value::ofBool(crt_); };
        x.set  = [](const Value& v, std::string&) {
            crt_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    return p;
}

// The `width` property a video board carries -- see the declaration above. The value lives
// in the board (the `slot` reference), so two video boards each remember their own; the
// board hands it to Display::acquire() as targetWidthPx when it draws, sizing its own window.
inline Property Display::widthProperty(int& slot) {
    Property x;
    x.name = "width";
    x.help = "Video window width in pixels: 'auto' (default) opens about half the screen "
             "wide, or a number like 1024. The height follows the board's own aspect, and "
             "the picture is a whole multiple of its pixels so it stays crisp";
    x.kind = Kind::Str;
    x.get  = [&slot] {
        return Value::ofStr(slot == 0 ? std::string("auto") : std::to_string(slot));
    };
    x.set  = [&slot](const Value& v, std::string& err) {
        std::string s = v.s();
        for (char& c : s) c = (char)std::tolower((unsigned char)c);
        if (s == "auto") { slot = 0; return true; }
        int n = 0;
        bool any = false;
        for (char c : s) {
            if (c < '0' || c > '9') { any = false; break; }
            n = n * 10 + (c - '0');
            any = true;
            if (n > 99999) break;
        }
        if (!any || n < 128 || n > 8192) {
            err = "width must be 'auto' or a whole number of pixels from 128 to 8192";
            return false;
        }
        slot = n;
        return true;
    };
    return x;
}

} // namespace altair
