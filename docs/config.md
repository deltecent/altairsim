# Machine configuration (TOML)

A machine is described by a TOML file. The **same state** is reachable at runtime through the monitor, and `CONFIG SAVE` saves it back out.

**The TOML keys for a board *are* its `properties()`** (see `DESIGN.md` §5) — there is no separate config schema per board. The loader and `CONFIG SAVE` both walk that one list, so they cannot drift, and a board added next year is configurable the day it lands with no changes here.

**`CONFIG SAVE` writes the machine, not your file.** It writes every board in full. It does not write a `base`, because a base can be a file, and that file can change later. It does not write your comments.

## Which machine you get

| You type | You get |
|---|---|
| `altairsim basic4k` | the built-in `basic4k` — **in every directory on earth** |
| `altairsim cfg/mine.toml`, `altairsim -f mine` | that file |
| `altairsim -m default` | the built-in, always |
| `altairsim -n` | an empty backplane |
| `altairsim` | **`./altairsim.toml` if the working directory has one**, else the built-in `default` |

**`./altairsim.toml` is the only file the simulator *finds* rather than is *given*, and it is found only when the command line names nothing at all.** That restriction is the whole licence for the feature. `looksLikeFile()` (`src/core/machines.h`) refuses to probe the disk on purpose — `altairsim default` must not become a different machine the day somebody saves a file called `default` next to it, because a command line that changes meaning because of its surroundings is a trap. That argument applies to every command that *names* a machine. A bare `altairsim` names none: it is not asking for `default`, it is asking for whatever machine is sensible *here*, and letting the directory answer is the `make(1)` bargain rather than the trap.

**It is never silent.** When the working directory's file is used, the simulator says so on **stderr** — because the failure this can otherwise cause is spending twenty minutes on a machine you did not know you were running. It goes to stderr and not stdout so that a `-s` script's output stays exactly what the script printed.

A found file is an *ordinary* config file, so it can `base` off a built-in and say only what is different:

```toml
# ./altairsim.toml -- the project's machine. Just `altairsim` boots it.
[machine]
name = "myproject"
base = "default"

[[board]]
id = "dsk0"             # the default's floppy controller (no type: modify it in place)...

  [[board.drive]]
  unit  = 0
  mount = "disks/cpm.dsk" # ...with this project's disk in drive 0
```

## Where a relative path is relative to

> **A relative path resolves against the machine's directory** — the folder the machine file
> was loaded from.

That covers `mount` and `base` in the file, the commands in a `startup` list, and a path that you
type at the prompt. A disk that the machine file mounts and a disk that you mount by hand are found
in the same place. (A **built-in** machine has no directory of its own, so its base is the directory
you launched from.)

The files that the monitor writes follow the same rule: `SAVE`, `SNAPSHOT`, `TRACE ON`,
`SET CONSOLE DEBUG=`, and `log` in `SET CONSOLE` and in `[console]`. The `--mcp` tools that take a
path follow it too.

**A path in a script is relative to the script's folder.** This is true for `-s` and for `DO`. The
reason is the same as for a machine file: you can move the script and its files together.

`SHOW PATHS` prints the base directory of the machine that you are running.

That a machine file's own paths point at its own directory is what makes it portable.
`tapes/MitsPS2/ps2int.toml` has this list in its `[machine]` table:

```toml
startup = [
  "MOUNT acr0:tape \"PS2-MON.TAP\"",   # the tape lying beside this file
  "LOAD \"LDRPS2.HEX\"",               # ...and the bootstrap beside it
  "RUN 0",
]
```

…and means the two files in its own directory. So both of these work, and mean the same machine:

```sh
cd tapes/MitsPS2 && altairsim ps2int.toml     # the way you will actually run it
altairsim tapes/MitsPS2/ps2int.toml           # ...and from anywhere else
```

That matters because **a machine file ships with its media beside it.** A user gets the binary and the `examples/` tree, each example a folder holding a machine file and the disk or tape it mounts — not this repository. A machine file that only resolved from the repository root would be a machine file that only worked for us, and every example in this tree used to be exactly that.

The same base covers what you type. When you type

```
altairsim> MOUNT dsk0:drive1 "scratch.dsk"
```

