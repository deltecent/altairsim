#include "boards/fujinet-link.h"

#include <algorithm>
#include <utility>

namespace altair {

namespace fujibus {

namespace {

constexpr uint8_t kEsc    = 0xDB;
constexpr uint8_t kEscEnd = 0xDC;  // ESC, this = a C0h in the data
constexpr uint8_t kEscEsc = 0xDD;  // ESC, this = a DBh in the data

constexpr uint8_t kMoreDescriptors = 0x80;
constexpr size_t  kMaxDescriptors  = 16;

// The sum of all bytes but the checksum's own, with each carry added back in.
uint8_t checksum(std::span<const uint8_t> packet) {
    unsigned sum = 0;
    for (size_t i = 0; i < packet.size(); ++i) {
        if (i == 4) continue;
        sum += packet[i];
        if (sum > 0xFF) sum -= 0xFF;
    }
    return static_cast<uint8_t>(sum);
}

// How many bytes of values a descriptor stands for.
size_t valueBytes(uint8_t descriptor) {
    const unsigned kind = descriptor & 7u;
    if (kind <= 4) return kind;  // that many 8-bit values
    return kind == 5 ? 2 : 4;    // one 16-bit; two 16-bit, or one 32-bit
}

}  // namespace

std::optional<Packet> decode(std::span<const uint8_t> inner) {
    std::vector<uint8_t> packet(inner.size());
    size_t               n = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] != kEsc) {
            packet[n++] = inner[i];
            continue;
        }
        if (++i == inner.size()) break;
        if (inner[i] == kEscEnd) packet[n++] = kEnd;
        if (inner[i] == kEscEsc) packet[n++] = kEsc;
    }
    packet.resize(n);

    if (n < kHeader) return std::nullopt;
    if ((packet[2] | packet[3] << 8) != static_cast<int>(n)) return std::nullopt;
    if (packet[4] != checksum(packet)) return std::nullopt;

    // The payload starts after the last descriptor and the values they all stand for.
    size_t  at     = kHeader;
    uint8_t d      = packet[5];
    size_t  values = valueBytes(d);
    for (size_t count = 1; d & kMoreDescriptors; ++count) {
        if (count == kMaxDescriptors || at == n) return std::nullopt;
        d = packet[at++];
        values += valueBytes(d);
    }
    if (values > n - at) return std::nullopt;
    at += values;

    Packet p;
    p.device  = packet[0];
    p.command = packet[1];
    p.payload.assign(packet.begin() + static_cast<std::ptrdiff_t>(at), packet.end());
    return p;
}

bool changesMount(uint8_t command) {
    // Mount and unmount an image, mount all, new disk, copy file, write the device slots, set a
    // device's path, unmount a host, and the two that choose what FujiNet starts from.
    constexpr std::array<uint8_t, 10> kCommands{0xF8, 0xE9, 0xD7, 0xE7, 0xD8,
                                                0xF1, 0xE2, 0xE6, 0xD6, 0xD9};
    return std::find(kCommands.begin(), kCommands.end(), command) != kCommands.end();
}

std::vector<uint8_t> encode(uint8_t device, uint8_t command, uint8_t descriptor,
                            std::span<const uint8_t> body) {
    const size_t         n = kHeader + body.size();
    std::vector<uint8_t> packet(n);
    packet[0] = device;
    packet[1] = command;
    packet[2] = static_cast<uint8_t>(n & 0xFF);
    packet[3] = static_cast<uint8_t>(n >> 8);
    packet[5] = descriptor;
    std::copy(body.begin(), body.end(), packet.begin() + kHeader);
    packet[4] = checksum(packet);

    std::vector<uint8_t> frame(2 * n + 2);  // every byte escaped, and the two ENDs
    size_t               w = 0;
    frame[w++]             = kEnd;
    for (const uint8_t b : packet) {
        if (b == kEnd || b == kEsc) {
            frame[w++] = kEsc;
            frame[w++] = b == kEnd ? kEscEnd : kEscEsc;
        } else {
            frame[w++] = b;
        }
    }
    frame[w++] = kEnd;
    frame.resize(w);
    return frame;
}

}  // namespace fujibus

