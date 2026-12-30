#include "boards/fujinet.h"

#include "core/bus.h"
#include "core/roms.h"
#include "core/statefile.h"
#include "core/value.h"
#include "host/endpoint.h"
#include "host/stream.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iterator>
#include <span>
#include <thread>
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

constexpr uint8_t kCtlFlush  = 0x08;
constexpr uint8_t kCtlRomOff = 0x10;
constexpr uint8_t kCtlLoad   = 0x20;  // | the image, 0-7

// THE LOAD STREAM: ten header bytes, then the image. An image that holds the text FNS1 gets the
// switches in the five bytes after it.
constexpr size_t  kLoadHeader  = 10;
constexpr uint8_t kLoadPhantom = 0x01;
constexpr uint8_t kLoadNone    = 0x80;  // no such image
constexpr char    kInfoMark[]  = {'F', 'N', 'S', '1'};
constexpr size_t  kInfoSize    = 5;
constexpr uint8_t kNoImage     = 0xFF;  // in a snapshot: nothing is loading

// THE BOOT PAGE IS STORED FOR PAGE FF AND PIPE A0. These are the bytes that hold one of the two,
// from roms/FUJI-BOOTPAGE/bootpage-s100.sites. The board adds the difference to each.
constexpr uint8_t kBuiltPage = 0xFF;
constexpr uint8_t kBuiltPipe = 0xA0;
constexpr uint8_t kPageSites[] = {2,  5,  10, 21, 30, 39,  48,  57,  66,
                                  75, 83, 91, 99, 106, 111, 117, 125, 131};
constexpr uint8_t kPipeSites[] = {15, 17, 23, 26, 32, 35, 41, 44, 50,  53,  59, 62,
                                  68, 71, 77, 79, 85, 87, 93, 95, 101, 113, 119};

const std::vector<std::string> kConsoles{"2sio", "88sio", "sio2"};  // C1 C0 = 0, 1, 2

constexpr int kJumpReads = 3;  // JMP and its address

constexpr uint16_t kDiskPort = 0x08;  // fixed: the board has no switches for it

// A drive is a FujiBus device of its own, and a sector number is one 32-bit value.
constexpr uint8_t kDevDrive   = 0x31;  // + the drive
constexpr uint8_t kCmdRead    = 0x52;
constexpr uint8_t kCmdWrite   = 0x57;
constexpr uint8_t kCmdPercom  = 0x4E;
constexpr uint8_t kOneLong    = 7;     // the descriptor

constexpr uint8_t kCmdSerial = 0x57;  // to the printer and to the modem: the packet is the data

constexpr auto kSendUnsent = std::chrono::seconds(10);  // as the FDC+ board

std::string byteCount(size_t n) { return std::to_string(n) + (n == 1 ? " byte" : " bytes"); }

}  // namespace

void FujiNetBoard::setResolver(EndpointResolver r) { g_resolver = std::move(r); }

FujiNetBoard::FujiNetBoard() : stream_(std::make_unique<NullStream>()) {
    tickZero_ = hostNs();
    burnPage();
    images_[0].at = 0x0100;
    images_[1].at = 0x4C00;
    std::string err;
    for (const auto& [img, name] : {std::pair{&images_[0], "builtin:fuji-config"},
                                    std::pair{&images_[1], "builtin:fuji-loader"}})
        if (!readImage(*img, name, err)) log_.push_back(err);

    link_.onFree   = [this](FujiLink::Turn turn) {
        if (turn == FujiLink::Turn::Serial) askSerial();
        else askDisk(turn == FujiLink::Turn::Check);
    };
    link_.onModem  = [this](uint8_t b) {
        if (!sio_) return;
        serial_.receive(b);
        ++modemIn_;
    };
    link_.mayMount = [this] { return !disk_.dirty(); };
    link_.onMount  = [this] { disk_.forget(); };
    newDisk();
}

FujiNetBoard::~FujiNetBoard() { sendUnsent(); }

uint64_t FujiNetBoard::hostNs() const { return hostNs_ ? hostNs_() : steadyNs(); }

void FujiNetBoard::setHostNs(std::function<uint64_t()> f) {
    hostNs_   = std::move(f);
    tickZero_ = hostNs();
}

// ---- the bus ----

