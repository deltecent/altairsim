#pragma once
//
// Joystick straps -- which host stick drives which connector on a board.
//
// A board with joystick connectors gives each one a property that names its source:
// 'none', 'auto', 'keyboard' (or 'kbd'), or a controller's index. The value, its check, the
// stick it resolves to and the text SHOW prints for it are the same on every such board,
// so they live here. What a board does with the stick is the board's own: the D+7A
// turns it into A/D readings, another board into switches.
//
// `autoIndex` is the gamepad that `auto` prefers for THIS connector: 0 for the first and
// 1 for the second. Two connectors on `auto` then claim two different gamepads, and a
// two-player setup works unconfigured. Without that gamepad, `auto` is the keyboard.

#include "core/value.h"
#include "host/joystick.h"

#include <string>

namespace altair {

// The stick behind a strap, from the state the last poll() cached. Absent (centered, no
// buttons) when nothing is behind it, or when `joy` is null.
StickState resolveStick(const Joystick* joy, const std::string& strap, int autoIndex);

// What the strap resolves to now, for SHOW: "-> gamepad 0  \"name\"", "-> keyboard",
// "-> unwired" and so on. The caller polls first.
std::string describeStick(const Joystick* joy, const std::string& strap, int autoIndex);

// The property that holds a strap. A value that is not a strap is refused, and `slot`
// does not change. `slot` must live as long as the property.
Property joystickProperty(std::string name, std::string help, std::string& slot);

} // namespace altair