using namespace fujibus;

// ---- the far end ----

void FujiLink::setConnected(bool up) {
    if (up == connected_) return;
    connected_ = up;
    state_     = State::Free;
    discard_   = false;
    inRx_      = false;
    rxLen_     = 0;
    out_.clear();
    finishBoard(nullptr);
}

void FujiLink::send(std::span<const uint8_t> frame) {
    out_.insert(out_.end(), frame.begin(), frame.end());
}

size_t FujiLink::output(std::span<uint8_t> out) const {
    const size_t n = std::min(out.size(), out_.size());
    std::copy_n(out_.begin(), n, out.begin());
    return n;
}

void FujiLink::sent(size_t n) {
    out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(std::min(n, out_.size())));
}

void FujiLink::modem(uint8_t b) {
    if (onModem) onModem(b);
}

void FujiLink::releaseRx() {
    modem(kEnd);
    for (size_t i = 0; i < rxLen_; ++i) modem(rx_[i]);
    rxLen_ = 0;
}

void FujiLink::receive(std::span<const uint8_t> bytes, uint64_t now) {
    for (const uint8_t b : bytes) {
        if (!inRx_) {
            if (b == kEnd) {
                inRx_    = true;
                rxSince_ = now;
            } else {
                modem(b);
            }
            continue;
        }
        if (b != kEnd) {
            if (rxLen_ == rx_.size()) {  // too long for a frame
                releaseRx();
                modem(b);
                inRx_ = false;
            } else {
                rx_[rxLen_++] = b;
            }
            continue;
        }
        if (frameIn()) {
            inRx_  = false;
            rxLen_ = 0;
        } else {
            // The END before these bytes was data, but this one can still start a frame.
            releaseRx();
            rxSince_ = now;
        }
    }
}

bool FujiLink::frameIn() {
    const std::span<const uint8_t> inner(rx_.data(), rxLen_);
    const std::optional<Packet>    p = decode(inner);
    if (!p) return false;

    if (p->device == kDevBoard) {  // FujiNet asks the board for something: it has nothing to give
        send(encode(kDevBoard, kNak));
        return true;
    }
    if (state_ == State::Free || p->device != device_) return true;  // nobody waits for it

    const bool wanted = state_ == State::Waiting;
    state_            = State::Free;
    if (!wanted) return true;  // the late reply, dropped

    if (owner_ == Owner::Board) {
        finishBoard(&*p);
    } else if (!discard_) {
        reply_.assign(rxLen_ + 2, kEnd);
        std::copy(inner.begin(), inner.end(), reply_.begin() + 1);
        replyAt_ = 0;
    }
    if (owner_ == Owner::Guest && mounting_ && onMount) onMount();
    return true;
}

void FujiLink::await(Owner owner, uint8_t device, uint64_t deadline) {
    state_    = State::Waiting;
    owner_    = owner;
    device_   = device;
    deadline_ = deadline;
    discard_  = false;
}

void FujiLink::sendBoard(uint64_t now) {
    send(boardFrame_);
    boardFrame_.clear();
    await(Owner::Board, boardDevice_, now + kBoardTimeout);
}

void FujiLink::sendGuest(uint64_t now) {
    send(guestFrame_);
    guestFrame_.clear();
    guestLast_ = true;
    if (guestDevice_ == kDevSerial) return;
    await(Owner::Guest, guestDevice_, now + kGuestTimeout);
    mounting_ = guestMounts_;
}

// The last reply must be read first, and every written sector must be with FujiNet before a disk
// can change.
bool FujiLink::guestCanGo() const {
    if (guestFrame_.empty() || !reply_.empty()) return false;
    return !guestMounts_ || !mayMount || mayMount();
}

