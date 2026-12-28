#include "host/joystick_strap.h"

#include "core/board.h"  // lowerAscii

#include <utility>

namespace altair {
namespace {

// Is `s` a well-formed non-negative decimal index? (A strap is a number or a keyword;
// this tells the two apart, at set-time and again when resolving.)
bool parseIndex(const std::string& s, int& out) {
    if (s.empty()) return false;
    int v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
        if (v > 32767) return false;  // no host has this many controllers; keep it sane
    }
    out = v;
    return true;
}

bool isKeyboard(const std::string& lowered) {
    return lowered == "keyboard" || lowered == "kbd";
}

bool validStrap(const std::string& lowered) {
    int idx = 0;
    return lowered == "none" || lowered == "auto" || isKeyboard(lowered) ||
           parseIndex(lowered, idx);
}

} // namespace

StickState resolveStick(const Joystick* joy, const std::string& strap, int autoIndex) {
    if (!joy) return {};
    const std::string s = lowerAscii(strap);
    if (isKeyboard(s)) return joy->keyboardStick();
    if (s == "auto")
        return joy->count() > autoIndex ? joy->stick(autoIndex) : joy->keyboardStick();
    int idx = 0;
    if (parseIndex(s, idx)) return joy->stick(idx);
    return {};  // "none"
}

std::string describeStick(const Joystick* joy, const std::string& strap, int autoIndex) {
    if (!joy) return "-> (no joystick service in this build)";
    const std::string s = lowerAscii(strap);
    // Keyed on count() alone, exactly as resolveStick() decides what to READ, so the
    // reported source can never disagree with the source the board reads.
    auto gamepad = [&](int i) -> std::string {
        if (joy->count() > i) {
            const std::string nm = joy->name(i);
            return "-> gamepad " + std::to_string(i) + (nm.empty() ? "" : "  \"" + nm + "\"");
        }
        return "-> gamepad " + std::to_string(i) + "  (not present)";
    };
    if (s == "none") return "-> unwired";
    if (isKeyboard(s))
        return joy->keyboardStick().present ? "-> keyboard" : "-> keyboard  (unavailable)";
    if (s == "auto") {
        if (joy->count() > autoIndex) return gamepad(autoIndex);
        return joy->keyboardStick().present
                   ? "-> keyboard  (no gamepad " + std::to_string(autoIndex) + ")"
                   : "-> nothing  (no gamepad " + std::to_string(autoIndex) +
                         ", no keyboard focus)";
    }
    int idx = 0;
    if (parseIndex(s, idx)) return gamepad(idx);
    return "-> (unrecognized)";
}

Property joystickProperty(std::string name, std::string help, std::string& slot) {
    Property x;
    x.name = std::move(name);
    x.help = std::move(help);
    x.kind = Kind::Str;
    x.get  = [&slot] { return Value::ofStr(slot); };
    x.set  = [&slot](const Value& v, std::string& err) {
        std::string s = lowerAscii(v.s());
        if (!validStrap(s)) {
            err = "expected 'none', 'auto', 'keyboard', or a device index (0, 1, ...)";
            return false;
        }
        slot = s;
        return true;
    };
    return x;
}

} // namespace altair
