# Boards

An Altair is a **backplane**, and everything in it is a board. The memory, the serial ports, the
disk controller, the front panel and the processor are all boards. Without the boards, only the
bus is left.

`altairsim` works in the same way. For this reason, the crystal is a property of the processor
*board*, and the sense switches are a property of the *front panel*. You can remove a board, add
a different one, and see what the software does.

This chapter starts with the commands that add, remove and show boards. After that, it tells you
what each board **is**: what the real hardware was, what it is for, and what can go wrong. **It
does not list the properties of each board.** The board reference at the back of this manual
lists every property of every board, from the program's own tables.

## Add, remove and look at boards

You can do everything by hand that a machine file does to a board.

| Command | |
|---|---|
| `BOARDS` | what is in the backplane |
| `SHOW BOARDS` | the board types that you can add, one line each |
| `SHOW BOARD <type>` | the description and settings of one type (add `UNITS` for only the units) |
| `BOARDS ADD <type> <id> [<key>=<value> ...]` | add a board, and set its settings |
| `BOARDS REMOVE <id>` | remove a board |
| `SHOW <id>` | the settings of one board in the machine, with the values that it accepts |
| `SET <id> <key>=<value>` | change one setting |

```
altairsim> BOARDS ADD virtc vi0
altairsim> SET vi0 rtc_source=line
altairsim> SHOW vi0
```

`BOARDS ADD` adds a board only when every setting is correct. A bad key, a bad value or a word
with no `=` is an error. The monitor shows the error and adds no board:

```
altairsim> BOARDS ADD 2sio sx bogus=1
sx has no property 'bogus'. Valid properties: port
sx: not added
```

**The keys at the prompt are the keys in a machine file.** `SET cpu0 clock_hz=2000000` at the
prompt and `clock_hz = 2000000` in a machine file set the same property.

When you have the machine that you want, type:

```
altairsim> CONFIG SAVE mine.toml
```

This writes the machine to a file, and the file loads back as the same machine.

### Look at a board type before you add it

`SHOW BOARD <type>` reads the *catalog*. It makes one board of that type, describes it, lists
its settings, and removes it again. Nothing is added to the backplane. For a disk controller,
the last lines name its units:

```
altairsim> SHOW BOARD dcdd
  dcdd  MITS 88-DCDD: 8" hard-sector floppy, up to 16 drives...
  ...
  This board has units: drive
  SHOW BOARD dcdd UNITS for their properties.
```

Under the legal values of each setting, `SHOW BOARD` gives a `default:` line. It is the value
that the setting has when a machine file does not set it. A setting that only shows live state
has no default, and has no line:

```
altairsim> SHOW BOARD 2sio
  2sio  MITS 88-2SIO: two 6850 ACIAs, units 'a' and 'b'. Four ports at
        BASE+0..3

  PROPERTY  HELP
  --------  ------------------------------------------------------------------
  port      Base address. The board decodes four ports: BASE+0 .. BASE+3
            values: 0x0 .. 0xFC
            default: 0x10

  This board has units: a, b
  SHOW BOARD 2sio UNITS for their properties.
```

Add `UNITS` to see only the units. Each unit has a heading with its **kind**, and after the
kind, the **command that fills it**:

```
altairsim> SHOW BOARD sol units

  Unit 'serial'  (serial, CONNECT)

  PROPERTY   HELP
  ---------  -----------------------------------------------------------------
  connect    The endpoint on the other end of this line (CONNECT sets this)
  ...

  Unit 'tape1'  (tape, MOUNT)
  mode       Which way the bytes go: play loads from the file, record saves to it
  ...
```

- A **serial** unit is an endpoint, so you `CONNECT` it, to `console`, a socket or a real port.
- A **disk**, **rom** or **tape** unit holds an image, so you `MOUNT` a file in it.
- A **cpu** unit is fixed on the board. It takes neither command, and the heading shows only its
  kind.

The heading tells you which command a unit takes, before you add the board.

When a *machine file* fills a unit, `UNITS` shows the TOML table and its keys instead. For a
disk controller, this is `[[board.drive]]` with its `mount`, `readonly` and `media` keys. You
can find the file form as easily as the prompt form.

## Contention

When two boards decode the same port, that is **contention**, and it happened on real backplanes
too. Both boards answer and both drive the data bus, so the processor reads the wrong value.

The simulator does not stop you from doing this. **It tells you about it.** For example, add an
`mds` to a machine that already has a `dcdd`:

```
altairsim> BOARDS ADD mds mds0
mds0: mds added
altairsim> SHOW BUS CONTENTION
  port 08 IN  driven by dsk0 mds0
  port 08 OUT driven by dsk0 mds0
  port 09 IN  driven by dsk0 mds0
  port 09 OUT driven by dsk0 mds0
  port 0A IN  driven by dsk0 mds0
  port 0A OUT driven by dsk0 mds0
```

The output names each port, the direction and both boards. If one board answers only `IN` and the
other answers only `OUT`, the two boards can share a port, and the command does not list it.

You can build a machine that does not work, on purpose, because a wrong setup is part of
developing hardware. The program shows you what is wrong.

## The boards

The boards are in groups, in the same order as the sections below.

**The whole machine**

| Type | What it is |
|---|---|
| `fp` | the front panel |
| `turnkey` | MITS 8800b Turnkey Module: the Altair with no front panel, on one board |

**Memory**

| Type | What it is |
|---|---|
| `memory` | RAM and ROM, as a list of regions |
| `bankmem` | bank-switched RAM: Vector Graphic, Cromemco 64KZ, North Star HRAM, ExpandoRAM II and III |
| `v2z80rom` | the onboard MASTER monitor ROM of the S100Computers V2 Z80 processor board. A paged EEPROM, not a processor |

**Processors**

| Type | What it is |
|---|---|
| `8080` | the MITS 88-CPU |
| `8085` | an 8085 processor board. It runs all 8080 code, and adds RIM, SIM and the TRAP and RST interrupts |
| `z80` | a Z80 processor board. The same bus, with a different instruction set |
| `vgzcb` | Vector Graphic ZCB: a Z80 single board computer with PROM, RAM, a serial port and a parallel port |
| `polycpu` | PolyMorphic Systems processor board: an 8080 with ROM, RAM, a serial port, a line clock and its own vectored interrupts |

**Serial ports and consoles**

| Type | What it is |
|---|---|
| `2sio` | MITS 88-2SIO: two serial ports. The usual console |
| `sio` | MITS 88-SIO: one serial port. The first MITS serial board |
| `sbc` | SD Systems SBC-100/200: the serial console, timer and parallel port of a Z80 single-board computer |
| `gsio` | a generic serial board with two channels, set up with straps |
| `io4` | SSM IO-4: two serial ports and four parallel ports |
| `interfacer1` | CompuPro Interfacer 1: two serial ports with a control port and interrupts |
| `propio` | S100Computers Console I/O: a serial console built on a Propeller chip |
| `pmmi` | PMMI MM-103: a Bell 103 telephone modem on one board |
| `vgbs` | Vector Graphic Bit Streamer: one 8251 serial port and two parallel ports |
| `vgbsii` | Vector Graphic Bitstreamer II: three 8251 serial channels, a 55 Hz clock and the interrupt mask |

**Cassette**

| Type | What it is |
|---|---|
| `acr` | MITS 88-ACR: the cassette interface |
| `uio` | MITS 88-UIO: a serial port and a cassette interface on one board |

**Printers**

| Type | What it is |
|---|---|
| `c700` | MITS 88-C700: the line-printer controller. Capture to a file |
| `lpc` | MITS 88-LPC: the other line-printer controller, with a line buffer |

**Parallel and analog I/O**

| Type | What it is |
|---|---|
| `pio` | MITS 88-PIO: an 8-bit parallel port, in and out |
| `4pio` | MITS 88-4PIO: up to four programmable parallel ports |
| `d7a` | Cromemco D+7A: analog and parallel I/O. Reads joysticks and plays their speakers |
| `music6` | Newtech Model 6 Music Board: a 6-bit D/A converter and a speaker |
| `ss100` | PAiA SS-100: a Votrax SC-01-A speech synthesizer. Says phonemes, with an interrupt for each |

**Floppy and disk controllers**

| Type | What it is |
|---|---|
| `dcdd` | MITS 88-DCDD: the 8″ floppy controller |
| `mds` | MITS 88-MDS: the 5¼″ minidisk controller |
| `fdcplus` | FarmTek FDC+: the 1.5 MB floppy, or the serial drive, where the disk images are on a drive server on a serial line |
| `hdsk` | MITS 88-HDSK: the Datakeeper hard-disk controller |
| `versafloppy` | SD Systems VersaFloppy I/II: a soft-sector floppy controller. Boots SDOS |
| `tarbell` | Tarbell #1011: a single-density floppy controller with its own boot PROM. Boots CP/M by itself |
| `tarbelldd` | Tarbell #2022: the double-density version, for mixed-density disks |
| `icom` | iCOM FD3712/FD3812: an 8″ floppy controller with its own boot PROM. Boots CP/M and FDOS |
| `disk1` | CompuPro Disk 1: an 8″ floppy controller with DMA, its own boot EPROM and a bit-banged serial line. Boots CompuPro CP/M 2.2N |
| `disk1a` | CompuPro Disk 1A: an 8″ floppy controller with DMA and its own boot EPROM. Boots CompuPro CP/M |
| `mdriveh` | CompuPro M-Drive/H: a 512K RAM disk on two I/O ports. CompuPro CP/M 2.2N uses it as drive `M:` |
| `mdsa` | North Star MDS-A: a single-density 5¼″ floppy controller in memory, with its own boot PROM. Boots CP/M and North Star DOS |
| `mdsad` | North Star MDS-A-D: the double-density version, for one-sided and two-sided disks |
| `16fdc` | Cromemco 16FDC: a floppy controller with a console UART and the RDOS 2.52 boot PROM. Boots CDOS |
| `64fdc` | Cromemco 64FDC: a floppy controller with a console UART and the RDOS 3.12 boot PROM. Boots CDOS |
| `jadedd` | Jade Double D: a double-density floppy controller with its own Z80. The host loads the program that the Z80 runs |
| `dualsd` | S100Computers Dual SD: two microSD cards as CP/M drives. Boots CP/M 3 |
| `dualide` | S100Computers IDE-AB: two CompactFlash cards as CP/M drives. Boots CP/M 3 |
| `vgdmdc` | Vector Graphic Dual-Mode: four 5.25-inch 16-hard-sector floppy drives |
| `vgmdc` | Vector Graphic Micropolis: four 5.25-inch 16-hard-sector floppy drives in memory, with its own boot PROM. Boots Vector CP/M |
| `polysd` | PolyMorphic Systems single density: three 5¼″ floppy drives with 10 hard sectors. Boots System 88 Exec |
| `polydd` | PolyMorphic Systems 5¼″ double density: three two-sided drives with 10 hard sectors. Boots System 88 Exec with the version 8.1 ROMs |

**Video and display**

| Type | What it is |
|---|---|
| `vdm1` | Processor Technology VDM-1: memory-mapped video. Needs a display |
| `dazzler` | Cromemco Dazzler: color graphics. Needs a display |
| `dazzler2` | Cromemco Dazzler II: the Dazzler with its picture in RAM on the board. Needs a display |
| `vdb8024` | SD Systems VDB-8024: an 80×24 video terminal on one board. Needs a display |
| `vgfwii` | Vector Graphic Flashwriter II: memory-mapped 80×24 video with the keyboard port. Needs a display |
| `polyvti` | PolyMorphic Video Terminal Interface: memory-mapped 64×16 video with block graphics and the keyboard port. Needs a display |
| `edacvs` | EDA Color Video & Sound Generator: a TMS9918A video chip with its own RAM, and an AY-3-8910 sound chip. Can read two MSX joysticks. Needs a display |
| `cadzilla` | CADzilla: an HD63484 ACRTC graphics board with a Bt453 color table. Needs a display |
| `sol` | Processor Technology Sol-PC: the onboard I/O of the Sol-20, on one board |

**Interrupts and the clock**

| Type | What it is |
|---|---|
| `virtc` | MITS 88-VI/RTC: vectored interrupts and a clock |
| `ss1` | CompuPro System Support 1: a real-time clock, a serial channel, an interval timer, two interrupt controllers and a math socket |
| `rtc100` | SciTronics RTC-100: a battery-backed real-time clock, with an optional interrupt each second |

**Arithmetic**

| Type | What it is |
|---|---|
| `fpb` | North Star FPB-A: decimal floating point arithmetic for North Star BASIC |

**Host integration**

| Type | What it is |
|---|---|
| `hostbridge` | file transfer to your computer. **Our own board, not a period board** |
| `fujinet` | FujiNet S-100 board: disk images, a modem and a printer from the FujiNet program `fujinet-pc`. A new design, not a period board |

**PROM programmers**

| Type | What it is |
|---|---|
| `pb1` | SSM PB1: program a 2708 or 2716 EPROM, and save it as a hex file |

## The whole machine

The front panel, and the turnkey board that replaces it.

### `fp`: the front panel

The front panel is **a board**, because it was one on a real Altair. It plugged into the bus
like the other boards. On a real Altair, the panel was how you toggled a bootstrap into memory.
Here, the monitor's `DEPOSIT` does that, and the board gives the machine its sense switches.

#### The SENSE switches, at port `FF`

The sense switches are the eight switches on the left of the address switches, `SA8` to `SA15`.
**`IN FFH` reads them.** They are **read-only**. An `OUT FF` does nothing on this board.

`SA15` is the **top** bit of the byte, and `SA8` is the bottom bit. The bits are in the same
order, left to right, as the switches on the panel:

```
switch   SA15  SA14  SA13  SA12  SA11  SA10   SA9   SA8
bit         7     6     5     4     3     2     1     0
value    0x80  0x40  0x20  0x10  0x08  0x04  0x02  0x01
```

This makes a period boot procedure easy to follow. "Raise A15 and A11" is `0x80` plus `0x08`, or
`%10001000` when you write it to look like the panel.

**The switches are important.** Period bootstraps read the sense switches to decide **what to
boot from**: which device, at which port, and at which speed. For this reason, every tape
machine in this package sets them:

```
sense = 0x80        # basic4k: load from the cassette
sense = %10000000   #          the same eight switches, drawn
sense = 0x8E        # ps2:     the 2SIO, and interrupts off
sense = %10001110   #          again, one digit per switch
```

`%` is not special to this board. It works for any number, at the prompt and in a machine file.
Do not write `0b` here: the switches are a hex setting, and in a hex number `B` is a digit.
*The Monitor* gives the full list of prefixes. Binary is easier to read for eight switches.
However you write the value, `SHOW fp0` shows it in hex.

If you set the switches wrong, the loader reads a device that is not there, and it gives no
error.

`sense` is a **board property**, because the switches are on the panel. There is no `sense` for
the machine, and the program gives an error if you try to set one.

### `turnkey`: the MITS 8800bt, on one board

The 8800b "turnkey" system had **no front panel**. One board, the Systems Turnkey Module, did
the work of the panel and more. It had the boot PROM, the serial port for the terminal, the
sense switches, and a circuit that booted the machine when you turned it on. This board is that
board, so a `turnkey` machine has **no `fp` and no separate `2sio`**. All three are on this
board. `altairsim turnkey` is the plain machine. Give it a disk and one of the two boot loaders
below (`start = "FF00"` for the floppy disk, `FC00` for the hard disk), and CP/M starts when the
machine turns on.

#### It boots itself

There is no front panel to toggle in a bootstrap, so the board has an **Auto-Start** circuit.
`RUN 0000` starts the processor at address 0, and the board puts a `JMP` on the bus, so that the
boot PROM runs first. This is what the START switch on the panel did. The `start` property is
the START ADDR switches: `FF00` runs the floppy loader, and `FC00` runs the hard-disk loader.
With `startup = ["RUN 0000"]` in the machine file, this happens when the program starts.

#### The boot PROM gets out of the way

The PROM is at `FC00`–`FFFF`. **A read there gets the PROM, not the RAM under it,** until the
first `IN` from port `FE` or `FF`. The PROM then switches itself off, and the machine has the
**full 64 KB** of RAM.
The PROM does not use the top of memory all the time. It is a boot device that gets out of the
way. The same `IN FF` that reads the sense switches switches it off. Period software, such as
Altair BASIC and the CP/M loaders, gets the full 64K in this way without knowing about it.

#### The console and the sense switches

The serial console is the `tty` unit, at port `10h`. It works like channel A of a `2sio`, so the
same software drives it. The sense switches are at port `FF`, as on the front panel. This board
uses `FF`, so **do not put an `fp` in a `turnkey` machine**. Both boards would answer the port.

The PROM sockets are a list, like the regions of a memory board:

```
[[board.socket]]
at    = 0xFC00      # socket L1: the hard-disk loader
mount = "builtin:hdbl"
```

## Memory

RAM, ROM, and the boards that switch banks of RAM.

### `memory`: RAM and ROM

A memory board is **a list of regions**. A real S-100 memory board was the same. It had banks of
chips, and each bank decoded the addresses that its jumpers set. A board with 56K of RAM at the
bottom and a 256-byte boot PROM at `FF00` was an ordinary board.

The `default` machine has two memory boards. `mem0` holds 64K of RAM, and `prom0` holds the
DBL boot PROM at `FF00`. A different boot PROM goes on `prom0`, in place of DBL.

#### `PHANTOM*`: how a boot PROM gets out of the way

The bus has a line called `PHANTOM*`. **A board pulls this line to switch another board off.**
When the processor reads the PROM at `FF00`, the PROM asserts `PHANTOM*`. The RAM board under it
stops answering, if its jumper tells it to obey `PHANTOM*`. Two boards decode `FF00`, and only
one answers.

In `default`, `mem0` obeys `PHANTOM*` for reads only (`honors_phantom = "read"`). A read at
`FF00`–`FFFF` gets DBL. A write there goes into the RAM under the PROM. DBL does not switch
itself off, so a read of that page always gets the PROM.

Some boot PROMs switch themselves off after the loader runs. The RAM under the PROM can then
be used again. The PROM on a `turnkey` board does this.

Whether a board obeys `PHANTOM*`, and whether it asserts it, are **jumpers** on the board. You
set them. If you set them wrong, the machine does not boot, and it does not tell you why. The
bus view in the monitor shows you both boards on the same page.

A plain `memory` board has no bank switching. Bank switching is a different board, `bankmem`.

### `bankmem`: bank-switched RAM

When 64K was not enough, S-100 makers put several planes of RAM at the same addresses. A
write-only **select port** chose which plane the processor saw. Each maker did this in a
different way, so `bankmem` is **one board with five decoders**. Its `card` property selects the
decoder:

| `card` | Real board | Select port | What a write does |
|---|---|---|---|
| `vector` | Vector Graphic 64K | `40` | **one bit for each bank**: `01`→bank 0, `02`→1, `04`→2 … `80`→7 |
| `cromemco64kz` | Cromemco 64KZ / 64KZ-II | `40` | **8-bit mask**: bit *N* turns bank *N* on. **Several banks can be on** (`28`→banks 3 and 5) |
| `northstar` | North Star HRAM | `C0` | bit 0 = on or off, bits 1–7 = which bank. Banks change **one at a time** |
| `expandoram2` | SD Systems ExpandoRAM II | `FF` | the low four bits are a **page number** (see the note below) |
| `expandoram3` | SD Systems ExpandoRAM III | `FF` | the low four bits are a **page number** (see *The ExpandoRAM III* below) |

`banks` sets the number of planes on the board: up to 8 for `vector` and `cromemco64kz`, 6 for
`northstar`, and 10 for `expandoram2` (11 with a partition). On `expandoram3`, `ram` sets the size instead. `fill` and `seed` work as they do on `memory`. The guest
writes the select port. At the monitor, you can write it yourself with `OUT`, and `SHOW` lists
every plane and which plane is on.

On `vector`, a select of a bank that the board does not carry takes the live bank off the bus, and
nothing answers until a bank that exists is selected. The `window_lo` and `window_hi` properties set
the addresses of each plane on `vector`. The default is `0000` to `FFFF`. The real board ships with
its last address at `DFFF`, which leaves room for a ROM and a video board.

The package has no operating system that uses banks. The quickest way to see the board work is
from the monitor. Save this machine file as `bankmem.toml`. It starts from the `z80` machine and
puts a `bankmem` board in place of its memory board:

```toml
[machine]
name = "bankmem"
base = "z80"

[[board]]
type  = "bankmem"
id    = "mem0"
card  = "vector"
banks = 8
```

Start it with `altairsim bankmem.toml`, and write the select port:

```
altairsim> OUT 40 01
port 40 <- 01
altairsim> DEPOSIT 1000 A0
altairsim> OUT 40 08
port 40 <- 08
altairsim> DEPOSIT 1000 B3
altairsim> OUT 40 01
port 40 <- 01
altairsim> DUMP 1000-1000
1000  A0                                                .
altairsim> OUT 40 08
port 40 <- 08
altairsim> DUMP 1000-1000
1000  B3                                                .
```

`OUT 40 08` selects bank 3, because bit 3 is on. It does not select bank 8. The two `DUMP`
commands read different bytes at the same address, because the plane changed.

> **The `expandoram2` pages.** The board uses only the low four bits of the byte, so `OUT FF 13`
> selects page 3. A PROM on the board makes each page from 16K banks on several boards.
> `bankmem` shows the guest the same pages, but it does not model each board. The two stock
> PROMs set a partition:
>
> - `partition = "ex48"` gives 48K pages at `0000`–`BFFF` and 16K of common RAM at `C000`.
>   Page `A` is only 16K, at `8000`–`BFFF`.
> - `partition = "ex32"` gives 32K pages at `0000`–`7FFF` and 32K of common RAM at `8000`.
>
> `ram` sets the RAM, and the program calculates the number of pages from it. With a partition,
> `ram` counts 64K boards of 16K chips, because the PROM maps are for those boards. For example,
> `ram = 256` with `ex48` is four boards, with pages 0–4. `ram = 512` with `ex48` is eight
> boards, with pages 0–9 and `A`. When the guest selects a page that has no RAM, nothing answers
> in the addresses of the page, and the common RAM continues to answer.
>
> With `partition = "none"` (the default), each page is a whole 64K plane. `ram = 256` is one
> board of 64K chips, with four pages. The ExpandoRAM II manual gives no page map for that
> board, so this setting is an approximation.
> The `vector`, `cromemco64kz`, `northstar` and `expandoram3` cards are exact.

#### The ExpandoRAM III

`card = "expandoram3"` models the PROM map of the SD Systems ExpandoRAM III. The board uses only
the low four bits of the byte that the guest writes to port `FF`. For example, `OUT FF 12`
selects page 2. Each board holds 256K of RAM in 16K cells. For each page, the PROM on the board
connects one cell to each 16K of the address space. These settings are the switches on the board:

| Setting | Values | What it does |
|---|---|---|
| `ram` | `256`, `512` | `256` is one board, with pages 0–4. `512` is two boards, with pages 0–9. |
| `config` | `cpm`, `oasis` | Switch 5 of S3. `cpm` (the default) puts 48K pages at `0000`–`BFFF` and 16K of common RAM at `C000`. `oasis` puts the common RAM at `0000` and the pages at `4000`–`FFFF`. |
| `bank_enable` | `00`–`FF` | Switches 1–4 of S3 on each board. Bit *board* × 4 + *bank* is on when that bank is on. The default `FF` turns every bank on. A bank that is off answers nothing. |

