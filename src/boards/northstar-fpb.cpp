#include "boards/northstar-fpb.h"

#include "core/statefile.h"

#include <cstdio>

namespace altair {

// ---------------------------------------------------------------------------
// Bus: memory reads of xFF0-xFFF. reference/NorthStar FPB-A Manual.md §1, §2.
// RESTART and DATAIN are restartAddr() and datainAddr(): see `decode` in the header.
// ---------------------------------------------------------------------------
bool NorthStarFpb::decodes(const BusCycle& c) const {
    if (!enabled_) return false;
    return c.type == Cycle::MemRead && (c.addr & 0xFFF0) == base_;
}

uint8_t NorthStarFpb::read(const BusCycle& c) {
    // The manual does not say what the other 14 addresses, or the RESTART read itself,
    // put on DI. They read FF here, as a bus with nothing driving it does.
    if (c.addr != datainAddr()) return 0xFF;

    // Before the answer, DATAIN is the "busy response": RD = 0, and the other bits are
    // not valid (§4.2). After the last result byte it is busy again until a RESTART.
    if (phase_ != Phase::Done) return 0x00;
    const int n = fpbBytes(cmd_);
    if (out_ == 0) {
        out_ = 1;
        return (uint8_t)(kFpbReady | result_.flags);
    }
    if (out_ <= n) return result_.value[(size_t)(out_++ - 1)];
    return 0x00;
}

void NorthStarFpb::snoop(const BusCycle& c) {
    if (c.type != Cycle::MemRead) return;

    // A read of the board's own block: the board drove it, so it is no operand. RESTART
    // starts a new operation from any state (GO forces the microprogram counter to 0).
    if ((c.addr & 0xFFF0) == base_) {
        if (c.addr == restartAddr()) {
            phase_ = Phase::Intake;
            cmd_ = 0;
            taken_ = 0;
            right_ = {};
            left_ = {};
            result_ = {};
            out_ = 0;
        }
        return;
    }

    // A data read: not an opcode fetch (SM1), not a DMA cycle (pHLDA). §3.1, §5.
    if (phase_ != Phase::Intake) return;
    if (c.status & StM1) return;
    if (bus_ && bus_->hlda()) return;
    take(c.data);
}

void NorthStarFpb::take(uint8_t byte) {
    if (taken_ == 0) {
        cmd_ = byte;
    } else {
        const int n = fpbBytes(cmd_);
        const int i = taken_ - 1;
        if (i < n) right_[(size_t)i] = byte;
        else left_[(size_t)(i - n)] = byte;
    }
    if (++taken_ < need()) return;

    // The N-th left byte: the operation runs. Later data reads are not taken.
    result_ = fpbOperate(cmd_, left_, right_);
    phase_ = Phase::Done;
    out_ = 0;
}

// ---------------------------------------------------------------------------
// Lifecycle. Power leaves the board in no defined state, and the manual asks for a
// dummy operation before the first real one (§3.3). Idle stands for that state.
// ---------------------------------------------------------------------------
void NorthStarFpb::power() {
    phase_ = Phase::Idle;
    cmd_ = 0;
    taken_ = 0;
    right_ = {};
    left_ = {};
    result_ = {};
    out_ = 0;
}

// ---------------------------------------------------------------------------
// State.
// ---------------------------------------------------------------------------
void NorthStarFpb::serialize(StateWriter& w) const {
    Board::serialize(w);
    w.u8((uint8_t)phase_);
    w.u8(cmd_);
    w.u8((uint8_t)taken_);
    for (uint8_t b : right_) w.u8(b);
    for (uint8_t b : left_) w.u8(b);
    for (uint8_t b : result_.value) w.u8(b);
    w.u8(result_.flags);
    w.u8((uint8_t)out_);
}

void NorthStarFpb::deserialize(StateReader& r) {
    Board::deserialize(r);
    const uint8_t ph = r.u8();
    phase_ = ph <= (uint8_t)Phase::Done ? (Phase)ph : Phase::Idle;
    cmd_ = r.u8();
    taken_ = r.u8();
    for (uint8_t& b : right_) b = r.u8();
    for (uint8_t& b : left_) b = r.u8();
    for (uint8_t& b : result_.value) b = r.u8();
    result_.flags = r.u8() & (kFpbOverflow | kFpbUnderflow | kFpbDivZero);
    out_ = r.u8();
    // A count past the end of its phase is a corrupt file: keep it in range.
    if (phase_ == Phase::Intake && taken_ >= need()) taken_ = need() - 1;
    if (taken_ > need()) taken_ = need();
    if (out_ > fpbBytes(cmd_) + 1) out_ = fpbBytes(cmd_) + 1;
}

// ---------------------------------------------------------------------------
// Reflection.
// ---------------------------------------------------------------------------
std::vector<Property> NorthStarFpb::properties() {
    std::vector<Property> p;
    Property x;
    x.name  = "base";
    x.help  = "The first address of the 16-byte block (jumpers 15..12 set A15..A12): "
              "0FF0, 1FF0 ... FFF0. The decode property says which addresses in it are RESTART "
              "and DATAIN. Default DFF0";
    x.kind  = Kind::Int;
    x.radix = 16;  // ON THE WIRE -> HEX (DESIGN.md 10.0.1)
    x.min   = 0x0FF0;
    x.max   = 0xFFF0;
    x.get   = [this] { return Value::ofInt(base_); };
    x.set   = [this](const Value& v, std::string& err) {
        if ((v.i() & 0x0FFF) != 0x0FF0) {
            err = "the FPB-A sets only A15..A12 by jumper, and A11..A4 are fixed high -- "
                  "the base must be xFF0 (0FF0, 1FF0 ... FFF0)";
            return false;
        }
        base_ = (uint16_t)v.i();
        return true;
    };
    p.push_back(std::move(x));

    Property d;
    d.name    = "decode";
    d.help    = "Which addresses of the block are RESTART and DATAIN. fpb-a: +2 and +1, "
                "as in the FPB-A manual. horizon: +E and +D, the modified board that "
                "the NS DOS FPBASIC expects at EFF0. Default fpb-a";
    d.kind    = Kind::Enum;
    d.choices = {"fpb-a", "horizon"};
    d.get     = [this] { return Value::ofStr(horizon_ ? "horizon" : "fpb-a"); };
    d.set     = [this](const Value& v, std::string& err) {
        if (v.s() != "fpb-a" && v.s() != "horizon") {
            err = "decode is fpb-a (RESTART +2, DATAIN +1) or horizon (RESTART +E, DATAIN +D)";
            return false;
        }
        horizon_ = v.s() == "horizon";
        return true;
    };
    p.push_back(std::move(d));
    return p;
}

namespace {

const char* operName(uint8_t cmd) {
    switch (cmd & 0x0F) {
    case kFpbAdd: return "add";
    case kFpbSub: return "subtract";
    case kFpbMul: return "multiply";
    case kFpbDiv: return "divide";
    default:      return "not defined";
    }
}

} // namespace

// The live picture for SHOW <id>: where the operation is, its command, and its status.
std::vector<std::string> NorthStarFpb::statusLines() const {
    char buf[96];
    std::vector<std::string> out;
    switch (phase_) {
    case Phase::Idle:
        out.push_back("phase    idle (no RESTART since power on)");
        return out;
    case Phase::Intake:
        if (taken_ == 0) std::snprintf(buf, sizeof buf, "phase    waiting for the command byte");
        else std::snprintf(buf, sizeof buf, "phase    taking operands (%d of %d bytes)",
                           taken_, need());
        break;
    case Phase::Done:
        if (out_ <= fpbBytes(cmd_))
            std::snprintf(buf, sizeof buf, "phase    done (%d of %d result bytes read)",
                          out_ == 0 ? 0 : out_ - 1, fpbBytes(cmd_));
        else std::snprintf(buf, sizeof buf, "phase    done (result read)");
        break;
    }
    out.push_back(buf);
    if (taken_ > 0 || phase_ == Phase::Done) {
        std::snprintf(buf, sizeof buf, "command  %02X  (%d digits, %s)", cmd_,
                      fpbDigits(cmd_), operName(cmd_));
        out.push_back(buf);
    }
    if (phase_ == Phase::Done) {
        const uint8_t s = (uint8_t)(kFpbReady | result_.flags);
        std::snprintf(buf, sizeof buf, "status   %02X  (RD%s%s%s)", s,
                      (s & kFpbOverflow) ? " OF" : "", (s & kFpbUnderflow) ? " UF" : "",
                      (s & kFpbDivZero) ? " DZ" : "");
        out.push_back(buf);
    }
    return out;
}

std::vector<MapEntry> NorthStarFpb::memMap() const {
    return {
        {(uint32_t)base_, (uint32_t)(base_ + 0xF), "read",
         horizon_ ? "FPB (horizon) -- DATAIN at +D, RESTART at +E; operands are taken "
                    "from data reads"
                  : "FPB-A -- DATAIN at +1, RESTART at +2; operands are taken from data reads"},
    };
}

} // namespace altair