you get the `scratch.dsk` in the machine's own directory — the same folder its own disks come from — no matter which shell you launched from. Typed paths used to resolve against your shell instead, which is how the identical disk could appear under two different names; `acceptance-media` has a control that fails the build if a typed path ever stops resolving against the machine's directory.

**There is no search path.** A file is looked for in exactly one place. If it is not there, the error gives the place it looked, then the name you wrote and the directory it started from:

```
sub/n.toml: line 5: dsk0: 'sub/nope.dsk': no such file
  ('nope.dsk' is relative to the machine's directory, sub/)
```

**What is stored is what you wrote.** `SHOW` prints, and `CONFIG SAVE` saves, the path *as it appears in the file* — so a machine saved out of `disks/mits-88mds/cpm22/` still says `mount = "CPM56K-1.DSK"` and still loads from its own directory. Only the *narration* ("`mounted …`", "`loaded …`") names where the file actually was, because that is a report of what happened rather than a record of what was asked for.

Absolute paths and the `builtin:` scheme are never re-based: `mount = "builtin:dbl"` is a ROM in the binary, not a file, and must never become one.

**A leading `~` is your home directory only in a path that you type, or in a path that you give to an `--mcp` tool.** In a machine file or a script it is an ordinary character, because a machine file is for other people's computers too. This is true for every path in the file: `mount`, `hostdir`, `connect`, `log`, `base` and a path in a `startup` command. The monitor replaces a `~` that you type before it stores the path. `SHOW` prints the full path, and `CONFIG SAVE` writes it.

### This is not a sandbox

**Nothing on this page confines anything.** The rule answers one question — *what is a relative path relative to* — and that is a lookup, not a fence. A machine file may write `../../../etc/passwd` and it will be opened. `MOUNT` has never been restricted to a directory tree, and none of this is a security boundary.

**The Host Bridge's `hostdir` is the other thing, and it is a real fence.** That one is a sandbox: it is the directory a *guest* program (`R.COM`, `W.COM`) is confined to, and it refuses `..` components, absolute paths, drive letters, and symlink escapes. It defaults to the directory you launched `altairsim` from. See `docs/boards/hostbridge.md`.

The two are independent and share no mechanism. They get confused because both end in the words "which directory?" — but one decides where a path **points**, and the other decides how far a guest may **reach**. Moving one would not move the other.

### A machine file runs commands

**Read a machine file from someone else before you load it.** Its `startup` list runs as soon as the machine is built. This is true on the command line and for `CONFIG LOAD`. An entry can be any monitor command, and `!` is a monitor command that runs a program on the **host**:

```toml
[machine]
base    = "default"
startup = ["!echo HOST-RAN"]   # runs in your shell, as you
```

A file with no `startup` runs the list of its `base`, so read the base also. This is the cost of having one language for the prompt and the file (`DESIGN.md` §10.0). The program does not ask before it runs the list.

## Errors name the line, and a table is written once

An error in the text of a file reads `<file>: line N: <what is wrong>`. `N` is the line of the key at fault, of the entry or text at fault in a `startup` list, or of the table header when the fault is the table (a sub-unit table that its board does not have, an unknown table, a `[[board]]` with no `id`). For a wrong key in a `[[board.drive]]` or `[[board.region]]`, the error also gives the line where that table starts. TOML puts a stray key in the last table opened, which can be far above it. Two errors have no line: a file that cannot be opened, and a machine with two units connected to the console. A fault inside a `base` file names both links: `mine.toml: line 3: base.toml: line 9: ...`.

**`[machine]`, `[console]`, `[display]` and `[terminal]` appear once per file; `[board.unit.<name>]` once per `[[board]]`; a key once per table.** A second one is refused and the error gives both lines — it is almost always two files pasted together, and before this check the second `[machine]` was reported as whatever its `base` tripped over. The scope is the *file*: a `base` is a separate file, so restating a table the base wrote is the ordinary delta. Two `[[board]]` blocks that MODIFY the same id stay legal. A key above the first table is an error, as is text after a table header, a `startup = [` that never closes, an entry in it with no quotes or no closing quote, and text after its `]`.