bool FujiNetBoard::decodes(const BusCycle& c) const {
    if (!enabled_) return false;
    if (c.type == Cycle::MemRead) {
        uint8_t v = 0;
        return memByte(c.addr, v);
    }
    if (c.type != Cycle::IoRead && c.type != Cycle::IoWrite) return false;
    return atDisk(c) || atPipe(c) || atSerial(c);
}

// Two blocks can have the same address. The disk controller answers first, then the pipe, then the
// 2SIO. read(), write() and ioMap() ask in this order.
bool FujiNetBoard::atDisk(const BusCycle& c) const {
    return fdc_ && (c.port() & 0xFC) == kDiskPort;
}

bool FujiNetBoard::atPipe(const BusCycle& c) const { return (c.port() & 0xFC) == port_; }

bool FujiNetBoard::atSerial(const BusCycle& c) const {
    return sio_ && (c.port() & 0xFC) == sioPort_;
}

// PHANTOM* goes with the reads that this board answers, and with nothing else. A write to the page
// belongs to the RAM below.
bool FujiNetBoard::assertsPhantom(const BusCycle& c) const {
    uint8_t v = 0;
    return enabled_ && phantom_ && c.type == Cycle::MemRead && memByte(c.addr, v);
}

// decodes(), read() and peek() all ask here, so they cannot disagree. Nothing moves: the count of
// the jump is in snoop().
//
// THE JUMP DOES NOT LOOK AT THE ADDRESS. The first three memory reads after RESET* get it, wherever
// they are, and with the boot page switched off too.
bool FujiNetBoard::memByte(uint16_t addr, uint8_t& out) const {
    if (jumpLeft_ > 0) {
        const std::array<uint8_t, kJumpReads> jmp{0xC3, 0x00, static_cast<uint8_t>(page_ >> 8)};
        out = jmp[static_cast<size_t>(kJumpReads - jumpLeft_)];
        return true;
    }
    if (rom_ && !romOff_ && (addr & 0xFF00) == page_) {
        out = boot_[addr & 0xFF];
        return true;
    }
    return false;
}

bool FujiNetBoard::peek(uint16_t addr, uint8_t& out) const { return enabled_ && memByte(addr, out); }

void FujiNetBoard::snoop(const BusCycle& c) {
    if (c.type != Cycle::MemRead || jumpLeft_ == 0) return;
    --jumpLeft_;
    if (jumpLeft_ == 0) decodeChanged();
}

// The switch turned off takes back a jump that has not happened yet.
void FujiNetBoard::configChanged() {
    if (!jump_) jumpLeft_ = 0;
    Board::configChanged();
}

void FujiNetBoard::burnPage() {
    Image       img;
    std::string err;
    boot_.fill(0xFF);
    const BuiltinRom* rom = findRom("fuji-bootpage");
    if (!rom || !decodeRom(*rom, 0, img, err)) {
        log_.push_back("the boot page is missing from this build. " + err);
        return;
    }
    for (const auto& [a, b] : img.bytes)
        if (a < boot_.size()) boot_[a] = b;
    const int page = (page_ >> 8) - kBuiltPage;
    const int pipe = port_ - kBuiltPipe;
    for (const uint8_t at : kPageSites) boot_[at] = static_cast<uint8_t>(boot_[at] + page);
    for (const uint8_t at : kPipeSites) boot_[at] = static_cast<uint8_t>(boot_[at] + pipe);
}

uint8_t FujiNetBoard::read(const BusCycle& c) {
    if (c.type == Cycle::MemRead) {
        uint8_t v = 0xFF;
        memByte(c.addr, v);
        return v;
    }
    if (atDisk(c)) return disk_.read(c.port() & 3, diskTime());
    if (!atPipe(c)) return serialRead(c.port() & 3);
    switch (c.port() & 3) {
    case 0: return getc();
    case 1: return status();
    case 2: return tick();
    default: return 0xFF;
    }
}

void FujiNetBoard::write(const BusCycle& c) {
    if (atDisk(c)) return disk_.write(c.port() & 3, c.data, diskTime());
    if (!atPipe(c)) {
        const unsigned reg = c.port() & 3;
        if (reg & 1) sioWrote_[reg >> 1] = true;
        return serial_.write(static_cast<int>(reg), c.data, serialTime());
    }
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
        topUp();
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
    if (v == kCtlRomOff) {
        romOff_ = true;
        decodeChanged();
        return;
    }
    if (v == kCtlFlush) mark(kFlush);
    if ((v & 0xF8) == kCtlLoad) mark(static_cast<Entry>(kLoad | (v & 7)));
}

