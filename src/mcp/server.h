#pragma once
//
// MCP server (DESIGN.md 11).
//
// MCP IS A FIRST-CLASS INTERFACE, NOT A WRAPPER. It does not shell out to the
// monitor and it does not screen-scrape: it sits on the same Machine and the
// same Board::properties() the CLI does, so the two cannot drift, and every
// result is structured JSON rather than an ASCII table someone has to re-parse.
//
// The clearest proof of that is board_set: its input schema is GENERATED from
// properties() at request time. A board added next year is fully agent-drivable
// -- with correct enums, ranges and runtime-settability -- the day it lands,
// and not one line of this file changes.

#include "core/machine.h"

#include <cstdint>
#include <iosfwd>

namespace altair {

// stdio JSON-RPC 2.0, line-delimited.
//
// `mirror` (empty = off) is a `socket:PORT[?ro]` spec: when set, the console the
// interactive tools drive is wrapped in a MirrorStream, so a human can `telnet` in to
// WATCH the session the assistant is running and TYPE back onto the line to take over
// (issue #381). The assistant still feed()/out()s the inner scripted line unchanged --
// the wrapper is transparent to the run loop.
//
// `log` (empty = off) is a file path: when set, the same console is also tapped to that
// file as plain text (`|FILE?fmt=text&append`), a transcript a person follows with
// `tail -f`. Watch-only, and independent of `mirror` -- a session may have both. The file
// is opened to append; whoever wants it to start empty truncates it first (main.cpp does).
//
// `toolLog` (empty = off) is a `--tool-log` sink (issue #672): each tool call and its result,
// as text, for a person who watches. A FILE (opened to append; main.cpp empties it first), or
// a watch-only mirror sink: `pty`, `pty:LINK`, `socket:PORT`, `serial:DEVICE`. A sink that
// cannot open makes runMcp return 2 before it reads a request.
int runMcp(Machine& m, std::istream& in, std::ostream& out, const std::string& mirror = "",
           const std::string& log = "", const std::string& toolLog = "");

// How many idle naps the free runs of this process have taken: Monitor::idleNaps() for the
// `start` tool (#948). A test reads it, from another thread while the guest runs, to check
// the nap decision without timing the guest.
uint64_t freeRunNaps();

} // namespace altair