The common RAM answers for every page. A page that has no cells on the boards has no RAM. Page 7
on one board and pages `A`–`F` are examples. When the guest selects such a page, nothing answers
in the addresses of the page, and the common RAM continues to answer. `partition` is refused on this
card, because the PROM sets the map.

A banked CP/M BIOS for the ExpandoRAM II with `partition = "ex48"` also runs on the ExpandoRAM
III with `config = "cpm"`. Both boards write the page number to port `FF`, and both put 48K pages
under 16K of common RAM at `C000`.

The ExpandoRAM III manual prints some cells of its page map incorrectly. `bankmem` corrects them.
The corrections change what the guest sees only when a bank is off. Start the machine with
`altairsim bankmem.toml --set "mem0 card=expandoram3"`:

```
set> SET mem0 card=expandoram3
mem0: card=expandoram3
altairsim> OUT FF 01
port FF <- 01
altairsim> DEPOSIT 1000 A1
altairsim> DEPOSIT C000 CC
altairsim> OUT FF 12
port FF <- 12
altairsim> DEPOSIT 1000 A2
altairsim> OUT FF 01
port FF <- 01
altairsim> DUMP 1000-1000
1000  A1                                                .
altairsim> DUMP C000-C000
C000  CC                                                .
altairsim> OUT FF 02
port FF <- 02
altairsim> DUMP 1000-1000
1000  A2                                                .
altairsim> DUMP C000-C000
C000  CC                                                .
altairsim> OUT FF 07
port FF <- 07
bank: page 7 has no RAM on expandoram3 (mem0, pages 0-4). Nothing answers 0000-BFFF; common still does.
```

`OUT FF 12` selects page 2, because the board ignores the high four bits. Address `1000` holds
`A1` on page 1 and `A2` on page 2. Address `C000` is common RAM, so it holds `CC` on every page.

### `v2z80rom`: the S100Computers V2 Z80 processor board's onboard monitor ROM

**This board is not a processor.** It is the **monitor ROM** on a real S100Computers V2 Z80
processor board. That ROM is an **8K EEPROM** that holds John Monahan's MASTER V6.6 ROM monitor.
A machine that uses this board also needs a `z80` board (below) for the processor. The real
board has the Z80 and its own firmware on one board, and here they are two boards.

The EEPROM has **two 4K pages**, and both pages use the addresses `F000`–`FFFF`. A write to port
`D3` selects the page. The same write can also switch the EEPROM off, so that the RAM under it
can be used. CP/M does this after it boots, to get a flat 64K of RAM. While the EEPROM is on, a
read in its window gets the EEPROM, not the RAM.

There is no `BOOT` command. **The monitor boots the machine.** `startup = ["RUN F000"]` starts
the monitor. At its `->` prompt, the **`I` command** boots CP/M 3 from a Dual SD card (below).
The machine file in the `dualsd` section uses this board.

## The processor boards

The S-100 processor boards are `8080`, `8085`, `z80`, `vgzcb` and `polycpu`. This section applies to
all of them. The sections after it describe each one.

**The processor is a board like the other boards.** It plugs into the backplane, and you can
remove it. With `-n`, you can build a machine with no processor. The `8080`, `8085` and `z80` boards
decode no ports and no addresses. They run the program, and they drive the bus to do that. You can put a
`z80` where an `8080` was, and the bus, the other boards and the debugger all work the same.

Every processor board has the same three properties:

- **`clock_hz`**, the crystal
- **`idle`**, which lets the processor rest at a prompt
- **`achieved_hz`**, a read-only value: the speed that the processor reached

### The crystal is on the board: `clock_hz`

The crystal is on the processor board, so `clock_hz` is a property of the board, not of the
machine. **`clock_hz = 0` is the default, and it means "run as fast as possible".** On a modern
computer, that is more than a hundred times as fast as a real Altair.

To run at the speed of a real 2 MHz Altair, type:

```
SET cpu0 clock_hz=2000000
```

To use that speed for one run of a machine file, and leave the file as it is, give the setting
on the command line: `altairsim mine.toml --set "cpu0 clock_hz=2000000"`. The machines chapter
describes `--set`.

**The guest sees the same result at either speed.** Each instruction takes the same number of
T-states. The crystal changes how the machine feels to you, not what it does. A cassette has its
own speed setting, `rate`, which the tapes chapter describes.

There is one exception, at the edge of the machine. A guest counts instructions to measure time.
At full speed, a guest's "three-second" timeout passes in a few milliseconds of your time. For
this reason, a guest that times something outside the machine, such as XMODEM through a serial
port, needs the real crystal. The troubleshooting chapter tells you more.

To see how much time has passed for the guest, type `SHOW CLOCK`:

```
altairsim> SHOW CLOCK
clock  (emulated time -- T-states since POWER, and what they are worth)

  elapsed    0.102953 s   (205905 T-states)
  crystal    2000000 Hz   SET cpu0 clock_hz=N
  pacing     paced -- emulated seconds keep step with real ones

  Elapsed is the GUEST's time, counted from the crystal above: the same
  division a 9600-baud line does to turn a character into T-states. It is
  not how long you have been sitting here, and running flat out is exactly
  when the two differ most.
```

The program counts the T-states since power on, and divides them by the crystal. The result is
the guest's time, not your time. A CP/M boot takes the same guest time at full speed and at 2
MHz. Use this number to measure a guest's own timeout.

**The `pacing` line tells you if a run keeps real time.** It reads `paced` when a crystal is
set, and `free` when `clock_hz` is 0. A crystal is always kept, also when you start the program
from a script with no terminal. If a script must be fast, leave `clock_hz` at 0, or put
`SET cpu0 clock_hz=0` at the start of the script.

#### The guest can set the crystal: `SIMCLK`

**`SIMCLK` is a CP/M program that sets `clock_hz` from the guest.** It uses the `hostbridge`
board, and it is on the CP/M disk in `examples/cpm`. `SIMCLK 0` runs the processor at full
speed. `SIMCLK 2000000` sets a 2 MHz crystal. `SIMCLK` with no number shows the crystal. Give
the rate in Hz, with digits only.

`SIMCLK` does the same as `SET cpu0 clock_hz=N`. The processor board checks the rate, and
`SHOW cpu0` shows the new value.

A `SUBMIT` file can use it. At 2 MHz, `ASM` is slow. The file `BUILD.SUB` below assembles
`HELLO.ASM`, a program of your own, at full speed. It then sets 2 MHz again:

```
SIMCLK 0
ASM HELLO
LOAD HELLO
SIMCLK 2000000
HELLO
```

Write the file on your computer, and copy it in with `R BUILD.SUB`. `SUB` is a text extension,
so `R` gives the file CP/M line ends.
`SUBMIT BUILD` then prints:

```
A>SIMCLK 0
SIMCLK: flat out

A>ASM HELLO
CP/M ASSEMBLER - VER 2.0
0118
000H USE FACTOR
END OF ASSEMBLY

A>LOAD HELLO

FIRST ADDRESS 0100
LAST  ADDRESS 0117
BYTES READ    0018
RECORDS WRITTEN 01


A>SIMCLK 2000000
SIMCLK: 2000000 Hz

A>HELLO
HELLO, WORLD
```

If the processor board refuses the rate, `SIMCLK` prints the reason, and the crystal does not
change:

```
A>SIMCLK 999999999
SIMCLK: clock_hz must be 0..100000000
```

### `idle`: the processor rests at a prompt

At a prompt, a guest only reads a serial status register again and again, and waits for a byte.
At full speed, that keeps one core of your computer busy. **`idle` lets the processor rest while
the guest reads an empty line.** It is on by default. The busy core then uses a few percent.
**The guest cannot see the difference**, because the processor starts again when a byte
arrives, before the next read. An XMODEM transfer is correct with `idle` on.

The processor rests when the guest waits on any serial line, on any port. The guest's console
line can connect to the console, a terminal window, a socket or a serial port. The
processor does not rest while a byte goes out or comes in on a line. Because of this, a transfer
on any line runs at full speed. When the console reads from a pipe or a file, the processor
never rests.

`idle` has an effect only at full speed. When you set a crystal with `clock_hz`, the program
already rests to keep the crystal's time, and the guest's time at a prompt stays correct.

To stop the rest, type `SET cpu0 idle=off`. Do this if a guest runs slower with `idle` on.

### `8080`: the MITS 88-CPU

The original processor board. The Altair shipped with it, and the other two processor boards
replace it. It has all the properties in the section above, and nothing more.

### `8085`: an 8085 processor

**The 8085 came after the 8080, and it runs every 8080 program** without a change. Of the three
processors, it is the nearest to the 88-CPU. Everything in *The processor boards* above applies.
This section gives only what the 8085 adds.

The 8085 adds `RIM` and `SIM`, which read and set the interrupt mask and the SID and SOD serial
pins. It also adds its own interrupts, `TRAP`, `RST 5.5`, `RST 6.5` and `RST 7.5`, as well as
the 8080's `INTR` line. The documented instructions are correct. This includes the one
instruction that is different from the 8080: `ANA` and `ANI` always set the auxiliary carry. The
undocumented instructions run too, and set the extra V and K flag bits. `DISASM` marks each
undocumented byte, as `DDT` does. The built-in `8085` machine has an `8085`, 64K of RAM and a
2SIO console.

No board drives the 8085's own *pins*: the `SID` and `SOD` serial lines, and the `TRAP`,
`RST 5.5`, `RST 6.5` and `RST 7.5` interrupt inputs. The S-100 bus does not carry them. Ordinary
interrupts on the `INTR` line work as they do on the 8080.

### `z80`: a Z80 processor

**The other processor that you can put in the machine.** It uses the same backplane, with a
different instruction set. Everything in *The processor boards* above applies. The built-in
`z80` machine has a `z80`, 64K of RAM and a 2SIO console, so that you can try the processor.

### `vgzcb`: Vector Graphic ZCB

**A Z80 processor, PROM, 1K of RAM, a serial port and a parallel port, on one board.** Do not add a
`z80` to a machine with this board, because `vgzcb` is the processor. Everything in *The processor
boards* above applies. The crystal of the real board is 4 MHz, so set `clock_hz = 4000000` for the
real speed.

The board decodes these addresses and ports:

| Address or port | What it is |
|---|---|
| `E000`-`EFFF` | PROM sockets, read only |
| `FC00`-`FFFF` | 1K of RAM. A write also goes out on the bus |
| `04`-`07` | An 8251 serial port: data at `04` and status and command at `05`, repeated at `06` and `07` |
| `08`-`0B` | An 8255 parallel port: ports A, B and C, and the control port |

Put the PROMs in `[[board.socket]]` tables. The board has three sockets. `at` is `E000`, `E400`,
`E800` or `EC00`. The size of the image sets the size of the chip, 1K, 2K or 4K:

```toml
[[board]]
type     = "vgzcb"
id       = "cpu0"
clock_hz = 4000000

  [[board.socket]]
  at    = E000
  mount = "builtin:vgmon43"
```

**After every reset, each address reads as the `E000` block.** The Z80 starts at 0000 and reads the
jump at `E000`. The board also pulls `PHANTOM*`, so a memory board that honors this line stays off
the bus. The first memory cycle in `E000`-`FFFF` ends both. The `boot` property turns off the first
part, and the `phantom` property turns off the second. A `memory` board honors this line by default.
On a `bankmem` board, set `honors_phantom = "all"`. End either board at `DFFF`.

These are the other properties:

| Property | What it sets |
|---|---|
| `group` | The group of 32 ports that holds both chips: `00`, `20` and so on to `E0` |
| `serial_port` | The base of the 8251 in the group, a multiple of 4 from `00` to `1C`. The default is `04` |
| `parallel_port` | The base of the 8255 in the group, a multiple of 4 from `00` to `1C`. The default is `08` |
| `wait` | `m1` adds one wait state to each M1 cycle, as the real board is shipped. `none` adds none. `all` adds one to each bus cycle |

The unit is `serial`. Its `baud` property has the eight values of the switch on the board, from 110
to 9600. The guest's clock factor divides this rate, so with a factor of 64 the rate is a quarter of
the value. The label 9600 runs at 9615 baud, as on the real board.

The board has no interrupt source. Nothing connects to the parallel port, so an input reads `FF`.

**Move the ports to use this board with a `vgbsii`.** At their default ports, the two boards
both decode `04`-`09`, and `SHOW BUS CONTENTION` reports it. Ports `0C` and `18` are free:

```toml
[[board]]
type          = "vgzcb"
id            = "cpu0"
clock_hz      = 4000000
serial_port   = 0C
parallel_port = 18
```

To try this for one run, without a change to the machine file, start altairsim with
`--set "cpu0 serial_port=0C" --set "cpu0 parallel_port=18"`. A guest that drives the parallel port
of the `vgzcb` must use the new port.

### `polycpu`: the PolyMorphic Systems processor board

**The processor board of the PolyMorphic POLY 88 and System 88.** It is an 8080 with three ROM
sockets, 512 bytes of RAM and an 8251 serial port. It also has a 50 or 60 Hz clock, a single-step
circuit and its own vectored interrupts. Do not add an `8080` to a machine with this board, because `polycpu` is the
processor. Everything in *The processor boards* above applies. The real board runs at 1.8432 MHz, so
set `clock_hz = 1843200` for the real speed.

**Start it with the built-in `poly88` machine.** That machine has this board, 56K of RAM at
`0000`-`DFFF`, the `polyvti` board below and PolyMorphic's monitor 4.0 in ROM. The processor board
answers each read at `0000`-`0FFF`, so a program gets the RAM from `1000`. The machine has no disk
controller.

1. Type `altairsim poly88`. The screen clears and shows only the cursor. The monitor prints no prompt.
2. Type in the video window. Press `Ctrl-Z` for the front panel. It shows the registers and the
   memory at the pointer.

These keys enter and run a program at the front panel:

| Key | What it does |
|---|---|
| `L`, a hex address, Return | Sets the memory pointer |
| Two hex digits, Space | Stores the byte and goes to the next address |
| `S`, then `P`, `H`, `D`, `B` or `A` | Sets the pointer to a saved register |
| `J`, a hex number, Return | Stores two bytes, the low byte first |
| `X` | Runs one instruction |
| `G` | Runs the program. `Ctrl-Z` stops it |
| `T` | Goes to the tape loader |

For example, these keys put a small program at `0C80`, set the program counter to it, and run one
instruction:

1. Type `LC80` and press Return.
2. Type `01 34 12 3C C3 84 0C` and press Space.
3. Type `SP` and then `JC80`, and press Return.
4. Press `X`. The `BC` line shows `1234`, and the `PC` line shows `0C83`.

**To load a tape, connect a file to the `cassette` unit.** A tape file holds the bytes of the tape,
not its sound. For example, these steps load PolyMorphic's BASIC. This machine file connects its tape
file, `BASIC.CAS`, to `poly88`. Save it as `polybasic.toml`, in the folder that has the tape file:

```toml
[machine]
name = "polybasic"
base = "poly88"

[[board]]
id = "cpu0"

  [board.unit.cassette]
  connect = "in:BASIC.CAS"
```

1. Type `altairsim polybasic.toml`.
2. Press `P` to select the PolyPhase tape format. `B` selects the older byte standard.
3. Type `BASIC` and press Return. The monitor shows each record as it loads. A `?` shows a record
   with a bad checksum.

The program starts at the end of the tape.

**Polex is a ROM that gives this machine a command prompt.** It is `builtin:polex311`, a monitor
extension by Martin Eberhard and Mike Douglas. It copies itself to `F400` and turns the memory of the
processor board off, so a program can use the RAM from `0040`. Polex keeps its interrupt vectors below
that address. It needs monitor 4.0, which `poly88` has. It also needs the two properties
`memory_disable` and `phantom`, and RAM up to `F7FF`. This machine file adds these to `poly88`. Save
it as `polex.toml`:

```toml
[machine]
name = "polex"
base = "poly88"

[[board]]
id             = "cpu0"
memory_disable = true
phantom        = true

  [[board.socket]]
  at    = 0400
  mount = "builtin:polex311"

[[board]]
id = "mem0"

  [[board.region]]
  type = "ram"
  at   = E000
  size = "6K"
```

1. Type `altairsim polex.toml`. The screen shows `Polex 3.11` and the prompt `>`.
2. In the video window, type `FI 100 10F A5` and press Return. This command fills 16 bytes of memory.
3. Type `DU 100 10F` and press Return. The screen shows the bytes:

```
Polex 3.11
>FI 100 10F A5
>DU 100 10F
0100: A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5 A5
>
```

These are the commands of Polex. The numbers are hexadecimal:

| Command | What it does |
|---|---|
| `DU <addr> [<end>]` | Shows memory |
| `EN <addr>` | Stores the bytes that you type. An empty line ends the command |
| `EX [<addr>]` | Runs the program at an address. The default is `0000` |
| `FI <addr> [<end> [<val>]]` | Fills memory. The default value is `00` |
| `HL [0\|1]` | Loads Intel hex from the serial port. `1` shows the data |
| `PO` | Goes to monitor 4.0 and its tape loader. Only a reset returns to Polex |
| `SB <rate>` | Sets the serial port. The first digit is the device: `0` is `cassette` and `1` is `printer`. The second digit is the rate code: `6` is 300 baud and `F` is 9600 baud |
| `TE` | Sends each key to the serial port, and shows what comes in. Press `ESC` to stop |

Polex starts with the `printer` unit at 9600 baud. Connect that unit to a line for `HL` and `TE`.