void FujiNetBoard::mark(Entry e) {
    stopLoad();
    toGuest_.clear();
    if (toFuji_.size() < kQueue) {
        toFuji_.push_back(e);
        ++marks_;
    }
    feed();
}

// ---- LOAD ----

bool FujiNetBoard::readImage(BootImage& img, const std::string& mount, std::string& err) const {
    std::vector<uint8_t> raw;
    if (mount.rfind("builtin:", 0) == 0) {
        const BuiltinRom* rom = findRom(mount.substr(8));
        if (!rom) {
            err = "no built-in ROM named '" + mount.substr(8) + "'. SHOW ROMS lists them.";
            return false;
        }
        raw.assign(rom->data, rom->data + rom->size);
    } else {
        const std::string file = resolvePath(mount);
        std::ifstream     f(file, std::ios::binary);
        if (!f) {
            err = "cannot open '" + file + "'" + pathNote(mount);
            return false;
        }
        raw = std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                   std::istreambuf_iterator<char>());
    }
    if (raw.empty()) {
        err = mount + ": no bytes";
        return false;
    }
    if (looksLikeHex(raw) || looksLikeSrec(raw)) {
        err = mount + ": this is a HEX or S-record file. LOAD needs a binary file";
        return false;
    }
    if (img.at + raw.size() > 0x10000) {
        err = mount + ": too long. The image loads at " + Value::ofInt(img.at).text(16) +
              " and must end at or below FFFF";
        return false;
    }
    img.mount = mount;
    img.bytes = std::move(raw);
    return true;
}

// The header and the switches are as they are now. A switch that moves later is for the next LOAD.
void FujiNetBoard::startLoad(int n) {
    const auto       which = static_cast<size_t>(n);
    const BootImage* img   = which < images_.size() ? &images_[which] : nullptr;
    if (img && img->bytes.empty()) img = nullptr;

    const size_t  len     = img ? img->bytes.size() : 0;
    const int     at      = img ? img->at : 0;
    const uint8_t pipe    = static_cast<uint8_t>(port_);
    const uint8_t page    = static_cast<uint8_t>(page_ >> 8);
    const uint8_t phantom = phantom_ ? kLoadPhantom : 0;

    const std::array<uint8_t, kLoadHeader> head{
        static_cast<uint8_t>(len),
        static_cast<uint8_t>(len >> 8),
        static_cast<uint8_t>(at),
        static_cast<uint8_t>(at >> 8),
        static_cast<uint8_t>(at),
        static_cast<uint8_t>(at >> 8),
        pipe,
        page,
        console_,
        static_cast<uint8_t>(phantom | (img ? 0 : kLoadNone)),
    };
    loading_ = n;
    loadAt_  = 0;
    load_    = std::vector<uint8_t>(kLoadHeader + len);
    std::copy(head.begin(), head.end(), load_.begin());
    if (!img) return;

    const auto body = load_.begin() + static_cast<std::ptrdiff_t>(kLoadHeader);
    std::copy(img->bytes.begin(), img->bytes.end(), body);
    const auto found = std::search(body, load_.end(), std::begin(kInfoMark), std::end(kInfoMark));
    // The last byte is the sectors per track of drive 0, or 0 when its disk is not known.
    const FujiDisk::Drive& d0  = disk_.drive(0);
    const uint8_t          spt = d0.mount == FujiDisk::Mount::Disk ? static_cast<uint8_t>(d0.sectors) : 0;
    const std::array<uint8_t, kInfoSize> info{pipe, page, console_, phantom, spt};
    if (static_cast<size_t>(load_.end() - found) >= std::size(kInfoMark) + kInfoSize)
        std::copy(info.begin(), info.end(),
                  found + static_cast<std::ptrdiff_t>(std::size(kInfoMark)));
}

void FujiNetBoard::stopLoad() {
    loading_ = -1;
    load_.clear();
    loadAt_ = 0;
}

