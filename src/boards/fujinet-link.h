#pragma once
//
// The FujiNet S-100 board's link to FujiNet (reference/FujiNet S-100.md, section 3).
//
// One byte stream joins the board to FujiNet, and everything shares it: the guest's requests, the
// board's own requests, and the modem. FujiLink keeps the rules of that stream. It knows nothing
// about the bus and nothing about sockets. The board gives it bytes and the time, and takes bytes
// away, so a test can drive every rule with no far end and no waiting.
//
//   - A request or a reply is a FujiBus packet in a SLIP frame.
//   - ONE request is outstanding at a time. Its reply is known by the device number alone, so a
//     late reply looks the same as the reply to the next request. That is why a timeout is
//     followed by a second wait that drops one reply before anything else is sent.
//   - Bytes from FujiNet that are not in a valid frame are modem data.
//
// Times are in nanoseconds, from any clock that does not go back.

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace altair {

namespace fujibus {

constexpr uint8_t kEnd = 0xC0;  // starts and ends a frame

constexpr uint8_t kAck = 0x06;
constexpr uint8_t kNak = 0x15;

constexpr uint8_t kDevSerial = 0x50;  // the modem: never sends a reply frame
constexpr uint8_t kDevBoard  = 0xFF;  // the board itself, for a request from FujiNet

constexpr size_t kHeader   = 6;
constexpr size_t kFrameMax = 2304;  // the longest frame, as sent

struct Packet {
    uint8_t              device  = 0;
    uint8_t              command = 0;
    std::vector<uint8_t> payload;  // what follows the header, the descriptors and their values
};

// Decode the bytes BETWEEN the two ENDs of a frame. Empty when they are not a valid packet.
std::optional<Packet> decode(std::span<const uint8_t> inner);

// Build a whole frame. `body` is everything after the first descriptor.
std::vector<uint8_t> encode(uint8_t device, uint8_t command, uint8_t descriptor = 0,
                            std::span<const uint8_t> body = {});

}  // namespace fujibus

class FujiLink {
public:
    static constexpr uint64_t kMs           = 1'000'000;
    static constexpr uint64_t kGuestTimeout = 30'000 * kMs;
    static constexpr uint64_t kBoardTimeout = 2'000 * kMs;
    static constexpr uint64_t kLateWindow   = 2'000 * kMs;
    static constexpr uint64_t kHoldTime     = 50 * kMs;

    // Called with each byte of modem data.
    std::function<void(uint8_t)> onModem;

    // ---- the far end ----

    // The connection was made or lost. Whatever was in progress is gone.
    void setConnected(bool up);
    bool connected() const { return connected_; }

    // Bytes that arrived from FujiNet.
    void receive(std::span<const uint8_t> bytes, uint64_t now);

    // Bytes for FujiNet: copy up to out.size() of them, then report how many were taken.
    size_t output(std::span<uint8_t> out) const;
    void   sent(size_t n);

    // Run the timeouts, and send the next request if the link is free.
    void poll(uint64_t now);

    // ---- the guest ----

    // False while a complete frame waits to be sent. A byte given then is not taken.
    bool guestReady() const { return guestFrame_.empty(); }
    bool guestByte(uint8_t b);

    // Take up to out.size() bytes of the reply. No new guest request is sent until it is all taken.
    size_t guestReply(std::span<uint8_t> out);

    // Drop a frame that is not sent yet, an unread reply, and the reply still to come.
    void guestFlush();

    // ---- the board's own requests ----

    // The reply, or nullptr for a timeout or a lost connection.
    using BoardReply = std::function<void(const fujibus::Packet*)>;

    // False if there is no connection, or if an earlier one is not finished. It goes before the
    // guest's next request.
    bool boardRequest(uint8_t device, uint8_t command, uint8_t descriptor,
                      std::span<const uint8_t> body, BoardReply done);

    // True while a request is outstanding, or its late reply can still come.
    bool busy() const { return state_ != State::Free; }

private:
    enum class State { Free, Waiting, Late };
    enum class Owner { Guest, Board };

    void send(std::span<const uint8_t> frame);
    void await(Owner owner, uint8_t device, uint64_t deadline);
    bool frameIn();    // an END closed the bytes in rx_; false = they are not a frame
    void releaseRx();  // they were modem data after all
    void modem(uint8_t b);
    void finishBoard(const fujibus::Packet* reply);

    bool     connected_ = false;
    State    state_     = State::Free;
    Owner    owner_     = Owner::Guest;
    uint8_t  device_    = 0;
    uint64_t deadline_  = 0;
    bool     discard_   = false;  // FLUSH came while the guest's request was outstanding

    std::deque<uint8_t> out_;

    // From FujiNet: what followed an END that may start a frame.
    bool                                    inRx_    = false;
    uint64_t                                rxSince_ = 0;
    size_t                                  rxLen_   = 0;
    std::array<uint8_t, fujibus::kFrameMax> rx_{};

    // From the guest: the frame it is writing, then the complete one.
    bool                                    inTx_  = false;
    size_t                                  txLen_ = 0;
    std::array<uint8_t, fujibus::kFrameMax> tx_{};
    std::vector<uint8_t>                    guestFrame_;
    uint8_t                                 guestDevice_ = 0;

    std::vector<uint8_t> reply_;  // for the guest, as a frame
    size_t               replyAt_ = 0;

    std::vector<uint8_t> boardFrame_;  // not sent yet
    uint8_t              boardDevice_ = 0;
    BoardReply           boardDone_;
};

}  // namespace altair