**The form of a value is checked, not only its text** (issue #1071). `startup` takes a list and every other key takes one value; the wrong one of the two is refused. So are a key with no value, a value with no closing quote or with text after it, and a missing or extra comma in a `startup` list. A text setting (`name`, `base`, `type`, `id`, and every `Str` or `Enum` property) needs quotes. A bare number stays legal there, and an `Enum` also takes a bare value that starts with a digit (`9511a`) or is hex (`E000`). `parse()` records whether a value had quotes, and `bareTextRefused()` in `src/config/toml.cpp` judges it against the property's kind. `SET` at the monitor has no such rule, because a typed value has no quotes. A UTF-8 byte-order mark at the start of a file is skipped.

## A load is all or nothing

**The loader builds the file in a scratch machine.** When the whole file is good, the scratch machine replaces the running one. When it is not, the running machine does not change. `loadTomlText()` in `src/config/toml.cpp` does this, and it does the same for the settings in `[console]`, `[display]` and `[terminal]`.

A machine file is a *machine*, and not a list of changes to what you have running. `altairsim mine.toml` and `CONFIG LOAD mine.toml` thus give the same machine. An earlier loader merged the file into the running machine, and that had two faults. `CONFIG LOAD` refused a file that `CONFIG SAVE` had just written, because the board ids were already in use. A load that failed could leave some of its boards behind.

`base` is the one case where a file is a set of changes, and the next section is about it.

## Why there is a `base`, and why `[[board]]` has four forms

*The rules are in `docs/manual/configuring.md`. These are the reasons.*

**`base` exists because a copied backplane goes wrong.** Two CP/M machine files once repeated the whole default machine by hand, and both left out the 2SIO. CP/M booted with no console, and nothing reported an error (`DESIGN.md` §10.0.2).

**A file names its base, and there is no default one.** `original` is a machine defined by what it does not have. With a base that nobody wrote, it would have to remove most of `default`.

| Form | Why it exists |
|---|---|
| **Add**: `type` and a new `id` | The only form in a file with no `base`. |
| **Modify**: an `id`, no `type` | The usual one. The file gives only what is different. |
| **Replace**: `type` and an `id` from the base | Regions are a list. A 24K region added to a 64K board overlaps it and does not make it smaller. A `type` therefore means that this is the whole board now. |
| **Remove**: `remove = true` | A base can have a board that the new machine must not have. |

**A `type` with an `id` that the same file already used is an error, and not a replace.** In one file it is a block that somebody copied and did not rename. Against a base it is a decision.

## Verbs

- **`MOUNT`** refers to **host files** (disk, tape and ROM images).
- **`CONNECT`** refers to **sockets and serial ports** (and the console).

In TOML these appear as the `mount` and `connect` keys; at the monitor they are the `MOUNT` and `CONNECT` commands. They mean the same thing.

## Endpoints (for `connect`)

**Not listed here.** The endpoints are specified once, in the User Manual's serial chapter
(`docs/manual/serial.md`), and `HELP CONNECT` prints the grammar from the same function the
resolver uses. A copy here would be a second list, and the one that used to be here had
already drifted: it named a `file:` endpoint that never existed and left out `telnet:`,
`in:`/`out:`, `terminal`, `printer:` and the taps. The *why* for the ones that need arguing is
in `docs/cli-commands.md` (*The endpoints*).

## Example — an annotated machine

This is a small ALTMON machine with its keys spelled out, and an 88-SIO added to show its straps.
It loads and boots ALTMON. The built-in `altmon` (`machines/altmon.toml`) has more: a floppy disk
controller, more RAM and the DBL PROM.

```toml
[machine]
name    = "altmon"
startup = ["RUN F800"]     # anything you can type, a config can do

# The front panel is a board too, and the SENSE switches are on it -- SA8..SA15,
# which the guest reads at port FF. They are NOT a [machine] key; see below.
[[board]]
type  = "fp"
id    = "fp0"
sense = 0x00

# The CPU is a board like any other (DESIGN.md §3) -- and THE CRYSTAL IS ON IT,
# which is why clock_hz is this board's property and NOT the machine's.
[[board]]
type     = "8080"
id       = "cpu0"
clock_hz = 0               # 0 = run flat out, AND IT IS THE DEFAULT.
                           # 2000000 = the real 88-CPU, real time, real waiting.

# Two 6850 ACIAs on one board. They share NOTHING -- separate baud jumpers,
# separate endpoints, separate interrupt straps -- so almost everything here is a
# UNIT property, not a board one.
[[board]]
type = "2sio"
id   = "sio0"
port = 10                  # HEX: a port is on the wire. Occupies 10-13.

  [board.unit.a]
  connect   = "console"
  baud      = 9600         # DECIMAL: a baud rate never is.
  interrupt = "none"       # none | int | vi0..vi7
                           #   "int" = pINT (pin 73). With no VI board in the machine
                           #   the IntAck cycle floats to 0xFF = RST 7. Real Altair.

  [board.unit.b]
  connect = "null"         # NOT an error: an unconnected 6850 sits there with TDRE
                           #   set forever and talks to nobody, exactly as the board
                           #   does with nothing in the second socket.

# The OTHER serial board -- MITS's first, and the one whose status bits are
# INVERTED (bit CLEAR = ready). One port, so unlike the 2SIO every jumper is a
# BOARD property: that is what they are on the PCB. See docs/boards/mits-88sio.md.
[[board]]
type      = "sio"
id        = "sio1"
port      = 0              # HEX, and MUST BE EVEN. Control at 00, data at 01.
rev       = "1"            # 1 = the errata mod done at the factory. THE DEFAULT.
                           #   On a rev 0 the UART's own flags ALSO appear at
                           #   status bits 5 (DAV) and 1 (TBMT); rev 1 drops them.
baud      = 9600           # DECIMAL. A jumper: software cannot change it.
data_bits = 8              # the NDB1/NDB2 pads. Soldered, not programmable --
stop_bits = 1              #   the NSB pad                 there is no control
parity    = "none"         #   the NPB/POE pads            register on this board.
connect   = "null"         # NOT "console": sio0:a has it, and a file that cables two
                           #   units to the one keyboard is refused.

  # TWO straps, not one. The manual is explicit that the input device and the
  # output device may be jumpered to DIFFERENT VI priorities; the card's "BH"
  # (both) pad is just one wire instead of two for the case where they agree.
in_int    = "int"          # the IN pad  (receiver):    none | int | vi0..vi7
out_int   = "none"         # the OUT pad (transmitter): none | int | vi0..vi7
                           #   Software must ALSO enable the interrupt, by writing
                           #   D0 (in) / D1 (out) to the control channel. The strap
                           #   is the wire; the enable is the flip-flop.

[[board]]
type = "memory"
id   = "mem0"
fill = "random"            # real static RAM does not come up zeroed

  [[board.region]]         # A board carries one or more POPULATED regions.
  type = "ram"             #   ram = writes are stored.  rom = writes are not decoded.
  at   = 0000
  size = "48K"             # ALTMON puts its stack at C000 and pushes DOWN

  [[board.region]]
  type  = "rom"
  at    = F800
  mount = "builtin:altmon" # compiled in: nothing to download, same on every OS
```

**Keep `[machine]` keys above the first `[[board]]`.** This is TOML scoping, not a rule of ours:
once a `[[board]]` (or any `[table]`) block opens, every bare key that follows belongs to *it*. A
`startup = [...]` written **after** a board block is read as a property of that board, and the file
does not load: `fp0 has no property 'startup'`. Put `name` and `startup` directly under `[machine]`,
before the first board, as above.

### The transform chain belongs to a screen, and never to a line

`UPPER`, `STRIP7OUT`, `CRLF`, `BSDEL` and the rest belong to `[console]` — **not** to a board and **not** to a unit. `[terminal]` has the same transforms for the window that `connect = "terminal"` opens, because a person reads text there too. Every other endpoint (socket, serial port, tape, file) is **8-bit clean, always**, because the next thing down that line may be XMODEM and a filter would corrupt it silently (DESIGN.md §7.2).

```toml
[console]
upper     = true         # fold keyboard input to uppercase -- MITS BASIC wants caps
strip7in  = true
strip7out = true         # the Teletype ignores bit 8; MITS BASIC sets it as a terminator
bsdel     = "bs"         # off | bs (fold DEL->BS) | del. A perennial CP/M annoyance.
crlf      = false        # usually WRONG to turn on: period software sends its own LF
echo      = false        # local echo, for half-duplex hardware
bell      = true
```

What a **board** gets instead is **line coding** — and only where it is really a jumper:

```toml
[[board]]
type      = "sio"        # the 88-SIO's word format IS a set of solder pads
id        = "sio0"
data_bits = 8            # NDB1/NDB2. A FRAME, not a mask -- see docs/boards/mits-88sio.md
stop_bits = 2            # NSB
parity    = "none"       # NPB/POE
```

On a real serial port those are programmed into the real port. On the **88-2SIO** there is no such property at all: the 6850's word format is a register the *guest* writes.

At the monitor that is `SET CONSOLE UPPER=ON`, and `SHOW CONSOLE` prints it. **It is not `SET sio0:a UPPER=ON`** — a board's line has to stay 8-bit clean, or a filter on it corrupts XMODEM, silently. For the terminal window it is `SET TERMINAL UPPER=ON`.

`[console]` also holds the settings of the monitor itself: the STOP key, the number base (`base`), the command history and the session log (`log`).

```toml
[console]
stop = 05                  # HEX. The STOP key (^E): it takes a RUN back to the monitor.
                           #   The guest NEVER SEES this byte, so it cannot disable it.
                           #   `attn` is the old spelling, and still accepted.
history = 100              # command lines kept in .altairsim_history (per launch dir).
                           #   Default 50; 0 turns the file off.
```

`rows`, `cols`, `pace`, `ansi` and `tabs` are specified in DESIGN.md §7.2 but **not built yet**.

**`[console]`, `[display]` and `[terminal]` are not boards**, because they describe the host: your screen, your keyboard and the windows that altairsim opens. The guest cannot see them, and a machine with two video boards still has one operator.

### A second 2SIO — same type, own config, different base port

```toml
[[board]]
type = "2sio"
id   = "sio1"
port = 14
```

## Example — a CP/M machine

The two disk images must be in a `disks` folder beside the file, or the file does not load.

```toml
[machine]
name     = "cpm-dev"

startup = [                # monitor commands, run in order once the boards exist.
  "RUN FF00",              #   start the DBL boot PROM. There is no BOOT command
]                          #   (DESIGN.md §10.0) — this is the operator's keystroke,
                           #   written down. Anything you can type, a config can do.

# The CPU is a board, and THE CRYSTAL IS ON IT -- which is why clock_hz is this
# board's property and not the machine's.
[[board]]
type     = "8080"
id       = "cpu0"
clock_hz = 2_000_000
idle     = true          # ...and so is the OTHER sleeping policy, and it is the DEFAULT.
                         # A guest at a prompt does nothing but poll an empty keyboard,
                         # and running that flat out cost a whole host core. Now it costs
                         # about 3%. The guest cannot tell -- no board behaves differently
                         # and emulated time is untouched; only the HOST sleeps. It
                         # takes that sleep only flat out (clock_hz = 0). With a crystal,
                         # as here, it already sleeps to keep time. Flat out,
                         # `idle = false` gets the spin back.

# ...and so is the front panel, which is where the SENSE switches live. DBL reads
# them at FF22 (`IN 0FFH`, bit 4) to pick the 2SIO's stop bits, so this is not
# decoration -- see docs/boards/mits-frontpanel.md.
[[board]]
type  = "fp"
id    = "fp0"
sense = 0x00               # SA8..SA15. Bit 4 is switch A12: up = 1 stop bit.

# One board, two regions: 64K of RAM, and the DBL boot PROM over the top page of it.
# The built-in `default` puts DBL on its own board, `prom0`, so that a write to FF00-FFFF
# reaches the RAM under it. Here that write is lost. DESIGN.md §4.2 has the rule.
[[board]]
type    = "memory"
id      = "mem0"
phantom = "all"            # What I ASSERT over my rom regions: none | read | all.
                           #   "all" (default) -> PHANTOM* (pin 67) on reads AND writes:
                           #   the ram region beneath switches off, so reads come from
                           #   ROM and writes vanish. DBL doesn't care either way — it
                           #   copies itself to RAM at 2C00 and runs there, and never
                           #   writes to FFxx at all. ("read" is an UNSOURCED strap; see
                           #   docs/boards/s100-memory.md.) The bus picks no winner — §4.2.

  [[board.region]]
  type = "ram"
  at   = 0x0000
  size = "64K"

  [[board.region]]
  type  = "rom"            # A rom region DOES NOT DECODE WRITES. It does not reject
  at    = 0xFF00           #   them — it never answers. Size comes from the image
  mount = "builtin:dbl"    #   (256 bytes -> FF00-FFFF), rounded up to a 100H page.
                           #   DBL 4.1 boot PROM, compiled in — nothing to download,
                           #   same on every OS. `SHOW ROMS` lists the built-ins and
                           #   docs/roms.md records their provenance. A bare path
                           #   ("roms/mine.bin") overrides it.
                           #   To change contents at runtime: LOAD x.hex ROM (§10.2).
                           #   The operator has a PROM burner; the guest does not.

[[board]]
type = "2sio"
id   = "sio2a"
port = 0x10
  [board.unit.a]
  connect = "console"

[[board]]
type   = "dcdd"
id     = "fdc"
port   = 0x08              # occupies 0x08-0x0A
drives = 4

  [[board.drive]]
  unit     = 0
  mount    = "disks/CPM22-8MB-56K.DSK"
  media    = "fdc8mb"      # dcdd: 8in | fdc8mb.  mds: minidisk.  Else probed by the BOARD
                           # from the file size. The choices are the BOARD's -- `minidisk` on a
                           # dcdd is an error, because it is a different controller.
  readonly = false

  [[board.drive]]
  unit  = 1
  mount = "disks/scratch.dsk"

# GUEST <-> HOST FILE TRANSFER, and it is OUR OWN BOARD -- MITS never made it.
# It is in the DEFAULT machine, so you usually inherit it rather than write this.
#
# NOT PORT 0xFE, which an earlier draft of this file said and which is wrong twice
# over: 0xFE is the 88-VI/RTC's real control register, and it is where AltairZ80 put
# its pseudo-device. 0x30 is wrong too -- that is the WD179X floppy controller. B0.
[[board]]
type    = "hostbridge"
id      = "hb0"
port    = B0               # 2 ports, B0-B1
hostdir = "./hostfiles"    # THE SANDBOX ROOT. Guest names cannot escape it: no `..`
                           # component, no absolute path, no drive letter, no symlink
                           # that resolves out. Subdirectories inside it are fine, and
                           # both `/` and `\` work on every host.
                           #
                           # EMPTY (the default) MEANS THE DIRECTORY YOU RAN altairsim
                           # FROM -- which is what makes `R FOO.ASM` work on the file
                           # you are looking at with nothing configured. (A relative
                           # hostdir you write still follows the path rule above.)
readonly = false           # ON makes it a one-way street: out of the host only.
```

Then, at the CP/M prompt (`hostbridge/cpm/*.ASM`, assembled in the machine with
`ASM`/`LOAD`):

```
HDIR              what is on the host
R  FOO.ASM        host -> CP/M          R *.ASM      R SRC/FOO.ASM
W  FOO.ASM        CP/M -> host          W *.HEX      W FOO.DAT T
```

`T` copies text and stops at the first `^Z`. `B` copies every byte. With no switch, `R` and `W` choose
by the extension of the CP/M name (`docs/boards/hostbridge.md`).

## The reference moved — and this file did not

**The normative TOML reference now lives in the User Manual** (`docs/manual/configuring.md`),
which is the document that ships to users and is therefore the document that has to be
complete. Every `[machine]` key, all four `[[board]]` forms, the region and drive tables, the
number rule, `[console]` — they are specified there, once.

They used to be specified *here as well*, and that was the bug. Two normative descriptions of
one format is precisely the "second schema" this project refuses everywhere else in the code,
committed in the docs instead — and the copy here had already drifted (it claimed a machine
could have "config-time properties" that are "rejected on a running machine", a rule that was
deleted in July 2026 and never existed in the code by the time anybody read the sentence).

**What stays here is the part that is not a specification: the arguments.** The worked examples
above, and the reasoning in them — why `clock_hz` is the CPU board's property and not the
machine's, why the SENSE switches are the front panel's, why the transform chain belongs to a
screen and never to a line, why a second 2SIO needs nothing but a different base port. That is
what a design document is for, and none of it belongs in a user manual.

If you are looking for **what a key does**, read the manual. If you are looking for **why the
format is shaped like this**, you are in the right place.

## And the per-board keys are not written down anywhere by hand

A board's `properties()` **are** its TOML keys. There is no separate schema, and there is no
hand-maintained table of them — `docs/manual/ref/boards.md` is *printed from the binary* by
`tools/gen-reference.cpp`, and a test fails if it is stale.

That is not a convenience. The first table of the memory board's defaults that anybody typed out
by hand, reading the source carefully, got three of eight rows wrong.