// While an image is on its way, GETC is kept full. So a reply from FujiNet finds no room, and
// comes after the image.
void FujiNetBoard::topUp() {
    if (loading_ < 0) return;
    while (loadAt_ < load_.size() && toGuest_.size() < kQueue)
        toGuest_.push_back(load_[loadAt_++]);
    if (loadAt_ >= load_.size()) stopLoad();
}

void FujiNetBoard::feed() {
    while (!toFuji_.empty() && link_.guestReady()) {
        const Entry e = toFuji_.front();
        toFuji_.pop_front();
        if (e > 0xFF) {
            --marks_;
            link_.guestFlush();
            if (e & kLoad) {
                startLoad(e & 7);
                topUp();
            }
        } else {
            link_.guestByte(static_cast<uint8_t>(e));
        }
    }
}

void FujiNetBoard::takeReply() {
    std::array<uint8_t, fujibus::kFrameMax> buf{};

    // The guest has asked for a FLUSH or a LOAD that is still in the queue, behind a frame that
    // waits for the link. A reply that comes now is older than that.
    if (marks_ > 0) {
        while (link_.guestReply(buf) > 0) {}
        return;
    }
    const size_t room = std::min(buf.size(), kQueue - toGuest_.size());
    const size_t n    = link_.guestReply(std::span<uint8_t>(buf).first(room));
    toGuest_.insert(toGuest_.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(n));
}

void FujiNetBoard::emptyPipe() {
    stopLoad();
    toFuji_.clear();
    marks_ = 0;
    toGuest_.clear();
    link_.guestFlush();
}

// ---- the disk controller ----

FujiDisk::Time FujiNetBoard::diskTime() const {
    if (!clock_) return {};
    return {clock_->now(), static_cast<uint64_t>(clock_->hz())};
}

void FujiNetBoard::newDisk() {
    disk_        = FujiDisk();
    disk_.onLost = [this](int drive, int track, int sector, const char* why) {
        if (!lost_.empty() && lost_.back().drive == drive && lost_.back().why == why)
            ++lost_.back().count;
        else
            lost_.push_back({drive, track, sector, why});
    };
}

// The link is free. One request goes out, and the next one waits for its reply.
void FujiNetBoard::askDisk(bool idle) {
    if (!fdc_) return;
    const std::optional<FujiDisk::Request> r = disk_.next(idle, hostNs());
    if (!r) return;

    using Kind = FujiDisk::Request::Kind;
    const Kind kind = r->kind;

    // The sector number, low byte first, and for a write the data.
    std::array<uint8_t, 4 + FujiDisk::kSector> body{};
    for (unsigned i = 0; i < 4; ++i) body[i] = static_cast<uint8_t>(r->block >> (8 * i));
    std::copy(r->data.begin(), r->data.end(), body.begin() + 4);
    const size_t  n   = kind == Kind::Geometry ? 0 : kind == Kind::Read ? 4 : body.size();
    const uint8_t cmd = kind == Kind::Geometry ? kCmdPercom : kind == Kind::Read ? kCmdRead : kCmdWrite;

    std::string what;
    if (auto* dc = debugChannel(); dc && dc->on(DISK)) {
        what = (kind == Kind::Geometry ? "mount check drive=" : kind == Kind::Read ? "read drive=" : "write drive=") +
               std::to_string(r->drive);
        if (kind != Kind::Geometry)
            what += " track=" + std::to_string(r->track) + " sector=" + std::to_string(r->sector);
        dbg::line(*dc) << what << "\n";
    }

    const auto done = [this, kind, what](const fujibus::Packet* p) {
        const bool good = p && p->command == fujibus::kAck;
        if (!good && !what.empty())
            dbg::line(*debugChannel()) << what << (p ? ": refused\n" : ": no reply\n");
        if (good && kind == Kind::Read) rxBytes_ += p->payload.size();
        disk_.reply(good, p ? std::span<const uint8_t>(p->payload) : std::span<const uint8_t>(), hostNs());
    };
    link_.boardRequest(static_cast<uint8_t>(kDevDrive + r->drive), cmd, n ? kOneLong : 0,
                       std::span<const uint8_t>(body).first(n), done);
}

// ---- the 2SIO ----

