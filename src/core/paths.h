#pragma once
//
// WHERE A RELATIVE PATH IS RELATIVE TO (docs/config.md).
//
//   A path WRITTEN INSIDE a file (a machine file, a script) is relative to THAT FILE.
//   A path TYPED at the prompt, or given to an --mcp tool, is relative to THE MACHINE's
//   directory -- the folder its file was loaded from.
//
// The first is what makes a machine file portable. `tapes/MitsPS2/ps2int.toml`
// says `MOUNT acr0:tape "PS2-MON.TAP"` and means the tape lying next to it -- so
// the directory can be copied anywhere, handed to anyone, and it still boots. A
// user gets the binary and the tapes/ and disks/ trees; they do not get this
// repository, and a machine file that only works from the repository root is a
// machine file that only works for us.
//
// The second gives one disk one name. `MOUNT dsk0:drive1 "scratch.dsk"` at the prompt and
// `mount = "scratch.dsk"` in the machine file are the same file, whatever shell the program
// was started from. A built-in machine has no directory, so its base is the shell's.
//
// So: the loader tells a board which window it is in (Board::setConfigDir), and
// the board asks this. Nobody guesses, and there is no search path -- a file is
// looked for in ONE place, and if it is not there you are told which place.

#include <string>

namespace altair {

// Expand a leading `~` in a path the OPERATOR TYPED (docs/config.md).
//
// `~` is a shell convention, not a filesystem one: a real shell rewrites `~/x`
// to `$HOME/x` BEFORE the program is handed the argument, so `altairsim ~/rom`
// works and `LOAD ~/rom` at the monitor prompt did not -- there is no shell in
// that loop, and std::ifstream has never heard of `~`. The monitor IS the shell
// for a typed path (core/paths.h), so it does the one thing the shell would have.
//
// Deliberately narrow:
//   - only a BARE `~` or a `~` followed by a path separator is expanded; `~user`
//     is left untouched (it would need getpwnam, and it is almost never wanted).
//   - if the home directory cannot be found, the `~` is left in place, so the
//     error the operator sees still shows exactly what they typed.
//
// A `~` written INSIDE a machine file or a script is NOT expanded -- that path is meant
// to be portable and handed to someone else, and `~` is host-specific. Nothing below the
// prompt can tell the two apart, so whoever TAKES a typed path calls this at once: the
// monitor's commands when no file is running, and the --mcp tools. What a board stores is
// then the full path, and CONFIG SAVE writes no `~` (issue #1101).
std::string expandUser(const std::string& path);

// For the end of an error about `path`: why a `~` in it named nothing. "" when `path` has
// no leading `~`. A typed `~` is expanded before it can fail, so one that did came from a file.
std::string tildeNote(const std::string& path);

// The directory `file` lives in, or "" if it names no directory at all.
//
// "" IS THE ANSWER FOR A BARE FILENAME, and it is the answer that matters most:
// `altairsim ps2int.toml`, run from the directory the file is in, resolves every
// path in it against "" -- which is to say against the working directory, which
// is that same directory. The common case costs nothing and changes nothing.
std::string dirOf(const std::string& file);

// `path`, as seen from `dir`. Returns `path` untouched when there is nothing to do:
//
//   - `dir` is empty          -- no config directory; the shell's cwd stands. This is NOT
//                                "somebody typed it": dirOf("x.toml") is empty too.
//   - `path` is absolute      -- it already says where it is.
//   - `path` has a SCHEME     -- `builtin:dbl` is not a file and must never become
//                                one. Two or more letters before the ':', so a
//                                Windows `C:\rom.bin` is a path and not a scheme.
std::string resolveFrom(const std::string& dir, const std::string& path);

} // namespace altair