**Bootmod is a ROM that adds a disk boot command to Polex.** It is `builtin:bootmod`, version 1.2, by Mike
Douglas. It goes in the third socket, at `0800`. At the start, it copies itself to the RAM at `F000`. It
needs Polex in the second socket and a disk controller. This machine file has Polex, Bootmod and a
Tarbell controller. `CPM22b12-56K-SSSD.DSK` is a CP/M disk for the POLY 88, from
[deramp.com](https://deramp.com/downloads/polymorphic/poly-88/software/Tarbell%20CPM/). Save the file as
`polycpm.toml`, in the folder that has the disk:

```toml
[machine]
name = "polycpm"
base = "poly88"

[[board]]
id             = "cpu0"
memory_disable = true
phantom        = true

  [[board.socket]]
  at    = 0400
  mount = "builtin:polex311"

  [[board.socket]]
  at    = 0800
  mount = "builtin:bootmod"

[[board]]
id = "mem0"

  [[board.region]]
  type = "ram"
  at   = E000
  size = "6K"

[[board]]
type      = "tarbell"
id        = "fdc0"
port      = E8
bootstrap = false

  [[board.drive]]
  unit  = 0
  mount = "CPM22b12-56K-SSSD.DSK"
```

1. Type `altairsim polycpm.toml`. The screen shows `Disk Boot Module 1.2` and the prompt `>`.
2. In the video window, type `BO` and press Return. CP/M starts:

```
Polex 3.11
Disk Boot Module 1.2
>BO
Booting Tarbell...

56K CP/M 2.2b v1.2
SD Tarbell on Poly-88

A>
```

`BO` looks for a controller in the order of this table, and boots from the first one. Type a name from the
first column to select one, for example `BO T`. Some controllers must be at a different address from the
usual one, because the POLY 88 uses that address. The disk must be made for the POLY 88 and for the
controller:

| Command | Controller | Board and settings |
|---|---|---|
| `BO M` | Micropolis | `vgmdc`, with `base = FC00` and `speed = "2mhz"` |
| `BO ND` | North Star double density | `mdsad`, with `base = E800` |
| `BO NS` | North Star single density | `mdsa`, with `base = E800` |
| `BO P` | PolyMorphic single density | `polysd`, which has no settings |
| `BO T` | Tarbell single density | `tarbell`, with `port = E8` and `bootstrap = false` |
| `BO A` | Altair 88-DCDD | `dcdd`, with `port = 80` |

A North Star controller answers at `E800`, so the RAM must not. Replace the `6K` region with two regions
of `2K`, at `E000` and at `F000`. `BO` with no name prints `Booting North Star DD...` for both North Star
controllers, and the disk boots.

**The Helper Monitor is a ROM with more memory commands, and it loads files through the serial port.**
It is `builtin:helprmon`, version 1.2, by Mike Douglas. It needs monitor 4.0, and it works with the
default settings of the processor board. Its banner is `POLYMON 1.2`. `builtin:polymon40` is a different
ROM: PolyMorphic's monitor 4.0. The Helper Monitor and Polex use the same socket, so a machine can have
one of the two. This machine file adds the Helper Monitor to `poly88`, and connects the tape file
`BASIC.CAS` to the `printer` unit. Save it as `helper.toml`, in the folder that has the tape file:

```toml
[machine]
name = "helper"
base = "poly88"

[[board]]
id = "cpu0"

  [[board.socket]]
  at    = 0400
  mount = "builtin:helprmon"

  [board.unit.printer]
  connect = "in:BASIC.CAS"
```

Press one letter for a command, and the monitor prints its name. Type the numbers with no spaces. The
command runs after the last digit, without Return.

1. Type `altairsim helper.toml`. The screen shows `POLYMON 1.2` and the prompt `*`.
2. In the video window, type `K2000200FA5`. This command fills 16 bytes of memory.
3. Type `D2000200F`. The screen shows the bytes:

```
POLYMON 1.2
*FILL 2000 200F A5
*DUMP 2000 200F
2000 A5A5 A5A5 A5A5 A5A5 A5A5 A5A5 A5A5 A5A5 ................
*
```

4. Press `L` to load the tape. The screen clears.
5. Press `P`, type `BASIC` and press Return. The tape loads at 2400 baud, and BASIC starts.

These are the commands of the Helper Monitor. The numbers are hexadecimal. `ESC` stops a command:

| Command | What it does |
|---|---|
| `B` | Goes to monitor 4.0. Only a reset returns to the Helper Monitor |
| `C <start> <end> <addr>` | Compares two blocks of memory |
| `D <start> <end>` | Shows memory |
| `E <start> <end> <addr>` | Exchanges two blocks |
| `F <start> <end> <byte> <byte>` | Finds two bytes |
| `G <addr>` or `J <addr>` | Runs the program at an address |
| `H` | Loads Intel hex from the `printer` unit, at 9600 baud |
| `I <port>` | Reads a port |
| `K <start> <end> <byte>` | Fills memory |
| `L` | Loads a tape file from the `printer` unit, at 2400 baud |
| `M <start> <end> <addr>` | Moves a block |
| `N` or `R` | Finds the end of RAM |
| `O <port> <byte>` | Writes a port |
| `P <addr>` | Changes memory. Press Space to keep a byte, and `ESC` to stop |
| `Q <start> <end>` | Shows the checksum of a block |
| `S <start> <end> <byte>` | Finds one byte |
| `T <start> <end>` | Tests memory until you press `ESC`. It changes the memory |

For `H`, connect an Intel hex file to the `printer` unit in the place of the tape.

The 4K of memory and the 16 ports move together. These are the addresses for the default `base` of
`0000`:

| Address or port | What it is |
|---|---|
| `0000`-`0BFF` | Three 1K ROM sockets. An empty one reads `FF` |
| `0C00`-`0DFF` | 512 bytes of RAM, repeated at `0E00`. A write also goes out on the bus |
| `00`-`03` | The 8251: data at `00`, and status and command at `01` |
| `04` | Bits 0 to 3 set the baud rate. Bit 4 selects the device: 0 is `cassette` and 1 is `printer` |
| `08` | A write clears the interrupt of the line clock |
| `0C` | A write arms single step |

Put the ROMs in `[[board.socket]]` tables. With `base = 0000`, `at` is `0000`, `0400` or `0800`.

**The interrupt order is the reverse of the MITS 88-VI.** `VI7` is the highest, and it gives `RST 0`.
`VI0` is the lowest, and it gives `RST 7`. The board does not connect pin 73, so an `interrupt = "int"`
on another board has no effect. `SHOW BUS IRQ` shows the vectors and gives a warning. Do not add a
`virtc` to this machine.

These are the other properties:

| Property | What it sets |
|---|---|
| `base` | The address of the memory, `0000`, `8000` or `E000`. The ports are at `00`, `80` or `E0`. The processor starts at `0000` with each setting |
| `line_hz` | The rate of the line clock, `50` or `60` |
| `clock_interrupt` | The interrupt line of the line clock. PolyMorphic's software needs the default, `vi1` |
| `serial_interrupt` | `vi3` or `none`, for the 8251. Monitor 4.0 needs the default, `vi3` |
| `memory_disable` | With `true`, a 1 in bit 5 of port `04` removes the memory of the board until the bit is 0. The ports stay |
| `phantom` | With `true`, the board pulls `PHANTOM*` for its own memory, so its writes do not change a memory board at the same address |

## Serial ports and consoles

The boards that have a serial port, for a console, a modem or both.

### `2sio`: MITS 88-2SIO

Two **6850 ACIAs**, units `a` and `b`, with four ports at BASE+0 to BASE+3. The base is `10` hex
by default, which is where every listing of the period expects it.

This is **the usual console board**, and `default` has one. CP/M and Microsoft BASIC use this
board.

#### The two halves are independent

**The two units are two separate chips on the same board.** Each unit has its own baud rate, its
own connection and its own interrupt setting. For example, unit `a` can be a console at 9600
baud, and unit `b` a modem at 1200 baud. One can use interrupts while the other is polled.

The serial chapter tells you what you can connect a unit to: your terminal, a TCP socket, or a
real serial port on your computer, with the modem control lines.

#### A program must reset each unit first

**A unit does nothing until the program writes a master reset (`03`) to its control port.** This
is how the real 6850 works after power-on. Until the master reset, the status port reads `00`,
and a character that the program writes is not sent. After the master reset, the program writes
the word format, for example `15` for 8 data bits and 1 stop bit. Every program of the period
that uses the board does these two writes first.

During this time the unit receives nothing. A key that you type, or a byte from a pipe or a file,
waits until the program resets the unit. A byte from a real serial port is lost, as on the real
board.

To find a program that uses a unit before it resets it, type `SET 6850 DEBUG=reset`. The monitor
then reports the first time the program reads or writes each unit before its master reset.

### `sio`: MITS 88-SIO

One **COM2502 UART**, unit `tty`, with two ports. This was **the first MITS serial board**. It
came before the 2SIO, and the earliest Altair software uses it. The `basic4k` machine uses it.

The port must be **even**. Control is at BASE, and data is at BASE+1.

#### On the default Rev 1 board, the status bits are inverted

**A clear bit means "ready".** This is correct for the board, and it is not a bug in the
simulator. MITS changed the board at the factory, and on the changed board, "ready" is bit 7 for
output and bit 0 for input, both inverted. Every program for the 88-SIO expects this. The I/O
routine of `basic4k` tests for zero, and that is correct.

The `rev` property selects the board. `rev = 1` is the changed board, and it is the default.
`rev = 0` is the board as it first shipped, which also shows the two signals, not inverted, on
bits 5 and 1.

`in_int` and `out_int` set where the receive and transmit interrupts go, as the pads on the real
board did.

### `sbc`: SD Systems SBC-100/200

SD Systems made S-100 boards for people who wanted a whole computer on as few boards as
possible. The **SBC-100** and **SBC-200** are **Z80 single-board computers**, with the
processor, memory, a serial console and more on one board. The `sbc` board models the parts that
the software uses. They are all in one block of eight ports, `78`–`7F`:

- an **Intel 8251 USART** console, unit `tty`, with data at `7C` and status and command at `7D`
- a **Z80-CTC** at `78`–`7B`, which gives a keyboard interrupt when a byte arrives
- a **parallel port** at `7E`–`7F`. A write to `7F` with bit 1 set switches the onboard memory
  off
- four sockets for **onboard PROMs**, and **1K of onboard RAM**

The 8251 is not the 6850 that the MITS boards use. Software for a 2SIO cannot use it. The SBC's
own **SD monitor** can. The processor is a separate `z80` board, and its `clock_hz` sets the
speed. `variant` selects the board: `sbc200` or `sbc100`.

#### It measures the speed of your terminal

The board has **auto-baud**. Run `altairsim sbc200`, and the SD monitor waits for you to **press
Return**. It times the bits of that one character, and sets its own baud rate to match. A
terminal at any common speed works. Nothing happens until you press Return. The program is not
stopped. It is waiting for that key.

#### The onboard memory

The jumpers of the real board set where its PROM sockets and its RAM are. The `sbc` board has
them as properties:

| Property | What it sets | Default |
|---|---|---|
| `rom_size` | the size of each PROM: `1K`, `2K`, `4K` or `8K` | `2K` |
| `bank` | the bank that holds the eight slots. A bank is eight times `rom_size` | `3`, which is `C000`–`FFFF` |
| `ram` | `true` puts the 1K RAM in the last slot of the bank | `true` |
| `start` | the auto-start address, a multiple of `1000` | `0000`, which is off |

With the defaults, the sockets are at `C000`, `C800`, `D000`, `D800`, `E000`, `E800` and `F000`,
and the RAM is at `F800`–`FFFF`. Put a PROM in a socket with a `[[board.socket]]` table. The
board refuses an address that is not a socket.

In a machine file:

```toml
[[board]]
type  = "sbc"
id    = "sbc0"
start = E000

  [[board.socket]]
  at    = E000
  mount = "builtin:msmonr21"
```

The machine needs a `memory` board with RAM under the onboard memory, and that board must have
`honors_phantom = "read"`. The onboard memory answers a read. A write also goes to the `memory`
board.

**Auto-start.** A Z80 starts at `0000` after a reset. With `start = E000`, the board makes the
Z80 read the PROM at `E000` after a reset, until the PROM reads port `7F`. Then memory is
normal again. Thus `RUN` starts the monitor, and `RESET` then `RUN` starts it again.

The `sbc200` machine boots the **SD monitor**. With the **DDBIOS** disk BIOS in a PROM socket
and a `versafloppy` controller, the monitor's `C` command boots **SDOS**. See the VersaFloppy
section below.

### `gsio`: the generic serial board, set up with straps

Most serial boards in this chapter model **one specific chip**, such as the 2SIO's 6850, the
SBC's 8251 or the 88-SIO's COM2502. Software must be written for that chip. **`gsio`** is
different. It models no specific chip. You **describe** the port with straps:

- which port is status and control, and which port is data
- which status bit means that a byte is waiting (`dav`)
- which status bit means that the transmitter is ready (`tbmt`)
- whether the shared **`inverter_gate`** inverts both bits

Use it for any polled interface that reads a status bit and then a data byte.

The board has **two independent serial channels**, units **`a`** and **`b`**. Each channel has
its own straps, `baud` and `connect`, in its own `[board.unit.a]` or `[board.unit.b]` table. By
default, `a` uses ports `0` and `1`, and `b` uses ports `2` and `3`.

You seldom set the straps one at a time. A **profile** sets them to match a known board:

- **`sior1`**: MITS SIO Rev 1. This is the default, and the SSM 8080 monitor expects it
- `sior0`: MITS SIO Rev 0
- `tuart`: Cromemco TU-ART
- `imsai-sio2`: IMSAI SIO-2
- `compupro-if2`: CompuPro Interfacer II
- `compupro-ss1`: CompuPro System Support 1

Select a profile for each channel, and then change any strap, as you would move a jumper. The
board is polled, with no interrupts. It **only sends and receives bytes**. It does not model
word length, parity or stop bits. A board that needs those is a separate board with a full
model.

### `io4`: SSM IO-4 (2P + 2S)

`gsio` describes a serial port with straps. **`io4`** is a specific board, the **SSM IO-4**. It
has **two full-duplex serial channels *and* four latched parallel ports**. Each serial channel
is a real UART with **programmable word length (5 to 8 bits), parity, stop bits and baud**. The
status byte can be strapped in many ways, as on the real board.

The **two serial channels** are units **`a`** (Serial A) and **`b`** (Serial B). Each has its
own `[board.unit.a]` or `[board.unit.b]` table, its own `baud` and its own `connect`. The serial
half uses a block of four ports, which must start at a multiple of four (default `0`–`3`). `a`
uses ports `0` and `1`, and `b` uses ports `2` and `3`.

#### Set the straps, or select a profile

The IO-4 had many jumpers, and each jumper is a property here:

- which data bit means that a byte is waiting (`stat_dav`)
- which data bit means that the transmitter is ready (`stat_tbmt`)
- four more status signals: `stat_teoc`, `stat_ror`, `stat_rpe` and `stat_rfe`
- whether the whole status byte is inverted (`invert_status`)
- whether the status port and the data port change places (`port_reversal`)

You seldom set these one at a time. A **`profile`** sets them to match a known host:
**`altair-rev1`** (the default, the MITS SIO Rev 1 console that the SSM 8080 monitor expects),
`altair-rev0`, `i8251`, `proctech`, `imsai`, and `custom` (all straps free for you to set).
Select a profile, and then change any strap, as you would move a jumper.

You can strap the three UART **error flags** (parity, framing and overrun) to the status byte,
but they always read as inactive. The serial line carries exact bytes and has no line noise. The
current-loop and RS-232 options of the real board are electrical, not programmable, so they are
not modeled.

#### The parallel half

The other half is **four 8212 latched ports**, two for input and two for output, as units
**`pa`** and **`pb`** (Parallel A and B). They use their own block of two ports (default `4` and
`5`), which must start at an even port. An input port latches a byte on its strobe and sets a
service-request flip-flop. A read gets the byte and clears the request. `CONNECT io40:pa …`
connects a port to a source or a sink of bytes, like a serial line. The `dav_bit`, `dav_source`
and `dav_active_low` straps set up a console with its status byte on one port and its data byte
on the other.

**If the two blocks of ports overlap, neither half answers** on the shared ports. The real board
was designed this way. It is not two boards on the same address.

#### Interrupts, if you strap them

The **W4 header** of the board sets the interrupts, and `io4` follows it. Each serial channel's
receive (`rx_int`) and transmit (`tx_int`), and each parallel input (`int`), can go to a
vectored interrupt line, to the plain interrupt pin, or to `none`. **There is no software
enable.** The strap is the enable, as on the real board. With no straps, the default, the board
is polled. A strapped transmit interrupt stays on while the transmitter is idle. A parallel
input sets its interrupt on the strobe, also when nothing reads the port. Connect these to a
`virtc`, and a received character or a parallel strobe goes to the RST that you strapped.

`SHOW io40` shows every unit, its ports and the live state of its lines.

### `interfacer1`: CompuPro Interfacer 1

**`interfacer1`** is the **CompuPro Interfacer 1**, the two-channel serial board of an early
CompuPro system. Each channel is a real UART with **word length, parity and stop bits that the
guest can change**, the **RS-232 modem lines**, and **receive and transmit interrupts**. Use it
in place of the `gsio` console when a program needs more than "send and receive a byte".

The two channels are units **`a`** and **`b`**, each with its own `[board.unit.a]` or
`[board.unit.b]` table, its own `baud` and its own `connect`. Each channel has its own pair of
ports, at any even address (`port`). By default `a` uses ports `0` and `1`, and `b` uses ports
`2` and `3`, the CompuPro standard. The data port is the lower address and the status port is
the higher one. `swap_ports = true` moves them for both channels, as the J14 jumper does.
`enabled = false` takes a channel off the bus.

#### The jumpers set the power-up state; the control port flips it

The real board has a jumper for each of eight control lines: the word format (`data_bits`,
`parity`, `parity_sense`, `stop_bits`), the two RS-232 outputs (`ca` for RTS and `cd` for DTR)
and the two interrupt enables (`rx_int_enable`, `tx_int_enable`). Each one is a property here.

An `OUT` to the status port **flips** lines away from their jumpers: a `1` bit changes that
line, and a `0` bit puts it back. Writing `00` puts every line back to its jumper, and so does
a reset. `SHOW` lists the last byte the guest wrote to the control port in `control`.

#### The status byte

D0 is TBMT (ready to send), D1 is DAV (a byte is waiting), and D2 is `opt`: the carrier input
or the UART's end-of-character. D6 and D7 are the DSR and CTS inputs. **An RS-232 input that is
ON reads 0**, as on the real board. The parity, overrun and framing error bits always read 0.

#### Interrupts

A channel's receive interrupt is on when a byte waits and `rx_int_enable` is on. Its transmit
interrupt is on when the transmitter is idle and `tx_int_enable` is on. `rx_int` and `tx_int`
send each one to a vectored interrupt line, `vi0` to `vi7`, or to `none` (the default). The
real board cannot reach the plain interrupt pin, so `int` is not a choice. Connect these to a
`virtc` for vectored interrupts.

### `propio`: S100Computers Console I/O

A **serial console** from the modern reproduction boards: the S100Computers Console I/O board.
It uses a Parallax Propeller chip, not a 6850 or an 8251, with status at `00` and data at `01`.
It is a polled console, unit `serial`. You `CONNECT` it to a terminal, a file, a socket or a
serial port, like other serial boards. The Dual SD machine uses it as its console.

`propio` is a **preset** of the serial model that `gsio` uses (above). The preset sets the ports
of this board, and which status bits mean "receive ready" and "transmit ready". The real board
has jumpers, so you can still change each strap. A Console I/O board with different jumpers
needs only a property or two, not a new board type.

### `pmmi`: PMMI MM-103 modem

A **Bell 103 telephone modem on one S-100 board**. It was the first S-100 modem that was
approved for a direct connection to the telephone line. In a real machine, it dialed, answered
and carried a serial link at up to 600 baud. It has unit `line`, and four ports from a base that
must be a multiple of four. The default base is `C0`. The DIP switch on the real board set it,
and the North Star software of PMMI used `E0`.

**A read and a write at the same port are different registers:**

| Port | Write | Read |
|---|---|---|
| BASE+0 | character format and modem control | UART status |
| BASE+1 | transmit | receive |
| BASE+2 | baud-rate divisor | modem status |
| BASE+3 | the modem chip's control word | nothing that the board drives |

The three control registers are **write-only**. The program must keep its own copy of what it
wrote, as it did on the real board.

#### The telephone line

The board does not model the tones of a Bell 103. The line carries exact bytes. You choose what
is at the other end of the line:

- **`dial = "host:port"`** is the number that the modem calls. When the guest takes the line off
  the hook and raises DTR, the board opens a TCP connection to `host:port`.
- **`answer = port`** makes the board answer calls. A TCP connection to that port rings the
  guest, and the guest answers it as it would answer a telephone call. When the guest drops DTR,
  the call ends, and the board waits for the next caller.
- On a `dial` or `answer` line, **`telnet`** (on by default) uses the Telnet protocol. A person
  with a `telnet` client then gets no double echo, and sends one key at a time. Set
  `telnet = off` for a raw connection, for example to another simulator.
- **`CONNECT`** connects the line to something else, as for other serial boards. With a real
  serial port, the guest's DTR goes to the port, and the port's CTS, DCD and RI come back in the
  modem status. `rtsdtr = on` makes RTS follow DTR, for a cable that needs it. With a file or a
  socket, the modem status always reads "connected and ready".

The board does not decode the dial pulses of the guest into a telephone number. The `dial`
property gives the number. The board also raises no interrupts.

`SHOW pmmi0` shows the live character format, baud rate, UART flags and modem lines, with the
base address. To try the board, add it to `default`. `BOARDS ADD pmmi pmmi0` adds it at `C0`.

### `vgbs`: Vector Graphic Bit Streamer

**One 8251 serial port and two parallel ports, on one board.** The board decodes four ports. The
`port` property is the first of them, and it must be a multiple of 4. The default is `00`:

| Port | OUT | IN |
|---|---|---|
| `00` | Parallel port A latch | The port A lines. They read `FF`, because no cable can be attached |
| `01` | Parallel port B latch | The port B lines. They read `FF` |
| `02` | 8251 data | 8251 data |
| `03` | 8251 mode and command | 8251 status |

The unit is `serial`. Its `baud` property has the eight values of the switch on the board, from
110 to 9600. The board has no clock and no interrupts.

### `vgbsii`: Vector Graphic Bitstreamer II

**Three 8251 serial channels, two parallel channels and a 55 Hz clock, on one board.** The board
decodes eight ports. The `port` property is the first of them, and it must end in 2: `02`, `12` and
so on to `72`. The default is `02`. This table uses base `22`:

| Port | OUT | IN |
|---|---|---|
| `22`–`27` | Serial A, B and C: data at the even port, mode and command at the odd port | Data at the even port, status at the odd port |
| `28` | The interrupt mask, which is also the parallel A latch | The J4 lines |
| `29` | The parallel B latch | The J5 lines. The read also clears the clock latch |

The units are `a`, `b` and `c`. Each one has a `baud` property with the eight values of the switch
on the board, from 110 to 9600.

The clock is 54.6 Hz, from the 2 MHz clock of the bus. The manual of the real board calls it 55 Hz.
The clock sets a latch, and only an `IN` from port `29` clears the latch.

Interrupts are jumpers on the real board, so each one is a property, and each is `none` by default.
`clock_int` is for the clock. `rx_int` and `tx_int` are properties of each unit. Each source also
has a bit in the mask. Bits 0 to 5 are TxRDY and RxRDY of serial A, B and C. Bit 6 is the clock.
The board gives no vector, so a Z80 or 8080 runs `RST 7`.

The `j4_d0` property sets what drives bit 0 of `IN 28`. It is `open` by default, and all the bits
then read 1. OASIS 5.5A needs `clock-latch`, because it reads that bit to tell its clock from a key.
No Vector Graphic document shows this wire. The value comes from what OASIS does.

No cable can be connected to the parallel channels.

Beside a `vgzcb`, move the ports of the `vgzcb`, as the section on that board shows.

## Cassette

Boards that read and write cassette tape.

### `acr`: MITS 88-ACR

The **cassette interface**. It is an 88-SIO channel B with an FSK modem, so a byte on the bus
becomes a tone on a tape, and a tone becomes a byte again. It has unit `tape` and default port
`06`. It runs at 300 baud, because that is what an audio cassette could carry.

With this board, an Altair needs no disk and no PROM. You enter a bootstrap by hand and load the
program from a cassette. **The tapes chapter describes this board**: how to load Altair 4K BASIC
3.1, and the `WIND`, `REWIND` and `EXTRACT` commands.

### `uio`: MITS 88-UIO

**A serial port and a cassette interface on one board.** The Universal I/O board is almost a
2SIO channel and an 88-ACR on the same board, with some parts shared. It has the same addresses
as the two boards that it replaces: a **6850 serial port** at `10` (unit `serial`) and a
**cassette section** at `06` (unit `tape`). Software that expects a 2SIO console and an ACR tape
finds both.

It adds **motor control** and a **modulation switch**. `SW-1` selects one of the two encodings
of the period: the MITS 300-baud format or the Kansas City standard. The tape section has the
same `WIND`, `REWIND` and `EXTRACT` commands and the same tape counter as the 88-ACR.

## Printers

Line-printer controllers. Each one sends its output to a file or to a print queue.

### `c700`: MITS 88-C700

The **line-printer controller**, an output-only board for an Altair C700 printer. It has unit
`prn` and default port `02`, which is the MITS default: control and status at `02`, data at
`03`.

The package has no printer, so **`CONNECT` the `prn` line to where you want the output**:

- a file: `CONNECT lpt0:prn out:printout.txt`
- the `console`, to see it print while it runs
- a `socket:`
- a real `serial:` printer
- a **real print queue on your computer**: `CONNECT lpt0:prn printer:linewriter`. This works
  when your build found a print system. The serial chapter gives the options.

The output is the exact bytes that the program sent, with the control codes. It is not a
formatted page.

You can use the board **polled or with interrupts**:

- **Polled:** write a character to the data port (`03`). Before the next character, read the
  status port (`02`) until bit 0, ACKNOWLEDGE, is set.
- **Interrupts:** set control bit 1 to turn on its **single-level interrupt**. The printer then
  interrupts the processor each time it takes a byte, and the handler sends the next byte.

The `interrupt` strap selects the line: pin 73 (`int`, the default), a vectored interrupt level
(`vi0` to `vi7`), or `none`. `interrupt_after` is switch SW2 #4 of the board. It sets whether
the interrupt comes after every character, or only after a CR or LF.

This machine file is the `default` machine with one of these boards added at `02`:

```toml
[machine]
name = "lineprinter"
base = "default"

[[board]]
type    = "c700"
id      = "lpt0"
port    = 02
connect = "null"
```

The output starts on `null`. To capture it, type `CONNECT lpt0:prn out:printout.txt`. To see
it, connect it to `console`, which takes the console from the terminal.

### `lpc`: MITS 88-LPC

The **other** line-printer controller, for the 88-LP printer. The `c700` drives the C700
printer. The `lpc` has the same two ports: control at an even base and data above it, with the
MITS default `02`. It drives the printer as the real one worked, and the output shows the
difference.

The C700 **passes every byte through**. The LPC **prints a line at a time**. The guest loads a
**6-bit character code** at a time into an **80-character line buffer**. Nothing prints until
the guest sends a **PRINT** command, or the buffer is full. **LINE FEED** and **CLEAR** are also
commands. For this reason, the output is the printed *page*: the codes changed to characters,
one text line for each printed line. On this board, the line breaks are commands, not data.

`CONNECT` its `prn` line to an `out:` file, the `console`, a `socket:` or a real `printer:`
queue. To add one at `02`, use the machine file of the `c700` above with `type = "lpc"`. The
board is polled. The interrupt of the real board is not modeled.

## Parallel and analog I/O

Parallel ports, one board that also reads analog inputs, and a music board.

### `pio`: MITS 88-PIO

An **8-bit parallel port**, in and out. It is the simplest way to move a byte that is not a
serial character. It has **two lines that you connect separately**: `out` for an output device
(a printer or a socket), and `in` for an input device (a keyboard or another socket). For
example, one board can write to an `out:` file and read a keyboard from the `console` at the
same time. The default ports are `04` and `05`. The board is **polled**. A byte moves when a
driver reads the status port for it.

### `4pio`: MITS 88-4PIO

The programmable version of the `pio`. It has up to **four Motorola 6820 PIAs** on one board,
and **the guest sets the direction of each port in software**. Each port is a section (`ja`,
`jb` and so on), and each section is a line that you can connect. It uses sixteen ports from a
default base of `20`. It is polled, like the `pio`.

The `pio` has a fixed eight bits each way. The `4pio` can be set up as the software needs. This
machine file adds both boards to the `default` machine, and the `pio` sends its output to a file:

```toml
[machine]
name = "parallel"
base = "default"

[[board]]
type = "pio"
id   = "pio0"
port = 04

  [board.unit.out]
  connect = "out:parallel-out.txt"

[[board]]
type  = "4pio"
id    = "pio1"
port  = 20
ports = 1
```

### `d7a`: Cromemco D+7A

An **analog and parallel I/O board**. It has one parallel port and **seven analog channels**, in
a block of eight ports (default base `18`). Each analog channel is an **A/D converter when you
read it and a D/A converter when you write it**, in 8-bit two's complement: `00` is 0 V, `7F` is
about +2.5 V, and `80` is about −2.5 V. On a real bench, it read sensors and drove instruments.

Here, it is the input and the sound of a **game console**. It reads **one or two JS-1 joysticks**. The X and Y
controls go to analog channels. The four buttons of each stick are **active-low** bits in the
parallel byte: the low four bits for one stick, and the high four bits for the other. The sticks
come from a **USB gamepad** on your computer, or from the **keyboard** (the arrow keys and a few
other keys) when there is no gamepad.

`joystick1` and `joystick2` select the device on your computer for each stick. Both are `auto`
by default, which gives each stick a **different** gamepad: stick 1 gets gamepad 0, and stick 2
gets gamepad 1. Two controllers work with no setup, and each stick uses the keyboard when its
gamepad is not there. `SHOW <id>` shows what each stick uses now (a named controller, the
keyboard, or nothing). `SHOW JOYSTICKS` lists the controllers that your computer has.

Each gamepad axis has a **center dead zone**, extending one eighth of full deflection
to either side of center. Within it the stick reads zero, so a small resting offset
does not make GOTCHA steer the wrong way after calibration. Outside it the readings
are unchanged: full deflection still gives `7F` or `81`. Dazzle Doodle still draws only
within the middle half of the stick's range. The keyboard controls are unchanged.

A machine that uses the sticks can set its video window to be a **display, not a keyboard**
(`[display] keyboard = "none"`). Your keys then move the stick and do not go to a prompt.

The board also plays the **speaker** of each JS-1. A JS-1 has no sound chip. The guest writes a
waveform to an analog channel, and the speaker plays the voltage. You hear it on the sound
output of your computer.

`speaker1` and `speaker2` give the analog channel of each speaker. The value is `none` or a
channel from `1` to `7`, and channel *n* is port base + *n*. The defaults are channel `1` (port
`19`) for stick 1 and channel `3` (port `1B`) for stick 2. Some software writes the second
speaker to port `1A`. For that software, set the channel to `2`:

```
altairsim> SET d7a0 speaker2=2
```

In a machine file:

```toml
[[board]]
type     = "d7a"
id       = "d7a0"
speaker2 = 2
```

**Sound needs a crystal.** At full speed (`clock_hz = 0`, the default), the guest does not keep
real time, and the board plays nothing. With a crystal the machine keeps real time, also when
you start it from a script with no terminal. Set the speed of the machine to hear the
sound:

```
altairsim> SET cpu0 clock_hz=4000000
```

`SHOW <id>` has one line for each speaker. The end of the line tells you the state:

| The line ends with | Meaning |
|---|---|
| `-> playing` | The guest changed the speaker output in the last half second of machine time. |
| `-> silent` | The guest does not drive the speaker now. |
| `-> silent: the machine has no crystal (clock_hz = 0)` | The machine runs at full speed. Set `clock_hz`. |
| `-> no sound device` | The program cannot open a sound output on your computer, or this build has no sound. |
| `-> unwired` | The setting is `none`. |

**The volume.** The `volume` setting sets how loud the board is on your computer, in dB, from
`-40` to `24`. The default is `0`. One setting is for both speakers. The guest cannot see the
setting, and the board does not change. For example, to make the sound half as loud:

```
altairsim> SET d7a0 volume=-6
```

When a sound is louder than the sound output of your computer can play, altairsim rounds off
its peaks. A peak that is much too loud stays at full scale for its length.

The timing of the board is not complete. A real D+7A holds the processor for a short time on
each analog read and write, and the simulated board does not. A guest that makes a tone with a
tight loop plays it at a higher pitch than on a real board.

### `music6`: Newtech Model 6 Music Board

A **music board**: one output port, a **6-bit D/A converter**, an amplifier and a speaker. The
board has no sound chip and no timer. A program makes the sound. It writes a value to the port,
waits, writes the next value, and the speaker plays the voltage. The time of the loop is the
pitch. You hear it on the sound output of your computer.

The default port is `24`. The board answers at **four addresses**, the port and the next three
(`24` to `27`), because the real board does not decode the low two address lines. The `port`
setting takes the sixteen addresses that the jumpers of the board can select: `04`, `14`, `24`
and so on to `F4`.

```
altairsim> BOARDS ADD music6 music0
altairsim> SET music0 port=44
```

In a machine file:

```toml
[[board]]
type = "music6"
id   = "music0"
port = 0x44
```

The board uses the **top six bits** of the byte. The low two bits do nothing, so a program that
changes only bit 0 or bit 1 is silent. The board has no input port: you cannot read the value
back. A reset does not clear the value. Only the power switch does.

**Sound needs a crystal.** At full speed (`clock_hz = 0`, the default), the guest does not keep
real time, and the board plays nothing. With a crystal the machine keeps real time, also when
you start it from a script with no terminal. The programs that Newtech supplied with
the board are timed for an 8080 at 2 MHz:

```
altairsim> SET cpu0 clock_hz=2000000
```

This short program is the test routine from the manual of the board. It plays a steady tone of
about 1009 Hz:

```
altairsim> DEPOSIT 0 97 06 40 05 C2 03 00 2F D3 24 C3 01 00
altairsim> RUN 0
```

`SHOW <id>` gives the value in the latch and a line for the speaker. The end of the speaker line
tells you the state:

| The line ends with | Meaning |
|---|---|
| `-> playing` | The guest changed the output in the last half second of machine time. |
| `-> silent` | The guest does not drive the board now. |
| `-> silent: the machine has no crystal (clock_hz = 0)` | The machine runs at full speed. Set `clock_hz`. |
| `-> no sound device` | The program cannot open a sound output on your computer, or this build has no sound. |

The amplifier and the volume control of the real board are not modeled. The `volume` setting
sets how loud the board is on your computer, in dB, from `-40` to `24`. The default is `0`. The
guest cannot see the setting.

### `ss100`: PAiA SS-100 speech synthesizer

A **speech board** with a Votrax SC-01-A chip. The guest writes one phoneme at a time, such as
`H`, `EH1` or `L`. The chip says the phoneme, then asks for the next one with an interrupt. You
hear the speech on the sound output of your computer.

The board has two output ports. The default base is `30`:

| Port | What a write does |
|---|---|
| `30` | Bits 0-5 are the phoneme code. Bits 6 and 7 are the inflection, which sets the pitch. The write starts the phoneme. |
| `31` | The control word. Bit 7 enables the interrupt. Bits 6-5 set the volume: `00` full, `01` medium, `10` low, `11` off. Bit 4 is the mode: 0 speech, 1 sound effects. Bits 3-0 set the master clock: `8` is the standard 720 kHz, `0` is faster and `F` is slower. |

The board has no input port. The `port` setting is the base, a multiple of `10` from `00` to
`F0`. The board decodes four ports from the base and uses the first two.

**The interrupt.** When the chip is ready for the next phoneme, and bit 7 of the control word is
1, the board requests an interrupt. The request stays until the guest writes the next phoneme or
clears bit 7. The `interrupt` setting is the jumper of the real board: `vi0` to `vi7`, or `int`
for the processor's interrupt line. The default is `vi0`, which PAiA's software uses. A `vi`
line needs a board that answers for it, such as the `virtc`. With `int` and no such board, the
bus reads `FF` when the processor takes the interrupt, and the 8080 does `RST 7`.

**The clock trim.** The real board has a trim pot, R21, that sets the master clock. PAiA's
booklet says to set it for 720 kHz with the control word `08`. The `r21` setting is the pot, in
ohms, from `0` to `1000`. The default is `500`, which gives 720 kHz at `08`. A higher value
gives a lower clock: a lower pitch and slower speech. R21 has an effect only in speech mode.
For example, `r21=690` gives about 700 kHz with the control word `20`:

```
altairsim> SET ss0 r21=690
```

At power-on, the control word is `00`, so the board requests no interrupt. The `RESET` switch
does not change the board.

**Sound needs a crystal.** At full speed (`clock_hz = 0`, the default), the guest does not keep
real time, and the board plays nothing. The interrupts still come at the right time. Set the
speed of the processor:

```
altairsim> SET cpu0 clock_hz=2000000
```

This short program says "hello" again and again. It enables the board at full volume and
720 kHz, then writes the next phoneme on each `RST 7`. The phonemes are at `0060`: `PA1`, `H`,
`EH1`, `L`, `O1`, `U1`, `PA1`, `PA1`, and `FF` to start again.

```
altairsim> BOARDS ADD ss100 ss0
altairsim> SET ss0 interrupt=int
altairsim> SET cpu0 clock_hz=2000000
altairsim> DEPOSIT 0000 31 00 10 21 60 00 3E 88 D3 31 FB 76 C3 0A 00
altairsim> DEPOSIT 0038 7E FE FF C2 42 00 21 60 00 7E D3 30 23 C9
altairsim> DEPOSIT 0060 3E 1B 02 18 35 37 3E 3E FF
altairsim> RUN 0000
```

`SHOW <id>` gives the last phoneme, the control word with the clock in kHz, and the sound:

```
  phoneme   18 L     inflection 0   A/R low (speaking)
  control   88  interrupt enabled, volume full, speech mode, XF8 = 720.0 kHz
  sound     -> playing
```

The end of the `sound` line tells you the state:

| The line ends with | Meaning |
|---|---|
| `-> playing` | The chip spoke in the last half second of machine time. |
| `-> silent` | The guest does not drive the board now. |
| `-> silent: the machine has no crystal (clock_hz = 0)` | The machine runs at full speed. Set `clock_hz`. |
| `-> no sound device` | The program cannot open a sound output on your computer, or this build has no sound. |

**The volume.** Bits 6-5 of the control word are the volume of the real board, and the guest
sets them. The `volume` setting is different. It sets how loud the speech is on your computer,
in dB, from `-40` to `24`. The default is `0`, and the guest cannot see it. Speech is quieter
than most music at the same level, because most of a word is quieter than its peaks. To make
the speech louder:

```
altairsim> SET ss0 volume=6
```

altairsim rounds off a peak that is too loud. At `6`, almost no peak reaches full scale. At
`10`, about one sample in fifty stays at full scale.

The clock in sound-effects mode is an estimate. It depends on a trim pot of the real board,
which the documentation does not give.

## Floppy and disk controllers

The disk controllers, from 8-inch floppy disks to CompactFlash. Several of them boot an
operating system by themselves.

For most of these controllers, the package has a built-in machine but no disk image. The machine
starts with empty drives, and you supply the image. The disks chapter tells you how to mount
one.

### Disk timing: `timing`

Some of these controllers stop the processor with **wait states** until the disk has the next
byte. They are the `tarbell`, `tarbelldd`, `versafloppy`, `16fdc`, `64fdc`, `mdsa` and `mdsad`.
The `timing` setting of the board sets how long the wait takes:

- **`full`** (the default): the byte is ready at once, and the wait takes no time. A seek also
  takes no time. Disk access is as fast as possible.
- **`real`**: the wait takes as long as on the real machine. A seek takes the step time of each
  track, and each byte comes at the speed of the disk. The processor loses that time, as it did
  on the real machine.

The bytes on the disk are the same with both settings. Use `real` for a guest that measures
time with the disk, or to see how fast the machine really was:

```
altairsim> SET fdc0 timing=real
```

In a machine file:

```toml
[[board]]
type   = "tarbell"
id     = "fdc0"
timing = "real"
```

With `real`, the processor must be fast enough for the disk, as on the real machine. On the
`tarbelldd`, a double-density disk without DMA needs a 4 MHz processor (`clock_hz = 4000000`). At
2 MHz, the guest loses data and reports a disk error.

### `vgdmdc`: Vector Graphic Dual-Mode Disk Controller

**Four floppy drives behind four ports and a 512-byte RAM.** The board has no commands. A program
fills the RAM or empties it through a port, and one `OUT` starts the read or the write of one sector.
The ports are `C0` to `C3` by default, and the `port` property moves them. The hard disk half of the
real board is not built.

The units are `drive0` to `drive3`. A disk image holds 275-byte slots, 16 on a track, with no file
header. A file of 677600 bytes has two sides, and a file of 338800 bytes has one side. A file of
any other size mounts with two sides and grows when a program writes to it.

The `vg3vipt.toml` machine file in the `vgfwii` section has this board, with all the drives
empty. Monitor 4.3 boots from `drive1`. To boot a disk:

1. Start the machine with `altairsim vg3vipt.toml`.
2. Press `Ctrl-E` to go to the monitor.
3. Type `MOUNT dm0:drive1 mydisk.vgi`.
4. Type `RUN`. Monitor 4.3 continues at its `Mon>` prompt.
5. Press `B`.

### `vgmdc`: Vector Graphic Micropolis Disk Controller

**Four floppy drives in a 1K block of memory, with a boot PROM.** The board has no ports. The
processor moves each byte of a sector through a register in the block, and the board holds the
processor until that byte is under the head. The boot PROM is at the base of the block, and the
registers are at base + `200`.

| Property | What it sets |
|---|---|
| `base` | The start of the 1K block, any 1K boundary from `C000` to `FC00`. The default is `F800`. A 48K Vector machine uses `D800` |
| `speed` | The processor speed that the board reports to the guest, `4mhz` (the default) or `2mhz`. This setting does not change the processor |
| `ready` | The drive-ready status. `forced` (the default) is true for any selected drive. `drive` is true only with a disk in the drive |
| `interrupt` | The interrupt jumper, for the interrupt on each sector. The default is `none`. Vector software does not use it |

The units are `drive0` to `drive3`, and the boot PROM reads `drive0`. A disk image holds 275-byte
slots, 16 on a track, 77 tracks, with no file header. A file of 338800 bytes has one side. A file up
to 127 bytes longer also has one side, and these bytes stay as they are. A file of any other size
mounts with two sides and grows when a program writes to it. You supply the disk image.

**Boot a disk with a `vgzcb` board.** Vector CP/M needs a Vector Monitor at `E000` and RAM up to
`DFFF`. The `B` key of Monitor 4.3 boots the Dual-Mode board, so use the `G` key for this board. With
`builtin:vgmon40` in the socket, the `B` key boots this board.

1. Put this machine file next to your disk image, and name the image `mydisk.vgi`:

   ```toml
   [machine]
   name    = "vg-micropolis"
   startup = ["RUN 0"]

   [display]
   focus    = true
   keyboard = "console"

   [[board]]
   type     = "vgzcb"
   id       = "cpu0"
   clock_hz = 4000000

     [[board.socket]]
     at    = E000
     mount = "builtin:vgmon43"

   [[board]]
   type = "vgfwii"
   id   = "fw0"

     [board.unit.keyboard]
     connect = "console"

   [[board]]
   type = "memory"
   id   = "mem0"

     [[board.region]]
     type = "ram"
     at   = 0
     size = "56K"

   [[board]]
   type = "vgmdc"
   id   = "mp0"

     [[board.drive]]
     unit  = 0
     mount = "mydisk.vgi"
   ```

2. Start altairsim with this file.
3. Type `GF800` and press Enter at the `Mon>` prompt. The disk boots to the `A>` prompt.

**Some Vector disks print to serial port A of a Bitstreamer II, at port `02`, and not to the
Flashwriter.** These disks show nothing on this machine. To boot one, do these steps:

1. Remove the `[board.unit.keyboard]` table from the `vgfwii` board. Only one unit can hold the console.
2. Add a `vgbsii` board, and set `connect = "console"` on its unit `a`.
3. Move the ports of the `vgzcb` board, as the section on that board shows.
4. Put `builtin:vgmon40c` in the socket. This Monitor uses serial port A.
5. Type `B` at the `Mon>` prompt.

**Put a disk in `drive0` before you boot.** With an empty drive, the boot PROM waits for a sector
that never comes, and the guest prints nothing.

### `polysd`: PolyMorphic Systems single-density disk controller

**Three 5¼-inch drives for the PolyMorphic 8813, the 8810 and the POLY 88.** The board has no jumpers. Its
ports are `20` to `2F`, and it interrupts on `VI5` at each sector. The processor moves each byte.

**The built-in `poly8813` machine has this board.** Its `polycpu` board has monitor 4.0 and
the disk ROMs of version 7.5. The `polyvti` board is at `1800`, and 56K of RAM starts at `2000`. The drives start
empty, and you supply the disk. With no disk, the screen shows `(Error 0306)`. The machine also has the
`hostbridge` board, `hb0`, at port `B0`. Its folder is the folder that you started altairsim in.

The units are `drive0` to `drive2`. PolyMorphic's software calls them 1 to 3.

Boot PolyMorphic's Exec. The system disk `EXEC961.PM` is in the PolyMorphic folder for the 8813 on
[deramp.com](https://deramp.com/downloads/polymorphic/). Save this machine file as `exec.toml`, in the
folder that has the disk:

```toml
[machine]
name = "exec"
base = "poly8813"

[[board]]
id = "sd0"

  [[board.drive]]
  unit  = 0
  mount = "EXEC961.PM"
```

1. Type `altairsim exec.toml`. After a few seconds, the screen shows this:

   ```
   (Exec 96 11/23/82- Top of RAM is FFFF)
   $
   ```

2. Type `LIST` and press Enter at the `$` prompt. Exec lists the files. When the screen is full, the
   list stops. Press a key to continue.
3. Type `BASIC` and press Enter. BASIC starts and prints its own prompt, `>`.

The machine runs at the speed of the real 8813, 1.8432 MHz. To run it as fast as your computer can, add
this to the machine file:

```toml
[[board]]
id = "cpu0"
clock_hz = 0
```

Do not set a faster crystal, such as `4000000`. The disk ROM counts instructions while it waits for a
sector, so at a faster crystal it prints `(Error 0302)`.

To change the disk while the machine runs:

1. Press `Ctrl-E` to go to the monitor.
2. Type `MOUNT sd0:drive0 "other.pm"`.
3. Type `RESET`, and then `RUN 0`. The ROM boots the new disk.

A disk image has 89,600 bytes: 35 tracks, 10 sectors and 256 bytes, on one side. It holds only the data.
The board makes the sector header and the checksum. An empty file is a blank disk, and it grows as the
guest writes to it. If a guest writes a header or a checksum that is not the standard one, the board
keeps the data. The monitor then prints one message for that disk.

The Bootmod ROM also reads this controller, with the command `BO P`. The section on `polycpu` shows how to
use that ROM.

The 8813 was also sold with a double-density controller. The section on `polydd` describes it, and the
built-in `poly8813dd` machine has it.

### `polydd`: PolyMorphic Systems 5¼-inch double-density disk controller

**Three 5¼-inch drives for the PolyMorphic 8813 and the 8810.** The real board has its own Z80
and ROM. The host sees only 768 bytes of the board's memory, at `1C00` to `1EFF`. It writes a command
there, and the board writes the answer there. The board has no ports and no interrupt.

altairsim does not run the board's Z80. It does what the board's ROM does with each command. Because of
this, a host program that sends its own Z80 code to the board gets error `0A`.

**The built-in `poly8813dd` machine has this board.** Its `polycpu` board has monitor 8.1 and the disk
ROMs of version 8.1. These ROMs do not read the single-density board, `polysd`. The `polyvti` board is
at `1800`, and 56K of RAM starts at `2000`. The drives start empty. With no disk, the screen shows
`(Error 0306)` after about 20 seconds. The machine also has the `hostbridge` board, `hb0`, at port `B0`.

The units are `drive0` to `drive2`. PolyMorphic's software calls them 1 to 3.

A two-sided disk image has 358,400 bytes: 35 cylinders, 2 sides, and 20 sectors of 256 bytes on each
track. It holds only the data, in the order of the sector numbers. The board makes the checksum. An image of
358,400 bytes is a formatted disk. A shorter file of whole sectors also mounts, and it grows as the guest
writes to it. A sector past its end reads as error `02`.

**Three settings match the board to its drives.** They are straps on the real board, and they apply to all
three drives.

| Setting | Values | What it does |
|---|---|---|
| `sides` | `2` (default) or `1` | Sets the sides of the drives. A one-sided disk has 700 sectors, and its image has 179,200 bytes. |
| `tracks` | `35` (default) or `77` | Sets the tracks on each side. `77` is for the Micropolis 1015 MOD II, a one-sided drive. Its disk has 1540 sectors, and its image has 394,240 bytes. |
| `timing` | `slow` (default) or `fast` | Selects the drive table at `1C0D` for two-sided drives with 35 tracks. The disk works at the same speed with each value. |

A real board with no straps has two sides, 35 tracks and fast timing.

Set `sides = 1` for a one-sided disk. With `sides = 2`, its image mounts as a two-sided disk that is not
full, and it grows when the guest writes past its end.

To use a one-sided disk on the `poly8813dd` machine, put the setting in a machine file:

```toml
[machine]
name = "exec-ss"
base = "poly8813dd"

[[board]]
id    = "dd0"
sides = 1

  [[board.drive]]
  unit  = 0
  mount = "one-sided.pm"
```

To change `sides` or `tracks` at the monitor, first remove the disks with `UNMOUNT`. Type `POWER` after
the change, because the board reads the straps at power-on.

The sectors of a single-density disk are the first 350 sectors of a double-density disk. Make a
double-density Exec disk from `EXEC961.PM`, the system disk in the section on `polysd`:

1. Copy `EXEC961.PM` to `EXEC961DD.PM`.
2. Add zeros to the end of `EXEC961DD.PM` until it has 358,400 bytes. On macOS or Linux, type
   `head -c 268800 /dev/zero >> EXEC961DD.PM`. On Windows, type
   `fsutil file seteof EXEC961DD.PM 358400`.

Boot Exec from the new disk. Save this machine file as `exec-dd.toml`, in the folder that has the disk:

```toml
[machine]
name = "exec-dd"
base = "poly8813dd"

[[board]]
id = "dd0"

  [[board.drive]]
  unit  = 0
  mount = "EXEC961DD.PM"
```

1. Type `altairsim exec-dd.toml`. After a few seconds, the screen shows this:

   ```
   (Exec 96 11/23/82- Top of RAM is FFFF)
   $
   ```

2. Type `LIST` and press Enter at the `$` prompt. The list starts with these lines. The disk now
   has 1400 sectors:

   ```
   Disk 820292 G has 32 files on it.
   347 sectors in use, 5 deleted, 1053 sectors free.
   ```

The machine runs at 1.8432 MHz. Add `clock_hz = 0` to `cpu0`, as in the section on `polysd`, to run it
as fast as your computer can.

To change the disk while the machine runs:

1. Press `Ctrl-E` to go to the monitor.
2. Type `MOUNT dd0:drive0 "other.pm"`.
3. Type `RESET`, and then `RUN 0`. The ROM boots the new disk.

### `dcdd`: MITS 88-DCDD

The **8″ hard-sector floppy controller**. It has up to sixteen drives, and three ports at `08`,
`09` and `0A`. **CP/M booted from this board**, and `default` has one.

It can also use the **8 MB medium**, a large format that the same controller can address. You
supply the image. The package has no 8 MB disk.

Its status bits are **inverted**, as on the 88-SIO. A clear bit means "ready". The `interrupt`
strap sets where the board's interrupt goes.

**The machine must run at 2 MHz, or at full speed.** The software for 8″ disks (Disk BASIC,
Altair DOS, CP/M) reads and writes two bytes each time through its loop, and it times the second
byte for a 2 MHz processor. At full speed, the board keeps the same 2 MHz time as the processor,
so the disk works. With a faster `clock_hz`, the software reads each byte before it arrives, as on
a real Altair with a fast processor, and the disk does not work. The boot PROM then prints `C`
again and again.

The disks chapter describes this board: the formats, how to mount a disk, write protection, and
the track buffer, which is why you go back to the `A>` prompt before you stop the machine.

### `mds`: MITS 88-MDS

The **5¼″ minidisk** controller, with four drives. **It has the same registers as the DCDD**, so
a program for one board drives the other. The drives are different:

| | `dcdd` | `mds` |
|---|---|---|
| Spindle | 360 RPM | **300 RPM** |
| Byte time | 32 µs | **64 µs** |
| Motor | always turning | **stops after 6.4 seconds** |

The minidisk motor does not turn all the time. It starts, and if nothing uses the drive, it
stops again. The software must handle this. To see it do that, set `motor` to `real`. The
default is `free`: the motor is always at speed, with no wait. The DCDD has no such setting,
because its motor never stopped.

**You supply the minidisk image.** The `minidisk` machine boots its PROM, but the package has no
5¼″ image, so the drives start empty.

#### It cannot be in the same machine as a `dcdd`

**The two boards use the same three ports.** This is the MITS address map. A real Altair with
both boards would have them both on the data bus at the same time. If you add both here, the bus
view names the conflict. Use one or the other.

### `fdcplus`: FarmTek FDC+ serial drive and 1.5 MB floppy

The FDC+ is a modern board that replaces the 88-DCDD and the 88-MDS. Its drive type switches
select what it does. This board does three drive types: **5**, the 1.5 MB floppy (see
[The 1.5 MB floppy](#the-15-mb-floppy-drive-type-5) below), and **6** and **7**, the serial drive.

In its **serial drive**
mode it has no disk drive. A **drive server** on another computer keeps the disk images, and the
board gets a whole track at a time over a serial line. To the software, the board is an 88-DCDD
or an 88-MDS, so CP/M and the boot PROM work as they are.

Use it to use the images on a drive server, to share one set of images between the simulator
and a real FDC+ Altair, or to test a drive server.

| Property | What it sets |
|---|---|
| `drivetype` | `7`: the server's disks are 8″ disks, including the 8 MB disk. `6`: they are minidisks. `5`: the 1.5 MB floppy, below. The board reads this at power-on, as the real switches are read. |
| `connect` | The drive server. `CONNECT fdc0:line` sets it too. |
| `baud` | The speed of the serial line: 9600, 19200, 38400, 57600, 76800, 230400, 403200 or 460800. Set the same speed on the server. The default is 403200, the fastest reliable speed. |
| `port` | `08`, or `80`. The board uses four ports. |

**The server mounts the images, not the simulator.** `MOUNT` on `fdc0:line` gives an error. A
drive that has no image on the server is not ready, as an empty drive is.

**Do not run the machine at full speed.** A guest counts instructions to measure time, and CP/M
stops looking for a sector after 1.4 seconds of its time at 2 MHz. At full speed, that is a few
milliseconds, and a track takes longer than that to arrive. A faster crystal is possible if the
line is fast too: 10 MHz with 230400 baud works, and 38400 baud needs 2 MHz.

To use a server on `/dev/cu.usbserial-AL009KFH` at 38400 baud in the `default` machine:

```
altairsim> BOARDS REMOVE dsk0
altairsim> BOARDS ADD fdcplus fdc0
altairsim> SET cpu0 clock_hz=2000000
altairsim> SET fdc0 baud=38400
altairsim> CONNECT fdc0:line serial:/dev/cu.usbserial-AL009KFH
altairsim> RUN FF00
```

The `default` machine's `dcdd` uses the same ports, so remove it first. On Windows, the device is
a name such as `serial:COM3`. `CONFIG SAVE` saves the machine to a file, so that you do the
setup only once.

A slower line makes a slower disk. At 38400 baud, a track takes about one second. When the machine
is not using the disk, the board writes changed tracks back to the server after about one second.
It also writes them back before a `DISCONNECT`, a `POWER`, or when you quit.

**If nothing comes after `RUN FF00`, the server did not answer.** The boot PROM has no time
limit: it waits until the drive is ready, and the drive is ready only when the server answers.
A real FDC+ does the same. To see what the line does, turn on the board's `error` debug flag:

```
altairsim> SET fdc0 DEBUG=error
```

It reports a server that does not answer (one time, and again when it answers), a track with a
bad checksum, a track that did not arrive in full, and each write that the server did not take.
The `link` flag shows the same, and also each request and each track. The debugging guide
tells you where the reports go.

#### The 1.5 MB floppy (drive type 5)

With `drivetype = 5`, the FDC+ runs a high-density floppy drive in a format of its own: each
track is **one sector of 10,240 bytes**, on both sides of the disk. A disk holds **1,525,760
bytes**, five times an Altair floppy. The board has four drives, `drive0` to `drive3`, and you
put a disk image in one with `MOUNT`. The serial line is not used.

**A stock Altair boot PROM boots this disk.** The PROM cannot read a 1.5 MB disk. But when the
PROM asks for a sector, the FDC+ gives it a sector of its own. That sector holds a short loader,
and the loader reads the real disk. So `RUN FF00` works with the DBL PROM of the `default`
machine.

**The machine must run at 2 MHz, or at full speed.** The CP/M for this disk moves a track with no
handshake: it reads a byte every 17 µs, slightly slower than the disk, and writes one every 14
µs, slightly faster. Those are 2 MHz loops. At full speed, the board keeps the same 2 MHz time as
the processor, so the disk works. With a faster `clock_hz`, CP/M reads bytes before the disk has
sent them, as on a real Altair with a fast processor, and the disk does not work.

To boot a CP/M disk image for this drive in the `default` machine:

```
altairsim> BOARDS REMOVE dsk0
altairsim> BOARDS ADD fdcplus fdc0
altairsim> SET fdc0 drivetype=5
altairsim> POWER
altairsim> MOUNT fdc0:drive0 CPM22-48K-HDF.dsk
altairsim> RUN FF00
```

The board reads `drivetype` at power-on, so `POWER` comes after it. A disk that is mounted
read-only is write-protected. The CP/M for this disk refuses to write to it, and CP/M then
shows `Bdos Err On A: Bad Sector`.

### `hdsk`: MITS 88-HDSK Datakeeper

A **hard-disk controller**, the "Datakeeper". CP/M boots from it when it does not boot from a
floppy disk. It is a separate controller with a **command and handshake protocol** and four
**256-byte page buffers**. Unlike the floppy disk boards, **it moves whole sectors for you**. It
does not shift bits in real time. It has eight ports, default `A0`–`A7`.

The **HDBL** boot PROM at `FC00` reads the descriptor page of the disk and starts the system.
With a CP/M 2.2 disk image mounted, you get an `A0>` prompt. The disk is **read/write**, and
CP/M saves to it.

### `versafloppy`: SD Systems VersaFloppy I & II

The **soft-sector floppy controller** of SD Systems, built on a **Western Digital FD177x**. It
is the board that boots **SDOS**, a CP/M-compatible system, on an SBC-200.

**One board type covers both versions.** `variant` selects the version:

- **`vfii`** (the default): the double-density VersaFloppy II, with an **FD1791**
- **`vfi`**: the single-density VersaFloppy I, with an **FD1771**

The two versions differ only in the controller chip and a few control bits. They have the same
eight ports (default `60`) and the same drivers. Neither version has a boot PROM. The boot BIOS
is in a separate PROM, which is the onboard socket on an SBC-100/200.

Add a `vfii`, mount an 8″ double-density SDOS disk, and use the **DDBIOS** of the SBC-200. The
disk commands of the monitor then work: **`C`** boots SDOS, and **`R`** and **`W`** read and
write sectors.

#### It checks the density

The density bit of port `63` must agree with the density of the track, as on the hardware. A
read at the wrong density ends in **Record Not Found**, and a seek with verify ends in Seek
Error. The DDBIOS finds the type of a disk this way: it reads an address at double density
first, then at single density. A single-density disk boots, and a double-density disk boots as
before.

#### It cannot format a blank disk

The `Z` command **formats** a disk. On this board, it cannot make a disk from nothing. A disk
image holds only the data. It has none of the gaps and address marks that a real format writes
between the sectors, so a low-level format has nothing to write. The controller reports a WRITE
FAULT. Mount a disk that already has a format, and reads and writes work. For a new SDOS disk,
copy a disk that is already formatted. The iCOM board has the same limit. The Cromemco boards
(below) can format a blank disk.

### `tarbell`: Tarbell #1011 single-density floppy

The **Tarbell Electronics #1011** (July 1977) was the S-100 floppy interface that booted CP/M on
many Altair and IMSAI machines. It is a **Western Digital FD1771** soft-sector controller with
eight ports, default `F8`. Unlike the VersaFloppy, it has **its own 32-byte boot PROM**, so you
do not type a boot command.

Turn the machine on with a disk in drive 0, and the machine boots itself. RESET puts the PROM at
address `0000`, over the bottom of memory. The PROM reads the first sector from the disk. When
the loaded code runs, the PROM switches off, and CP/M starts. The `tarbell` machine has this
board. Mount a CP/M disk in drive 0, and you get the `A>` prompt with no monitor first. With no
disk in the drive, the PROM has nothing to load, and it stops. Put a disk in and reset.

The `bootstrap` switch turns the PROM off. The board is then a plain disk controller, for a
machine that boots in a different way. It has four drives, which the software selects. The disks
are 8″ single density, with 128-byte sectors. The board recognizes a disk by the size of its
image.

### `tarbelldd`: Tarbell #2022 double-density floppy

The **#2022** (1979–80) is the #1011 with a **Western Digital FD1791**, which reads **double
density** as well as single density. It boots in the same way, with the same boot PROM and the
same `F8` ports. It boots from a **mixed-density** disk: the first track is single density, so
that the boot PROM can read it, and the other tracks are double density. The `tarbelldd` machine
boots CP/M 2.2 from a disk of this kind.

This board does everything that the `tarbell` does. It adds double density, and a **DMA
register** at port `FD`. With DMA, the board moves data to memory itself, without the processor.
Use this board for a double-density Tarbell image, and the `tarbell` for a single-density image.
The board recognizes the two kinds by the size of the image.

The board checks the density. The density bit of `OUT FC` must agree with the density of the
track, as on the hardware, and a read or a write at the wrong density gives **Record Not Found**.
A mixed-density disk needs a boot loader that sets the bit for the double-density tracks. The
two double-density CP/M disks of the Tarbell example have one. A disk of your own with an older
loader, one that reads track 1 with the bit clear, does not boot: write its boot sector again
with a loader that sets the bit.

### `icom`: iCOM FD3712 / FD3812 8″ floppy

An **8″ floppy controller** of a different kind. Like the Datakeeper, it uses **commands and a
handshake**. It does not shift bits. It holds a whole sector, and the processor moves the bytes
through two ports (default `C0`–`C1`). The disk driver of the operating system is in a **boot
PROM** in high memory. One board covers both iCOM versions: the single-density **FD3712**, and
the double-density **FD3812**. The FD3812 disk is mixed density, with a single-density track 0
and double-density tracks after it. The board recognizes the two by the size of the image.

The `rom` property selects the PROM, and the PROM selects the system that boots:

- **`builtin:icom-fd3712-cpm`** (the default) boots **CP/M 2.2**, single density, from the PROM
  at `F000`.
- **`builtin:icom-fd3812-cpm`** boots **CP/M 2.23**, double density, also at `F000`.
- **`builtin:icom-fd3712-fdos`** boots iCOM's own **FDOS** from the PROM at `C000`. FDOS is not
  CP/M. It has a `!` prompt, and its own `LIST`, `EDIT`, `ASMB` and other commands.

The `icom` machine boots CP/M 2.2 as soon as you mount a disk. Reads and writes of a formatted
disk work. Like the other controllers here, it cannot format a **blank** disk from nothing.

### `disk1a`: CompuPro Disk 1A

The **CompuPro Disk 1A** (1984) is a floppy controller with an **NEC µPD765A** chip, a **DMA**
engine and a **boot EPROM**. It has four ports at `C0`–`C3`, and up to four drives. The board
moves each byte between the disk and memory itself, without the processor.

The boot EPROM holds sixteen 512-byte routines. The `routine` switch picks one, and RESET puts
it at address `0000`. Routine 0, the default, reads track 0 of drive 0 into memory at `0100`.
It then switches the EPROM off and starts the loader that it read. The `boot` switch turns the
EPROM off, for a machine that boots in a different way.

This machine file has this board, a Z80 processor, 64K of RAM and a **System Support 1**.
Save it as `disk1a.toml`, and start it with `altairsim disk1a.toml`:

```toml
[machine]
name    = "disk1a"
startup = ["RUN 0"]

[[board]]
type     = "z80"
id       = "cpu0"
clock_hz = 0

[[board]]
type = "ss1"
id   = "ss1"
base = 50

  [board.unit.serial]
  connect = "console"

[console]
strip7out = true
bsdel     = "bs"

[[board]]
type = "disk1a"
id   = "fd0"
port = C0

[[board]]
type           = "memory"
id             = "mem0"
fill           = "random"
honors_phantom = "read"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "64K"
```

The console is the serial port of the System Support 1. The machine starts the EPROM at once.
With no disk in drive 0, routine 0 tries again and again. To boot a CompuPro CP/M disk:

1. Press `Ctrl-E` to get the monitor.
2. Mount the disk in drive 0.
3. Run from `0000`.

```
altairsim> MOUNT fd0:drive0 "CCPM22.DSK"
altairsim> RUN 0
```

The board recognizes a disk by the size of its image. An 8″ CompuPro disk has a single-density
track 0, which the EPROM reads, and its other tracks can be double density. A disk can have one
side or two. A smaller image that has no known size is a blank disk. CompuPro's `FORMAT.COM`
formats it.

A blank disk needs `media`, which gives the diskette its size and sides. `8ds` is an 8″ disk with
two sides, and `5ss` is a 5.25″ disk with one side. Without `media`, the board refuses a blank,
and the error names the values to set. This command puts a blank 8″ two-sided disk in drive 1:

```
altairsim> MOUNT fd0:drive1 BLANK.DSK CREATE media=8ds
```

In a machine file:

```toml
[[board]]
id = "fd0"

  [[board.drive]]
  unit   = 1
  mount  = "BLANK.DSK"
  media  = "8ds"
  create = true
```

`create` makes the empty file `BLANK.DSK` if it is not there. The drive keeps its `media` when
`MOUNT` puts a different disk in it.

Three 5.25″ formats have 327,680 bytes, and two have 655,360 bytes. The board refuses an image
of these sizes, because the size does not tell it the format. Set `media` to the whole format,
such as `5ds-dd512` for two sides of 8 × 512-byte sectors. The error message names the values
that fit the image.

These things are not part of the board:

- **A 5.25″ disk boots from unit 2.** Routines 2 and 3 of the EPROM read it.
- **Only routines 0–3 run.** The other routines are for the 8086, 68000 and 32016 processors.
- **CompuPro CP/M 2.2Q does not run.** Its BIOS needs the 8088 of the CompuPro CPU 8085/88
  board.

### `disk1`: CompuPro Disk 1

The **CompuPro Disk 1** (1981) is the board that came before the Disk 1A. It has the same
**NEC µPD765A** chip, **DMA** engine and four ports at `C0`–`C3`, and up to four drives. Port 3
is different. On the Disk 1, bit 7 of port 3 is a serial line with no UART. A guest program
sends and receives each bit itself, with a delay loop for the timing.

The boot EPROM holds eight 256-byte routines. The `routine` switch picks one, and RESET puts it
at address `0000`. The built-in EPROM is a copy of a factory EPROM. Routines 4–7 are for the
8080, 8085 and Z80, and routine 4 is the default. Each reads the start of track 0 of an 8″ disk
in drive 0 into memory at `0100`, switches the EPROM off, and starts the loader. Each routine
passes a different console code to the loaded system:

| Routine | Console of CompuPro CP/M 2.2N |
|---|---|
| 4 | The Interfacer at `00`/`01` |
| 5 | An Interfacer at `10`/`11` |
| 6 | The serial channel of the System Support 1 |
| 7 | An Interfacer 3 or 4 at `10` |

Routines 0–3 are for the 8086 and do not run here.

This machine file has this board, a Z80 processor, 64K of RAM, a **System Support 1** and an
Interfacer I console. Save it as `disk1.toml`, and start it with `altairsim disk1.toml`:

```toml
[machine]
name    = "disk1"
startup = ["RUN 0"]

[[board]]
type     = "z80"
id       = "cpu0"
clock_hz = 0

[[board]]
type = "gsio"
id   = "if1"

  [board.unit.a]
  profile = "compupro-if2"
  connect = "console"

  [board.unit.b]
  data_port     = 02
  status_port   = 03
  dav           = 1
  tbmt          = 0
  inverter_gate = false

[console]
strip7out = true
bsdel     = "bs"

[[board]]
type = "ss1"
id   = "ss1"
base = 50

[[board]]
type = "disk1"
id   = "fd0"
port = C0

[[board]]
type           = "memory"
id             = "mem0"
fill           = "random"
honors_phantom = "read"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "64K"
```

The console is the first serial port of the Interfacer I, at ports `00`
and `01`, as the CompuPro CP/M 2.2N BIOS expects. To boot a CompuPro CP/M 2.2N disk:

1. Press `Ctrl-E` to get the monitor.
2. Mount the disk in drive 0.
3. Run from `0000`.

```
altairsim> MOUNT fd0:drive0 "CPM22N.DSK"
altairsim> RUN 0
```

To use the System Support 1 as the console, set routine 6 and move the console:

```
altairsim> SET fd0 routine=6
altairsim> CONNECT if1:a null
altairsim> CONNECT ss1:serial console
```

Each boot logs one line, `fd0: serial: a break on the line (no stop bit); nothing sent`. The
CP/M 2.2N BIOS sets bit 7 of port 3 to 1, and 1 holds the serial line at SPACING. Nothing is
connected to the line, so nothing is lost. To use the line, connect its `serial` unit:

```
altairsim> CONNECT fd0:serial telnet:2323
altairsim> SET fd0:serial baud=1200
```

Set `baud` to the rate of the guest's delay loop.

To format a blank disk, give its drive `media = "8ds"`, an 8″ disk with two sides. Without
`media`, the board refuses a blank, and the error names `8ss` and `8ds`. This command puts a
blank 8″ two-sided disk in drive 1:

```
altairsim> MOUNT fd0:drive1 BLANK.DSK CREATE media=8ds
```

In a machine file:

```toml
[[board]]
id = "fd0"

  [[board.drive]]
  unit   = 1
  mount  = "BLANK.DSK"
  media  = "8ds"
  create = true
```

`create` makes the empty file `BLANK.DSK` if it is not there. `FORMAT.COM` formats drive B
with two sides, and `STAT B:` reports a 1200K drive.

These things are not part of the board:

- **The board runs 8″ drives only.** A Disk 1 ran 5.25″ drives only after a change to the
  board's parts and wiring. The board refuses a 5.25″ disk image.
- **This machine file has no M-Drive/H RAM disk.** The 2.2N BIOS reports `0 M-Drive/H` and
  continues. To add one, see the `mdriveh` section below.

### `mdriveh`: CompuPro M-Drive/H

The **CompuPro M-Drive/H** (1982) is a RAM disk. Each board holds 512K of RAM. The board
decodes two I/O ports and no memory. The guest writes a 22-bit address to the address port,
and then reads or writes bytes at the data port.

| Port | OUT | IN |
|---|---|---|
| `C6` | Writes the byte at the address, then adds 1 to the address | Reads the byte at the address, then adds 1 to the address |
| `C7` | Loads one byte of the address. Three OUTs load it, high byte first | Not decoded. The bus reads `FF` |

The `port` property sets the base, and it must be even. Up to eight boards decode the same two
ports, and together they make one 4 MB disk. One `mdriveh` entry is the whole set, and
`boards = N` gives it N boards. An address on a board that is not there reads `FF`. The
CompuPro BIOS counts the boards with this behavior.

A bus reset keeps the RAM. The files on the RAM disk stay through a `RESET` and a reboot.
`POWER` fills the RAM again, per `fill` and `seed`, and the files are lost.

CompuPro CP/M 2.2N, on the `disk1` floppy controller, uses the board as drive `M:`. To add
one board to the `disk1.toml` machine file above, add this entry:

```toml
[[board]]
type = "mdriveh"
id   = "md0"
```

At cold boot the BIOS counts the boards, and its program `MFORM` formats drive `M:`:

```
CompuPro Systems 64K CP/M 2.2N
1 M-Drive/H

FORMATTING MEMORY DRIVE

A>
```

`M:` is a 508K drive with one board, and a 2016K drive with eight. After a `RESET`, `MFORM`
finds `M:` formatted and does not format it again. To give the set eight boards, type
`SET md0 boards=8` and then `POWER`.


### `mdsa` and `mdsad`: North Star MDS-A and MDS-A-D

The **North Star Micro-Disk System** was a 5¼″ hard-sector floppy system for 8080 and Z80
machines. The `mdsa` is the single-density controller of 1977. The `mdsad` is the
double-density controller of 1978, which also reads and writes single density.

**These boards have no ports.** Each one decodes a 1 K block of memory, from `E800` to `EBFF`.
A program gives a command when it reads an address in the block. The low byte of the address is
the command, or the data byte to write. A read of `EB90` on the `mdsa` starts the drive motors
and returns a status byte.

**A `DUMP` of the block gives commands to the board.** `DUMP` and `EXAMINE` read memory as the
processor does, and on this board a read is a command. `DISASM` and the debugger look at
memory without a read. They show the boot PROM, and `FF` for the other addresses.

Each board has its own **256-byte boot PROM** in the block. The `northstar` machine has an
`mdsa`, and the `northstardd` machine has an `mdsad`. The drives start empty, and you supply
the image. To boot a disk:

1. Start the `northstar` machine.
2. Mount the image in the first drive: `MOUNT fd0:drive0 <file>`.
3. Start the boot PROM: `RUN E900`.

| | `mdsa` | `mdsad` |
|---|---|---|
| Start the boot PROM | `RUN E900` | `RUN E800` |
| Drives | 3 | 4 |
| Density | single | single and double |
| Sides | 1 | 1 or 2 |
| The motors stop after (`motor = "real"`) | 3.2 seconds | 9.6 seconds |

**`drive0` is the drive that North Star software calls drive 1.** The units of a board start at
0, as on every controller. North Star DOS and the boot PROM start at 1.

The board recognizes a disk by the size of its image. An image holds only the data of each
sector:

| Format | Sectors | Bytes/sector | Sides | File size | Board |
|---|---|---|---|---|---|
| `sd` | 35 × 10 | 256 | 1 | **89,600** | `mdsa`, `mdsad` |
| `dd` | 35 × 10 | 512 | 1 | **179,200** | `mdsad` |
| `quad` | 35 × 10 | 512 | 2 | **358,400** | `mdsad` |

The boot PROM of the `mdsad` boots a double-density disk. To boot a single-density disk, use
the `mdsa`. The `mdsad` reads and writes a single-density disk in a drive that it does not
boot from.

An empty file is a blank disk. On the `mdsa`, a blank disk is single density. On the `mdsad`,
a blank disk gets its density from the first sector that the guest writes, which is what the
format command of the guest decides. On the `mdsad`, a file of any other size does not mount.
Set `media` on the drive to give the format.

One image has one density. The `mdsad` does not write a single-density sector to a
double-density image, and the monitor tells you when the guest tries. A write-protected disk
shows in the status byte of the board, so the guest knows before it writes.

`motor` works as it does on the `mds`. With `free`, the default, the motors run until the guest
stops them. With `real`, they stop after the time in the table, and the guest starts them again.
`interrupt` sets where the interrupt of the board goes. The board makes an interrupt at each
sector, 50 times a second, only when the guest arms it. North Star DOS and CP/M do not arm it.
`base` moves the block, but the boot PROM in the board is the standard part, which runs only at
`E800`.

#### Double-density North Star DOS and the memory at `2000`

Double-density North Star DOS keeps the track of drive 1 in the byte at `2000`. It reads that
byte before it writes it, and the boot PROM does not write it. If the byte is `80` or more, the
DOS moves the head to a wrong track, and the boot fails. A second `RUN E800` then boots,
because the DOS wrote the byte during the first boot.

The `northstardd` machine starts with all its memory at zero, so the first boot works. If you
add an `mdsad` to a different machine, set `fill = "zero"` on the memory board, or start the
boot two times. CP/M and single-density North Star DOS do not have this problem.

### `16fdc` and `64fdc`: Cromemco 16FDC and 64FDC

Cromemco's double-density floppy controllers. Each board has three things on it:

- a **Western Digital FD1793** floppy controller, for single and double density, with up to four
  drives. Its registers are at `30`–`34`.
- a **TMS 5501** console UART, unit `tty`, at `00`–`09`
- an **RDOS** boot PROM at `C000`. The 16FDC has 4K of RDOS 2.52. The 64FDC, from 1983, has 8K
  of RDOS 3.12, at `C000`–`DFFF`.

`OUT 40H` switches the PROM off, and RESET switches it on again. With the `bootstrap` strap on
(the default), RDOS boots the disk. With it off, RDOS gives its monitor prompt.

Both boards boot Cromemco **CDOS**. The package has no CDOS disk and no built-in machine for
these boards, so you add the board and supply the disk. **These boards can format a blank
disk.** Mount a blank image, and the guest's own format program writes the tracks.

RDOS boots drive A. To boot a different drive, set `boot_drive` to `B`, `C` or `D`. This sets the
boot-drive switches of the board. RDOS reads them for the automatic boot, and for its `B` command
when you give no drive letter:

```
altairsim> SET fdc0 boot_drive=B
```

In a machine file:

```toml
[[board]]
type       = "64fdc"
id         = "fdc0"
boot_drive = "B"
```

The boards check the density. Bit D6 of port `34` must agree with the density of the track, as
on the hardware, and a read or a write at the wrong density gives **Record Not Found**. A
5.25-inch double-density track that a program formats is recorded as double density. Both boards
use the same density bit at the same 250 kbit/s for 5.25-inch single and double density, so the
bit is the only thing that tells the two apart.

Port `04` bit D6 reads `0` on the 16FDC. On the 64FDC it always reads `1`. CDOS reads this bit
for each 8-inch drive: a `0` marks a PerSci drive, which CDOS homes with the `¬RESTORE` line of
port `04` (D3). The 64FDC has no such line, so CDOS homes its drive with the disk chip.

The boards are polled. They deliver no interrupts. The other switches of the boards are fixed:
the console has a preset baud rate, and RDOS boots from a floppy disk.

### `jadedd`: Jade Double D

The **Jade Double D** (Rev C, 1980) is a double-density floppy controller with its own **Z80**
processor, 2K of RAM and a **Western Digital FD1791**. The host processor never reaches the
FD1791. It sees 1K of the board's RAM through a window in its own memory, and it controls the
board through one port. The host writes a program or a command into the RAM, and the board's Z80
runs it and does the disk work. Jade's CP/M loads the board's program, DCM2, from the disk.

The board's Z80 runs on the board's own crystal: 4 MHz with 8″ drives, and 2 MHz with 5″ drives.
It runs only while the host processor runs. At the monitor, with the machine stopped, the board's
Z80 does not move.

| Setting | Values | What it does |
|---|---|---|
| `port` | `40`–`43` | The host port. The default is `43`, the port that the Jade software uses. |
| `window` | `E000`–`FC00`, on a 1K boundary | Where the host sees the board's RAM. The default is `E000`. |
| `phantom` | `true`, `false` | With `true`, the board pulls PHANTOM\* while the host reads the window. The window can then be over RAM that obeys PHANTOM\*. The default is `false`. |
| `interrupt` | `none`, `vi0`–`vi7` | The vectored interrupt line that the board pulls when its Z80 halts. The default is `none`. |
| `size` | `8`, `5` | The drive size. `8` runs the Z80 at 4 MHz, and `5` runs it at 2 MHz. The default is `8`. |

The host port has these bits:

| Bit | `OUT` | `IN` |
|---|---|---|
| D0 | `1`: the host has the RAM. `0`: the board has it. | `0`: the board's Z80 has halted. |
| D1 | Interrupt the board's Z80. While the host has the RAM, this bit also selects which 1K of the 2K is in the window. | Bit A10 of the window address. |
| D2, D3 | Not used. | Bits A11 and A12 of the window address. |
| D4–D6 | Not used. | Always `1`. |
| D7 | Reset the board's Z80, which starts at `0000`. | Always `1`. |

One `OUT` sets all three bits. `OUT 43 02` gives the RAM to the board and interrupts its Z80.
`OUT 43 80` gives the RAM to the board and starts its Z80 at `0000`. After a reset, the host has
the RAM.

`SHOW` gives the PC of the board's Z80, and whether the Z80 runs, has halted, or is stopped
because the host has the RAM:

```
altairsim> BOARDS ADD jadedd fd0
fd0: jadedd added
altairsim> MOUNT fd0:drive0 CPM22DD.DSK
fd0:drive0: mounted CPM22DD.DSK
altairsim> SET fd0 interrupt=vi2
altairsim> SHOW fd0
```

`SHOW fd0` prints this line after the settings:

```
  board Z80  PC 0000  stopped  RAM held by the host
```

The board has up to four drives. It recognizes a disk by the size of the image:

| Image size | Disk |
|---|---|
| 489,728 bytes | A Jade double-density disk. Track 0 is single density, and tracks 1–76 are double density, with 50 sectors. |
| 259,328 bytes | A Jade single-density disk. Track 0 and tracks 2–76 are single density. Track 1, the system track, is double density. |
| 256,256 bytes | An IBM 3740 single-density disk. |
| Smaller | A blank disk. The guest can format it. |

The board refuses an image of any other size. The board checks the density. A read at the wrong
density gives **Record Not Found**, as on the hardware.

This machine file boots Jade CP/M 2.2. Save it as `jadedd.toml`:

```toml
[machine]
name    = "jadedd"
startup = ["RUN F000"]

[[board]]
type     = "8080"
id       = "cpu0"
clock_hz = 0

[[board]]
type = "2sio"
id   = "sio0"
port = 10

  [board.unit.a]
  connect = "console"
  baud    = 9600

  [board.unit.b]
  connect = "null"
  baud    = 9600

[[board]]
type = "fp"
id   = "fp0"

[[board]]
type   = "jadedd"
id     = "fd0"
port   = 43
window = E000
size   = "8"

[[board]]
type    = "hostbridge"
id      = "hb0"
port    = B0
hostdir = ""

[[board]]
type = "memory"
id   = "mem0"
fill = "random"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "56K"

  [[board.region]]
  type  = "rom"
  at    = F000
  mount = "builtin:ddboot-2sio"

[console]
bsdel = "bs"
```

The machine has an 8080 processor, 56K of RAM, an 88-2SIO, this
board, and a boot PROM, **DDBOOT-2SIO** (`builtin:ddboot-2sio`), at `F000`. The PROM is in the
host's memory, not on the board. It starts the board's Z80, which reads CP/M from drive 0. The CP/M BIOS on Jade's
disks uses the PROM's console routines, so the PROM stays in memory while CP/M runs.

The console is channel A of the 88-2SIO at port `10`. Jade's own PROM, `builtin:ddboot`, reads a
console at ports `00` and `01`. Jade marked those ports as the places to change for the owner's
console board. `builtin:ddboot-2sio` is Jade's PROM, changed at those places for the 88-2SIO. No
other byte of the PROM is different. To boot CP/M:

1. Type `altairsim jadedd.toml`. With no disk in drive 0, the PROM prints `INSERT SYSTEM DISKETTE` and
   waits.
2. Press `Ctrl-E` to go to the monitor.
3. Type `MOUNT fd0:drive0 JADE20K.DSK`, with the name of your Jade system disk.
4. Type `RUN`. The PROM reads the drive again and boots CP/M:

```
JADE COMPUTER PRODUCTS
20K CP/M 2.2 DDBIOS2


A>
```

A disk with a 56K system prints `56K CP/M 2.2 DDBIOS2`.

Jade's `FORMAT` program makes a new disk. The CP/M BIOS on the 56K disk has two drives, A: and
B:, so put the new disk in drive B. `FORMAT` reads each answer as a line, so press Return after
each one. To make a double-density disk that boots:

1. Press `Ctrl-E` to go to the monitor.
2. Type `MOUNT fd0:drive1 NEW.DSK CREATE`, with the name of the new disk.
3. Type `RUN` to go back to CP/M.
4. Type `FORMAT`.
5. Type `B` at `Select DRIVE to be FORMATTED:`.
6. Type `1` at `ENTER Function NUMBER:`. `FORMAT` formats the disk and asks for the next function.
7. Type `4`, then `A` at `READ System from DRIVE:`. `FORMAT` reads the system tracks of drive A.
8. Type `5`. `FORMAT` writes the system tracks to drive B.
9. Press `Ctrl-C` to go back to `A>`.

Function `2` makes a Jade single-density disk, and function `3` makes an IBM 3740 disk. `FORMAT`
can also reformat a disk to a different layout. The image file then changes to the size of the
new layout, so the next `MOUNT` reads the disk correctly.

These things are not part of the board:

- **The serial port.** The board's EIA output is not connected. DCM2 sends list output there, and
  that output is lost.
- **Two-sided disks.** Each drive has one side.
- **The 24-bit address mode.** The window is in the 16-bit address space.
- **The debugger on the board's Z80.** `BREAK`, `STEP` and `REGS` work on the host processor only.

### `dualsd`: S100Computers Dual SD

A **modern** disk controller among the period boards. The S100Computers Dual SD board puts **two
microSD cards** on the S-100 bus as drives with 512-byte sectors, and a Z80 machine runs **CP/M
3** from them. Like the iCOM and the Datakeeper, it uses **commands and a handshake**. It has
two ports (default `80`–`81`), and a microcontroller on the board does the card I/O. Each SD
card is one CP/M drive. The **socket** of the card gives the drive letter: socket 1 is A:, and
socket 2 is B:.

**It has no boot PROM.** The monitor on the processor board boots it. For this reason, this
machine file has three main boards: a `z80` for the processor, the `v2z80rom` monitor EEPROM,
whose `I` command reads CP/M 3 from the card, and this controller. Save it as `dualsd.toml`:

```toml
[machine]
name    = "dualsd"
startup = ["RUN F000"]

[console]
bsdel = "bs"

[[board]]
type     = "z80"
id       = "cpu0"
clock_hz = 0

[[board]]
type = "v2z80rom"
id   = "rom0"

[[board]]
type    = "propio"
id      = "con0"
connect = "console"

[[board]]
type = "dualsd"
id   = "sd0"
port = 80

[[board]]
type = "fp"
id   = "fp0"

[[board]]
type    = "hostbridge"
id      = "hb0"
port    = B0
hostdir = ""

[[board]]
type = "memory"
id   = "mem0"
fill = "random"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "64K"
```

Start it with `altairsim dualsd.toml`, type `I` at the `->` monitor prompt, and CP/M 3 starts
at `A>`.

**Mount a card in both sockets.** The CP/M 3 boot ROM checks that each socket has a card before
it starts. With a card in socket 1 only, the loader boots and then stops. Put the bootable
system card in socket 1, and a blank card in socket 2.

A card is a raw **`.img` file, with a `.geo` file beside it** that gives the true size of the
card. The `.img` can be **shorter** than the card, with only the live file system in it. Every
sector after its end reads as an erased card does, as all `FF`. For this reason, a card that is
hundreds of megabytes on real flash can be a few megabytes here. `MOUNT … CREATE` makes a
**blank** data card, an empty `.img` and its `.geo`, for the guest to format. A *bootable* card
must come from a real image, because nothing can make its system tracks. You supply the images.

**The board refuses an image that has no `.geo`.** The `.geo` has the same name as the image, and
it is in the same folder. It is a text file. This line in it gives the size of the card in
512-byte sectors:

```
sectors 15616
```

Type this command to make a blank card of that size, with its `.geo`:

```
altairsim> MOUNT sd0:drive1 blank.img CREATE format=dualsd
```

### `dualide`: S100Computers IDE-AB (CompactFlash)

The other half of the same S100Computers board. The Dual SD part drives microSD cards. The
**IDE-AB** part drives **two CompactFlash cards**, through an 8255 parallel port that connects
to the IDE bus of a CF card (default ports `30`–`34`). Its two cards are CP/M drives A: and B:,
and it boots the same **CP/M 3**. It stores data on a card in the same layout as the SD part, so
**a card image works on both boards**.

**It has no boot PROM** either. This machine file has the `z80`, the `v2z80rom` monitor EEPROM
and this controller:

```toml
[machine]
name    = "dualide"
startup = ["RUN F000"]

[console]
bsdel = "bs"

[[board]]
type     = "z80"
id       = "cpu0"
clock_hz = 0

[[board]]
type = "v2z80rom"
id   = "rom0"

[[board]]
type    = "propio"
id      = "con0"
connect = "console"

[[board]]
type = "dualide"
id   = "ide0"
port = 30

[[board]]
type = "fp"
id   = "fp0"

[[board]]
type    = "hostbridge"
id      = "hb0"
port    = B0
hostdir = ""

[[board]]
type = "memory"
id   = "mem0"
fill = "random"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "64K"
```

At the `->` monitor prompt, the **`P` command** (not the `I` of the Dual SD) reads CP/M 3 from
CompactFlash drive 0, and CP/M starts at `A>`.

The cards are the same as on the Dual SD board: a raw **`.img` with a `.geo` file beside it**.
The board refuses an image that has no `.geo`.
The image can stop after the live file system, with `FF` after its end. `MOUNT … CREATE` makes a
blank data card, and a bootable card must come from a real image. For the **whole board** at
once, add the `dualsd` board of the Dual SD machine file to this one. CompactFlash is then A: and
B:, and microSD is C: and D:, with one CP/M 3 system on all four drives.

## Video and display

Boards that show a picture in a window.

Each video board opens its own window. `[display]` in the configuring chapter sets which window
gets the keyboard, and how the picture looks.

**Closing a video window stops the machine. It does not quit the program.** The close box does
what `STOP` does. The guest stops at an instruction boundary, and you get the monitor prompt,
with the machine where it was. `RUN` continues in the same window. `QUIT` leaves the program.

A window that you close at the monitor prompt stays closed until the next `RUN`. The monitor
command `DISPLAY CLOSE` closes all of altairsim's windows in the same way. It does not change
the guest.

Under `--mcp`, the close box closes only its window, and the guest does not stop. The window
stays closed until the next `run`, `start` or `step`.

### The window size: the `width` property

Every video board, such as the VDM-1, the Dazzler or the PolyMorphic VTI, has a **`width`**
property. It sets the width of the window in pixels. `auto`, the default, makes the window about **half as wide as
the screen**. A number such as `width = 1024` asks for that many pixels. **The height follows
from the shape of the board's picture.** With the default look, the program draws each pixel of
the board as a whole number of screen pixels, so that the picture stays sharp. A thin dark
border fills the rest. With the period look (`[display] crt = true`), the picture fills the
width that you asked for, because a soft picture has no square pixels to keep sharp. A width
that is too big for the screen is made smaller.

The built-in `terminal` window (see the serial chapter) sets its size in the same way, with a
`width=` option in its connect string, not a board property.

`width` is a property of the board, not of `[display]`. On real hardware, each board had its own
video output and could drive its own monitor. The same is true here. Add a VDM-1 and a Dazzler
to one machine, and you get two pictures in two windows. The keyboard is still shared. Whichever
window you type in, the keys go to the machine.

### A stopped machine's window does not redraw

The window stays live when the machine is stopped. You can move it, and you can close it. If you
close it at the monitor prompt, `RUN` opens a new one the next time a program draws. A stopped
machine does **not** redraw the picture, because the running machine draws it. This has two
results:

- **A change such as `SET vdm0 video=reverse` does not show** until you type `RUN` again. The
  program keeps the setting, but nothing redraws the screen until the machine runs.
- **The cursor does not blink** while the machine is stopped. To see it blink, use `sol20`,
  where SOLOS runs in a loop and does not halt.

### `vdm1`: Processor Technology VDM-1

**Memory-mapped video.** A 1K screen of **16 rows by 64 columns** is in the machine's own
address space, at `CC00` by default. A program puts a character on the screen when it *stores a
byte*. It needs no port and no driver. For this reason, the board is fast, and it needs no
`CONNECT`, because the screen is memory.

One port (default `CC`) does the rest. A write to it sets which row is at the top of the screen.
This is how the VDM-1 scrolls: the text does not move, but the window on it does. A read of the
port gives two timing bits. The software uses them to avoid writing while the beam draws.

Bit 7 of each byte is the **cursor and blink** flag, not part of the character. For this reason,
the board draws 128 characters from a real character ROM, not 256.

The `sol20` machine uses it, with the SOLOS monitor as its driver.

### `dazzler`: Cromemco Dazzler

The **first color graphics board for the S-100 bus**. The VDM-1 shows text, and the Dazzler
shows a **picture**. It does this in the same way, from a **frame buffer in the machine's own
RAM**. You point the board at a block of 512 bytes or 2 KB, at any 512-byte boundary, and it
shows that memory on the screen. A program draws when it *stores bytes*, with no port in the
inner loop.

Two ports (default `0E` and `0F`) set the rest. The first turns the board on or off, and sets
where the frame buffer is. The second sets the format: the resolution, the size and the color.
This gives four modes: **32×32 or 64×64** elements in color or grey, and **64×64 or 128×128**
on/off elements, in **16 colors** or 16 greys.

A 64×64 picture is very small, so the board's `width` property (above) makes the window about the
size of a VDM-1 window.

### `dazzler2`: Cromemco Dazzler II

The Dazzler II is **a modern board**, not a period product. It works like the Dazzler: the same two
ports (`0E` and `0F`), the same four modes and the same picture. The difference is where the
picture is kept. The Dazzler reads its picture out of the machine's RAM. The Dazzler II keeps the
picture in **4 KB of RAM on the board**. It watches the processor's writes to memory, and it keeps
a copy of each one that is in its 4 KB window. The window starts at the address you set with
`OUT 0E`.

Use `dazzler2` to **test a program for a real Dazzler II**. The board shows what the real board
shows, and the Dazzler hides these things:

- The board RAM has no defined contents until the program sets the base. A program that draws its
  picture *before* `OUT 0E` shows random data. The `seed` property sets the data, so the same
  seed gives the same picture each time.
- The picture can be at an address that has no RAM in the machine, such as a ROM or an empty
  slot. The Dazzler shows nothing there.
- The board shows 2 KB of its 4 KB. The `page` property is `0` for the first half, or `800` for
  the second half. On the board, this is jumper P18 pins 31 and 32.
- A read of the status port (`IN 0E`) gives `0` in bits 0 to 5. The Dazzler gives `1`. A program
  that waits for the value `3F` can wait for ever.

The board does not model the second color map, the page bit set by the program, or the
joystick circuit that is also on the real board. The `d7a` board serves the joystick. For the
Cromemco games, use `dazzler`.

### `edacvs`: EDA Color Video & Sound Generator

A **color video and sound board** from Electronic Design Associates (1980). It has two chips. The
Texas Instruments **TMS9918A** makes the picture, with 16 colors and 32 sprites. The General
Instrument **AY-3-8910** makes the sound, with three tone channels, noise and an envelope.

The picture is in 16 KB of RAM on the board. The processor reaches that RAM only through the video
chip, so the board uses no memory addresses.

The board decodes four ports from `port` (default `80`, a multiple of 4):

| Port | `OUT` | `IN` |
|---|---|---|
| `80` | The number of a sound register | The value of that sound register |
| `81` | The value for that sound register | `FF` |
| `82` | A byte for the video RAM | A byte from the video RAM |
| `83` | The video registers and the video RAM address | The video status |

**The video chip.** Two bytes to port `83` set a video register: the value, then `80` plus the
register number. Two bytes also set the video RAM address: the low byte, then the high byte. Add
`40` to the high byte before a write. Each `IN` or `OUT` at port `82` then moves to the next address.

| Mode | Picture |
|---|---|
| Graphics I | 32×24 characters of 8×8 pixels. Each group of 8 characters has two colors |
| Graphics II | 256×192 pixels, with two colors for each 8 pixels of a line |
| Multicolor | 64×48 blocks, each in its own color |
| Text | 40×24 characters of 6×8 pixels, in two colors, with no sprites |

The `vdp` setting is the chip in the socket: `9918a`, the default, or `9918`. The `9918` is the
first version of the chip, and it has no Graphics II mode.

**The sound chip.** Write the register number to port `80`, then the value to port `81`.

**The interrupt.** The video chip can interrupt at the end of each picture, about 60 times a
second. The `interrupt` setting is the jumper of the real board: `none`, the default, or `vi0` to
`vi7`. The board has no jumper to the processor's interrupt line. A `vi` line needs a board that
answers for it, such as the `virtc`. The program must also set bit 5 of video register 1. An `IN`
from port `83` clears the interrupt. A program with no interrupt can read port `83` and test
bit 7, which is 1 at the end of each picture.

The pictures come 59.92 times a second at every processor speed, and also at full speed.

**The wait state.** `wait=true` adds one wait state to each access to the board. The real board has
jumpers for this, because it may need the wait state at 4 MHz. The default is `false`.

**Sound needs a crystal.** At full speed (`clock_hz = 0`, the default), the guest does not keep
real time, and the board plays nothing. The picture works at every speed. This example shows a
dark yellow screen and plays a tone of 440 Hz:

```
altairsim> BOARDS ADD edacvs cvs0
altairsim> SET cpu0 clock_hz=2000000
altairsim> DEPOSIT 0000 3E 80 D3 83 3E 81 D3 83 3E 0A D3 83 3E 87 D3 83
altairsim> DEPOSIT 0010 AF D3 80 3E FE D3 81 3E 07 D3 80 3E FE D3 81
altairsim> DEPOSIT 001F 3E 08 D3 80 3E 0F D3 81 C3 27 00
altairsim> RUN 0000
```

Press `Ctrl-E` to stop it. The first line of the program sets the video registers 1 and 7. The
other two lines set the sound registers 0, 7 and 8, then the program loops.

`SHOW <id>` gives the video mode, the registers of both chips, and the sound:

```
  video     blank, interrupt disabled
  vdp regs  00 80 00 00 00 00 00 0A   status 80, address 0000
  psg regs  FE 00 00 00 00 00 00 FE 0F 00 00 00 00 00 FF FF
  sound     -> playing
```

`blank` means that bit 6 of video register 1 is 0, and the window shows one color. The end of the
`sound` line tells you the state:

| The line ends with | Meaning |
|---|---|
| `-> playing` | The board makes a sound, or the guest wrote a sound register in the last half second of machine time. |
| `-> silent` | There is nothing to hear now. |
| `-> silent: the machine has no crystal (clock_hz = 0)` | The machine runs at full speed. Set `clock_hz`. |
| `-> no sound device` | The program cannot open a sound output on your computer, or this build has no sound. |

The `volume` setting sets how loud the board is on your computer, in dB, from `-40` to `24`. The
default is `0`. The guest cannot see the setting.

**Joysticks.** The sound chip has two parallel ports, A and B, on a connector of the board. The MSX
home computers use the same chip, and read two joysticks through these ports. The board can have an
**MSX joystick adapter** on that connector. The adapter is an add-on. It was not an EDA product, and
software for the board from 1980 does not know of it.

`joystick1` and `joystick2` select the device on your computer for each stick. The default is `none`.
With `none` for both, there is no adapter, and the two ports read `FF`.

| Value | The stick is |
|---|---|
| `none` | Nothing. The stick reads as centered, with no trigger pressed |
| `auto` | Gamepad 0 for `joystick1`, and gamepad 1 for `joystick2`. If that gamepad is not there, the keyboard |
| `keyboard` | The arrow keys, with Space for trigger A and `Z` for trigger B |
| A number | The gamepad with that number. `SHOW JOYSTICKS` lists them |

The keys move the stick only while the board's window has the keyboard. Set `[display] keyboard` to
`"none"`, or the same keys also go to the guest. In a machine file:

```toml
[machine]
base = "default"

[[board]]
type      = "edacvs"
id        = "cvs0"
joystick1 = "auto"
joystick2 = "1"

[display]
keyboard = "none"
```

A program reads a stick in three steps:

1. Write `BF` to sound register 7. This makes port A an input and port B an output, with the sound off.
   A program that also plays sound must keep bit 7 at 1 and bit 6 at 0 in each write to register 7.
2. Write `2F` to sound register 15 for joystick 1, or `5F` for joystick 2.
3. Read sound register 14. A bit is 0 while its switch is closed:

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| Switch | Always 1 | Always 1 | Trigger B | Trigger A | Right | Left | Down | Up |

An MSX stick has switches, not a range of positions. A direction is on when a gamepad's stick is more
than half of the way to that side. Two directions can be on at the same time.

This example reads joystick 1 and gives the four directions to the video chip as a color:

```
altairsim> BOARDS ADD edacvs cvs0
altairsim> SET cvs0 joystick1=auto
altairsim> SET DISPLAY keyboard=none
altairsim> DEPOSIT 0000 3E 07 D3 80 3E BF D3 81 3E 0F D3 80 3E 2F D3 81
altairsim> DEPOSIT 0010 3E 0E D3 80 DB 80 E6 0F D3 83 3E 87 D3 83 C3 14 00
altairsim> RUN 0000
```

Click in the board's window. The window is white while the stick is centered. It is gray for up,
magenta for down, light yellow for left and cyan for right. Press `Ctrl-E` to stop the program.

`SHOW <id>` has a line for each stick that is not `none`:

```
  joystick1 (auto)        -> keyboard  (no gamepad 0)
  joystick2 (1)           -> gamepad 1  (not present)
```

At power-on, the picture is blank and the sound is off. The `RESET` switch does not change the
board, because the real board has no connection to it.

The board does not model the external video input. The only device for the two parallel ports of the
sound chip is the joystick adapter. A change that a program makes in the middle of a picture shows in the whole picture.

### `cadzilla`: an HD63484 ACRTC graphics board

This board is **a new custom product based on period components**, not a period product. It
uses two real chips from the middle of the 1980s. The **Hitachi HD63484 ACRTC** is a CRT
controller with a *drawing processor* and up to 2 MB of its own frame memory. The **Brooktree
Bt453** is a RAMDAC: a color table of 256 entries, with three video DACs on one chip.

The VDM-1 and the Dazzler show a picture from the machine's RAM. The CADzilla board keeps its
picture in its own memory, and the processor never addresses a pixel. The guest **draws with
commands**, for example "move here", "draw a line to there" and "clear this block". The guest
writes each command into the FIFO of the ACRTC, one word at a time, and the chip draws.

The board decodes one block of 8 I/O ports from `port` (default `70`):

| Port | What it is |
|---|---|
| `port` | The ACRTC address register (write) and status register (read). |
| `port+1` | The board's own MODE register, write only. It holds the sync polarity, the access mode of the board's fetch logic, and the two overlay bits `OLEN` (bit 3) and `OLSEL` (bit 4). A bus reset sets it to 0. |
| `port+2` | The ACRTC control register that the address names, one byte at a time. The high byte is at an even address, and the low byte is at the odd address. |
| `port+3` | Not decoded. On the real board, it is the high byte of a 16-bit transfer. An 8080 or Z80 does only 8-bit transfers. |
| `port+4` to `port+7` | The Bt453: the address register, the color table (red, green, then blue), the address again, and the overlay colors. |

The timing and display registers of the ACRTC increment the address after each byte. For this
reason, one address write loads a whole block of these registers.

The ACRTC sends out an 8-bit value for each pixel. The Bt453 changes that value into a color from
its table. A guest sets its colors when it loads the table. A new table changes the colors of the
picture with no redraw.

**The monitor is part of the board.** The `mode` property sets a fixed-frequency display:
`640x480`, `800x600` or `1024x768` (the default), with the timing of the real board. 1024x768
uses a 64 MHz pixel clock. Set the mode in the machine file or with `SET`. The window always
has the size of the mode, as the frame of a real monitor does. The timing registers of the
ACRTC set where the picture is in that frame. A picture that starts where the back porch of the
mode ends fills the frame. A picture that starts one cycle early or late moves, and its edge is
cut off.

The ACRTC does some things differently from its manual, and the board does what the real chip
does:

- The chip reads one more fetch than `HDW` says. A picture of W fetches needs `HDW` = W − 2
  (single access). The tables of the CADzilla libraries are correct.
- An AREA stop sets CED but not ARD. After a stop, the chip ignores all commands until the
  guest sets ABT in CCR.
- PAINT keeps four seeds. It gives each extra seed to the guest through the read FIFO as three
  words: X, Y and the pattern pointer. PAINT ends only after the guest reads all of them. The
  guest then paints from each seed again.

The shift register of the board is wired for **8 bits per pixel and 8 words for each fetch**. A
guest must set the ACRTC to 8 bits per pixel and an address increment of +8. Each fetch reads 8
words that start at a multiple of 8, so the board ignores the low 3 bits of a start address.
`SHOW <id>` has a `wiring` line. The line shows `ok`, or it names the setting that is wrong.

**The overlay** is a second picture of 1 bit for each pixel, in its own memory. Where an overlay
bit is 1, the Bt453 shows its **overlay color 2** in place of the color from the table. The
overlay shows only when the `OLEN` bit of the MODE register is 1. To draw the overlay, the guest
uses an ACRTC screen with the CHR bit set in its memory width register. The board sends each
drawing access to that screen to the overlay memory, not to the frame memory. The `OLSEL` bit
of the MODE register selects which half of the overlay memory the guest draws. Do not enable
that screen for display: the board then shows frame memory in its area, and the `wiring` line
names the screen. To set overlay color 2, write `02` to `port+4`, then red, green and blue to
`port+7`.

**The board needs a display.** An SDL3 build opens a window with the board's id as its title. A
build with no display runs in the same way and shows nothing. The frame memory is 2 MB, and you
cannot change it.

`SHOW <id>` gives these straps and live values:

| Name | What it is |
|---|---|
| `port`, `mode`, `draw_rate`, `width` | Straps. You set them in the machine file or with `SET`. |
| `interrupt` | A strap. It sets the S-100 line for the IRQ\* output of the board: `none` (the default), `int`, or `vi0` to `vi7`. On the real board, it is switch 8 of SW1. |
| `video` | Live. `on` when the ACRTC shows a picture. |
| `picture` | Live. The size of the picture, and its position in the frame. |
| `wiring` | Live. `ok`, or the ACRTC setting that does not agree with the board. |
| `hspol`, `vspol`, `amode`, `olen`, `olsel` | Live. The bits of the MODE register. |
| `status` | Live. The ACRTC status register. |
| `irq` | Live. Whether the board asserts an interrupt now. |

**The `draw_rate` strap sets the drawing speed.** With `full` (the default), the ACRTC completes
each command immediately. The write FIFO is always empty, and the guest never waits for the
chip. This is the fastest setting when you develop a program. With `real`, each command takes
the time that the Hitachi data sheet gives for it. The ACRTC draws only in the memory cycles
that the display does not use. These depend on the access mode and on the priority bit of the
operation mode register. While the chip draws, the next command words stay in the write FIFO.
The FIFO status bits and the command-end bit (CED) change at the times that the real chip
changes them. Use `real` for a guest that is sensitive to time, for example a game:

```
SET cad0 draw_rate=real
```

The ACRTC clock comes from the pixel clock of the `mode`. It is the pixel clock divided by 8 in
single access mode, or by 4 in interleaved access mode. The processor's `clock_hz` does not
change the drawing time that the guest sees. At each `clock_hz`, a drawing command takes the
same number of processor instructions. With `clock_hz = 0`, the host does not wait, and the
guest sees no change.

**The raster counter tells a guest where the display is in the frame.** Register `80` of the ACRTC
counts the rasters of a frame from 0. It starts again at 0 for each frame. It counts at both settings of
`draw_rate`. At 1024x768 it counts from 0 to 805, and the first raster of the picture is 29.

**A new start address shows from the next picture.** Registers `CC` to `CF` of the ACRTC hold the
start address of the base screen. The ACRTC takes this address once a frame, immediately before the
picture starts. A guest that has two buffers writes the address of the new buffer, and then waits for
the next picture. If the guest draws on the old buffer before that, the picture can tear, as it does
on the real board. When the machine is stopped at the monitor, a new start address shows after the
machine runs again.

The `cadzilla` machine is the board alone, with a console for you to type at. The board does
every drawing command of the ACRTC: lines, rectangles, circles, ellipses, arcs, area paint,
patterns, and block and area copies.

### `vdb8024`: SD Systems VDB-8024

An **80-column by 24-line video terminal on one board**. The `sbc` board gives an SBC-100/200 a
serial port for a terminal. The VDB-8024 gives it *the terminal itself*: a complete display with
a keyboard, on the backplane.

**It is not memory-mapped.** None of its screen is in the machine's address space. To the
computer, it is **two I/O ports**, a status port and a data port at `00` and `01`, that work
like a terminal on a line. The program reads the status to see whether a key is waiting or the
display is ready. It writes a character or a control code to the data port, and it reads a typed
key from the same port. The screen, its memory and its own processor are all behind those two
ports, as on the real board. The real board had its ports fixed at `00`. The board here has a
`port` property so that you can move them, as the `sol` does below.

The board is polled by default. The `interrupt` strap (`vi0` to `vi7`) sends a keyboard
interrupt to a vectored interrupt line, for the SBC-200's CTC. The SD video CBIOS needs this.

It runs **`sdmonv21`**, the video version of the SD monitor. It is the same monitor as in the
serial `sbc200` machine, with the same commands and the same `.` prompt. You **do not press
Return first**, because the VDB has no serial speed to measure. Save this machine file as
`sbc200v.toml`. It is an SBC-200 with the video monitor in its PROM socket and a VDB-8024 as the
console:

```toml
[machine]
name    = "sbc200v"
startup = ["RUN"]

[display]
focus    = true
keyboard = "console"

[[board]]
type     = "z80"
id       = "cpu0"
clock_hz = 4000000

[[board]]
type      = "vdb8024"
id        = "vdb0"
port      = 00
interrupt = "vi2"

  [board.unit.keyboard]
  connect = "console"

[[board]]
type    = "sbc"
id      = "sbc0"
variant = "sbc200"
port    = 7C
start   = E000

  [[board.socket]]
  at    = E000
  mount = "builtin:sdmonv21"

  [[board.socket]]
  at    = F000
  mount = "builtin:ddb200"

[[board]]
type           = "memory"
id             = "mem0"
fill           = "random"
honors_phantom = "read"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "64K"
```

Start it with `altairsim sbc200v.toml`. The prompt is on the screen as soon as the machine
starts. This gives the monitor's `.` prompt **in the video window**.

Like a Sol-20, **the window is the console.** The machine sets `focus=on`, so the window keeps
the keyboard while the guest runs. Keys typed in the window and at the terminal go to the
monitor together. The characters come from the board's own character font, with true descenders
on `g`, `j`, `p`, `q` and `y`, as the font PROM of the hardware drew them.

The board obeys the same control codes as its firmware: carriage return, line feed, backspace,
tab, cursor up and right, clear screen and home, and the `ESC` sequences that move the cursor
and erase to the end of a line or of the screen. A full line wraps, and a line feed on the
bottom line scrolls the page up.

### `vgfwii`: Vector Graphic Flashwriter II

An **80-column by 24-line text screen and the keyboard port, on one board.** The screen is **2K
of the machine's own memory**, at `F000` by default. A program puts a character on the screen
when it stores a byte, as on the VDM-1. The 24 rows of 80 characters are the first 1920 bytes.
The last 128 bytes do not show, and they are ordinary RAM.

Bits 0 to 6 of a byte choose one of 128 characters. Codes `00` to `1F` are blocks of graphics.
Bit 7 shows the cell in reverse video. The board has no cursor, so a program makes one by
reversing a cell.

Two input ports, `00` and `01` by default, carry the keyboard. **Both ports are read only.** An
`OUT` to them reaches nothing. Port `00` is the status. Bit 6 is 1 and bit 0 is 0 when a key
waits, and bit 5 is 0 during the blanking between two pictures. The other bits read 1. A read of
port `01` gives the key and clears the flag. A read of port `00` leaves the flag as it is.

The `keyboard` unit takes the keys. Connect it to `console` and the keys of the video window
reach the guest. The `interrupt` property is `int` by default. A waiting key then pulls the
interrupt line of the bus until the program reads port `01`. The board gives no vector, so a
Z80 or 8080 runs `RST 7`. Set `interrupt = "none"` for a program that polls.

The `base` property moves the screen to any 2K block from `C000` to `F800`. Vector Graphic's
Monitor 4.3 expects `F000`. The `port` property moves the two ports to an even address from `00`
to `0E`. The `fill` property sets the screen RAM at power-on. Real RAM is not zeroed, so the
default is `random`.

The board does not make a program wait for the picture, as the real board did. The status bit 5
is a 60 Hz clock. With `clock_hz` set, it follows emulated time. At `clock_hz=0`, it follows host time.

This machine file has this board and Monitor 4.3 in ROM at `E000`. Save it as `vg3vipt.toml`:

```toml
[machine]
name    = "vg3vipt"
startup = ["RUN"]

[display]
focus    = true
keyboard = "console"

[[board]]
type     = "vgzcb"
id       = "cpu0"
clock_hz = 4000000

  [[board.socket]]
  at    = E000
  mount = "builtin:vgmon43"

[[board]]
type = "vgfwii"
id   = "fw0"

  [board.unit.keyboard]
  connect = "console"

[[board]]
type = "vgdmdc"
id   = "dm0"

[[board]]
type      = "bankmem"
id        = "ram0"
card      = "vector"
window_lo = 0000
window_hi = DFFF
banks     = 1
fill      = "random"
```

Start it with `altairsim vg3vipt.toml`. The Monitor prints `VECTOR GRAPHIC` and its `Mon>`
prompt **in the video window**. Press `R` for the registers. Type `DE000E03F` and Return to dump
the Monitor's first bytes. The window is the console, so the keys go to the Monitor. The drives are empty, so `B` prints `BOOT FLOPPY` and
returns to the prompt. See `vgdmdc` for how to boot a disk.

Without SDL3 the machine runs the same and shows no window. The command `DUMP F000-F77F` shows
the screen as bytes.

### `polyvti`: PolyMorphic Systems Video Terminal Interface

A **64-column by 16-line screen with block graphics, and the keyboard port, on one board.** It is
the screen of the PolyMorphic POLY 88 and System 88, and it also works in an Altair. The screen is
**1K of the machine's own memory**, at `F800` by default. A program puts a character on the screen
when it stores a byte, as on the VDM-1. The first byte is the top left corner, and each line is 64
bytes.

**Bit 7 of a byte selects a character or graphics.** With bit 7 set, the other bits choose one of
128 characters. ASCII `A` is `41`, so a program stores `C1`. With bit 7 clear, the byte is six
blocks, two across and three down, and **a 0 bit is a bright block**. For example, `3F` is a blank
cell and `00` is a full bright one. The whole screen is 128 by 48 blocks. The board has no cursor,
so a program writes `FF`, a solid block, for one.

**The keyboard ports follow the address of the screen.** The high byte of `base` is the data port,
and the next port is the status. They are `F8` and `F9` for a screen at `F800`, or `88` and `89`
for a screen at `8800`. Bit 0 of the status is **0** when a key waits, and the other bits read 1. A
read of the data port gives the key and clears the flag. Both ports are read only.

The `keyboard` unit takes the keys. Connect it to `console` and the keys of the video window
reach the guest. These properties set the rest:

| Property | What it does |
|---|---|
| `base` | Moves the screen to any 1K block, and the keyboard ports with it. PolyMorphic used `F800` in the POLY 88, `1800` in the System 88 and `8800` in other machines |
| `interrupt` | The line that a waiting key pulls until the program reads the data port. The default is `vi2`, as the board was shipped. Use `int` for a program that expects `RST 7`, and `none` for a program that polls |
| `columns` | `32` makes the second half of each line dark. A line is still 64 bytes |
| `fill` | The screen RAM at power-on. Real RAM is not zeroed, so the default is `random` |

The board needs a free 1K of memory. The `default` machine has RAM at every address, so this
machine file has its own memory board, with RAM from `0000` to `F7FF`. Its small program waits for a
key, sets bit 7 and puts the character on the screen. Save the file as `polyvti.toml`:

```toml
[machine]
name    = "polyvti"
startup = [
  "FILL F800-FBFF 3F",
  "DEPOSIT 0 21 00 F8 DB F9 0F DA 03 00 DB F8 F6 80 77 23 C3 03 00",
  "RUN 0",
]

[display]
focus    = true
keyboard = "console"

[[board]]
type = "8080"
id   = "cpu0"

[[board]]
type = "polyvti"
id   = "vti0"

  [board.unit.keyboard]
  connect = "console"

[[board]]
type = "memory"
id   = "mem0"
fill = "random"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "62K"
```

Start it with `altairsim polyvti.toml`. The first startup command clears the screen, the second
stores the program, and the third runs it. Type in the video window, and the characters appear from
the top left corner. To go back to the monitor, close the window.

Without SDL3 the machine runs the same and shows no window. The command `DUMP F800-FBFF` shows the
screen as bytes.

The built-in `poly88` machine also has this board, with the `polycpu` processor board and
PolyMorphic's monitor. *The processor boards* shows how to use it. The built-in `poly8813` machine has
the board at `1800`, with the `polysd` disk controller. The built-in `poly8813dd` machine has it at
`1800`, with the `polydd` disk controller.

### `sol`: Processor Technology Sol-PC

The **onboard I/O of the Sol-20, as one board**, because it was one board on a real Sol-20. The
Sol was not an Altair with boards in it. It was one machine, with the serial port, keyboard,
parallel port and cassette interface all on the processor board, at `F8`–`FE`. On the real
hardware, those addresses were fixed. Here, the board has a `base` property so that you can move
it. This is the one change from the hardware, and the reference records it.

You reach the parts of the board as units. `serial`, `printer` and `keyboard` are lines that you
`CONNECT`. `tape1` and `tape2` are cassette decks that you `MOUNT`. The keyboard is connected to
the console by default. It takes what you type, from the video window when there is one, or from
your terminal.

#### The special keys of the keyboard

The Sol keyboard has eight keys that send codes with no ASCII equal. You use them to control
SOLOS and the screen:

| Key | Sends | What it does | Press | Or type |
|---|---|---|---|---|
| `←` | `81` | Cursor left one | ← | Ctrl-A |
| `→` | `93` | Cursor right one | → | Ctrl-S |
| `↑` | `97` | Cursor up one | ↑ | Ctrl-W |
| `↓` | `9A` | Cursor down one | ↓ | Ctrl-Z |
| `HOME CURSOR` | `8E` | Cursor to the top left, screen untouched | Home | Ctrl-N |
| `MODE SELECT` | `80` | Return to the command mode, restarting the command line | F1 | Ctrl-@ |
| `CLEAR` | `8B` | Erase the screen, cursor home | F2 | Ctrl-K |
| `LOAD` | `8C` | Nothing. Neither SOLOS nor CONSOL uses it | F3 | none |

**The `Press` column works only in the video window.** When the window has focus, your arrow
keys, Home, and F1 to F3 send these codes. They cannot work from a terminal. There, an arrow key
or a function key sends an escape sequence, not one byte, and the guest needs `ESC` as a
character, so the program cannot safely read those sequences. From a terminal, use the last
column.

A PC keyboard has no `MODE SELECT`, `CLEAR` or `LOAD` key, so **F1** is `MODE SELECT`, **F2** is
`CLEAR`, and **F3** is `LOAD`. On a Mac, the function keys reach the window only if the system
sends F1, F2 and so on as plain function keys. If not, hold `fn`.

**The last column is how the hardware worked.** The code of each special key is `80` plus the
control code for the same action, because the display driver of SOLOS clears the top bit of each
character before it uses it. For example, `CLEAR` and Ctrl-K go to the same routine. The command
reader clears the top bit too. For this reason, a NUL byte is `MODE SELECT`. Type Ctrl-@
(Ctrl-Space on many keyboards), and SOLOS drops the line that you were typing and gives a new
prompt.

The console is 8-bit clean. If you can send the byte itself, for example with a paste, a script
or a terminal macro, the real code works too.

One register (`FA`) gives the state of *all* of these parts at once, with **mixed polarity**.
The keyboard and parallel bits are active-low, and the tape bits are active-high. This is what
the hardware did, and the period software inverts the bits that it needs.

#### The cassette decks

The Sol's cassette interface is on the main board, and it has **two decks**, `tape1` and
`tape2`. The 88-ACR has one. Everything in the tapes chapter applies to them, with a different
unit name. Always give the name of the deck. The program refuses a plain `WIND sol0`, because it
does not know which tape to move.

```
altairsim> MOUNT sol0:tape1 "mytape.tap"
altairsim> SET sol0:tape1 mode=record
altairsim> REW sol0:tape1
```

There are three differences from the ACR, and each one comes from the hardware:

- **The Sol controls the motors.** `OUT 0FAh` starts and stops each deck, and SOLOS does this
  for you. `SAVE` starts the deck, writes, and stops it. For this reason, a Sol tape plays only
  while the guest runs it, and a deck with its motor off gives nothing. When the motor stops,
  the board writes the recording out. The 88-ACR cannot see the deck, so it cannot do this. The
  Sol still cannot **wind** the tape by itself, because a motor line says only "turn", not which
  way. You use `WIND` and `REWIND` for that.
- **The guest sets the speed.** The ACR's 300 baud is fixed. The Sol's cassette runs at 300 or
  1200 baud, and bit D5 of `OUT 0FAh` selects the speed while the machine runs. The SOLOS
  command `SE TA` sets that bit.
- **The modulation is CUTS, not the ACR's FSK.** A Sol tape is `cuts1200` (1200 and 600 Hz) at
  1200 baud, one octave below the ACR's 2400 and 1850 Hz. It can also read Kansas City
  (`kcs300`, 2400 and 1200 Hz). For this reason, the 88-ACR refuses a Sol tape. The tapes
  chapter tells you more.

When a tape is mounted, the SOLOS commands work:

```
>SA MYPROG 0100 01FF        (save memory to the tape)
>GE MYPROG                  (find it again and load it)
>CA                         (catalog what is on the tape)
```

**To write audio that a real Sol can load**, you need the right tones, and also the right
*shape* and level. A real Sol CUTS modem is a flip-flop that divides a master clock into a
square wave. An RC network rounds the wave, and the tape records it at a moderate level. Three
properties copy this when the board writes a `.WAV` file. Their defaults come from measurements
of a real archived tape:

| Property | Default | What it does |
|---|---|---|
| `leader` | `3` | Seconds of steady tone before the data. The real tape has 3.05 s. The ACR's leader is longer, 15 s |
| `trailer` | `2` | Seconds of tone after the data. The real tape has 1.93 s |
| `rc` | `4000` | The corner of the low-pass filter that rounds the edges, in Hz. It rounds the edges of the square wave as the modem's RC network and the cassette do. CUTS only |

`level` (percent of full scale, default `36`) applies to both boards, and the tapes chapter
describes it. With these defaults, a CUTS tape from the simulator has its tones on the same
clock grid as a real Sol expects, at the level of a real tape. It is made to load on the
hardware, not only to read back here.

Add a `vdm1` to this board, and you have the **`sol20`** machine, which starts the real SOLOS
operating system.

## Interrupts and the clock

Vectored interrupts and real-time clocks.

### `virtc`: MITS 88-VI/RTC

Two things on one board.

**Vectored interrupts.** The board has eight lines, **VI0 to VI7**. You strap a device to a
line. When the device interrupts, **level *n* becomes `RST n`**. The processor jumps to `8×n`,
and the correct handler runs, with no polling. **VI0 has the highest priority**, and the board
enforces it: a lower level cannot interrupt a higher level while the higher level is being
handled.

With interrupts, the machine can do other work and does not have to wait in a loop. Every board
with an interrupt strap in its properties, such as the serial boards and the floppy controllers,
is strapped to one of these lines, to `int`, or to nothing.

**A real-time clock**, on the same board. It gives a periodic interrupt from the 60 Hz power
line, or from the system clock divided down. The `rtc_source` jumper selects which.

The board has one port, at `FE`, and it is **write-only**. You cannot read anything back.
Interrupt boards are easy to set up wrong, so read the reference for this board before you strap
anything to it.

The `ps2int` machine shows the board in use, with a MITS Programming System II tape **that you
supply**. The package has no such tape, so its cassette deck starts empty.

### `ss1`: CompuPro System Support 1

A **multifunction** board. On the real board, one block of 16 ports holds a serial channel, an
interval timer, two interrupt controllers, a battery-backed **real-time clock and calendar**,
and a socket for a math coprocessor. This board models the **clock**, the **serial channel**,
the **interval timer**, the **two interrupt controllers** and the **math socket**. The math
socket is empty by default.

The clock is an OKI MSM5832. It starts with **the date and time of your computer**, so a guest
program that reads it gets the real time. A guest can also **set** it. After that, the clock
keeps the setting, and the time is kept through a RESET, as the battery on the real chip did.
The block is at base **`50H`** by default, the CompuPro convention. The `base` property moves
it.

The serial channel is a **2651 UART** at `5C`–`5F`. It is a spare serial port. A guest sets its
rate, its frame and its RS-232 handshake through the mode and command registers. You connect it
with `CONNECT ss1:serial <endpoint>`. Its `baud`, `interrupt` and `connect` are unit settings,
which `SHOW ss1` shows.

The interval timer is an **Intel 8253** at `54`–`57`. It has three independent 16-bit counters,
which a guest can use as timers or as square-wave and rate generators. The counters count at 2
MHz, and their outputs go to the interrupt controllers. `SHOW ss1` prints a live `timer` line
with the mode, count and output of each counter.

The interrupt system is two **Intel 8259A** controllers at `50`–`53`, cascaded as master and
slave:

- The master watches seven vectored interrupt lines of the bus, VI0 to VI6, and drives the
  processor's interrupt pin.
- The slave watches VI7 and the sources on the board. These are the three timer outputs, the
  math chip, and the UART's transmit-ready and receive-ready signals. The slave sends them to
  the master.

A guest sets them up in the usual 8259A way, with the ICW and OCW words, and unmasks the sources
that it wants. On an interrupt, the controller gives the processor a `CALL` to the vector of the
source with the highest priority. `SHOW ss1` prints a live `pic` line with the request,
in-service and mask registers of each controller. The master is the interrupt priority encoder
of the machine, so do not also add a `virtc`. The two boards would both answer the interrupt
acknowledge.

The math socket takes an **AMD 9511A** (Intel 8231A) or an **AMD 9512** (Intel 8232). The
`math` property selects the chip: `none` (the default), `9511a` or `9512`. With no chip, the
two ports read `FF`, as on a stock board. The chip is at `58` (data) and `59` (command and
status). A guest pushes the operands, writes a command and pops the result.

- The **9511A** does 16-bit and 32-bit fixed point, 32-bit floating point, and the functions
  SQRT, SIN, COS, TAN, ASIN, ACOS, ATAN, LOG, LN, EXP and PWR.
- The **9512** does 32-bit and 64-bit floating point in the format of the proposed IEEE standard:
  add, subtract, multiply and divide.

Each command takes the number of cycles that the data sheet gives, at 2 MHz. If the guest uses the data
port or writes a command before a command ends, the board holds the processor in wait states
until the command ends. The chip's END signal goes to slave IR5 and its SVREQ signal goes to slave IR4,
so a guest can also wait for an interrupt. `SHOW ss1` prints a live `mathchip` line with the
state of the chip, its status and the top of its stack.

```
altairsim> SET ss1 math=9511a
```

In a machine file:

```toml
[[board]]
type = "ss1"
id   = "ss1"
math = "9511a"
```

Put that table in a machine file with `base = "default"` to add the board to a stock Altair. The
console stays on the 2SIO. The clock is at `5A` (command) and `5B` (data). The board reference gives the
digit map, the read and set sequences and the register layouts.

### `rtc100`: SciTronics RTC-100

A **battery-backed calendar clock**, and nothing else. SciTronics sold it in 1980 for machines
that did not know the date. It has an OKI MSM5832 clock chip, the same chip as on the System
Support 1, behind a 6821 parallel interface, on four ports in a row.

It starts with **the date and time of your computer**, so a guest gets the real time. When a
guest sets it, the clock keeps that setting through a RESET and a power cycle, as the lithium
cell of the real board did. `SHOW <id>` prints a live `time` line with the time on the clock and
how far it is from the time of your computer.

The base address is the PORT switch of the board, and it **must be a multiple of 4**. The switch
decodes only the top six address bits, and the bottom two bits select one of the four ports. The
default is `F0`. A guest reads the clock one BCD digit at a time. It writes the number of the
digit to the first port, and reads the digit back **in the top half of the byte**. For this
reason, the period drivers for this board all mask and rotate the byte at the end.

It can also **interrupt once a second**, to drive a clock display in the background. Set
`interrupt` to `int`, and the board pulls the interrupt line of the machine. `restart` selects
the `RST` that it gives the processor (0 to 7, the INT switch of the board). The manual of the
board says that 0 and 7 are often used by other things. With `interrupt` set to `none`, the
board never interrupts, and it still keeps the correct time.

## Arithmetic

A board that does arithmetic for the guest. The `ss1` board also has a socket for a math chip.

### `fpb`: North Star FPB-A floating point board

A **floating point board** for North Star BASIC. It adds, subtracts, multiplies and divides
**decimal** values of 2 to 14 digits. North Star DOS has a version of BASIC for it, `FPBASIC`,
which works in 8 digits.

The board decodes **16 bytes of memory**, not I/O ports. One setting places it:

| Setting | Values | What it does |
|---|---|---|
| `base` | `0FF0`, `1FF0` … `FFF0`. Default `DFF0` | The first address of the 16 bytes. The jumpers of the real board set only the top hex digit, so `base` must end in `FF0`. |

A read of `base+2`, `+6`, `+A` or `+E` starts an operation (RESTART). A read of `base+1`, `+5`,
`+9` or `+D` gives the status and the result (DATAIN). The FPB-A manual gives only `+2` and
`+1`. Every copy of `FPBASIC` on the North Star DOS disks reads `EFFE` and `EFFD`, so the
board answers at all four addresses of each group.

**For the `FPBASIC` of North Star DOS, set `base=EFF0`.**

```
altairsim> BOARDS ADD fpb fpb0
altairsim> SET fpb0 base=EFF0
```

In a machine file:

```toml
[[board]]
type = "fpb"
id   = "fpb0"
base = 0xEFF0
```

At `EFF0`, the board is above the 56K of RAM of the `northstar` and `northstardd` machines, so
you add only the board. Boot North Star DOS, type `GO FPBASIC`, then `PRINT 2/3`. With the
board, BASIC prints ` .66666667`. With no board, or with the wrong `base`, it prints
`NUMERIC OV ERROR`.

**No RAM can be in the page of the board.** The `memory` board decodes whole pages of 256
bytes. RAM in the page of the board also answers the reads of the board, and the guest gets
wrong results. For `base=DFF0`, RAM must end at `DEFF`. The `northstar` and `northstardd`
machines have 56K of RAM, to `DFFF`. To put the board at `DFF0` in one of them, replace the
memory board in your machine file. A `type` with the `id` of the base replaces the whole board.
A `[[board.region]]` alone adds a region and keeps the 56K region.

```toml
[[board]]
type = "memory"
id   = "mem0"
fill = "random"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "57088"              # 0000-DEFF
```

**The board takes its operands from the bus.** A program reads RESTART. After that, the board
takes the byte of each memory read that is not the first byte of an instruction. The first
byte is the command, and the next bytes are the two values. The program then reads the status
and the result from DATAIN. A program written for the board does this for you.

The board gives the answer **at once**. The real board took some microseconds, and a program
waits for it, so a program written for the board gets the same bytes. A RESET does not change
the board, because the real board has no reset line. `SHOW <id>` gives the step of the current
operation, the command byte and the status.

## Host integration

These boards connect the machine to your computer, or to a program that runs on it. They are not
period hardware.

### `hostbridge`: our own board, not a period board

**This board never existed.** It is the one part of the machine that is not history, and this
manual says so.

It moves **files between the guest and your computer**, in both directions. It is **sandboxed**.
The guest sees one folder that you choose, and **it cannot leave that folder**. It cannot use
`..` or an absolute path to leave it. This is a fixed rule, not a setting.

The default port is `B0`. **The utilities are not in the board.** `R`, `W`, `HDIR` and
`SIMCLK` are ordinary CP/M `.COM` programs. They are on a disk, they run at the `A>` prompt,
and they use the two ports of the board, as any other program in the machine could. They were
assembled *in the machine*, with the machine's own assembler, from 8080 source that ships with
the package. You can read their code.

`SIMCLK` sets the crystal of the processor board from the guest. *The crystal is on the board*,
above, describes it. The file-transfer chapter describes the other three utilities. The board is
the fastest way to get your own code into CP/M. XMODEM also works, over an ordinary serial line,
as it did on real machines.

### `fujinet`: FujiNet S-100 board

The board gives the machine disk images, a modem and a printer from
[FujiNet](https://fujinet.online). FujiNet is an open project that makes network devices for old
computers. The board here connects to `fujinet-pc`, the FujiNet program for macOS, Linux and Windows.

**No real board exists yet.** The FujiNet project has designed the first version, Rev0. This board
follows that design and its software. Nobody has compared it with hardware.

**The built-in `fujinet` machine has this board.** It is the `default` machine without two
of its boards: the disk controller `dsk0` and the boot PROM `prom0`. The `fujinet` board answers at their
addresses. The machine runs at 2 MHz.

#### Boot CP/M from FujiNet

You need the RS232 build of `fujinet-pc`. It is in the *FujiNet-PC Nightly* release on the
[FujiNet releases page](https://github.com/FujiNetWIFI/fujinet-firmware/releases). The name of the
file starts with `fujinet-pc-RS232`, and ends with the name of your system. These steps use the CP/M
disk from the package.

1. Unpack the file. It makes the folder `fujinet-pc-RS232`.
2. Copy `examples/cpm/cpm22b23-56k.dsk` from the package into the folder `fujinet-pc-RS232/SD`.
3. Open a second terminal, and go to the folder `fujinet-pc-RS232`.
4. Type `./run-fujinet`. On Windows, type `.\run-fujinet.bat`. Let the program run. If macOS refuses to run
   it, type `xattr -dr com.apple.quarantine .` in the same folder, and then type `./run-fujinet` again.
5. In the first terminal, type `altairsim fujinet`. After about 3 seconds, the screen shows CONFIG, the
   setup program of FujiNet:

   ```
    FujiNet CONFIG     Hosts and Devices

    HOST SLOTS
     1  SD
     2  fujinet.online
   ```

6. Press Enter. CONFIG lists the files of host `1`, which is the folder `SD`.
7. Press the down-arrow key to go to `cpm22b23-56k.dsk`, and press Enter.
8. Press `1` to select drive slot 1.
9. Press `W` to let the guest write to the disk. Enter makes the disk read-only.
10. Press `Esc` to go back to the first screen. Slot 1 now shows `1W cpm22b23-56k.dsk`.
11. Press `Esc` again. CP/M boots from slot 1:

    ```
    56K CP/M 2.2b v2.3
    For Altair 8" Floppy

    A>
    ```

The guest writes to the image in the folder `SD`. The disk in the package does not change.

FujiNet remembers the slots. The next time, start `fujinet-pc`, type `altairsim fujinet`, and press
`Esc` when CONFIG appears.

To go back to CONFIG while the guest runs, for example to change a disk:

1. Press `Ctrl-E` to go to the monitor.
2. Type `RESET`, and then `RUN FF00`.

**If the screen stays empty, FujiNet did not answer.** CONFIG waits 45 seconds, and then shows empty
slots. altairsim prints this message:

```
fuji0: no answer from FujiNet at socket:127.0.0.1:1985. The board calls again until it answers
```

Start `fujinet-pc`. The board connects without a command. After that, type `RESET` and `RUN FF00`.

**`fujinet-pc` listens on port 1985.** To use another port, for example 1986, change the `port` line below
`[BOIP]` in its file `fnconfig.ini` to `port=1986`. Then give the same port to the board:

```
$ altairsim fujinet --set "fuji0 connect=socket:127.0.0.1:1986"
```

#### What is on the board

The board has four parts. Each part has its own switch, except the pipe, which is always on. The switches
are off when you add the board, and on in the `fujinet` machine.

| Part | Switch | Address | What it does |
|---|---|---|---|
| Pipe | none | ports `A0` to `A3` | carries messages between the guest and FujiNet. CONFIG uses it |
| Disk controller | `fdc` | ports `08` to `0B` | has the same registers as the 88-DCDD. Its drives 0 to 7 are drive slots 1 to 8 of FujiNet |
| 2SIO | `sio` | ports `14` to `17` | has the same registers as the 88-2SIO. The first channel is the modem, and the second is the printer |
| Boot page | `rom` | memory `FF00` to `FFFF` | `RUN FF00` starts CONFIG. `RUN FF03` boots the disk in slot 1 without CONFIG |

`SHOW fuji0` shows if FujiNet is connected, and which drives have a disk. `MOUNT` does not work on this
board, because FujiNet holds the disk images.

#### The disks

FujiNet can mount 8″ Altair images, minidisk images and 8 MB images. An image can be in the folder `SD`, or
on a TNFS server. In CONFIG, each host slot is one of these places.

- **Keep the processor at 2 MHz.** The CP/M BIOS counts instructions while it waits for a sector. With no
  speed limit, the wait is only a few milliseconds. If FujiNet is slower than that, CP/M shows
  `Bdos Err On A: Bad Sector`.
- **The guest does not see a write that FujiNet refuses.** This happens when a disk is read-only. CP/M shows
  no error, but altairsim prints a message with the drive, the track and the sector. The real board has
  the same fault.
- **Change a disk with CONFIG, and not from the web page of `fujinet-pc`.** The board does not always see a change
  from the web page. CP/M then writes to the new disk with the directory of the old one, and files are lost.
  The real board has the same fault.
- **The boot page stays on after CP/M boots.** It covers the RAM from `FF00`. The CP/M in the steps
  above does not use that RAM. If your guest needs it, type `OUT A1 10` in the monitor.

#### The modem and the printer

A program for the 88-2SIO works with these ports if you can set its port address. The modem is at `14`, and
the printer is at `16`. The CP/M in the steps above does not send its printer output to these ports.

- **The printer:** open `http://localhost:8000` in a browser, and select *Download your current
  print-out*. This is the web page of `fujinet-pc`. A `fujinet-pc` from before 2027
  can lose a block of 256 bytes that has no line feed. A newer one prints it.
- **The modem:** to call another computer, the guest sends a command such as `ATDTexample.com:23` and a
  carriage return. The guest must send the whole command with no pause. `fujinet-pc` does not
  understand a command that you type one key at a time.
- **The guest cannot end a call.** `fujinet-pc` sends `+++` and `ATH` to the other computer as data. The other
  computer must end the call.

## PROM programmers

A board that does not run software, but *programs* it into a chip. You load a period EPROM
programmer routine and run it. The bytes that it programs go into a socket, and you can save the
socket to a file.

### `pb1`: SSM PB1

The **SSM PB1** (Solid State Music) is a 2708 and 2716 EPROM programmer. It has a **4K window**
in memory (default `D000`) for its two sockets: **U22** holds a 2708 (1K), and **U23** holds a
2716 (2K). It has one **control port** (default `10`). **The default machine has its 2SIO at
`10` too**, so move one of the two boards when you add a `pb1`.

Software programs the chip:

1. An `OUT` to the control port arms the board and selects the chip. Write `01` for the 2708, or
   `02` for the 2716.
2. After that, every byte that the guest **writes into the window** is programmed into the chip.
3. A **read** of the window disarms the board again. The period routines end in this way, and it
   turns the LED off.

"Programming is a write, and disarming is a read" has two results:

- **A socket starts erased**, with every byte `FF`. **Programming can only clear bits to 0.** It
  cannot set them, as on a real EPROM. Program a *blank* chip. A second program over the first
  gives the AND of the two.
- The program is in the board, not on your computer. To keep it, **`SAVE` it to a file**
  (below). A power cycle reads the sockets again from their mounts, so a program that you did
  not save is lost.

#### Programming an EPROM, and making a hex file

You need this board, not only a write to memory, because you want to run the period *software*.
The PB1 manual has SSM's programmer routines, one for the 2708 and one for the 2716. Each
routine copies bytes from `4000` into the socket. The 2708 routine starts at `0100`. The package
does not include these routines. Enter one from the manual, or `LOAD` it from a hex file of your
own. After that, put the data at `4000`, run the routine, and save the result:

```
altairsim> FILL 4000-43FF E5
altairsim> LOAD PROG2708.HEX
altairsim> BREAK F021
altairsim> RUN 100
altairsim> SAVE eprom.hex D000-D3FF
```

- `FILL` puts the 1K that you want to program at `4000`. You can also `LOAD` your own data
  there.
- `LOAD PROG2708.HEX` loads the 2708 routine.
- `BREAK F021` is needed because SSM's routine ends with a jump to SSM's own system monitor, at
  `F021`. A machine without that monitor has nothing at `F021`. The breakpoint stops the
  machine at that jump, after the chip is programmed. The next section shows a machine that
  has the monitor, and needs no breakpoint.
- `RUN 100` runs the routine. It arms the board and programs the 2708.
- `SAVE` reads the socket window from the bus and writes it to a file. After it is programmed,
  the socket reads like other memory. `eprom.hex` is an ordinary Intel HEX image of the chip.
  You can give it to another tool, or `LOAD` it again later.

Your own routine works in the same way. It writes `01` to port `10` (or `02` for a 2716), and
then writes the data into the window. After it runs, `SAVE` the window.

#### With the SSM monitor

SSM wrote the routines for the **SSM 8080 System Monitor**. Each routine ends with a jump to
the monitor at `F021`. The manual also has two check routines, which print `P` (pass) or `F`
(fail) through the monitor's console-output routine at `F009`. The package has that monitor as
the built-in ROM `ssm-8080mon`. Put it in the machine, and the routines run as SSM wrote them.

The monitor has its console on a serial port at `00` and `01`, as an `io4` has by default. Thus
this machine has an `io4` as its console, RAM below the window of the `pb1`, and the monitor at
`F000`:

```toml
[machine]
name = "pb1"

[[board]]
type = "8080"
id   = "cpu0"

[[board]]
type = "io4"
id   = "io40"

  [board.unit.a]
  connect = "console"

[[board]]
type   = "pb1"
id     = "pb1"
port   = 10
window = D000

[[board]]
type = "memory"
id   = "mem0"

  [[board.region]]
  type = "ram"
  at   = 0000
  size = "52K"

  [[board.region]]
  type  = "rom"
  at    = F000
  mount = "builtin:ssm-8080mon"
```

Put the data and the routine in memory as before, and then start the monitor:

```
altairsim> FILL 4000-43FF E5
altairsim> LOAD PROG2708.HEX
altairsim> RUN F000
```

The monitor prints its name and its prompt, which is a period:

```
MONITOR V1.0
.
```

Type `G100` and press Enter. `G` is the monitor's command to run a program. The routine programs
the chip and then jumps to `F021`, and the monitor prints its name and its prompt again:

```
.G100

MONITOR V1.0
.
```

Press `Ctrl-E` to go back to the `altairsim>` prompt, and `SAVE` the window as before.

A check routine runs in the same way, with `G` and its start address. It prints its result
before the monitor prints its name. This is the manual's copy-verify routine, which starts at
`0180`, after a good burn:

```
.G180
P
MONITOR V1.0
.
```

The board also has an optional **EPROM area on the board** (U11 to U14 on the real board). These
are read-only chips that you mount above `8000` with `[[board.prom]]` (`at` and `mount`). Use
them as the *source* when you copy one EPROM to another.