FujiSerial::Time FujiNetBoard::serialTime() const {
    if (!clock_) return {};
    return {clock_->now(), static_cast<uint64_t>(clock_->hz())};
}

uint8_t FujiNetBoard::serialRead(int reg) {
    const auto    c      = reg & 2 ? FujiSerial::Printer : FujiSerial::Modem;
    const bool    waits  = serial_.unread(c) > 0;
    const uint8_t v      = serial_.read(reg);
    if (reg & 1) {
        if (waits) ++rxBytes_;
        return v;
    }
    // A guest that sends reads the status before each byte, to see that there is room. That is
    // work, not waiting. So is a wait for room, while FujiNet is there to make some.
    const bool sends = sioWrote_[c] || (!(v & FujiSerial::kRoom) && link_.connected());
    if (!waits && !sends) ++emptyPolls_;
    sioWrote_[c] = false;
    return v;
}

void FujiNetBoard::newSerial() {
    for (const auto& [c, name] : {std::pair{FujiSerial::Modem, "modem"},
                                  std::pair{FujiSerial::Printer, "printer"}})
        if (const size_t n = serial_.waiting(c))
            log_.push_back(std::string(name) + ": " + byteCount(n) +
                           " lost. The cause: not sent to FujiNet");
    serial_ = FujiSerial();
    sioWrote_.fill(false);
}

// The link is free. The printer goes first, and FujiNet answers each of its packets. The modem
// never answers. With `sio` off there is nothing here to send.
void FujiNetBoard::askSerial() {
    auto*      dc    = debugChannel();
    const bool debug = dc && dc->on(SIO);

    const std::vector<uint8_t> page = serial_.next(FujiSerial::Printer, serialTime());
    if (!page.empty()) {
        printing_ = page.size();
        if (debug) dbg::line(*dc) << "printer: " << byteCount(printing_) << "\n";
        link_.boardRequest(fujibus::kDevPrinter, kCmdSerial, 0, page,
                           [this, debug](const fujibus::Packet* p) {
                               const size_t n = std::exchange(printing_, 0);
                               if (p && p->command == fujibus::kAck) return;
                               loss_[p ? PrinterRefused : PrinterSilent].bytes += n;
                               if (debug)
                                   dbg::line(*debugChannel()) << "printer: " << byteCount(n)
                                                              << (p ? ": refused\n" : ": no reply\n");
                           });
        return;
    }

    // Nothing makes the modem wait but a stream that takes no more. Its packets then stay in the
    // queue, and the guest sees that the queue is full.
    std::array<uint8_t, 1> one{};
    if (link_.output(one) > 0) return;
    const std::vector<uint8_t> packet = serial_.next(FujiSerial::Modem, serialTime());
    if (packet.empty()) return;
    if (debug) dbg::line(*dc) << "modem: " << byteCount(packet.size()) << "\n";
    link_.boardSend(fujibus::kDevSerial, kCmdSerial, packet);
}

// ---- what the guest wrote goes home ----

bool FujiNetBoard::unsent() const {
    if (disk_.dirty() || printing_ > 0) return true;
    std::array<uint8_t, 1> one{};
    return sio_ && (serial_.waiting(FujiSerial::Modem) > 0 ||
                    serial_.waiting(FujiSerial::Printer) > 0 || link_.output(one) > 0);
}

