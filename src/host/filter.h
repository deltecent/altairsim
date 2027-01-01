#pragma once
//
// FilterStream -- the CONSOLE's transform chain (DESIGN.md 7.2).
//
// A ByteStream that wraps another ByteStream and mangles the bytes on the way
// through. THE CONSOLE OWNS ONE (host/console.h), and it is the only one on a LINE
// TO A DEVICE -- see the argument below for why a socket, a serial port or a tape
// must never get one.
//
// THE ONE CARVE-OUT is the console's STAND-IN under `--mcp`. When the AI drives the
// machine, the console is rebound to a headless `scripted` line (src/mcp/server.cpp)
// and the real Console -- transform chain and all -- is bypassed. That scripted line
// IS the console: it has the AI (and any mirror watcher) on the end of it, not a
// device, so it wants the SAME transforms the console owns. So the MCP console binding
// wraps its scripted line in a FilterStream that FOLLOWS Console::instance()'s settings
// (follow(), below) -- not a copy of them, so a SET CONSOLE mid-session reaches the
// guest (issue #529). This is not the forbidden case: it is a terminal's transforms on
// a terminal's stand-in, never a strip7out on a binary wire.
//
// AN EARLIER VERSION OF THIS FILE ARGUED THE OPPOSITE, at some length: that the
// chain belonged on the LINE, inside every UART, so that `SET sio0 UPPER=ON`
// would work on a socket as well as on the console. It is a seductive argument
// and it is WRONG, because a line is not a terminal:
//
//   A card's connector goes to a modem, a socket, a paper-tape reader or a real
//   /dev/tty.usbserial, and the next thing down it is XMODEM -- 8-BIT BINARY. A
//   `strip7out` on that line masks bit 7 of every byte of the transfer and does
//   it SILENTLY. Set it once for MITS BASIC, forget, and every binary file that
//   ever leaves the machine is quietly corrupt.
//
// The 88-ACR reached this conclusion first and refused the chain outright -- "a
// tape is binary, not text" (tests/test_88acr.cpp) -- and every other endpoint
// deserves the same protection. So: socket, serial port, tape, file and loopback
// are 8-BIT CLEAN, ALWAYS. Only the console transforms, because only the console
// has a human on the end of it, and every one of these transforms is a fact about
// a TERMINAL.
//
// What a LINE has instead is LINE CODING -- baud, data bits, parity, stop bits.
// That is hardware (the 88-SIO's jumpers, the 6850's control register), it lives
// on the card, and on a real serial port it is programmed into the real port.
// A frame is not a filter.
//
// These settings are PROPERTIES, declared through the same Property layer as a
// board's -- so SET, SHOW, TOML, CONFIG SAVE, MCP and tab completion all pick them
// up with no code anywhere. There is one schema.
//
// DIRECTIONS, named from the GUEST's point of view, because the guest is who we
// are lying to:
//   inbound  = keyboard -> guest   (what the human typed)
//   outbound = guest -> screen     (what the program printed)

#include "core/value.h"
#include "host/stream.h"

#include <memory>
#include <string>
#include <vector>

namespace altair {

// Where a rubout key should end up. A perennial CP/M annoyance and worth a
// property of its own: a modern terminal's Backspace sends DEL (0x7F), and a
// great deal of period software only understands BS (0x08) -- so the key does
// nothing at all and you conclude the emulator is broken.
enum class BsMap {
    Off,  // pass whatever the terminal sent
    Bs,   // fold DEL -> BS   (what most period software wants)
    Del,  // fold BS -> DEL   (what a few things want instead)
};

// The transform settings, as one block so a follower can read another filter's live.
struct FilterSettings {
    bool   upper     = false;
    bool   strip7in  = false;
    bool   strip7out = false;
    bool   crlf      = false;
    bool   echo      = false;
    bool   bell      = true;
    BsMap  bsmap     = BsMap::Off;
};

class FilterStream : public ByteStream {
public:
    explicit FilterStream(std::unique_ptr<ByteStream> inner) : inner_(std::move(inner)) {}

    ByteStream* inner() override { return inner_.get(); }

    // Run on another filter's transforms instead of this one's own -- the one carve-out to
    // "the Console owns the filter" (see the header): the `--mcp` console binding makes its
    // scripted stand-in follow the chain the real Console holds. It reads the SETTINGS live,
    // so a SET CONSOLE lands at once; never the wrapped stream. `o` must outlive this filter
    // (the Console is a process singleton). This filter's own properties() then set
    // settings nothing reads -- a follower is never the one SET CONSOLE addresses.
    void follow(const FilterStream& o) { s_ = &o.own_; }
    bool follows(const FilterStream& o) const { return s_ == &o.own_; }

    // THERE IS NO reconnect(). There used to be, because the chips each built a
    // FilterStream around whatever was plugged into them and a fresh CONNECT threw
    // the transforms away. The console's keyboard and screen are not plugged in and
    // cannot be unplugged, so the chain it owns is built once and outlives every
    // CONNECT in the machine -- including a board taking the console from another.

    // The chain is transparent about what it wraps: SHOW says `console`, not
    // `filter(console)`. The filter is not a thing the operator plugged in.
    std::string doDescribe() const override { return inner_->describe(); }

    size_t read(uint8_t* buf, size_t n) override;
    size_t doWrite(const uint8_t* buf, size_t n) override;

    bool readable() const override { return inner_->readable(); }
    bool pacedReceive() const override { return inner_->pacedReceive(); }
    bool realWire() const override { return inner_->realWire(); }
    bool writable() const override { return inner_->writable(); }
    size_t rxPending() const override { return inner_->rxPending(); }
    size_t txPending() const override { return inner_->txPending(); }
    void flush() override { inner_->flush(); }
    void pump() override { inner_->pump(); }

    // The modem pins and the line settings pass STRAIGHT THROUGH, untransformed.
    // The filter chain mangles DATA -- it folds case, it maps a rubout. A pin is not
    // data, and a filter that had an opinion about carrier would be inventing one.
    LineStatus status() const override { return inner_->status(); }
    void setControl(const LineControl& c) override { inner_->setControl(c); }
    bool setParams(const LineParams& p, std::string& err) override {
        return inner_->setParams(p, err);
    }

    // The transform set. Declared once, consumed by everything.
    std::vector<Property> properties();

    // Every transform back to its default. A machine file starts from these.
    void resetSettings() { own_ = FilterSettings{}; }

private:
    std::unique_ptr<ByteStream> inner_;

    FilterSettings        own_;
    const FilterSettings* s_ = &own_;  // own_, or the settings of the filter we follow()
};

} // namespace altair