void FujiLink::poll(uint64_t now) {
    if (state_ == State::Waiting && now >= deadline_) {
        state_    = State::Late;
        deadline_ = now + kLateWindow;
        if (owner_ == Owner::Board) finishBoard(nullptr);
    } else if (state_ == State::Late && now >= deadline_) {
        state_ = State::Free;
    }

    // An END that no frame followed. While a reply is due, it can be the start of that reply.
    if (inRx_ && state_ == State::Free && now - rxSince_ >= kHoldTime) {
        releaseRx();
        inRx_ = false;
    }

    if (!connected_) {
        guestFrame_.clear();  // there is nobody to ask, and the guest times out
        return;
    }
    if (state_ != State::Free) return;

    const auto offer = [this, now](Turn turn) {
        if (onFree) onFree(turn);
        if (boardFrame_.empty()) return false;
        guestLast_ = false;
        sendBoard(now);
        return true;
    };
    if (!boardFrame_.empty()) return sendBoard(now);
    if (guestCanGo() && !guestLast_) return sendGuest(now);
    if (offer(Turn::Disk)) return;
    if (guestCanGo()) return sendGuest(now);
    guestLast_ = false;
    if (offer(Turn::Serial)) return;
    offer(Turn::Check);
}

// ---- the guest ----

bool FujiLink::guestByte(uint8_t b) {
    if (!guestReady()) return false;
    if (!inTx_) {
        inTx_  = b == kEnd;  // anything before a frame is noise
        txLen_ = 0;
        return true;
    }
    if (b != kEnd) {
        // The limit counts the two ENDs.
        if (txLen_ + 2 == kFrameMax) inTx_ = false;
        else tx_[txLen_++] = b;
        return true;
    }
    if (txLen_ == 0) return true;  // two ENDs in a row

    inTx_ = false;
    const std::span<const uint8_t> inner(tx_.data(), txLen_);
    if (const std::optional<Packet> p = decode(inner)) {
        guestDevice_ = p->device;
        guestMounts_ = p->device == kDevFuji && changesMount(p->command);
        guestFrame_.assign(txLen_ + 2, kEnd);
        std::copy(inner.begin(), inner.end(), guestFrame_.begin() + 1);
    }
    return true;
}

size_t FujiLink::guestReply(std::span<uint8_t> out) {
    const size_t n = std::min(out.size(), reply_.size() - replyAt_);
    std::copy_n(reply_.begin() + static_cast<std::ptrdiff_t>(replyAt_), n, out.begin());
    replyAt_ += n;
    if (replyAt_ == reply_.size()) {
        reply_.clear();
        replyAt_ = 0;
    }
    return n;
}

void FujiLink::guestFlush() {
    inTx_ = false;
    guestFrame_.clear();
    reply_.clear();
    replyAt_ = 0;
    // The request is with FujiNet, and its reply still comes. The link stays busy until it does.
    if (state_ == State::Waiting && owner_ == Owner::Guest) discard_ = true;
}

// ---- the board's own requests ----

bool FujiLink::boardRequest(uint8_t device, uint8_t command, uint8_t descriptor,
                            std::span<const uint8_t> body, BoardReply done) {
    if (!connected_ || boardDone_ || !done) return false;
    boardFrame_  = encode(device, command, descriptor, body);
    boardDevice_ = device;
    boardDone_   = std::move(done);
    return true;
}

bool FujiLink::boardSend(uint8_t device, uint8_t command, std::span<const uint8_t> body) {
    if (!connected_ || state_ != State::Free) return false;
    send(encode(device, command, 0, body));
    return true;
}

void FujiLink::finishBoard(const Packet* reply) {
    boardFrame_.clear();
    // Empty before the call: the callback can ask for the next one.
    if (BoardReply done = std::exchange(boardDone_, nullptr)) done(reply);
}

}  // namespace altair