// Quit, POWER, DISCONNECT and a new CONNECT: what the guest wrote goes home first. FujiNet can be
// gone or slow, so this wait has an end.
//
// With no connection, a printer line or a modem command that the guest is still writing stays open.
void FujiNetBoard::sendUnsent() {
    disk_.finishWrite();
    if (link_.connected()) serial_.finish();
    const auto give = std::chrono::steady_clock::now() + kSendUnsent;
    while (unsent() && link_.connected() && std::chrono::steady_clock::now() < give) {
        pump();
        if (unsent()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (disk_.dirty()) disk_.linkChanged("FujiNet did not take the write in time");
}

void FujiNetBoard::unplug() {
    link_.setConnected(false);
    disk_.linkChanged();
}

// RESET* AND POC* EMPTY THE PIPE, deselect the drive, turn the boot page on again and arm the
// power-on jump. The 2SIO does not change. The connection to FujiNet stays: the ESP32-S3 is not on
// the bus and does not see either signal.
void FujiNetBoard::reset(Reset) {
    emptyPipe();
    disk_.reset(diskTime());
    romOff_   = false;
    jumpLeft_ = jump_ ? kJumpReads : 0;
    decodeChanged();
}

void FujiNetBoard::power() {
    sendUnsent();
    newDisk();
    newSerial();
    emptyPipe();
    last_     = 0x00;
    tickZero_ = hostNs();
}

// ---- the host ----

void FujiNetBoard::pump() {
    const uint64_t now = hostNs();
    disk_.pass(diskTime(), now);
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
    loss_[ModemLate].bytes += serial_.takeLost();
    if (const size_t n = std::exchange(modemIn_, 0))
        if (auto* dc = debugChannel(); dc && dc->on(SIO))
            dbg::line(*dc) << "modem: " << byteCount(n) << " from FujiNet\n";

    if (!up && link_.connected()) {
        unplug();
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
        disk_.linkChanged();  // a restored machine has disks until now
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
    sendUnsent();
    unplug();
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
    sendUnsent();
    unplug();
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
            burnPage();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "connect";
        x.help = "Where FujiNet is, for example socket:127.0.0.1:1985 (CONNECT sets this)";
        x.kind = Kind::Str;
        x.get  = [this] { return Value::ofStr(connectSpec_); };
        x.set  = [this](const Value& v, std::string& err) { return applyEndpoint(v.s(), err); };
        p.push_back(std::move(x));
    }
    const auto onOff = [&p](const char* name, const char* help, bool& sw) {
        Property x;
        x.name = name;
        x.help = help;
        x.kind = Kind::Bool;
        x.get  = [&sw] { return Value::ofBool(sw); };
        x.set  = [&sw](const Value& v, std::string&) {
            sw = v.b();
            return true;
        };
        p.push_back(std::move(x));
    };
    {
        Property x;
        x.name = "fdc";
        x.help = "FDC switch: the disk controller answers at 08. Drives 0-7 are FujiNet's disk slots 1-8";
        x.kind = Kind::Bool;
        x.get  = [this] { return Value::ofBool(fdc_); };
        x.set  = [this](const Value& v, std::string&) {
            if (v.b() == fdc_) return true;
            sendUnsent();
            newDisk();
            fdc_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name = "sio";
        x.help = "SIO switch: a 2SIO answers at `sioport`. Channel A is FujiNet's modem, channel B is its printer";
        x.kind = Kind::Bool;
        x.get  = [this] { return Value::ofBool(sio_); };
        x.set  = [this](const Value& v, std::string&) {
            if (v.b() == sio_) return true;
            sendUnsent();
            newSerial();
            sio_ = v.b();
            return true;
        };
        p.push_back(std::move(x));
    }
    {
        Property x;
        x.name  = "sioport";
        x.help  = "2SIO PORT switches: the first of the four 2SIO ports. A multiple of 4";
        x.kind  = Kind::Int;
        x.radix = 16;
        x.min   = 0;
        x.max   = 0xFC;
        x.get   = [this] { return Value::ofInt(sioPort_); };
        x.set   = [this](const Value& v, std::string& err) {
            if (v.i() & 3) {
                err = "the 2SIO PORT switches set A2-A7, so the 2SIO starts at a multiple of 4 "
                      "(14, 18, ...)";
                return false;
            }
            sioPort_ = static_cast<uint16_t>(v.i());
            return true;
        };
        p.push_back(std::move(x));
    }
    onOff("rom", "ROM switch: the boot page answers memory reads", rom_);
    {
        Property x;
        x.name  = "page";
        x.help  = "BOOT PAGE switches: where the 256-byte boot page is. A multiple of 100";
        x.kind  = Kind::Int;
        x.radix = 16;
        x.min   = 0;
        x.max   = 0xFF00;
        x.get   = [this] { return Value::ofInt(page_); };
        x.set   = [this](const Value& v, std::string& err) {
            if (v.i() & 0xFF) {
                err = "the BOOT PAGE switches set A8-A15, so the page starts at a multiple of 100 "
                      "(FF00, FE00, ...)";
                return false;
            }
            page_ = static_cast<uint16_t>(v.i());
            burnPage();
            return true;
        };
        p.push_back(std::move(x));
    }
    onOff("phantom", "PHA switch: pull PHANTOM* while the board answers a memory read", phantom_);
    onOff("jump", "POJ switch: after RESET, the first three memory reads give a jump to the boot page",
          jump_);
    {
        Property x;
        x.name = "console";
        x.help = "C1 C0 switches: the console that CONFIG and the loader use. 2sio (at 10), 88sio "
                 "(at 00) or sio2 (IMSAI SIO-2, at 02). The board itself does not use it";
        x.kind    = Kind::Enum;
        x.choices = kConsoles;
        x.get     = [this] { return Value::ofStr(kConsoles[console_]); };
        x.set     = [this](const Value& v, std::string&) {
            for (size_t i = 0; i < kConsoles.size(); ++i)
                if (v.s() == kConsoles[i]) console_ = static_cast<uint8_t>(i);
            return true;
        };
        p.push_back(std::move(x));
    }
    const auto image = [this, &p](const char* name, const char* help, BootImage& img) {
        Property x;
        x.name = name;
        x.help = help;
        x.kind = Kind::Str;
        x.get  = [&img] { return Value::ofStr(img.mount); };
        x.set  = [this, &img](const Value& v, std::string& err) {
            return readImage(img, v.s(), err);
        };
        p.push_back(std::move(x));
    };
    image("config", "What boot page +0 loads at 0100: builtin:<name> or a binary file", images_[0]);
    image("loader", "What boot page +3 loads at 4C00: builtin:<name> or a binary file", images_[1]);
    return p;
}

std::vector<std::string> FujiNetBoard::statusLines() const {
    std::vector<std::string> s;
    s.push_back(!plugged()           ? "FujiNet: not connected"
                : link_.connected() ? "FujiNet: connected"
                                    : "FujiNet: no answer");
    for (int n = 0; n < FujiDisk::kDrives; ++n) {
        const FujiDisk::Drive& d = disk_.drive(n);
        if (d.mount != FujiDisk::Mount::Disk) continue;
        s.push_back("drive " + std::to_string(n) + ": " + std::to_string(d.tracks) + " tracks of " +
                    std::to_string(d.sectors) + " sectors");
    }
    if (sio_) {
        s.push_back("modem: bytes that wait: " + std::to_string(serial_.waiting(FujiSerial::Modem)) +
                    " for FujiNet, " + std::to_string(serial_.unread(FujiSerial::Modem)) + " for the guest");
        s.push_back("printer: bytes that wait: " + std::to_string(serial_.waiting(FujiSerial::Printer)) +
                    " for FujiNet");
    }
    if (rom_ && romOff_) s.push_back("boot page: turned off by the guest, until RESET");
    if (jumpLeft_ > 0) s.push_back("power-on jump: waits for the next memory read");
    return s;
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
    std::vector<MapEntry> m;
    if (fdc_)
        m = {{kDiskPort, kDiskPort, "status/select", "FujiNet disk status / drive select"},
             {kDiskPort + 1, kDiskPort + 1, "sector/command", "FujiNet disk sector position / step, head, write"},
             {kDiskPort + 2, kDiskPort + 2, "data", "FujiNet disk sector data, 137 bytes"},
             {kDiskPort + 3, kDiskPort + 3, "read", "FujiNet disk, not used: reads 00"}};

    // A block that is behind another one at the same address does not answer.
    const auto add = [&m](uint16_t base, const std::array<MapEntry, 4>& ports) {
        if (std::any_of(m.begin(), m.end(), [base](const MapEntry& e) { return e.lo == base; })) return;
        for (MapEntry e : ports) {
            e.lo += base;
            e.hi += base;
            m.push_back(std::move(e));
        }
    };
    add(port_, {{{0, 0, "read/write", "FujiNet pipe data: GETC / PUTC"},
                 {1, 1, "read/write", "FujiNet pipe STATUS / CONTROL"},
                 {2, 2, "read", "FujiNet pipe TICK: 1 kHz counter"},
                 {3, 3, "read", "FujiNet pipe, not used: reads FF"}}});
    if (sio_)
        add(sioPort_, {{{0, 0, "status/control", "FujiNet 2SIO channel A, the modem"},
                        {1, 1, "read/write", "FujiNet 2SIO channel A, the modem: data"},
                        {2, 2, "status/control", "FujiNet 2SIO channel B, the printer"},
                        {3, 3, "read/write", "FujiNet 2SIO channel B, the printer: data"}}});
    return m;
}

std::vector<MapEntry> FujiNetBoard::memMap() const {
    if (!rom_) return {};
    return {{page_, static_cast<uint32_t>(page_) + 0xFF, "read",
             "FujiNet boot page (off after ROMOFF, until RESET)"}};
}

std::vector<std::string> FujiNetBoard::drainLog() {
    std::vector<std::string> out;
    for (auto& l : log_) out.push_back(id + ": " + std::move(l));
    log_.clear();
    for (const Lost& l : lost_)
        out.push_back(id + ": drive " + std::to_string(l.drive) + ": " + std::to_string(l.count) +
                      (l.count == 1 ? " written sector" : " written sectors") +
                      " did not reach the disk, from track " + std::to_string(l.track) + " sector " +
                      std::to_string(l.sector) + ". The cause: " + l.why);
    lost_.clear();

    static constexpr std::array<const char*, 3> kLossText{
        "modem: %. The cause: the guest did not read them in time",
        "printer: %. The cause: FujiNet refused them",
        "printer: %. The cause: FujiNet did not answer"};
    const uint64_t now = hostNs();
    for (size_t i = 0; i < loss_.size(); ++i) {
        Loss& l = loss_[i];
        if (l.bytes == 0 || now < l.sayAt) continue;
        std::string text = kLossText[i];
        text.replace(text.find('%'), 1, byteCount(l.bytes) + " lost");
        out.push_back(id + ": " + text);
        l = {0, now + kLossEvery};
    }
    return out;
}

// ---- SNAPSHOT and RESTORE ----
//
// The queues and the counter travel. A request that is with FujiNet does not, and neither does a
// frame that the guest has only half written: the guest times out and asks again. The boot page is
// the switches' and does not travel, but ROMOFF and the count of the jump do. A LOAD that is not
// finished goes on: its place travels, and the image comes from the board that is restored.
//
// A sector that the guest wrote and that is not with FujiNet travels too, and is sent after the
// RESTORE. The machine that is replaced sends its own first. The bytes that wait in the 2SIO travel
// in the same way, in both directions.
//
// The switches do not travel. A block that is off here takes nothing from the snapshot.

void FujiNetBoard::serialize(StateWriter& w) const {
    Board::serialize(w);
    w.u16(static_cast<uint16_t>(toFuji_.size()));
    for (const Entry e : toFuji_) w.u16(e);
    w.u16(static_cast<uint16_t>(toGuest_.size()));
    for (const uint8_t b : toGuest_) w.u8(b);
    w.u8(last_);
    w.u8(tick());
    w.boolean(romOff_);
    w.u8(static_cast<uint8_t>(jumpLeft_));
    w.u8(loading_ < 0 ? kNoImage : static_cast<uint8_t>(loading_));
    w.u32(static_cast<uint32_t>(loadAt_));
    disk_.serialize(w);
    serial_.serialize(w);
}

void FujiNetBoard::deserialize(StateReader& r) {
    sendUnsent();
    Board::deserialize(r);
    emptyPipe();
    for (size_t n = r.u16(); n > 0 && r.ok(); --n) {
        const Entry e = r.u16();
        toFuji_.push_back(e);
        if (e > 0xFF) ++marks_;
    }
    for (size_t n = r.u16(); n > 0 && r.ok(); --n) toGuest_.push_back(r.u8());
    last_     = r.u8();
    tickZero_ = hostNs() - r.u8() * FujiLink::kMs;
    romOff_   = r.boolean();
    jumpLeft_ = std::min<int>(r.u8(), kJumpReads);

    const uint8_t image = r.u8();
    const size_t  at    = r.u32();
    disk_.deserialize(r);
    if (!fdc_) newDisk();
    newSerial();
    serial_.deserialize(r);
    if (!sio_) serial_ = FujiSerial();
    // A connection that is still being made gets its time. The sectors to send wait for it.
    if (!link_.connected() && (!plugged() || saidDown_)) disk_.linkChanged();
    if (r.ok() && image != kNoImage) {
        startLoad(image & 7);
        loadAt_ = std::min(at, load_.size());
    }
    decodeChanged();
}

}  // namespace altair
