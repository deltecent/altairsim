<!-- GENERATED FROM THE PROGRAM ITSELF. Do not edit by hand.
     Every default, range and description below is printed from the same tables the
     monitor resolves against, so it cannot disagree with the program you are running. -->

# Boards and their parameters

Every key below is a key you may write in a machine file, and the *same* key you
may `SET` at the monitor prompt. That is not a coincidence and it is not a
convention: a board's properties **are** its TOML schema, so there is nothing here
that could disagree with the program.

Numbers follow the one rule: **on the wire → hex, never on the wire → decimal.**
A port is hex; a baud rate and a drive count are decimal. The defaults below are
printed in each property's own base.

The catalogue is **grouped by function** — CPU, memory, disk, serial, and so on —
and within a group the boards are in **alphabetical order**.

**CPU**

| Type | What it is |
|---|---|
| [`8080`](#8080) | MITS 88-CPU: 8080A CPU board |
| [`8085`](#8085) | Generic 8085 CPU board |
| [`polycpu`](#polycpu) | PolyMorphic processor board: 8080, ROM, RAM, 8251, interrupts |
| [`vgzcb`](#vgzcb) | Vector Graphic ZCB: Z-80 single board computer |
| [`z80`](#z80) | Generic Z80 CPU board |

**Memory**

| Type | What it is |
|---|---|
| [`bankmem`](#bankmem) | Bank-switched RAM (Vector, Cromemco, North Star, ExpandoRAM) |
| [`memory`](#memory) | RAM/ROM board: plain, unbanked memory regions |
| [`v2z80rom`](#v2z80rom) | S100Computers V2 Z80: paged monitor EEPROM |

**Disk**

| Type | What it is |
|---|---|
| [`16fdc`](#16fdc) | Cromemco 16FDC: floppy controller + console UART, RDOS 2.52 |
| [`64fdc`](#64fdc) | Cromemco 64FDC: floppy controller + console UART, RDOS 3.12 |
| [`dcdd`](#dcdd) | MITS 88-DCDD: 8" hard-sector floppy controller |
| [`disk1`](#disk1) | CompuPro Disk 1: uPD765A floppy controller with DMA |
| [`disk1a`](#disk1a) | CompuPro Disk 1A: uPD765A floppy controller with DMA |
| [`dualide`](#dualide) | S100Computers IDE-AB: two CompactFlash sockets for CP/M 3 |
| [`dualsd`](#dualsd) | S100Computers Dual SD: two microSD sockets for CP/M 3 |
| [`fdcplus`](#fdcplus) | FarmTek FDC+: 1.5 MB floppy (drive type 5), serial drive (6, 7) |
| [`hdsk`](#hdsk) | MITS 88-HDSK Datakeeper: Pertec hard disk controller |
| [`icom`](#icom) | iCOM FD3712/FD3812: 8" floppy controller with boot PROM |
| [`jadedd`](#jadedd) | Jade Double D: double-density controller, own Z80 |
| [`mdriveh`](#mdriveh) | CompuPro M-Drive/H: 512K RAM disk on two I/O ports |
| [`mds`](#mds) | MITS 88-MDS: 5.25" minidisk controller |
| [`mdsa`](#mdsa) | North Star MDS-A: single-density 5.25" floppy controller |
| [`mdsad`](#mdsad) | North Star MDS-A-D: double-density 5.25" floppy controller |
| [`polydd`](#polydd) | PolyMorphic double-density disk: 5.25" controller, 3 drives |
| [`polysd`](#polysd) | PolyMorphic single-density disk: 5.25" controller, 3 drives |
| [`tarbell`](#tarbell) | Tarbell #1011: single-density floppy controller |
| [`tarbelldd`](#tarbelldd) | Tarbell #2022: double-density floppy controller |
| [`versafloppy`](#versafloppy) | SD Systems VersaFloppy I/II: WD177x floppy controller |
| [`vgdmdc`](#vgdmdc) | Vector Graphic Dual-Mode: 5.25" floppy controller, 4 drives |
| [`vgmdc`](#vgmdc) | Vector Graphic Micropolis: 5.25" floppy controller, 4 drives |

**Serial**

| Type | What it is |
|---|---|
| [`2sio`](#2sio) | MITS 88-2SIO: two 6850 serial ports |
| [`gsio`](#gsio) | Generic SIO: two strap-configurable serial channels |
| [`interfacer1`](#interfacer1) | CompuPro Interfacer 1: two serial channels |
| [`io4`](#io4) | SSM IO-4: two serial + two parallel ports |
| [`pmmi`](#pmmi) | PMMI MM-103: Bell 103 modem |
| [`propio`](#propio) | S100Computers Console IO: Propeller console serial port |
| [`sbc`](#sbc) | SD Systems SBC-100/200: Z80 single-board computer |
| [`sio`](#sio) | MITS 88-SIO: one serial port (COM2502 UART) |
| [`turnkey`](#turnkey) | MITS 8800b Turnkey Module: boot PROM, serial, auto-start |
| [`vgbs`](#vgbs) | Vector Graphic Bit Streamer: one 8251, two parallel ports |
| [`vgbsii`](#vgbsii) | Vector Graphic Bitstreamer II: 3 8251s, 55 Hz clock |

**Tape**

| Type | What it is |
|---|---|
| [`acr`](#acr) | MITS 88-ACR: audio cassette interface |
| [`uio`](#uio) | MITS 88-UIO: serial port + cassette interface |

**Parallel and printer**

| Type | What it is |
|---|---|
| [`4pio`](#4pio) | MITS 88-4PIO: up to four 6820 parallel ports |
| [`c700`](#c700) | MITS 88-C700: Centronics line-printer controller |
| [`d7a`](#d7a) | Cromemco D+7A: analog + parallel I/O, joysticks |
| [`lpc`](#lpc) | MITS 88-LPC: 88-LP line-printer controller |
| [`music6`](#music6) | Newtech Model 6 Music Board: 6-bit D/A and speaker |
| [`pio`](#pio) | MITS 88-PIO: 8-bit parallel port |

**Video**

| Type | What it is |
|---|---|
| [`cadzilla`](#cadzilla) | CADzilla: HD63484 ACRTC graphics board with a Bt453 RAMDAC |
| [`dazzler`](#dazzler) | Cromemco Dazzler: color graphics |
| [`dazzler2`](#dazzler2) | Cromemco Dazzler II: color graphics, on-board RAM |
| [`edacvs`](#edacvs) | EDA Color Video & Sound: TMS9918A video and AY-3-8910 sound |
| [`polyvti`](#polyvti) | PolyMorphic VTI: 64x16 video with block graphics, keyboard port |
| [`vdb8024`](#vdb8024) | SD Systems VDB-8024: 80x24 video terminal board |
| [`vdm1`](#vdm1) | Processor Technology VDM-1: 16x64 memory-mapped video |
| [`vgfwii`](#vgfwii) | Vector Graphic Flashwriter II: 80x24 video and keyboard port |

**Systems**

| Type | What it is |
|---|---|
| [`sol`](#sol) | Processor Technology Sol-PC I/O: serial, keyboard, tape |

**PROM programmer**

| Type | What it is |
|---|---|
| [`pb1`](#pb1) | SSM PB1: 2708/2716 EPROM programmer |

**Other**

| Type | What it is |
|---|---|
| [`fp`](#fp) | Altair front panel: the SENSE switches at IN 0FFH |
| [`fpb`](#fpb) | North Star FPB-A: BCD floating point arithmetic board |
| [`fujinet`](#fujinet) | FujiNet S-100 board: pipe, disk controller, 2SIO and boot page |
| [`hostbridge`](#hostbridge) | Host Bridge: file transfer to the host (not a period board) |
| [`rtc100`](#rtc100) | SciTronics RTC-100: battery-backed clock/calendar |
| [`ss1`](#ss1) | CompuPro System Support 1: interrupts, timer, clock, serial |
| [`ss100`](#ss100) | PAiA SS-100: Votrax SC-01-A speech synthesizer |
| [`virtc`](#virtc) | MITS 88-VI/RTC: vectored interrupts + real-time clock |


## CPU

### `8080`

MITS 88-CPU: an 8080A CPU board. Decodes nothing -- it drives the bus

**Units:** `8080` (cpu)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `clock_hz` | int | `0` | `0` .. `100000000` | Crystal on the board. 0 runs flat out -- as fast as the host can. |
| `idle` | bool | `true` | `true` \| `false` | At full speed, rest while the guest reads an empty serial line, on any port. On by default. The guest cannot see the rest. |
| `achieved_hz` | int | — | — | LIVE: T-states per real second the run loop last reached -- the crystal you got, beside the one you asked for. Show-only; 0 until it has run. **(show-only — not a key you may set)** |


### `8085`

Generic 8085 CPU board. Decodes nothing -- it drives the bus. The 88-CPU's twin, with an 8085 core (RIM/SIM + TRAP/RST 5.5/6.5/7.5)

**Units:** `8085` (cpu)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `clock_hz` | int | `0` | `0` .. `100000000` | Crystal on the board. 0 runs flat out -- as fast as the host can. |
| `idle` | bool | `true` | `true` \| `false` | At full speed, rest while the guest reads an empty serial line, on any port. On by default. The guest cannot see the rest. |
| `achieved_hz` | int | — | — | LIVE: T-states per real second the run loop last reached -- the crystal you got, beside the one you asked for. Show-only; 0 until it has run. **(show-only — not a key you may set)** |


### `polycpu`

PolyMorphic Systems processor board (POLY 88, System 88): an 8080 with 4K of on-board memory and 16 ports, moved together by BASE (default 0000). Three 1K ROM sockets ([[board.socket]], at + mount), 512 bytes of RAM at BASE+C00, one 8251 (units 'cassette' and 'printer', CONNECT), a 50/60 Hz line clock, single step, and an interrupt encoder for VI0-VI7 in which VI7 is the highest and VIn gives RST 7-n. Pin 73 is not connected

**Units:** `8080` (cpu), `cassette` (serial, CONNECT), `printer` (serial, CONNECT)

#### `[[board.socket]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `at` | int | any | Where the ROM sits: BASE, BASE+400 or BASE+800 |
| `mount` | string | text | What is in the socket: builtin:<name> or a HEX/BIN path, up to 1K. Relative to THIS FILE. |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `clock_hz` | int | `0` | `0` .. `100000000` | Crystal on the board. 0 runs flat out -- as fast as the host can. |
| `idle` | bool | `true` | `true` \| `false` | At full speed, rest while the guest reads an empty serial line, on any port. On by default. The guest cannot see the rest. |
| `achieved_hz` | int | — | — | LIVE: T-states per real second the run loop last reached -- the crystal you got, beside the one you asked for. Show-only; 0 until it has run. **(show-only — not a key you may set)** |
| `base` | enum | `0000` | `0000` \| `8000` \| `E000` | Address of the 4K of on-board memory (pad J, R or S). The 16 ports are at its high byte. The processor still starts at 0000 |
| `line_hz` | enum | `60` | `50` \| `60` | The AC line frequency, which is the rate of the line clock |
| `clock_interrupt` | enum | `vi1` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the line clock goes (pad A): none or vi0 to vi7. PolyMorphic software needs vi1 *(interrupt strap)* |
| `serial_interrupt` | enum | `vi3` | `none` \| `vi3` | Jumper K: the 8251 interrupts on vi3, or not at all. Monitors 3.0 and 4.0 need vi3 *(interrupt strap)* |
| `memory_disable` | bool | `false` | `true` \| `false` | Trace HH is cut and pad H is connected: a 1 in bit 5 of port 4 removes the on-board memory until the bit is 0 again. The ports stay |
| `phantom` | bool | `false` | `true` \| `false` | A wire from pad J to bus pin 67: the board pulls PHANTOM* for each access to its own memory, so a write does not change the memory board under it |

#### Unit `cassette` — `[board.unit.cassette]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint in place of the cassette interface (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `printer` — `[board.unit.printer]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the printer line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `vgzcb`

Vector Graphic ZCB: a Z-80 processor with up to three PROM sockets in E000-EFFF ([[board.socket]], at + mount), 1K of RAM at FC00, one 8251 (unit 'serial', ports 04-07, 06 and 07 repeat 04 and 05) and one 8255 (ports 08-0B). After a reset the board pulls PHANTOM* and every address decodes as the E000 block, until the first memory cycle in E000-FFFF. No on-board interrupts

**Units:** `z80` (cpu), `serial` (serial, CONNECT)

#### `[[board.socket]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `at` | int | any | Where the PROM sits: E000, E400, E800 or EC00 |
| `mount` | string | text | What is in the socket: builtin:<name> or a HEX/BIN path, 1K to 4K. Relative to THIS FILE. |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `clock_hz` | int | `0` | `0` .. `100000000` | Crystal on the board. 0 runs flat out -- as fast as the host can. |
| `idle` | bool | `true` | `true` \| `false` | At full speed, rest while the guest reads an empty serial line, on any port. On by default. The guest cannot see the rest. |
| `achieved_hz` | int | — | — | LIVE: T-states per real second the run loop last reached -- the crystal you got, beside the one you asked for. Show-only; 0 until it has run. **(show-only — not a key you may set)** |
| `group` | int | `0x0` | `0x0` .. `0xE0` | The 32-port group of both chips (area G): 00, 20, 40 ... E0 |
| `serial_port` | int | `0x4` | `0x0` .. `0x1C` | Base of the 8251 in the group (area E). Data at BASE, status and command at BASE+1, repeated at BASE+2 and BASE+3 |
| `parallel_port` | int | `0x8` | `0x0` .. `0x1C` | Base of the 8255 in the group (area E): ports A, B, C and control |
| `boot` | bool | `true` | `true` \| `false` | Jumper B: after a reset every address decodes as the E000 block, until the first memory cycle in E000-FFFF |
| `phantom` | bool | `true` | `true` \| `false` | Jumper C: the board pulls PHANTOM* from a reset until the first memory cycle in E000-FFFF |
| `wait` | enum | `m1` | `m1` \| `none` \| `all` | Area N, the automatic wait state: m1 = one after each M1, none, or all = one on each bus cycle |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | enum | `9600` | `110` \| `150` \| `300` \| `600` \| `1200` \| `2400` \| `4800` \| `9600` | Switch S1, for a guest that selects a clock factor of 16. The 2 MHz clock over 13 makes the label 9600 run at 9615 |
| `connect` | string | `null` | text | The endpoint on the serial line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `z80`

Generic Z80 CPU board. Decodes nothing -- it drives the bus. The 88-CPU's twin, with a Z80 core

**Units:** `z80` (cpu)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `clock_hz` | int | `0` | `0` .. `100000000` | Crystal on the board. 0 runs flat out -- as fast as the host can. |
| `idle` | bool | `true` | `true` \| `false` | At full speed, rest while the guest reads an empty serial line, on any port. On by default. The guest cannot see the rest. |
| `achieved_hz` | int | — | — | LIVE: T-states per real second the run loop last reached -- the crystal you got, beside the one you asked for. Show-only; 0 until it has run. **(show-only — not a key you may set)** |


## Memory

### `bankmem`

S-100 bank-switched RAM. One card, five decoders (card=vector|cromemco64kz|northstar|expandoram2|expandoram3): a write-only select port swaps which RAM plane(s) drive the bus. Each card owns its own decode -- one-hot select (Vector 40), 8-bit bank mask (Cromemco 40), on/off+one-hot toggle (North Star C0), PROM page-select (ExpandoRAM II FF, low nibble), or the ExpandoRAM III PROM map (FF, low nibble)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `card` | enum | `vector` | `vector` \| `cromemco64kz` \| `northstar` \| `expandoram2` \| `expandoram3` | which banked card this is -- each owns its own decode: vector \| cromemco64kz \| northstar \| expandoram2 \| expandoram3 |
| `port` | int | `0x40` | `0x0` .. `0xFF` | the write-only bank-select port. Card default (vector/cromemco 40, northstar C0, expandoram2/expandoram3 FF); overridable, as the real boards relocate it |
| `partition` | enum | `none` | `none` \| `ex48` \| `ex32` | ExpandoRAM II common-memory partition (the EX-48/EX-32 PROM): none \| ex48 \| ex32. ex48 = 48K banked (0000-BFFF) + 16K common (C000-FFFF); ex32 = 32K banked + 32K common (8000-FFFF). The common region is identical in every bank -- what a banked CP/M's resident OS and bank-switch routine live in. `none` (default) is a whole 64K plane |
| `window_lo` | int | `0x0` | `0x0` .. `0xFFFF` | vector: the first address of each plane. A 64K board starts at 0000 |
| `window_hi` | int | `0xFFFF` | `0x0` .. `0xFFFF` | vector: the last address of each plane, jumper area D on a 64K board: FFFF, DFFF (as shipped) or BFFF |
| `banks` | int | `8` | `1` .. `11` | how many switchable banks/planes/pages this subsystem carries (one per board). Card-capped: vector/cromemco 8, northstar 6, expandoram2 10 (11 with a partition: page A). The common region (partition) is not a bank. Setting `ram` derives this. expandoram3 carries 5 pages per board, so it takes 5 or 10 |
| `config` | enum | `cpm` | `cpm` \| `oasis` | ExpandoRAM III S3 switch 5, which PROM map is in force: cpm (ON, the factory setting) = pages in 0000-BFFF under a common 16K at C000; oasis (OFF) = pages in 4000-FFFF over a common 16K at 0000 |
| `bank_enable` | int | `0xFF` | `0x0` .. `0xFF` | ExpandoRAM III S3 bank enables: bit = board x 4 + bank, set = enabled (factory FF). On each board, S3 switch 4 is bank 0 and switch 1 is bank 3. A switched-off bank answers nothing |
| `ram` | int | `512` | `1` .. `640` | total board RAM in KB. Sets the bank count from the current partition: with ex48, 256 -> 5 banks; with none (whole plane), 256 -> 4 banks of 64K. The real ExpandoRAM II is 64K (16K chips) or 256K (64K chips); with ex48 or ex32, ram counts 64K boards of 16K chips (ex48 512 = 8 boards, pages 0-A). expandoram3: 256 (one board) or 512 (two boards) |
| `honors_phantom` | enum | `none` | `none` \| `read` \| `all` | A JUMPER. Another board pulls PHANTOM* (a boot PROM shadowing the RAM this card sits under) -- do I switch off? none \| read \| all. `read` keeps answering writes so a cold-boot loader falls through to this RAM while the PROM shadows reads (an ExpandoRAM II under the SBC-200 boot PROM). Default none -- a plain banked-RAM machine has no PROM overlay |
| `active` | string | — | — | the live bank(s) right now -- the guest sets this by writing the select port. Show-only here **(show-only — not a key you may set)** |
| `fill` | enum | `random` | `zero` \| `random` | RAM contents at power-on: zero \| random (real RAM is not zeroed) |
| `seed` | int | `1` | any | seed for fill=random -- the same seed fills RAM the same way at every POWER, so a run is repeatable |


### `memory`

RAM/ROM board: a list of regions and PHANTOM* -- plain, unbanked memory (bank switching is its own board, `bankmem`)

#### `[[board.region]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `type` | enum | `ram` \| `rom` | RAM, or ROM (which needs a `mount`, unless you want an empty socket) |
| `at` | int | `0x0` .. `0xFFFF` | Where it starts. An address: 0000, F800 |
| `size` | int | `1` .. `65536` | How much. Decimal, and it takes a suffix: 48K, 1024, 2M |
| `mount` | string | text | The ROM image. A file (relative to THIS FILE), or builtin:<name> |
| `relocate` | bool | `true` \| `false` | Move a HEX/S-record image to `at` instead of its own record address |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `honors_phantom` | enum | `all` | `none` \| `read` \| `all` | A JUMPER. Another board pulls PHANTOM* -- do I switch off? none \| read \| all |
| `phantom` | enum | `all` | `none` \| `read` \| `all` | What I ASSERT over my rom regions: none \| read \| all |
| `fill` | enum | `random` | `zero` \| `random` | RAM contents at power-on: zero \| random (real RAM is not zeroed) |
| `seed` | int | `1` | any | Seed for fill=random. The same seed fills RAM the same way at every POWER, so a run is repeatable; change it for a different junk pattern |
| `pages` | string | — | — | the composite page map -- which pages this board answers for. Derived from the regions you declared **(show-only — not a key you may set)** |


### `v2z80rom`

S100Computers V2 Z80 CPU board -- its onboard paged monitor EEPROM (the Z80 itself is board 'z80cpu'). An 8K 28C64 at F000-FFFF holding two 4K pages, builtin:master0 (low) / master1 (high), selected by OUT D3H bit1 (bit0=1 inactivates the EEPROM so RAM shows through). Shadows RAM in its window while enabled. Cold-start the MASTER monitor with startup=["RUN F000"]; the 'I' command boots CP/M 3 off a dualsd card

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xD3` | `0x0` .. `0xFF` | Page/ROM-control latch (D3H): bit1 = EEPROM A12 page select, bit0 = ROM inactivate |


## Disk

### `16fdc`

Cromemco 16FDC: WD FD1793 soft-sector floppy (single + double density), up to 4 drives. Disk registers at 30-34, a TMS 5501 console UART at 00-09 (unit 'tty'), and a 4K RDOS 2.52 boot PROM at C000 (OUT 40H banks it out, RESET restores it). Boots CDOS

**Units:** `tty` (serial, CONNECT), `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `bootstrap` | bool | `true` | `true` \| `false` | The BOOT/MON strap. On (default): the RDOS ROM is mapped at C000 and ¬BOOT reads low, so RDOS boots the disk. Off: the ROM still answers but ¬BOOT reads high (the monitor prompt instead of an auto-boot) |
| `boot_drive` | enum | `A` | `A` \| `B` \| `C` \| `D` | The boot-drive switches (16FDC switches 7 and 8, 64FDC switches 3 and 4). RDOS reads them for an automatic boot, and for its B command with no drive letter |
| `drives` | int | `4` | `1` .. `4` | Drives on the controller (A-D, one-hot select DS4-DS1) |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a disk access completes at once. real: with Auto Wait armed, IN 34 holds READY until DRQ or the end of the command, so seek, head settle and byte times take emulated time, as on the board |

#### Unit `tty` — `[board.unit.tty]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `0` .. `76800` | Line rate. The guest sets it by writing the baud register; this seeds it and shows the effective rate (0 = the register selected no rate) |
| `rate` | string | `full` | text | Console speed: full (as fast as the guest reads) \| real (wall-clock baud) |
| `dcd` | enum | `ground` | `ground` \| `wired` | /DCD pin: grounded on the card, or wired to the connector |
| `cts` | enum | `ground` | `ground` \| `wired` | /CTS pin: grounded on the card, or wired -- and then it gates the transmitter |
| `lines` | string | — | — | Live pin state (show-only). CAPITALS = asserted. in: DCD CTS **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `64fdc`

Cromemco 64FDC: the 16FDC's 1983 successor -- same FD1793 + TMS 5501, carrying an 8K RDOS 3.12 boot PROM at C000-DFFF (OUT 40H banks it out, RESET restores it). Boots CDOS

**Units:** `tty` (serial, CONNECT), `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `bootstrap` | bool | `true` | `true` \| `false` | The BOOT/MON strap. On (default): the RDOS ROM is mapped at C000 and ¬BOOT reads low, so RDOS boots the disk. Off: the ROM still answers but ¬BOOT reads high (the monitor prompt instead of an auto-boot) |
| `boot_drive` | enum | `A` | `A` \| `B` \| `C` \| `D` | The boot-drive switches (16FDC switches 7 and 8, 64FDC switches 3 and 4). RDOS reads them for an automatic boot, and for its B command with no drive letter |
| `drives` | int | `4` | `1` .. `4` | Drives on the controller (A-D, one-hot select DS4-DS1) |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a disk access completes at once. real: with Auto Wait armed, IN 34 holds READY until DRQ or the end of the command, so seek, head settle and byte times take emulated time, as on the board |

#### Unit `tty` — `[board.unit.tty]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `0` .. `76800` | Line rate. The guest sets it by writing the baud register; this seeds it and shows the effective rate (0 = the register selected no rate) |
| `rate` | string | `full` | text | Console speed: full (as fast as the guest reads) \| real (wall-clock baud) |
| `dcd` | enum | `ground` | `ground` \| `wired` | /DCD pin: grounded on the card, or wired to the connector |
| `cts` | enum | `ground` | `ground` \| `wired` | /CTS pin: grounded on the card, or wired -- and then it gates the transmitter |
| `lines` | string | — | — | Live pin state (show-only). CAPITALS = asserted. in: DCD CTS **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `dcdd`

MITS 88-DCDD: 8" hard-sector floppy, up to 16 drives. Three ports at BASE+0..2. INVERTED status bits

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive on the daisy chain |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The DRIVE senses it, so the guest is never told: it writes, the head is inhibited, the bytes go nowhere *(also `writeprotect`)* |
| `media` | enum | `8in` \| `fdc8mb` | Force the format instead of probing the image's size |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it -- a fresh disk to FORMAT. Pair with `media` to pick its geometry |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x8` | `0x0` .. `0xFD` | Base address. The board decodes three ports: BASE+0 .. BASE+2 |
| `drives` | int | `4` | `1` .. `16` | Drives on the daisy chain |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the card's interrupt is soldered *(interrupt strap)* |


### `disk1`

CompuPro Disk 1 (1981), the Disk 1A's predecessor: an NEC uPD765A floppy controller for 8" drives, single and double density, up to 4 drives. Four ports at BASE+0..3 (default C0): 765 status, 765 data, board status / DMA address, and a bit-banged serial line on D7. All data moves by DMA. Carries a 2716 boot EPROM whose selected 256-byte routine answers at 0000 over PHANTOM* until the guest switches it off; any reset turns it back on

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT), `serial` (serial, CONNECT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `media` | enum | `8ss` \| `8ss-sd` \| `8ss-dd256` \| `8ss-dd512` \| `8ss-dd1024` \| `8ds` \| `8ds-sd` \| `8ds-dd256` \| `8ds-dd512` \| `8ds-dd1024` | The diskette: its size and sides, such as 8ds, or a whole format, such as 8ds-dd1024. A blank disk needs it. Without it, the size of the image decides |
| `create` | bool | `true` \| `false` | Make an empty disk file if it is not there, then mount it as a blank disk. A blank needs `media` |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xC0` | `0x0` .. `0xFC` | Base address (S2-3..8). The board decodes four ports: BASE+0 .. BASE+3 (default C0) |
| `rom` | string | `builtin:DISK1` | text | The boot EPROM: builtin:DISK1 (default), or a 2716 image file (Intel HEX, S-records or binary) |
| `routine` | int | `4` | `0` .. `7` | Boot routine (S2-1..2 and J17): the 256-byte page of the EPROM at 0000. J17 at A adds 4. In builtin:DISK1, 4-7 are 8080/Z80 code (default 4) |
| `boot` | bool | `true` | `true` \| `false` | Boot EPROM enable (S1-4). On (default, S1-4 OFF): the ROM answers reads at 0000-00FF over PHANTOM* after a reset. Off: a plain disk controller |
| `port3` | enum | `serial` | `serial` \| `motor` | S1-3: what the port 3 D7 latch drives. serial (default): the RS-232 output line. motor: the MOTOR ON line of the minifloppy cable, D7 = 0 on |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the 765's INT goes (J0-J7 = vi0-vi7, J8 = int; default none, polled) *(interrupt strap)* |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `115200` | Line rate: the far end's setting, and what the guest's delay loop must match. 8 data bits, no parity, 1 stop bit |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `disk1a`

CompuPro Disk 1A: an NEC uPD765A floppy controller for 8" and 5.25" drives, single and double density, up to 4 drives. Four ports at BASE+0..3 (default C0): 765 status / drive select, 765 data, board status / DMA address, motor control. All data moves by DMA. Carries a boot EPROM whose selected 512-byte routine answers at 0000 over PHANTOM* until the guest switches it off; any reset turns it back on

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `media` | enum | `8ss` \| `8ss-sd` \| `8ss-dd256` \| `8ss-dd512` \| `8ss-dd1024` \| `8ds` \| `8ds-sd` \| `8ds-dd256` \| `8ds-dd512` \| `8ds-dd1024` \| `5ss` \| `5ss-sd` \| `5ss-dd256` \| `5ss-dd512` \| `5ss-dd1024` \| `5ds` \| `5ds-sd` \| `5ds-dd256` \| `5ds-dd512` \| `5ds-dd1024` | The diskette: its size and sides, such as 8ds, or a whole format, such as 8ds-dd1024. A blank disk needs it. Without it, the size of the image decides |
| `create` | bool | `true` \| `false` | Make an empty disk file if it is not there, then mount it as a blank disk. A blank needs `media` |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xC0` | `0x0` .. `0xFC` | Base address (S3-2..7). The board decodes four ports: BASE+0 .. BASE+3 (default C0) |
| `rom` | string | `builtin:DISK1A` | text | The boot EPROM: builtin:DISK1A (default), or a 2764 image file (Intel HEX, S-records or binary) |
| `routine` | int | `0` | `0` .. `15` | Boot routine (S1-2..5): the 512-byte page of the EPROM at 0000. 0-3 are 8080/Z80 code |
| `boot` | bool | `true` | `true` \| `false` | Boot EPROM enable (S3-8). On (default): the ROM answers reads at 0000-01FF over PHANTOM* after a reset. Off: a plain disk controller |
| `sense_switch` | bool | `true` | `true` \| `false` | S3-1, read in status bit 2. On (default, reads 0): the CompuPro ROM tells the OS to use a System Support 1 console. Off: an Interfacer 3/4 |
| `mini_motor_control` | bool | `true` | `true` \| `false` | Jumper J11, in the 5.25" MTR ON line. On (default, J11 installed): bit 7 of the Motor Control Register runs the 5.25" motors, and they stop about 15 seconds after the last access. Off: the 5.25" motors run all the time. The 8" motors always follow bits 4-7 |
| `interrupt` | enum | `vi4` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the 765's INT goes (J10; CompuPro used vi4) *(interrupt strap)* |


### `dualide`

S100Computers IDE-AB (CF): the IDE/CompactFlash half of the IDE+ESP32 combination board -- two CF sockets (drives 0/1 = A:/B:) for CP/M 3. Five 8255 ports at BASE+0..4 (default 30): A/B data, C control lines, mode config, drive select. Programmed-I/O ATA register engine (LBA read/write, 512-byte sectors). No boot PROM -- the CPU board's monitor boots CP/M from the CF. Mounts the SAME card image as dualsd (a .img with a .geo geometry sidecar); pair with dualsd for the full A:/B:+C:/D: system

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `1` | Which CF socket (0 = drive A:, 1 = drive B:) |
| `mount` | string | text | The card image (a .img with a sibling .geo geometry) to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the card *(also `writeprotect`)* |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x30` | `0x0` .. `0xFB` | Base address. The board decodes five 8255 ports: BASE..BASE+4 (A,B,C,cfg,drive) |


### `dualsd`

S100Computers Dual SD: two microSD sockets (drives 0/1) presented as raw 512-byte-sector CF/SD cards, for CP/M 3. Two ports at BASE+0..1 (default 80): status/command + data. Programmed-I/O command/handshake engine (33H-lead + 8 commands). No boot PROM -- the CPU board's monitor loads CP/M from track 0. Mount a card image (a .img with a .geo geometry sidecar)

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `1` | Which SD socket (0 = drive 1 / C:, 1 = drive 2 / D:) |
| `mount` | string | text | The card image (a .img with a sibling .geo geometry) to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the card *(also `writeprotect`)* |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x80` | `0x0` .. `0xFE` | Base address. The board decodes two ports: BASE (status/command) and BASE+1 (data) |


### `fdcplus`

FarmTek FDC+. drivetype=5 is the 1.5 MB floppy: one 10,240-byte sector a track, from the disk images in drive0..drive3. drivetype=7 (8", with the 8 MB drive) and 6 (Minidisk) are the serial drive, which is compatible with the 88-DCDD/88-MDS. A drive server on unit 'line' holds the images, and the board fetches a whole track at a time. The drive type is read at power-on. Four ports at BASE+0..3 (08 or 80)

**Units:** `line` (serial, CONNECT), `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive: 0-3. Drive type 5 only |
| `mount` | string | text | The 1.5 MB disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive tells the card, and the card tells the 8080: status bit 4 *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x8` | `0x0` .. `0xFC` | Base address: 08, or 80 with the address jumpers moved. Four ports, BASE+0 .. BASE+3 |
| `drivetype` | int | `7` | `5` .. `7` | Drive Type switches (S3), read at power-on: 5 = 1.5 MB floppy, 6 = serial drive as a Minidisk, 7 = serial drive as an 8" drive |
| `baud` | int | `403200` | `9600` .. `460800` | Serial drive baud rate: 9600, 19200, 38400, 57600, 76800, 230400, 403200 (preferred) or 460800 |
| `connect` | string | `null` | text | The drive server on the other end of the line (CONNECT sets this) |

#### Unit `line` — `[board.unit.line]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `hdsk`

MITS 88-HDSK Datakeeper: Pertec hard disk, 256-byte sectors from a linear .DSK. Eight ports at BASE+0..7 (default A0). Command/handshake protocol, four page buffers

**Units:** `drive0` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | any | Which logical drive (slot = unit*2 + platter) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xA0` | `0x0` .. `0xF8` | Base address. The board decodes eight ports: BASE+0 .. BASE+7 |
| `drives` | int | `1` | `1` .. `8` | Logical drives (one platter each): slot = unit*2 + platter |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the card's interrupt is soldered *(interrupt strap)* |


### `icom`

iCOM FD3712/FD3812 8" floppy: a programmed-I/O command/handshake controller on the S-100 Interface board. Two ports at BASE+0..1 (default C0) plus a boot PROM and 6810 scratch RAM in high memory (rom=builtin:icom-fd3712-cpm | icom-fd3712-fdos | icom-fd3812-cpm). Boots CP/M 2.2 (single and double density) and FDOS. Up to 4 drives

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `1` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk *(also `writeprotect`)* |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xC0` | `0x0` .. `0xFE` | Base address. The board decodes two ports: BASE (command/status) and BASE+1 (data) |
| `rom` | string | `builtin:icom-fd3712-cpm` | text | The boot PROM this interface board carries: builtin:icom-fd3712-cpm (CP/M 2.2, single density, F000), builtin:icom-fd3712-fdos (FDOS, C000), or builtin:icom-fd3812-cpm (CP/M 2.2, double density, F000). The window base and the 6810 scratch RAM follow the image |
| `drives` | int | `2` | `1` .. `4` | Drives on the controller (unit 0..3, selected by cDRVSEC bits 7:6) |


### `jadedd`

Jade Double D Rev C: an intelligent double-density floppy controller with its own Z80A, 2 K RAM and WD FD1791. The host loads a program (Jade's DCM2) through a 1 K window at E000-FC00 and talks to it through one port (40-43, default 43). Up to 4 drives

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x43` | `0x40` .. `0x43` | The host I/O port, set by switches P0 and P1: 40, 41, 42 or 43 (default 43, the port the Jade software uses) |
| `window` | int | `0xE000` | `0xE000` .. `0xFC00` | Where the host sees the 1 K memory window, set by switches M10-M12: a 1 K boundary from E000 to FC00 (default E000) |
| `phantom` | bool | `false` | `true` \| `false` | The PHAN* jumper. On: the board pulls PHANTOM* while the host reads the window, so the window can overlap RAM that honors PHANTOM* |
| `interrupt` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | The VI line the board pulls when its Z80 has halted (none by default) *(interrupt strap)* |
| `size` | enum | `8` | `8` \| `5` | The CLOCK SELECT jumper. 8: 8-inch drives, Z80 at 4 MHz, FD1791 at 2 MHz. 5: 5.25-inch drives, Z80 at 2 MHz, FD1791 at 1 MHz |


### `mdriveh`

CompuPro M-Drive/H (board 197B): a solid-state disk of 512K dynamic RAM per board, reached through two I/O ports at BASE, BASE+1 (default C6, C7). Three OUTs to BASE+1 load a 22-bit address, high byte first; each IN or OUT at BASE moves one byte and counts the address up. One entry is the whole set of up to 8 boards (`boards`); an address on a board that is not there reads FF. Neither reset changes the RAM; POWER refills it

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xC6` | `0x0` .. `0xFE` | Base address (S1-1..7 = A7-A1). The data port is BASE, the address port BASE+1 (default C6) |
| `boards` | int | `1` | `1` .. `8` | How many 512K boards share the ports, 1-8. They take the cascade numbers 0 to boards-1 (S1-8..10), so they fill the address space from 0 without a gap |
| `fill` | enum | `random` | `zero` \| `random` | RAM contents at power-on: zero \| random (real RAM is not zeroed) |
| `seed` | int | `1` | any | seed for fill=random -- the same seed fills RAM the same way at every POWER, so a run is repeatable |
| `address` | int | — | — | the 22-bit address counter -- the guest loads it with three OUTs to BASE+1 **(show-only — not a key you may set)** |


### `mds`

MITS 88-MDS: 5.25" minidisk, 4 drives. Same three ports as the dcdd -- but 300 RPM, 64 us/byte, and a motor that stops after 6.4 s

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive on the daisy chain |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The DRIVE senses it, so the guest is never told: it writes, the head is inhibited, the bytes go nowhere *(also `writeprotect`)* |
| `media` | enum | `minidisk` | Force the format instead of probing the image's size |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it -- a fresh disk to FORMAT. Pair with `media` to pick its geometry |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x8` | `0x0` .. `0xFD` | Base address. The board decodes three ports: BASE+0 .. BASE+2 |
| `drives` | int | `4` | `1` .. `4` | Drives on the daisy chain |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the card's interrupt is soldered *(interrupt strap)* |
| `motor` | enum | `free` | `free` \| `real` | free: always at speed (default). real: 1 s spin-up, and it stops after 6.4 s |


### `mdsa`

North Star MDS-A: single-density 5.25" hard-sector floppy, up to 3 drives. No ports: a 1 K memory block at BASE (default E800) where a memory READ is the command. Boot PROM on the board -- RUN E900

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `2` | Which drive. Unit 0 is the drive that North Star calls drive 1 |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the diskette. The guest sees it in the WP status bit *(also `writeprotect`)* |
| `media` | enum | `sd` | Force the format instead of probing the image's size |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it -- a blank diskette for the guest to format |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xE800` | `0x0` .. `0xFC00` | Origin of the 1 K block. The built-in PROM is the standard part and runs only at E800 |
| `drives` | int | `3` | `1` .. `3` | Drives on the cable |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the sector-pulse interrupt is jumpered (lower left of the board) *(interrupt strap)* |
| `motor` | enum | `free` | `free` \| `real` | free: the motors run until they are stopped (default). real: they stop by themselves after the board's count of revolutions |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a read-data or write-data access completes at once. real: it holds READY until the byte is under the head, so a sector transfer takes emulated time, as on the board |


### `mdsad`

North Star MDS-A-D: double-density 5.25" hard-sector floppy (single, double and two-sided), up to 4 drives. No ports: a 1 K memory block at BASE (default E800) where a memory READ is the command. Boot PROM on the board -- RUN E800

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive. Unit 0 is the drive that North Star calls drive 1 |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the diskette. The guest sees it in the WP status bit *(also `writeprotect`)* |
| `media` | enum | `sd` \| `dd` \| `quad` | Force the format instead of probing the image's size |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it -- a blank diskette for the guest to format |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xE800` | `0x0` .. `0xFC00` | Origin of the 1 K block. The built-in PROM is the standard part and runs only at E800 |
| `drives` | int | `4` | `1` .. `4` | Drives on the cable |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the sector-pulse interrupt is jumpered (lower left of the board) *(interrupt strap)* |
| `motor` | enum | `free` | `free` \| `real` | free: the motors run until they are stopped (default). real: they stop by themselves after the board's count of revolutions |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a read-data or write-data access completes at once. real: it holds READY until the byte is under the head, so a sector transfer takes emulated time, as on the board |


### `polydd`

PolyMorphic Systems 5.25" double density disk controller (System 88 8813 and 8810): three drives with 20 sectors of 256 bytes on a track. Straps set one or two sides (`sides`), 35 or 77 tracks (`tracks`) and the drive table (`timing`). The host works through shared memory at 1C00-1EFF: a control area, a state byte at 1C04 and two pages. The board is a model of what its Z80 program (ROM 035095) does there; it does not run that program, so command F7 (run host code) answers an error. The image holds the data alone, in logical sector order: 358,400 bytes with two sides, 179,200 with one

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `2` | Which drive, 0 to 2. PolyMorphic software calls them 1 to 3 |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. A write gets error 05, and the disk keeps its bytes *(also `writeprotect`)* |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `sides` | int | `2` | `1` .. `2` | Sides of the drives (IC50 pin 15). A one-sided disk has 700 sectors. Remove the disks before you change it |
| `tracks` | enum | `35` | `35` \| `77` | Tracks on each side (IC50 pin 13), read at power-on. 77 is for the Micropolis 1015 MOD II, a one-sided drive. Remove the disks before you change it |
| `timing` | enum | `slow` | `slow` \| `fast` | Drive table for two-sided drives with 35 tracks (IC50 pin 4), read at power-on. It changes only the bytes at 1C0D |


### `polysd`

PolyMorphic Systems single-density disk controller (POLY 88, System 88): three 5.25" drives of 35 tracks, 10 hard sectors and 256 bytes, one side. A 6852 at ports 20-27 and an 8255 at ports 28-2F, with no jumpers. The guest moves each byte. Each sector pulls VI5. The image holds the data alone (89,600 bytes), and the board makes the sector header and the checksum

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `2` | Which drive, 0 to 2. PolyMorphic software calls them 1 to 3 |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The guest reads it at port 29 bit 5, and the disk keeps its bytes *(also `writeprotect`)* |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

*No settable properties.*


### `tarbell`

Tarbell #1011: single-density WD FD1771 floppy, up to 4 drives. Eight ports at BASE+0..7 (default F8). Carries a 32-byte boot PROM that shadows 0000 over PHANTOM* -- boots CP/M automatically at reset (bootstrap=on)

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `bootstrap` | bool | `true` | `true` \| `false` | The boot-PROM enable DIP. On (default): the 32-byte PROM shadows 0000 over PHANTOM* at reset and boots the disk. Off: a plain disk controller, no PROM |
| `port` | int | `0xF8` | `0x0` .. `0xF8` | Base address. The board decodes eight ports: BASE+0 .. BASE+7 (default F8) |
| `drives` | int | `4` | `1` .. `4` | Drives on the controller (binary select 0-3) |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the card's interrupt is soldered *(interrupt strap)* |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a disk access completes at once. real: the wait port holds READY until the next byte or the end of the command, so seek, head settle and byte times take emulated time, as on the board |


### `tarbelldd`

Tarbell #2022: double-density WD FD1791 floppy (mixed-density media, SD track 0), up to 4 drives. The single-density card's twin with a bitmap OUT-FC latch and a port-FD DMA/ext-addr register. Same 32-byte boot PROM

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `bootstrap` | bool | `true` | `true` \| `false` | The boot-PROM enable DIP. On (default): the 32-byte PROM shadows 0000 over PHANTOM* at reset and boots the disk. Off: a plain disk controller, no PROM |
| `port` | int | `0xF8` | `0x0` .. `0xF8` | Base address. The board decodes eight ports: BASE+0 .. BASE+7 (default F8) |
| `drives` | int | `4` | `1` .. `4` | Drives on the controller (binary select 0-3) |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the card's interrupt is soldered *(interrupt strap)* |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a disk access completes at once. real: the wait port holds READY until the next byte or the end of the command, so seek, head settle and byte times take emulated time, as on the board |
| `dmaport` | int | `0xE0` | `0x0` .. `0xF0` | Base of the on-card 8257 DMA controller's 16-port register block (default E0). The DMA-mode CBIOS programs ADR/WCT here; the SD2DD strap is E0 |


### `versafloppy`

SD Systems VersaFloppy I/II: WD FD177x soft-sector floppy, up to 4 drives. Eight ports at BASE+0..7 (default 60). variant=vfi (FD1771, single density) | vfii (FD1791, single+double). Boots SDOS with the SBC-200 + DDBIOS

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive (0..3) |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The drive senses it, so the guest is never told *(also `writeprotect`)* |
| `media` | enum | `8sd` \| `8dd` \| `8dd256` \| `8sd-ds` \| `8dd-ds` \| `8dd256-ds` \| `5sd` \| `5sd-ds` \| `5dd` \| `5dd-ds` | Force the format instead of probing the image's size |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `variant` | enum | `vfii` | `vfi` \| `vfii` | Which board: vfi (FD1771, single density) or vfii (FD1791, single and double density). vfii is the default -- it boots SDOS's DD-256 disks |
| `port` | int | `0x60` | `0x0` .. `0xF8` | Base address. The board decodes eight ports: BASE+0 .. BASE+7 (60H) |
| `drives` | int | `4` | `1` .. `4` | Drives on the controller (one-hot select D0-D3) |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the card's interrupt is soldered *(interrupt strap)* |
| `timing` | enum | `full` | `full` \| `real` | Disk timing. full: a disk access completes at once. real: the data port holds READY until the next byte or the end of the command (while the wait-state circuit is enabled), so seek, head settle and byte times take emulated time, as on the board |


### `vgdmdc`

Vector Graphic Dual-Mode Disk Controller, floppy half: 4 drives of 77-track 16-hard-sector disks in 275-byte slots, 1 or 2 sides, at four ports from PORT (default C0). A 512-byte buffer RAM, a 32-bit ECC, and a 4-second motor timer. While busy the board answers no port. Monitor 4.3 boots from drive 1

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive, 0 to 3. Monitor 4.3 boots from drive 1 |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The guest reads it at status 0 bit 0, and the drive drops the write *(also `writeprotect`)* |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xC0` | `0x0` .. `0xF0` | Base address, set by jumper block D. The board decodes BASE+0 .. BASE+3 |


### `vgmdc`

Vector Graphic Micropolis Disk Controller Board: 4 drives of 77-track 16-hard-sector disks in 275-byte slots, in a 1K memory block at BASE (default F800). A boot PROM, four registers at BASE+200, no buffer and no DMA: the guest moves each byte, paced by PRDY. Holds the MBOOT ROM

**Units:** `drive0` (disk, MOUNT), `drive1` (disk, MOUNT), `drive2` (disk, MOUNT), `drive3` (disk, MOUNT)

#### `[[board.drive]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `unit` | int | `0` .. `3` | Which drive, 0 to 3. The boot ROM reads drive 0 |
| `mount` | string | text | The disk image to put in it. Relative to THIS FILE. |
| `readonly` | bool | `true` \| `false` | Write-protect the disk. The guest reads it at status bit 4, and the board drops the write *(also `writeprotect`)* |
| `create` | bool | `true` \| `false` | Make the disk file (empty) if it is not there, then mount it |
| `faults` | string | text | Bad sectors on the disk: <track>/<head>/<sector> <kind> [count=N], with a ';' between two faults. The kind is data, id, missing or write. With no count, the sector fails each time. The image does not change |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xF800` | `0xC000` .. `0xFC00` | Base address, set by W1-W4. Any 1K boundary from C000 to FC00. Vector's 56K machines use F800, and 48K machines use D800 |
| `speed` | enum | `4mhz` | `4mhz` \| `2mhz` | Jumper W9: the processor speed that sector register bit 5 reports |
| `ready` | enum | `forced` | `forced` \| `drive` | RDY status: forced is true with a drive selected, the Rev. 1 standard. drive is true only with a disk in the drive |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Interrupt jumper, for the interrupt on each sector *(interrupt strap)* |


## Serial

### `2sio`

MITS 88-2SIO: two 6850 ACIAs, units 'a' and 'b'. Four ports at BASE+0..3

**Units:** `a` (serial, CONNECT), `b` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x10` | `0x0` .. `0xFC` | Base address. The board decodes four ports: BASE+0 .. BASE+3 |

#### Unit `a` — `[board.unit.a]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `76800` | Line rate. A JUMPER on the real card -- software cannot change it, and there is no free-running setting: the rate paces the line |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this channel's IRQ is jumpered: none \| int \| vi0..vi7 *(interrupt strap)* |
| `dcd` | enum | `ground` | `ground` \| `wired` | /DCD pin: grounded on the card, or wired to the connector |
| `cts` | enum | `ground` | `ground` \| `wired` | /CTS pin: grounded on the card, or wired -- and then it gates the transmitter |
| `lines` | string | — | — | Live pin state (show-only). CAPITALS = asserted. in: DCD CTS, out: RTS BRK **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `b` — `[board.unit.b]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `76800` | Line rate. A JUMPER on the real card -- software cannot change it, and there is no free-running setting: the rate paces the line |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this channel's IRQ is jumpered: none \| int \| vi0..vi7 *(interrupt strap)* |
| `dcd` | enum | `ground` | `ground` \| `wired` | /DCD pin: grounded on the card, or wired to the connector |
| `cts` | enum | `ground` | `ground` \| `wired` | /CTS pin: grounded on the card, or wired -- and then it gates the transmitter |
| `lines` | string | — | — | Live pin state (show-only). CAPITALS = asserted. in: DCD CTS, out: RTS BRK **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `gsio`

Generic SIO: a strap-configurable serial board with TWO independent channels, units 'a' and 'b' (configure each under [board.unit.a] / [board.unit.b]). Basic transmit/receive only -- no programmable word length, parity, stop bits or framing/overrun status; a specific card that needs those is a separate emulated board. Per channel you strap: a status/control port (status_port -- read synthesizes DAV/TBMT at bit positions you pick, write is discarded) and a data port (data_port); one inverter_gate knob inverts both status bits together. Built-in profiles preset the straps: profile=sior1 (MITS SIO Rev 1, the default) | sior0 (MITS SIO Rev 0) | tuart (Cromemco TU-ART) | imsai-sio2 | compupro-if2 (CompuPro Interfacer II) | compupro-ss1 (CompuPro System Support 1). Channel a defaults to ports 0/1, b to 2/3. Polled, no interrupts. CONNECT each channel to a file, socket, serial port, in:/out:

**Units:** `a` (serial, CONNECT), `b` (serial, CONNECT)

#### Board properties

*No settable properties.*

#### Unit `a` — `[board.unit.a]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `profile` | enum | `sior1` | `custom` \| `sior1` \| `sior0` \| `tuart` \| `imsai-sio2` \| `compupro-if2` \| `compupro-ss1` | Built-in card to preset the straps from: custom, or a named board. Selecting one sets status_port/data_port/bits/inverter_gate (still overridable) |
| `status_port` | int | `0x0` | `0x0` .. `0xFF` | Status(read)/control(write) port. Control writes are discarded |
| `data_port` | int | `0x1` | `0x0` .. `0xFF` | Data port: receive(read)/transmit(write) |
| `dav` | int | `0` | `0` .. `7` | Status bit (0-7) carrying DAV, data available (a byte to receive) |
| `tbmt` | int | `7` | `0` .. `7` | Status bit (0-7) carrying TBMT, transmit buffer empty (ready to send) |
| `inverter_gate` | bool | `true` | `true` \| `false` | Route both status bits through the inverter gate -- asserted DAV/TBMT read 0 (active low) |
| `baud` | int | `9600` | any | Line rate programmed onto a CONNECTed real serial port (8N1). Inert on a socket/file; does not pace the emulated line |
| `connect` | string | `null` | text | The endpoint on the serial line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `b` — `[board.unit.b]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `profile` | enum | `sior1` | `custom` \| `sior1` \| `sior0` \| `tuart` \| `imsai-sio2` \| `compupro-if2` \| `compupro-ss1` | Built-in card to preset the straps from: custom, or a named board. Selecting one sets status_port/data_port/bits/inverter_gate (still overridable) |
| `status_port` | int | `0x2` | `0x0` .. `0xFF` | Status(read)/control(write) port. Control writes are discarded |
| `data_port` | int | `0x3` | `0x0` .. `0xFF` | Data port: receive(read)/transmit(write) |
| `dav` | int | `0` | `0` .. `7` | Status bit (0-7) carrying DAV, data available (a byte to receive) |
| `tbmt` | int | `7` | `0` .. `7` | Status bit (0-7) carrying TBMT, transmit buffer empty (ready to send) |
| `inverter_gate` | bool | `true` | `true` \| `false` | Route both status bits through the inverter gate -- asserted DAV/TBMT read 0 (active low) |
| `baud` | int | `9600` | any | Line rate programmed onto a CONNECTed real serial port (8N1). Inert on a socket/file; does not pace the emulated line |
| `connect` | string | `null` | text | The endpoint on the serial line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `interfacer1`

CompuPro Interfacer 1 (Godbout 133H): two serial channels 'a' and 'b', each a real 1602-family UART at its own 2-port block (switch S2/S3: port, enabled; default A at 00-01, B at 02-03), data at the even address and status at the odd one unless J14 swaps them (swap_ports). An OUT to the status address writes a control latch: each 1 bit inverts that line from its power-up strap and each 0 returns it, for the word format (data_bits 7/8, parity_sense, parity, stop_bits), the RS-232 outputs ca (RTS) and cd (DTR), and the two interrupt enables; reset clears the latch. The status byte is TBMT D0, DAV D1, OPT D2 (opt = cf or eoc), PE D3, OR D4, FE D5, CC D6, CB D7; the RS-232 inputs read 0 when ON. Per channel, RxINT (DAV and the RX enable) and TxINT (TBMT and the TX enable) are jumpered on J11 to vi0..vi7 or none (rx_int/tx_int); J11 has no pin-73 position. Baud from switch S1, 50-19200. CONNECT each channel to a file, socket, serial port, in:/out:

**Units:** `a` (serial, CONNECT), `b` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `swap_ports` | bool | `false` | `true` \| `false` | J14: move the trace from B-C to A-B, so both channels have status at the switch address and data at +1. Off (factory) = data first, status second |

#### Unit `a` — `[board.unit.a]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x0` | `0x0` .. `0xFE` | Switch S2 (Channel A) / S3 (Channel B), positions 1-7: the channel's 2-port block, A7-A1, so an even address |
| `enabled` | bool | `true` | `true` \| `false` | Switch S2/S3 position 8: off = ON = the channel is removed from the I/O space |
| `baud` | enum | `9600` | `50` \| `75` \| `110` \| `134.5` \| `150` \| `300` \| `600` \| `1200` \| `1800` \| `2000` \| `2400` \| `3600` \| `4800` \| `7200` \| `9600` \| `19200` | Switch S1 (positions 1-4 for A, 5-8 for B): the BR1941 rate |
| `data_bits` | enum | `8` | `7` \| `8` | Power-up NBI (J7/J8 1-16 = 7, 2-15 = 8). Control bit D7 flips it |
| `parity_sense` | enum | `odd` | `odd` \| `even` | Power-up EPS (J7/J8 3-14 = odd, 4-13 = even). Control bit D6 flips it |
| `parity` | enum | `off` | `on` \| `off` | Power-up NP (J7/J8 5-12 = on, 6-11 = off). Control bit D5 flips it |
| `stop_bits` | enum | `1` | `1` \| `2` | Power-up TSB (J7/J8 7-10 = 1, 8-9 = 2). Control bit D4 flips it |
| `ca` | enum | `spacing` | `spacing` \| `marking` | Power-up CA, RS-232 RTS (J9/J10 1-16 = spacing/ON, 2-15 = marking/OFF). Control bit D3 flips it |
| `cd` | enum | `spacing` | `spacing` \| `marking` | Power-up CD, RS-232 DTR (J9/J10 3-14 = spacing/ON, 4-13 = marking/OFF). Control bit D2 flips it |
| `tx_int_enable` | enum | `off` | `off` \| `on` | Power-up TXINTE (J9/J10 5-12 = off, 6-11 = on). Control bit D1 flips it |
| `rx_int_enable` | enum | `off` | `off` \| `on` | Power-up RXINTE (J9/J10 7-10 = off, 8-9 = on). Control bit D0 flips it |
| `opt` | enum | `cf` | `cf` \| `eoc` | J12 (A) / J13 (B): what status bit D2 reads -- cf = the RS-232 CF input (B-A, reads 0 when ON), eoc = the UART's End Of Character (B-C) |
| `rx_int` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | J11: where RxINT (DAV AND RXINTE) is jumpered: none \| vi0..vi7 *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | J11: where TxINT (TBMT AND TXINTE) is jumpered: none \| vi0..vi7. A LEVEL, held while the transmitter is idle *(interrupt strap)* |
| `control` | int | — | — | What the guest last wrote to the control port (the 74LS175 latches) **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `b` — `[board.unit.b]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x2` | `0x0` .. `0xFE` | Switch S2 (Channel A) / S3 (Channel B), positions 1-7: the channel's 2-port block, A7-A1, so an even address |
| `enabled` | bool | `true` | `true` \| `false` | Switch S2/S3 position 8: off = ON = the channel is removed from the I/O space |
| `baud` | enum | `9600` | `50` \| `75` \| `110` \| `134.5` \| `150` \| `300` \| `600` \| `1200` \| `1800` \| `2000` \| `2400` \| `3600` \| `4800` \| `7200` \| `9600` \| `19200` | Switch S1 (positions 1-4 for A, 5-8 for B): the BR1941 rate |
| `data_bits` | enum | `8` | `7` \| `8` | Power-up NBI (J7/J8 1-16 = 7, 2-15 = 8). Control bit D7 flips it |
| `parity_sense` | enum | `odd` | `odd` \| `even` | Power-up EPS (J7/J8 3-14 = odd, 4-13 = even). Control bit D6 flips it |
| `parity` | enum | `off` | `on` \| `off` | Power-up NP (J7/J8 5-12 = on, 6-11 = off). Control bit D5 flips it |
| `stop_bits` | enum | `1` | `1` \| `2` | Power-up TSB (J7/J8 7-10 = 1, 8-9 = 2). Control bit D4 flips it |
| `ca` | enum | `spacing` | `spacing` \| `marking` | Power-up CA, RS-232 RTS (J9/J10 1-16 = spacing/ON, 2-15 = marking/OFF). Control bit D3 flips it |
| `cd` | enum | `spacing` | `spacing` \| `marking` | Power-up CD, RS-232 DTR (J9/J10 3-14 = spacing/ON, 4-13 = marking/OFF). Control bit D2 flips it |
| `tx_int_enable` | enum | `off` | `off` \| `on` | Power-up TXINTE (J9/J10 5-12 = off, 6-11 = on). Control bit D1 flips it |
| `rx_int_enable` | enum | `off` | `off` \| `on` | Power-up RXINTE (J9/J10 7-10 = off, 8-9 = on). Control bit D0 flips it |
| `opt` | enum | `cf` | `cf` \| `eoc` | J12 (A) / J13 (B): what status bit D2 reads -- cf = the RS-232 CF input (B-A, reads 0 when ON), eoc = the UART's End Of Character (B-C) |
| `rx_int` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | J11: where RxINT (DAV AND RXINTE) is jumpered: none \| vi0..vi7 *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | J11: where TxINT (TBMT AND TXINTE) is jumpered: none \| vi0..vi7. A LEVEL, held while the transmitter is idle *(interrupt strap)* |
| `control` | int | — | — | What the guest last wrote to the control port (the 74LS175 latches) **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `io4`

SSM IO-4 (2P+2S): the real Solid State Music board -- two full-duplex serial channels AND a four-port parallel section. Serial units 'a'/'b' are real 1602-family UARTs with programmable word length (data_bits 5-8), parity and stop bits (unlike the generic gsio), plus the full status-word strap-up (stat_* map, invert_status, port_reversal) and named profiles (default altair-rev1). A 4-port block set by switch S3 (default 0-3): Serial A status/data at BASE+0/+1, Serial B at BASE+2/+3. Parallel units 'pa'/'pb' are 8212 latched ports (input latch + service request, output latch) on their own 2-port block set by switch S4 (par_port, default 4-5): Parallel A at PAR+0, B at PAR+1; a byte the far end sends is strobed in, a write latches out, and the §3.2.2 status/data console flag is strappable (dav_bit/dav_source/dav_active_low). If the two blocks overlap, neither section answers the shared ports. Each serial channel's receive (DAV) and transmit (TBMT) and each parallel input (service request) can raise an interrupt, strapped on header W4 to a VI line, pin 73 (int), or none (rx_int/tx_int per serial channel, int per parallel port) -- there is no software enable, the strap is the enable, and a parallel input interrupt rises even when the port is not addressed. Configure each unit under [board.unit.a] / [board.unit.pa] etc.; CONNECT each to a file, socket, serial port, in:/out:

**Units:** `a` (serial, CONNECT), `b` (serial, CONNECT), `pa` (serial, CONNECT), `pb` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x0` | `0x0` .. `0xFC` | Serial base address (switch S3) -- a 4-PORT BLOCK, so a multiple of 4. Serial A at BASE+0/+1, Serial B at BASE+2/+3 |
| `par_port` | int | `0x4` | `0x0` .. `0xFE` | Parallel base address (switch S4) -- a 2-PORT BLOCK, so a multiple of 2. Parallel A (J6-in/J5-out) at BASE, Parallel B (J4-in/J3-out) at BASE+1. If it overlaps the serial block, neither section answers the shared ports |

#### Unit `a` — `[board.unit.a]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `profile` | enum | `altair-rev1` | `custom` \| `altair-rev1` \| `altair-rev0` \| `i8251` \| `proctech` \| `imsai` | Preset the status straps from a host personality: custom, altair-rev1 (the default and the SSM 8080 monitor console), altair-rev0, i8251, proctech, imsai. Sets stat_*, invert_status and port_reversal (overridable) |
| `stat_dav` | enum | `0` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying DAV, data available (0-7 \| none) |
| `stat_tbmt` | enum | `7` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying TBMT, transmit buffer empty (0-7 \| none) |
| `stat_teoc` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying TEOC, transmitter end of character (0-7 \| none) |
| `stat_ror` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying ROR, receiver over-run (0-7 \| none; always inactive) |
| `stat_rpe` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying RPE, receiver parity error (0-7 \| none; always inactive) |
| `stat_rfe` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying RFE, receiver framing error (0-7 \| none; always inactive) |
| `invert_status` | bool | `true` | `true` \| `false` | Invert every status bit -- a 74368 buffer (negative sense): an asserted signal reads 0, an inactive one reads 1. Off = 74367 (positive sense) |
| `port_reversal` | bool | `false` | `true` \| `false` | Reverse the channel's two ports (S1/S2-PR): off = status first, data last (MITS, Proc Tech); on = data first, status last (IMSAI) |
| `rx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the receive interrupt (a new character, DAV) is strapped on header W4: none \| int \| vi0..vi7. Canonical: vi1 (Serial A) / vi0 (Serial B) *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the transmit interrupt (buffer empty, TBMT) is strapped on header W4: none \| int \| vi0..vi7. It is a LEVEL -- held while the transmitter is idle. Canonical: vi2 (Serial A) / vi3 (Serial B) *(interrupt strap)* |
| `baud` | int | `9600` | `50` .. `25000` | Line rate (header W3). RX and TX share one rate here -- a real host serial port cannot be split. Canonical IO-4 rates: 55-9600 |
| `data_bits` | int | `8` | `5` .. `8` | Data bits per character (S1/S2 NDB1+NDB2) |
| `stop_bits` | int | `1` | `1` .. `2` | Stop bits (S1/S2 NSB): 1 or 2 |
| `parity` | enum | `none` | `none` \| `odd` \| `even` | Parity (S1/S2 NPB/POE): none \| odd \| even |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `b` — `[board.unit.b]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `profile` | enum | `altair-rev1` | `custom` \| `altair-rev1` \| `altair-rev0` \| `i8251` \| `proctech` \| `imsai` | Preset the status straps from a host personality: custom, altair-rev1 (the default and the SSM 8080 monitor console), altair-rev0, i8251, proctech, imsai. Sets stat_*, invert_status and port_reversal (overridable) |
| `stat_dav` | enum | `0` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying DAV, data available (0-7 \| none) |
| `stat_tbmt` | enum | `7` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying TBMT, transmit buffer empty (0-7 \| none) |
| `stat_teoc` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying TEOC, transmitter end of character (0-7 \| none) |
| `stat_ror` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying ROR, receiver over-run (0-7 \| none; always inactive) |
| `stat_rpe` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying RPE, receiver parity error (0-7 \| none; always inactive) |
| `stat_rfe` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit carrying RFE, receiver framing error (0-7 \| none; always inactive) |
| `invert_status` | bool | `true` | `true` \| `false` | Invert every status bit -- a 74368 buffer (negative sense): an asserted signal reads 0, an inactive one reads 1. Off = 74367 (positive sense) |
| `port_reversal` | bool | `false` | `true` \| `false` | Reverse the channel's two ports (S1/S2-PR): off = status first, data last (MITS, Proc Tech); on = data first, status last (IMSAI) |
| `rx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the receive interrupt (a new character, DAV) is strapped on header W4: none \| int \| vi0..vi7. Canonical: vi1 (Serial A) / vi0 (Serial B) *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the transmit interrupt (buffer empty, TBMT) is strapped on header W4: none \| int \| vi0..vi7. It is a LEVEL -- held while the transmitter is idle. Canonical: vi2 (Serial A) / vi3 (Serial B) *(interrupt strap)* |
| `baud` | int | `9600` | `50` .. `25000` | Line rate (header W3). RX and TX share one rate here -- a real host serial port cannot be split. Canonical IO-4 rates: 55-9600 |
| `data_bits` | int | `8` | `5` .. `8` | Data bits per character (S1/S2 NDB1+NDB2) |
| `stop_bits` | int | `1` | `1` .. `2` | Stop bits (S1/S2 NSB): 1 or 2 |
| `parity` | enum | `none` | `none` \| `odd` \| `even` | Parity (S1/S2 NPB/POE): none \| odd \| even |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `pa` — `[board.unit.pa]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on this parallel port's line (CONNECT sets this): a file, socket, printer, in:/out: file, null. A WRITE latches out; a byte the far end sends is strobed into the input latch |
| `dav_bit` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit a data-available flag is jumpered onto when this port is read (§3.2.2 status/data console): 0-7, or none |
| `dav_source` | enum | `self` | `self` \| `sibling` | Whose service request the dav_bit shows: self (this port's) or sibling (the other parallel port's -- the status/data console reads the data port's flag at the status port) |
| `dav_active_low` | bool | `false` | `true` \| `false` | Present the data-available flag active-low -- the dav_bit reads 0 when a byte is waiting (§3.2.2 "D0 going low"). Off = active-high |
| `int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this parallel input's interrupt (a byte latched in, service request) is strapped on header W4: none \| int \| vi0..vi7. Canonical: vi6 (Parallel A) / vi5 (Parallel B) *(interrupt strap)* |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `pb` — `[board.unit.pb]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on this parallel port's line (CONNECT sets this): a file, socket, printer, in:/out: file, null. A WRITE latches out; a byte the far end sends is strobed into the input latch |
| `dav_bit` | enum | `none` | `none` \| `0` \| `1` \| `2` \| `3` \| `4` \| `5` \| `6` \| `7` | Data-bus bit a data-available flag is jumpered onto when this port is read (§3.2.2 status/data console): 0-7, or none |
| `dav_source` | enum | `self` | `self` \| `sibling` | Whose service request the dav_bit shows: self (this port's) or sibling (the other parallel port's -- the status/data console reads the data port's flag at the status port) |
| `dav_active_low` | bool | `false` | `true` \| `false` | Present the data-available flag active-low -- the dav_bit reads 0 when a byte is waiting (§3.2.2 "D0 going low"). Off = active-high |
| `int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this parallel input's interrupt (a byte latched in, service request) is strapped on header W4: none \| int \| vi0..vi7. Canonical: vi6 (Parallel A) / vi5 (Parallel B) *(interrupt strap)* |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `pmmi`

PMMI MM-103: Bell 103 modem on an S-100 card, unit 'line'. Four ports at BASE+0..3 (default C0), read/write different registers. dial=host:port places a call over TCP when the guest goes off-hook with DTR; answer=port rings the guest on an inbound call. CONNECT the line to a file, socket or real serial port instead. Pulse digits are not decoded; no interrupts

**Units:** `line` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xC0` | `0x0` .. `0xFC` | Base address -- the 6-position DIP. Four ports at BASE..BASE+3; MUST be on a 4-port boundary. Default C0 (North Star alternative E0) |
| `connect` | string | `null` | text | The endpoint on the phone line (CONNECT sets this). in:/out: a file, ... |
| `dial` | string |  | text | Originate target host:port (empty = cannot dial). SH off-hook + DTR dials it; the guest's pulse digits are not decoded |
| `answer` | string |  | text | Auto-answer TCP port (empty/0 = will not answer). DTR arms the listener; an inbound call RINGS until the guest answers with RI |
| `rtsdtr` | bool | `false` | `true` \| `false` | Mirror DTR onto RTS on a CONNECTed serial port (for cables that need RTS asserted to pass data). Default off |
| `telnet` | bool | `true` | `true` \| `false` | Speak the Telnet protocol on a dial=/answer= line, for a human telnet client (no double echo, character-at-a-time). Default on; telnet=off for a raw pipe to another simulator |
| `frame` | string | — | — | Live UART frame (show-only), e.g. 8N1. Set by OUT BA+0 bits 2-6 **(show-only — not a key you may set)** |
| `baud` | int | — | — | Live line rate (show-only), 250000/(16*N) from the OUT BA+2 divisor **(show-only — not a key you may set)** |
| `uart` | string | — | — | Live UART status (show-only). CAPITALS = asserted: TBMT DAV **(show-only — not a key you may set)** |
| `lines` | string | — | — | Live modem lines (show-only). CAPITALS = asserted: SH RI DTR ST DT RING CTS AP (DT/RING/CTS/AP from the phone line + handshake state machine) **(show-only — not a key you may set)** |

#### Unit `line` — `[board.unit.line]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `propio`

S100Computers Console IO Board (Parallax-Propeller console), unit 'serial'. A strap-configurable serial subtype preset to the board's documented convention: status/data at 00/01, RX-ready = status bit 1, TX-ready = status bit 2, both active high. Every strap (status_port/data_port/dav/tbmt/inverter_gate) is still overridable -- the real board is jumpered. Polled, no interrupts. CONNECT it to a file, socket, serial port, in:/out:

**Units:** `serial` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `profile` | enum | `custom` | `custom` \| `sior1` \| `sior0` \| `tuart` \| `imsai-sio2` \| `compupro-if2` \| `compupro-ss1` | Built-in card to preset the straps from: custom, or a named board. Selecting one sets status_port/data_port/bits/inverter_gate (still overridable) |
| `status_port` | int | `0x0` | `0x0` .. `0xFF` | Status(read)/control(write) port. Control writes are discarded |
| `data_port` | int | `0x1` | `0x0` .. `0xFF` | Data port: receive(read)/transmit(write) |
| `dav` | int | `1` | `0` .. `7` | Status bit (0-7) carrying DAV, data available (a byte to receive) |
| `tbmt` | int | `2` | `0` .. `7` | Status bit (0-7) carrying TBMT, transmit buffer empty (ready to send) |
| `inverter_gate` | bool | `false` | `true` \| `false` | Route both status bits through the inverter gate -- asserted DAV/TBMT read 0 (active low) |
| `baud` | int | `9600` | any | Line rate programmed onto a CONNECTed real serial port (8N1). Inert on a socket/file; does not pace the emulated line |
| `connect` | string | `null` | text | The endpoint on the serial line (CONNECT sets this): a file, socket, serial port, in:/out: file, null, loopback |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `sbc`

SD Systems SBC-100/200: Z80 single-board computer. One 8-port block (78-7F): Intel 8251 console (unit 'tty', data 7C / status 7D, RxD->/DSR auto-baud for MSMONR21), Z80-CTC (78-7B) whose ch1 raises a mode-2 keyboard interrupt (vector 0x82) off the 8251 RxRDY, and a parallel port (7E/7F) whose OUT 7F bit 1 switches the onboard PROM out. Optional onboard boot PROM via [[board.socket]] (at+mount). variant=sbc100|sbc200

**Units:** `tty` (serial, CONNECT)

#### `[[board.socket]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `at` | int | any | Where the socket sits: a socket address of the bank (etch: E000 = monitor, F000 = disk BIOS) |
| `mount` | string | text | What is in the socket: builtin:<name> or a HEX/BIN path. Relative to THIS FILE. |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `variant` | enum | `sbc200` | `sbc100` \| `sbc200` | Which board: sbc100 (2.4576 MHz) or sbc200 (4 MHz). The console, CTC and PROM behave alike here; the CPU crystal is set on the z80 card |
| `rxd2dsr` | bool | `true` | `true` \| `false` | RxD strapped to /DSR (the SBC auto-baud jumper). Off = a plain 8251 /DSR |
| `port` | int | `0x7C` | `0x0` .. `0xFE` | Base I/O address (a card jumper). Data at BASE, status/command at BASE+1. The etch default is 7C |
| `rom_size` | enum | `2K` | `1K` \| `2K` \| `4K` \| `8K` | Size of each PROM socket (the X1 jumpers): 1K, 2K, 4K or 8K. The etch is 2K |
| `bank` | int | `3` | `0` .. `7` | Which bank the onboard memory is in (the X1 jumpers). A bank is eight sockets' worth: 0-7 for 1K, 0-3 for 2K, 0-1 for 4K, 0 for 8K. The etch is 3 (C000-FFFF) |
| `ram` | bool | `true` | `true` \| `false` | The onboard 1K static RAM is jumpered in (X3-15 to X3-16). It is the last socket's worth of the bank: F800-FFFF on the etch |
| `start` | int | `0x0` | `0x0` .. `0xF000` | Auto-start address (the X16/X17/X18 jumpers): after a reset the Z80 reads the PROM here. A multiple of 1000; 0000 = no auto-start |

#### Unit `tty` — `[board.unit.tty]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `76800` | Line rate. On the SBC the CTC generates it; here it paces the receive line and sizes the auto-baud bit. No free-running setting (min 50) |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this port's IRQ is jumpered: none \| int \| vi0..vi7 (decoded; not yet honored) *(interrupt strap)* |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `sio`

MITS 88-SIO: one COM2502 UART, unit 'tty'. Two ports at BASE+0..1. INVERTED status bits

**Units:** `tty` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x0` | `0x0` .. `0xFE` | Base address -- MUST BE EVEN. Control at BASE, data at BASE+1 |
| `rev` | enum | `1` | `0` \| `1` | Board revision. 1 = the factory errata mod: ready is bit 7 (out) and bit 0 (in), both inverted. 0 = as shipped, which also reports them true-sense on bits 5 and 1 |
| `baud` | int | `9600` | `50` .. `25000` | Line rate. A JUMPER on the real card -- software cannot change it |
| `data_bits` | int | `8` | `5` .. `8` | Data bits per character. The NDB1/NDB2 pads |
| `stop_bits` | int | `1` | `1` .. `2` | Stop bits. The NSB pad: GND = 1, +V = 2 |
| `parity` | enum | `none` | `none` \| `odd` \| `even` | The NPB/POE pads: none \| odd \| even |
| `in_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the IN pad is soldered (RX): none \| int \| vi0..vi7 *(interrupt strap)* |
| `out_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the OUT pad is soldered (TX): none \| int \| vi0..vi7 *(interrupt strap)* |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |

#### Unit `tty` — `[board.unit.tty]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `turnkey`

MITS 8800b Turnkey Module: phantom boot PROM (FC00-FFFF), integrated 6850 SIO (unit 'tty', default 0x10), sense switches at FF, and the Auto-Start JMP jam. Sockets via [[board.socket]]

**Units:** `tty` (serial, CONNECT)

#### `[[board.socket]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `at` | int | any | Where the socket sits in the window (FC00/FD00/FE00/FF00) |
| `mount` | string | text | What is in the socket: builtin:<name> or a HEX/BIN path. Relative to THIS FILE. |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `prom` | int | `0xFC00` | `0x0` .. `0xFC00` | PROM ADDR switches: base of the 1K boot-PROM window (FC00-FFFF normal) |
| `start` | int | `0xFC00` | `0x0` .. `0xFF00` | START ADDR switches: Auto-Start jams JMP here at reset (a multiple of 256) |
| `sense` | int | `0x0` | `0x0` .. `0xFF` | Sense switches (SW6/SW7), read at port FF |
| `sio_base` | int | `0x10` | `0x0` .. `0xFE` | Base address of the integrated 6850 SIO (0x10 = 2SIO Port A) |

#### Unit `tty` — `[board.unit.tty]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `76800` | Line rate. A JUMPER on the real card -- software cannot change it, and there is no free-running setting: the rate paces the line |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this channel's IRQ is jumpered: none \| int \| vi0..vi7 *(interrupt strap)* |
| `dcd` | enum | `ground` | `ground` \| `wired` | /DCD pin: grounded on the card, or wired to the connector |
| `cts` | enum | `ground` | `ground` \| `wired` | /CTS pin: grounded on the card, or wired -- and then it gates the transmitter |
| `lines` | string | — | — | Live pin state (show-only). CAPITALS = asserted. in: DCD CTS, out: RTS BRK **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `vgbs`

Vector Graphic Bit Streamer: an I/O board at four ports from a multiple of 4. Base+0 and +1 are parallel ports A and B, with latched outputs and open inputs that read FF. Base+2 and +3 are the data and status of one 8251 (unit 'serial'). No clock and no interrupts

**Units:** `serial` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x0` | `0x0` .. `0xFC` | Base of the four ports, set by the pads beside U7: a multiple of 4 |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | enum | `9600` | `110` \| `150` \| `300` \| `600` \| `1200` \| `2400` \| `4800` \| `9600` | The baud switch, for a guest that selects a clock factor of 16. The 2 MHz clock over 13 makes the label 9600 run at 9615 |
| `connect` | string | `null` | text | The endpoint on the serial line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `vgbsii`

Vector Graphic Bitstreamer II: three 8251 serial channels (units a, b, c), two parallel latches and a 55 Hz clock latch at eight ports from PORT (default 02). OUT to PORT+6 is the interrupt mask, and IN from PORT+7 clears the clock latch. Interrupts are jumpers, off by default. `j4_d0` is the wire OASIS needs on bit 0 of IN PORT+6

**Units:** `a` (serial, CONNECT), `b` (serial, CONNECT), `c` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x2` | `0x2` .. `0x72` | Base address (area W): 02, 12, 22, 32, 42, 52, 62 or 72. The board decodes eight ports from there |
| `clock_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers the clock latch, through mask bit 6: none \| int \| vi0..vi7 *(interrupt strap)* |
| `j4_d0` | enum | `open` | `open` \| `clock-latch` | What drives pin 11 of J4, which is bit 0 of IN x8: open, or clock-latch (U4 pin 5). OASIS needs clock-latch. No Vector Graphic document shows it |

#### Unit `a` — `[board.unit.a]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | enum | `9600` | `110` \| `150` \| `300` \| `600` \| `1200` \| `2400` \| `4800` \| `9600` | The channel's eight-position switch, for a guest that selects a clock factor of 16 |
| `rx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers RxRDY, through its mask bit: none \| int \| vi0..vi7 *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers TxRDY, through its mask bit: none \| int \| vi0..vi7. It is a level, held while the transmitter is ready *(interrupt strap)* |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `b` — `[board.unit.b]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | enum | `9600` | `110` \| `150` \| `300` \| `600` \| `1200` \| `2400` \| `4800` \| `9600` | The channel's eight-position switch, for a guest that selects a clock factor of 16 |
| `rx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers RxRDY, through its mask bit: none \| int \| vi0..vi7 *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers TxRDY, through its mask bit: none \| int \| vi0..vi7. It is a level, held while the transmitter is ready *(interrupt strap)* |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `c` — `[board.unit.c]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | enum | `9600` | `110` \| `150` \| `300` \| `600` \| `1200` \| `2400` \| `4800` \| `9600` | The channel's eight-position switch, for a guest that selects a clock factor of 16 |
| `rx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers RxRDY, through its mask bit: none \| int \| vi0..vi7 *(interrupt strap)* |
| `tx_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where area A jumpers TxRDY, through its mask bit: none \| int \| vi0..vi7. It is a level, held while the transmitter is ready *(interrupt strap)* |
| `connect` | string | `null` | text | The endpoint on this channel's line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


## Tape

### `acr`

MITS 88-ACR: cassette. An 88-SIO B + an FSK modem, unit 'tape'. Brings the WIND/REWIND/EXTRACT verbs and a tape counter

**Units:** `tape` (tape, MOUNT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x6` | `0x0` .. `0xFE` | Base address -- MUST BE EVEN. Control at BASE, data at BASE+1 |
| `rev` | enum | `1` | `0` \| `1` | Board revision. 1 = the factory errata mod: ready is bit 7 (out) and bit 0 (in), both inverted. 0 = as shipped, which also reports them true-sense on bits 5 and 1 |
| `baud` | int | `300` | `50` .. `25000` | Line rate. A JUMPER on the real card -- software cannot change it |
| `data_bits` | int | `8` | `5` .. `8` | Data bits per character. The NDB1/NDB2 pads |
| `stop_bits` | int | `1` | `1` .. `2` | Stop bits. The NSB pad: GND = 1, +V = 2 |
| `parity` | enum | `none` | `none` \| `odd` \| `even` | The NPB/POE pads: none \| odd \| even |
| `in_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the IN pad is soldered (RX): none \| int \| vi0..vi7 *(interrupt strap)* |
| `out_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the OUT pad is soldered (TX): none \| int \| vi0..vi7 *(interrupt strap)* |

#### Unit `tape` — `[board.unit.tape]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `mode` | enum | `play` | `play` \| `record` | Which way the bytes go: play loads from the file, record saves to it |
| `format` | enum | `auto` | `auto` \| `raw` \| `fsk300` | How to read the mounted file: auto \| raw \| fsk300 |
| `leader` | int | `15` | `0` .. `120` | Seconds of idle tone before recorded data, when writing audio |
| `trailer` | int | `5` | `0` .. `120` | Seconds of idle tone after recorded data, when writing audio |
| `waveform` | enum | `square` | `square` \| `sine` | Carrier shape when writing audio: square (like real hardware) \| sine |
| `level` | int | `36` | `1` .. `100` | Recording level as a percent of full scale, when writing audio |
| `rate` | enum | `full` | `full` \| `real` | Playback speed: full (as fast as the guest reads) \| real (wall-clock baud) |
| `detected` | string | — | — | What the mounted tape turned out to be (empty if nothing is mounted) **(show-only — not a key you may set)** |
| `position` | string | — | — | Where the tape head is now: mm:ss / total (percent) -- show-only **(show-only — not a key you may set)** |
| `counter` | enum | `on` | `on` \| `off` | Live tape counter on the console during a load: on \| off |
| `stop` | string | `off` | off \| end \| mm:ss | Auto-stop playback at this time: off \| end \| <mm:ss> |


### `uio`

MITS 88-UIO: serial + cassette on one board. A 6850 (unit 'serial', default 0x10) and an 88-ACR cassette section (unit 'tape', default 0x06) with motor control and a SW-1 MITS/Kansas-City modulation switch. Defaults reproduce the standard 0x10 + 0x06 layout

**Units:** `tape` (tape, MOUNT), `serial` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x6` | `0x0` .. `0xFE` | Base address -- MUST BE EVEN. Control at BASE, data at BASE+1 |
| `rev` | enum | `1` | `0` \| `1` | Board revision. 1 = the factory errata mod: ready is bit 7 (out) and bit 0 (in), both inverted. 0 = as shipped, which also reports them true-sense on bits 5 and 1 |
| `baud` | int | `300` | `50` .. `25000` | Line rate. A JUMPER on the real card -- software cannot change it |
| `data_bits` | int | `8` | `5` .. `8` | Data bits per character. The NDB1/NDB2 pads |
| `stop_bits` | int | `1` | `1` .. `2` | Stop bits. The NSB pad: GND = 1, +V = 2 |
| `parity` | enum | `none` | `none` \| `odd` \| `even` | The NPB/POE pads: none \| odd \| even |
| `in_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the IN pad is soldered (RX): none \| int \| vi0..vi7 *(interrupt strap)* |
| `out_int` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the OUT pad is soldered (TX): none \| int \| vi0..vi7 *(interrupt strap)* |
| `serial_port` | int | `0x10` | `0x0` .. `0xFE` | Serial (6850) base -- SW-2. 0x10 = 2SIO Port A (default); SW-2 ON = 0x18 |
| `standard` | enum | `mits` | `mits` \| `kansas` | SW-1 tape modulation: mits (2400/1850) \| kansas (Kansas City 2400/1200) |
| `motor` | enum | — | — | Tape-recorder motor relay (guest-driven: OUT 6,127 = on, OUT 6,191 = off) **(show-only — not a key you may set)** |

#### Unit `tape` — `[board.unit.tape]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `mode` | enum | `play` | `play` \| `record` | Which way the bytes go: play loads from the file, record saves to it |
| `format` | enum | `auto` | `auto` \| `raw` \| `fsk300` | How to read the mounted file: auto \| raw \| fsk300 |
| `leader` | int | `15` | `0` .. `120` | Seconds of idle tone before recorded data, when writing audio |
| `trailer` | int | `5` | `0` .. `120` | Seconds of idle tone after recorded data, when writing audio |
| `waveform` | enum | `square` | `square` \| `sine` | Carrier shape when writing audio: square (like real hardware) \| sine |
| `level` | int | `36` | `1` .. `100` | Recording level as a percent of full scale, when writing audio |
| `rate` | enum | `full` | `full` \| `real` | Playback speed: full (as fast as the guest reads) \| real (wall-clock baud) |
| `detected` | string | — | — | What the mounted tape turned out to be (empty if nothing is mounted) **(show-only — not a key you may set)** |
| `position` | string | — | — | Where the tape head is now: mm:ss / total (percent) -- show-only **(show-only — not a key you may set)** |
| `counter` | enum | `on` | `on` \| `off` | Live tape counter on the console during a load: on \| off |
| `stop` | string | `off` | off \| end \| mm:ss | Auto-stop playback at this time: off \| end \| <mm:ss> |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `76800` | Line rate. A JUMPER on the real card -- software cannot change it, and there is no free-running setting: the rate paces the line |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this channel's IRQ is jumpered: none \| int \| vi0..vi7 *(interrupt strap)* |
| `dcd` | enum | `ground` | `ground` \| `wired` | /DCD pin: grounded on the card, or wired to the connector |
| `cts` | enum | `ground` | `ground` \| `wired` | /CTS pin: grounded on the card, or wired -- and then it gates the transmitter |
| `lines` | string | — | — | Live pin state (show-only). CAPITALS = asserted. in: DCD CTS, out: RTS BRK **(show-only — not a key you may set)** |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


## Parallel and printer

### `4pio`

MITS 88-4PIO: up to four 6820 PIAs, sections ja/jb.. per port. 16 ports from BASE (default 20). Software-set direction; CONNECT each section

**Units:** `ja` (serial, CONNECT), `jb` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x20` | `0x0` .. `0xF0` | Base address -- must be on a 16-address boundary. 16 ports from here |
| `ports` | int | `1` | `1` .. `4` | How many 6820 PIAs are populated (1..4 -- J, K, L, M) |

#### Unit `ja` — `[board.unit.ja]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this section (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `jb` — `[board.unit.jb]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this section (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `c700`

MITS 88-C700: Centronics line-printer controller, unit 'prn'. Two ports at BASE+0..1 (default 02). Output-only; CONNECT it to a file, a socket, or a real printer queue

**Units:** `prn` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x2` | `0x0` .. `0xFE` | Base address -- MUST BE EVEN. Control/status at BASE, data at BASE+1 |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `interrupt` | enum | `int` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the printer's interrupt is soldered: none \| int (pin 73) \| vi0..vi7 *(interrupt strap)* |
| `interrupt_after` | enum | `char` | `char` \| `crlf` | SW2 #4: raise the interrupt after every 'char' or only after a 'crlf' |

#### Unit `prn` — `[board.unit.prn]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `d7a`

Cromemco D+7A: analog + parallel I/O. Eight ports from BASE (default 18): one parallel port + seven two's-complement A/D-in/D/A-out channels. Reads 1-2 JS-1 joysticks from the host

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x18` | `0x0` .. `0xF8` | Base of the 8-port block (A7..A3 jumpers): parallel at BASE, analog at BASE+1..7. A multiple of 8; default 18 |
| `joystick1` | string | `auto` | text | Which host controller drives JS-1 console 1: 'none', 'auto' (the matching gamepad -- console 1->pad 0, console 2->pad 1 -- or the keyboard), 'keyboard', or a device index like 0 |
| `joystick2` | string | `auto` | text | Which host controller drives JS-1 console 2: 'none', 'auto' (the matching gamepad -- console 1->pad 0, console 2->pad 1 -- or the keyboard), 'keyboard', or a device index like 0 |
| `speaker1` | string | `1` | text | The analog output that JS-1 console 1's speaker is on: 'none', or a channel 1 to 7 (channel n is port BASE+n). Default 1 |
| `speaker2` | string | `3` | text | The analog output that JS-1 console 2's speaker is on: 'none', or a channel 1 to 7 (channel n is port BASE+n). Default 3 |
| `volume` | int | `0` | `-40` .. `24` | How loud the board's sound is on this computer, in dB: -40 to +24. A host setting; the board does not change. A peak that would pass full scale is rounded off. Default 0 |


### `lpc`

MITS 88-LPC: 88-LP line-printer controller, unit 'prn'. Two ports at BASE+0..1 (default 02). Line-buffered: 6-bit codes + PRINT/LINE FEED/CLEAR. CONNECT it to a file, a socket, or a real printer queue

**Units:** `prn` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x2` | `0x0` .. `0xFE` | Base address -- MUST BE EVEN. Control/status at BASE, data at BASE+1 |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |

#### Unit `prn` — `[board.unit.prn]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `music6`

Newtech Model 6 Music Board: one write-only port into a 6-bit D/A, an amplifier and a speaker. Answers at four addresses from BASE (default 24); DO7..DO2 are latched. A program makes the sound by writing the port in a timed loop. Needs a crystal (clock_hz) to play

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x24` | `0x0` .. `0xF4` | The output port (jumpers J1..J8 set A7..A4): 04, 14, 24 ... F4. The board answers at this address and the next three. Default 24 |
| `volume` | int | `0` | `-40` .. `24` | How loud the board's sound is on this computer, in dB: -40 to +24. A host setting; the board does not change. A peak that would pass full scale is rounded off. Default 0 |


### `pio`

MITS 88-PIO: 8-bit parallel port, units 'out'/'in'. Two ports at BASE+0..1 (default 04). CONNECT a printer, a keyboard, a socket

**Units:** `out` (serial, CONNECT), `in` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x4` | `0x0` .. `0xFE` | Base address -- MUST BE EVEN. Control/status at BASE, data at BASE+1 |

#### Unit `out` — `[board.unit.out]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `in` — `[board.unit.in]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


## Video

### `cadzilla`

CADzilla: an HD63484 ACRTC graphics board with a Bt453 RAMDAC and 2 MB of fixed frame memory, on a fixed VESA monitor (mode: 640x480, 800x600, 1024x768 (default)). One 8-port I/O block at BASE (default 70): ACRTC RS=0 at +0, MODE register at +1 (write-only: HSPOL/VSPOL/AMODE/OLEN), ACRTC RS=1 at +2, Bt453 at +4..+7. Draws by command through the ACRTC FIFO; wired for 8 bpp, GAI +8, single or interleaved access set by MODE AMODE. Interrupts (SW1-8) optional (interrupt=none|int|vi0..vi7). Needs a Display

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x70` | `0x0` .. `0xF8` | I/O base -- one 8-port block: BASE the ACRTC address/status, BASE+1 the MODE register, BASE+2 the ACRTC data/FIFO port, BASE+4..+7 the Bt453. A multiple of 8; default 70 |
| `mode` | enum | `1024x768` | `640x480` \| `800x600` \| `1024x768` | The monitor: a fixed-frequency raster with the board's own timing, the ACRTC's picture placed in it by its HDS/VDS. 640x480, 800x600 or 1024x768 (default, 64 MHz) |
| `draw_rate` | enum | `full` | `full` \| `real` | Drawing speed. full: each ACRTC command completes at once. real: each command takes its HD63484 data-sheet time, and the write FIFO fills as on the real board |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | SW1-8: the S-100 line for the ACRTC's IRQ*. none (default) disconnects it. int (pin 73) or vi0..vi7 is asserted while an enabled status flag is set *(interrupt strap)* |
| `video` | string | — | — | LIVE: whether the ACRTC is displaying -- OMR STR and DCR SE1 both set. Show-only **(show-only — not a key you may set)** |
| `picture` | string | — | — | LIVE: the size in pixels of the picture that the ACRTC is set to show, and the position of its top-left corner in the monitor's frame. Show-only **(show-only — not a key you may set)** |
| `wiring` | string | — | — | LIVE: 'ok' when the ACRTC settings agree with the board's wiring (CCR GBM 8 bpp, OMR GAI +8 words, OMR ACM the same as MODE AMODE, no displayed screen with MWR CHR set). If not, it names the setting that is wrong, and the picture is scrambled. Show-only **(show-only — not a key you may set)** |
| `hspol` | string | — | — | LIVE: MODE register bit 0, the horizontal sync polarity. The simulator shows the value but does not use it. Show-only **(show-only — not a key you may set)** |
| `vspol` | string | — | — | LIVE: MODE register bit 1, the vertical sync polarity. The simulator shows the value but does not use it. Show-only **(show-only — not a key you may set)** |
| `amode` | string | — | — | LIVE: MODE register bit 2, the access mode of the board's fetch logic: single or interleaved. The ACRTC's OMR ACM bit must agree (see wiring). Show-only **(show-only — not a key you may set)** |
| `olen` | bool | — | — | LIVE: MODE register bit 3, overlay display enable. Off, the overlay is not shown; drawing into it still works. Show-only **(show-only — not a key you may set)** |
| `olsel` | int | — | — | LIVE: MODE register bit 4, overlay select. Which half of the overlay memory a CHR screen draws into: 0 the half for the lower 1 MB of frame memory, 1 the upper. Show-only **(show-only — not a key you may set)** |
| `status` | int | — | — | LIVE: the ACRTC status register -- CER ARD CED LPD RFF RFR WFR WFE. Show-only **(show-only — not a key you may set)** |
| `irq` | bool | — | — | LIVE: whether IRQ* is asserted right now -- an enabled status flag pending AND the interrupt strap not 'none'. Show-only **(show-only — not a key you may set)** |


### `dazzler`

Cromemco Dazzler: color graphics from a framebuffer in main RAM. Two ports at BASE+0..1 (default 0E): control/status and format. 32x32 to 128x128, 16 colors/greys. Needs a Display

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xE` | `0x0` .. `0xFE` | I/O base port -- control/status (BASE) and format (BASE+1). Even; default 0E |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |
| `video` | string | — | — | LIVE: whether the Dazzler is displaying -- OUT BASE D7 (on/off). Show-only **(show-only — not a key you may set)** |
| `resolution` | string | — | — | LIVE: picture size in elements, decoded from the format byte (D6 X4, D5 size): 32x32, 64x64 or 128x128. Show-only **(show-only — not a key you may set)** |
| `color` | string | — | — | LIVE: color vs black-and-white -- format D4. Show-only **(show-only — not a key you may set)** |
| `size` | string | — | — | LIVE: framebuffer footprint -- format D5: 512 bytes (one quadrant) or 2 KB (four quadrants). Show-only **(show-only — not a key you may set)** |
| `base` | int | — | — | LIVE: framebuffer start address in RAM -- OUT BASE D6-D0 << 9. Show-only **(show-only — not a key you may set)** |


### `dazzler2`

Cromemco Dazzler II (a modern board): the Dazzler with its picture in 4 KB of RAM on the card, not main RAM. It watches memory writes, so the picture can sit in a ROM or an empty address, and it holds undefined data until a base is set. Ports 0E/0F as the Dazzler. Needs a Display

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xE` | `0x0` .. `0xFE` | I/O base port -- control/status (BASE) and format (BASE+1). Even; default 0E |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |
| `video` | string | — | — | LIVE: whether the Dazzler is displaying -- OUT BASE D7 (on/off). Show-only **(show-only — not a key you may set)** |
| `resolution` | string | — | — | LIVE: picture size in elements, decoded from the format byte (D6 X4, D5 size): 32x32, 64x64 or 128x128. Show-only **(show-only — not a key you may set)** |
| `color` | string | — | — | LIVE: color vs black-and-white -- format D4. Show-only **(show-only — not a key you may set)** |
| `size` | string | — | — | LIVE: framebuffer footprint -- format D5: 512 bytes (one quadrant) or 2 KB (four quadrants). Show-only **(show-only — not a key you may set)** |
| `base` | int | — | — | LIVE: framebuffer start address in RAM -- OUT BASE D6-D0 << 9. Show-only **(show-only — not a key you may set)** |
| `page` | enum | `0` | `0` \| `800` | Which 2 KB half of the card's 4 KB RAM is shown: 0 = the first, 800 = the second, at +800H (jumper P18 pins 31-32 closed) |
| `seed` | int | `1` | any | Seed for the undefined contents of the card RAM at power-on. The same seed gives the same contents at every power |


### `edacvs`

EDA Color Video & Sound Generator: a TMS9918A video processor with 16 KB of its own RAM and an AY-3-8910 sound generator. Four ports from BASE (default 80): sound register number and data, video RAM data, video registers and status. The 60 Hz frame interrupt goes to a VI line (interrupt=none|vi0..vi7, default none). Needs a Display, and a crystal (clock_hz) to play

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x80` | `0x0` .. `0xFC` | Base of the 4-port block (the DIP switch at U11 sets A7-A2): sound at BASE and BASE+1, video at BASE+2 and BASE+3. A multiple of 4; default 80 |
| `vdp` | enum | `9918a` | `9918a` \| `9918` | The video chip in U13: 9918a (default), or 9918, the original, which has no Graphics II mode |
| `interrupt` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the video chip's interrupt goes (J4), about 60 times a second: vi0-vi7, or none (default) *(interrupt strap)* |
| `wait` | bool | `false` | `true` \| `false` | One wait state for each access to the board (J5 and J6). Default off |
| `joystick1` | string | `none` | text | The host stick that drives joystick 1 of an MSX joystick adapter on P2: auto (gamepad 0, else the keyboard), keyboard, a device index, or none (default). With none for both, P2 is empty |
| `joystick2` | string | `none` | text | The host stick that drives joystick 2 of an MSX joystick adapter on P2: auto (gamepad 1, else the keyboard), keyboard, a device index, or none (default). With none for both, P2 is empty |
| `volume` | int | `0` | `-40` .. `24` | How loud the board's sound is on this computer, in dB: -40 to +24. A host setting; the board does not change. A peak that would pass full scale is rounded off. Default 0 |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |


### `polyvti`

PolyMorphic Systems Video Terminal Interface: 1K of memory-mapped video RAM at BASE (default F800) shown as 16 lines of 64 characters. A byte with bit 7 set is a character, and any other byte is six graphics blocks. The high byte of BASE is the keyboard data port, and the next port is the status. Unit 'keyboard' (CONNECT). A key pulls a VI line (`interrupt`, default vi2). Needs a Display

**Units:** `keyboard` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xF800` | `0x0` .. `0xFC00` | Video RAM base address, a 1K block. Its high byte is also the keyboard data port, and the status port is the next one up |
| `interrupt` | enum | `vi2` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Keyboard interrupt line (JMP2): a key pulls it until the data port is read. No vector *(interrupt strap)* |
| `columns` | enum | `64` | `64` \| `32` | Characters shown on each line (JMP4). At 32 the second half of each 64-byte line is dark |
| `fill` | enum | `random` | `zero` \| `random` | Video RAM at power-on: zero \| random (real RAM is not zeroed) |
| `seed` | int | `1` | any | Seed for fill=random. The same seed fills the RAM the same way at every POWER, so a run is repeatable; change it for a different pattern |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |

#### Unit `keyboard` — `[board.unit.keyboard]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of the keyboard line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `vdb8024`

SD Systems VDB-8024: an 80x24 video terminal on one board -- the video console for an SBC-100/200 (the alternative to the 8251). Two I/O ports at BASE+0..1 (default 00): status/keyboard/display. Unit 'keyboard' (CONNECT). Optional keyboard-strobe interrupt strap (interrupt=vi0..vi7) for the SBC-200's CTC to vector -- what the SD video CBIOS needs; polled by default. Boots sdmonv21. Needs a Display

**Units:** `keyboard` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x0` | `0x0` .. `0xFE` | Low I/O port: status (IN base+0) / keyboard (IN base+1) / display (OUT base+1). The real card is fixed at 00 |
| `cursor` | enum | `blink` | `off` \| `blink` \| `steady` | Cursor at the current cell: off, blink, or steady (the board default is a blinking cursor) |
| `video` | enum | `normal` | `normal` \| `reverse` | Screen video polarity: normal (light on dark) or reverse |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Keyboard-strobe interrupt strap: none = polled (default), or the S-100 VI line the keyboard raises while a byte waits (the SBC-200 CTC vectors it -- video CBIOS straps vi2) *(interrupt strap)* |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |

#### Unit `keyboard` — `[board.unit.keyboard]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of the keyboard line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `vdm1`

Processor Technology VDM-1: memory-mapped 16x64 video, screen RAM at BASE (default CC00), scroll/status port (default CC). MCM6576 character ROM; control codes 00-1F show their glyphs unless `blanking` says not. Needs a Display

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xCC00` | `0x0` .. `0xFC00` | Screen-RAM base address -- 1 KB-aligned (16x64 = 1024 bytes) |
| `port` | int | `0xCC` | `0x0` .. `0xFC` | I/O port -- scroll (OUT) / status (IN). Low two bits are zero |
| `video` | enum | `normal` | `normal` \| `reverse` | Video polarity (SW1/SW2): normal (light on dark) or reverse |
| `cursor` | enum | `blink` | `off` \| `blink` \| `steady` | Cursor for a byte with bit 7 set (SW3/SW4): off, blink, or steady |
| `blanking` | enum | `none` | `none` \| `crvt` \| `control` \| `all` | Control-code and text blanking (SW5/SW6): none = every code shows its glyph; crvt = also a CR blanks the rest of its line and a VT the rest of the screen; control = crvt, and codes 00-1F are blank; all = only cursor blocks show |
| `fill` | enum | `random` | `zero` \| `random` | Screen RAM at power-on: zero \| random (real RAM is not zeroed; 0x00 shows as a box) |
| `seed` | int | `1` | any | Seed for fill=random. The same seed fills the screen the same way at every POWER, so a run is repeatable; change it for a different pattern |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |


### `vgfwii`

Vector Graphic Flashwriter II: 2K of memory-mapped video RAM at BASE (default F000) shown as 24 rows of 80 characters, and two input ports at PORT (default 00): status and keyboard data. Unit 'keyboard' (CONNECT). The key flag drives pin 73 with no vector, so the acknowledge reads as RST 7 (`interrupt`). Needs a Display

**Units:** `keyboard` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xF000` | `0xC000` .. `0xF800` | Video RAM base address: a 2K block from C000 to F800 (area F) |
| `port` | int | `0x0` | `0x0` .. `0xE` | Status port (IN). The data port is the next one up. Even, 00 to 0E (area J) |
| `interrupt` | enum | `int` | `none` \| `int` | Key flag to pin 73 (area L): int = fitted, or none. No vector, so the acknowledge reads as RST 7 *(interrupt strap)* |
| `fill` | enum | `random` | `zero` \| `random` | Video RAM at power-on: zero \| random (real RAM is not zeroed) |
| `seed` | int | `1` | any | Seed for fill=random. The same seed fills the RAM the same way at every POWER, so a run is repeatable; change it for a different pattern |
| `width` | string | `auto` | text | Video window width in pixels: 'auto' (default) opens about half the screen wide, or a number like 1024. The height follows the board's own aspect, and the picture is a whole multiple of its pixels so it stays crisp |

#### Unit `keyboard` — `[board.unit.keyboard]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of the keyboard line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


## Systems

### `sol`

Processor Technology Sol-PC I/O: serial, keyboard, parallel, CUTS tape as one board. Seven ports F8..FE. Units serial/printer/keyboard (CONNECT) and tape1/tape2 (MOUNT). Brings the WIND/REWIND/EXTRACT verbs and a tape counter

**Units:** `serial` (serial, CONNECT), `printer` (serial, CONNECT), `keyboard` (serial, CONNECT), `tape1` (tape, MOUNT), `tape2` (tape, MOUNT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xF8` | `0x0` .. `0xF8` | Base I/O port (decodes BASE+0..6). Fixed at F8 on a real Sol-PC |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this line (CONNECT sets this) |
| `baud` | int | `9600` | `1` .. `1000000` | Serial line speed (the strap on the Sol-PC's serial UART) |
| `data_bits` | int | `8` | `5` .. `8` | Serial word length: 8, 7, or 6 (the Sol-PC DIP) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `printer` — `[board.unit.printer]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `keyboard` — `[board.unit.keyboard]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `connect` | string | `null` | text | The endpoint on the other end of this line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |

#### Unit `tape1` — `[board.unit.tape1]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `mode` | enum | `play` | `play` \| `record` | Which way the bytes go: play loads from the file, record saves to it |
| `format` | enum | `auto` | `auto` \| `raw` \| `cuts1200` \| `kcs300` | How to read the mounted file: auto \| raw \| cuts1200 \| kcs300 |
| `leader` | int | `3` | `0` .. `120` | Seconds of idle tone before recorded data, when writing audio |
| `trailer` | int | `2` | `0` .. `120` | Seconds of idle tone after recorded data, when writing audio |
| `waveform` | enum | `square` | `square` \| `sine` | Carrier shape when writing audio: square (like real hardware) \| sine |
| `level` | int | `36` | `1` .. `100` | Recording level as a percent of full scale, when writing audio |
| `rc` | int | `4000` | `1000` .. `20000` | Edge-rounding low-pass corner in Hz, when writing CUTS audio |
| `rate` | enum | `full` | `full` \| `real` | Playback speed: full (as fast as the guest reads) \| real (wall-clock baud) |
| `detected` | string | — | — | What the cassette in this deck turned out to be (empty if none) **(show-only — not a key you may set)** |
| `position` | string | — | — | Where this deck's head is now: mm:ss / total (percent) -- show-only **(show-only — not a key you may set)** |
| `counter` | enum | `on` | `on` \| `off` | Live tape counter on the console during a load: on \| off |
| `stop` | string | `off` | text | Auto-stop playback at this time: off \| end \| <mm:ss> |

#### Unit `tape2` — `[board.unit.tape2]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `mode` | enum | `play` | `play` \| `record` | Which way the bytes go: play loads from the file, record saves to it |
| `format` | enum | `auto` | `auto` \| `raw` \| `cuts1200` \| `kcs300` | How to read the mounted file: auto \| raw \| cuts1200 \| kcs300 |
| `leader` | int | `3` | `0` .. `120` | Seconds of idle tone before recorded data, when writing audio |
| `trailer` | int | `2` | `0` .. `120` | Seconds of idle tone after recorded data, when writing audio |
| `waveform` | enum | `square` | `square` \| `sine` | Carrier shape when writing audio: square (like real hardware) \| sine |
| `level` | int | `36` | `1` .. `100` | Recording level as a percent of full scale, when writing audio |
| `rc` | int | `4000` | `1000` .. `20000` | Edge-rounding low-pass corner in Hz, when writing CUTS audio |
| `rate` | enum | `full` | `full` \| `real` | Playback speed: full (as fast as the guest reads) \| real (wall-clock baud) |
| `detected` | string | — | — | What the cassette in this deck turned out to be (empty if none) **(show-only — not a key you may set)** |
| `position` | string | — | — | Where this deck's head is now: mm:ss / total (percent) -- show-only **(show-only — not a key you may set)** |
| `counter` | enum | `on` | `on` \| `off` | Live tape counter on the console during a load: on \| off |
| `stop` | string | `off` | text | Auto-stop playback at this time: off \| end \| <mm:ss> |


## PROM programmer

### `pb1`

SSM PB1: 2708/2716 EPROM programmer + on-board EPROM board. A 4K programming-socket window (default D000, sockets U22=2708/U23=2716) and one control port (default 10): OUT arms the board and picks the chip (D0=2708, D1=2716), then a window write burns a byte and a window read disarms it. Save the burn to a host hex file with `SAVE file window`. Optional read-only on-board EPROM area via [[board.prom]] (at + mount). The board ships no firmware -- run any 2708/2716 burner, such as SSM's own from the PB1 manual

**Units:** `u22` (rom, MOUNT), `u23` (rom, MOUNT)

#### `[[board.socket]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `chip` | enum | `2708` \| `2716` | Which programming socket: 2708 (U22, 1K) or 2716 (U23, 2K) |
| `mount` | string | text | A source or erased chip image to put in the socket. Relative to THIS FILE. |

#### `[[board.prom]]` — a list you may add

| Key | Kind | Legal | Meaning |
|---|---|---|---|
| `at` | int | `0x8000` .. `0xFFFF` | Where the on-board EPROM sits. An address at or above 8000. |
| `mount` | string | text | The firmware image: a file (relative to THIS FILE), or builtin:<name>. |

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x10` | `0x0` .. `0xF0` | Control port: an OUT here arms the board and picks 2708 (D0) or 2716 (D1). Only A4-A7 decode, so it must be an x0H address (00, 10, .. F0) |
| `window` | int | `0xD000` | `0x0` .. `0xF000` | The 4K programming-socket window, on a 4K boundary (0000, 1000, .. F000). The guest writes bytes here to burn, and reads here to disarm |


## Other

### `fp`

Altair front panel: the SENSE switches a guest reads at IN 0FFH -- a configured byte (SET fp0 sense= or TOML), not toggled here. No OUT

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `sense` | int | `0x0` | `0x0` .. `0xFF` | The SENSE switches, SA8..SA15 -- what IN 0FFH reads |


### `fpb`

North Star FPB-A: a hardware floating point board that adds, subtracts, multiplies and divides BCD values of 2 to 14 digits. No ports: a 16-byte memory block at BASE (default DFF0). A read of BASE+2 is RESTART, and the board takes the command and the operands from the data reads that follow. DATAIN (BASE+1) returns the status, then the result. No memory may decode the page of the block

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0xDFF0` | `0xFF0` .. `0xFFF0` | The first address of the 16-byte block (jumpers 15..12 set A15..A12): 0FF0, 1FF0 ... FFF0. A read with A1 set is RESTART (+2, +6, +A, +E), and a read with A0 set is DATAIN (+1, +5, +9, +D). +3, +7, +B and +F are both. Default DFF0 |


### `fujinet`

FujiNet S-100 board, Rev0: the FujiBus pipe, the disk controller, the 2SIO and the boot page. The pipe is four ports from BASE (default A0) that carry packets between the guest and FujiNet: PUTC/GETC at +0, STATUS/CONTROL at +1, a 1 kHz counter at +2; +3 reads FF. CONNECT the unit 'link' to a running fujinet-pc, for example socket:127.0.0.1:1985. The board calls again when the connection is lost. With fdc=on, an 88-DCDD compatible disk controller answers at 08-0B, and its drives 0-7 are FujiNet's disk slots 1-8. With sio=on, a 2SIO answers at `sioport` (default 14-17): channel A is FujiNet's modem, and channel B is its printer. With rom=on, 256 bytes at `page` (default FF00) start the machine: RUN FF00 loads FujiNet's CONFIG program through the pipe, and RUN FF03 loads the disk boot loader. phantom=on takes RAM off the bus while the board answers a memory read, and jump=on starts the boot page after RESET. No interrupts

**Units:** `link` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xA0` | `0x0` .. `0xFC` | PIPE PORT switches: the first of the four pipe ports. A multiple of 4 |
| `connect` | string | `null` | text | Where FujiNet is, for example socket:127.0.0.1:1985 (CONNECT sets this) |
| `fdc` | bool | `false` | `true` \| `false` | FDC switch: the disk controller answers at 08. Drives 0-7 are FujiNet's disk slots 1-8 |
| `sio` | bool | `false` | `true` \| `false` | SIO switch: a 2SIO answers at `sioport`. Channel A is FujiNet's modem, channel B is its printer |
| `sioport` | int | `0x14` | `0x0` .. `0xFC` | 2SIO PORT switches: the first of the four 2SIO ports. A multiple of 4 |
| `rom` | bool | `false` | `true` \| `false` | ROM switch: the boot page answers memory reads |
| `page` | int | `0xFF00` | `0x0` .. `0xFF00` | BOOT PAGE switches: where the 256-byte boot page is. A multiple of 100 |
| `phantom` | bool | `false` | `true` \| `false` | PHA switch: pull PHANTOM* while the board answers a memory read |
| `jump` | bool | `false` | `true` \| `false` | POJ switch: after RESET, the first three memory reads give a jump to the boot page |
| `console` | enum | `2sio` | `2sio` \| `88sio` \| `sio2` | C1 C0 switches: the console that CONFIG and the loader use. 2sio (at 10), 88sio (at 00) or sio2 (IMSAI SIO-2, at 02). The board itself does not use it |
| `config` | string | `builtin:fuji-config` | text | What boot page +0 loads at 0100: builtin:<name> or a binary file |
| `loader` | string | `builtin:fuji-loader` | text | What boot page +3 loads at 4C00: builtin:<name> or a binary file |

#### Unit `link` — `[board.unit.link]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `hostbridge`

Host Bridge: guest <-> host file transfer, sandboxed. OUR OWN BOARD, not a period one. Two ports at BASE+0..1. R.COM/W.COM/HDIR.COM

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xB0` | `0x0` .. `0xFE` | Base port. Two ports: BASE+0 command/status, BASE+1 data |
| `hostdir` | string |  | text | The sandbox root. Guest names resolve here and CANNOT escape it. Empty = the shell's working directory |
| `hostdir_root` | string | — | — | LIVE: the sandbox root as RESOLVED -- the actual directory the guest is fenced into. Show-only; `hostdir` is what was written. **(show-only — not a key you may set)** |
| `readonly` | bool | `false` | `true` \| `false` | Refuse OPEN_WRITE and DELETE -- the guest may read the host, not change it |


### `rtc100`

SciTronics RTC-100: an S-100 battery-backed real-time clock/calendar (OKI MSM5832) behind a 6821 PIA. Four consecutive ports from a base that must be a multiple of 4 (port A data/direction at base+0 -- digit address in the low nibble, digit data in the HIGH nibble on a read; port A control at base+1 -- CA2 is the clock's Hold, low = stopped; port B at base+2 -- bit 0 is the Write strobe; port B control at base+3 -- CB2 is the Read line). Keeps time from the host, battery-backed across RESET, and settable by the guest. Optional once-a-second interrupt on pin 73, vectored by the card itself with RST 0-7 (the `restart` switch)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xF0` | `0x0` .. `0xFC` | Base address -- MUST BE A MULTIPLE OF 4. Four consecutive ports |
| `interrupt` | enum | `none` | `none` \| `int` | The once-a-second interrupt: none \| int (pin 73, vectored by `restart`) |
| `restart` | int | `7` | `0` .. `7` | INT switch: which RST the card jams on acknowledge, 0-7 (vector 8n). 0 and 7 are legal but commonly taken by other devices |
| `time` | string | — | — | LIVE: the date/time the MSM5832 is showing, and its offset from host time **(show-only — not a key you may set)** |


### `ss1`

CompuPro System Support 1: multifunction S-100 board. Dual 8259A interrupt controllers in a master/slave cascade (master/slave at base+0..+3; master watches VI0-6 and drives pin 73, slave takes the timer OUTs and the UART's Rx/TxRDY), an 8253 interval timer (three counters + control at base+4..+7, 2 MHz clock), the OKI MSM5832 battery-backed real-time clock/calendar (command/data at base+10/+11) and a 2651 UART serial channel (base+12..+15); base default 50H. The math socket (base+8/+9) takes an AMD 9511A or 9512 with `math`, and is empty by default

**Units:** `serial` (serial, CONNECT)

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `base` | int | `0x50` | `0x0` .. `0xF0` | Base port of the 16-port I/O block. CompuPro standard is 50H |
| `math` | enum | `none` | `none` \| `9511a` \| `9512` | The chip in the math socket (U13): none (the stock empty socket), 9511a (AMD Am9511A, Intel 8231A) or 9512 (AMD Am9512, Intel 8232) |
| `clock` | string | — | — | LIVE: the date/time the MSM5832 is showing, and its offset from host time **(show-only — not a key you may set)** |
| `timer` | string | — | — | LIVE: the three 8253 counters -- mode, current count and OUT level **(show-only — not a key you may set)** |
| `pic` | string | — | — | LIVE: the master/slave 8259A -- IRR/ISR/IMR and the master's INT pin **(show-only — not a key you may set)** |
| `mathchip` | string | — | — | LIVE: the math chip -- busy/idle, stack pointer, status, top of stack, END/SVREQ/ERR **(show-only — not a key you may set)** |

#### Unit `serial` — `[board.unit.serial]`

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `baud` | int | `9600` | `50` .. `19200` | Line rate. The 2651 generates it from Mode Register 2, so the guest's MR2 write overwrites this; it seeds the line before then (min 50) |
| `interrupt` | enum | `none` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where this port's IRQ is jumpered: none \| int \| vi0..vi7. The chip raises it on RxRDY; the standard board routes it through the 8259A instead *(interrupt strap)* |
| `connect` | string | `null` | text | The endpoint on the other end of the line (CONNECT sets this) |
| `title` | string |  | text | Name of a terminal window on this unit. Empty means the unit's address |


### `ss100`

PAiA SS-100: a Votrax SC-01-A phoneme speech synthesizer. Two write-only ports from BASE (default 30): data (phoneme b0-5, inflection b6-7) and control (enable, volume, mode, master clock). A/R raises an interrupt when enabled (interrupt=none|int|vi0..vi7, default vi0). Needs a crystal (clock_hz) to play

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0x30` | `0x0` .. `0xF0` | Base of the 4-port block (S1-S4 set A7-A4): data at BASE, control at BASE+1. A multiple of 10; default 30 |
| `r21` | int | `500` | `0` .. `1000` | The R21 trim pot, in ohms (0-1000): it sets the master clock in speech mode. Default 500, mid-travel: 720 kHz at XF8, as the booklet calibrates it |
| `interrupt` | enum | `vi0` | `none` \| `int` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the A/R request goes (the jumper): vi0-vi7, or int for PINT. Default vi0, RST 7 as PAiA's software expects *(interrupt strap)* |
| `volume` | int | `0` | `-40` .. `24` | How loud the board's sound is on this computer, in dB: -40 to +24. A host setting; the board does not change. A peak that would pass full scale is rounded off. Default 0 |


### `virtc`

MITS 88-VI/RTC: vectored interrupts (VI0-VI7 -> RST n) and a real-time clock. One port at FE

#### Board properties

| Key | Kind | Default | Legal | Meaning |
|---|---|---|---|---|
| `port` | int | `0xFE` | `0x0` .. `0xFF` | Control port. 0xFE (376 octal) on the real card -- write only |
| `rtc_source` | enum | `line` | `line` \| `clock` | RTC clock source jumper: the 60 Hz line, or 10 kHz off the 2 MHz clock |
| `rtc_divide` | enum | `1` | `1` \| `10` \| `100` \| `1000` | RTC divider jumper: source frequency / 1, 10, 100 or 1000 |
| `rtc_interrupt` | enum | `none` | `none` \| `vi0` \| `vi1` \| `vi2` \| `vi3` \| `vi4` \| `vi5` \| `vi6` \| `vi7` | Where the RTC's interrupt ("RI") is jumpered: none \| vi0..vi7. Leave it `none` to run the PS2 package *(interrupt strap)* |
| `vi_enabled` | bool | — | — | LIVE: is the 88-VI structure enabled? (control bit 7; POC clears it) **(show-only — not a key you may set)** |
| `level_live` | bool | — | — | LIVE: is the current-level comparison in circuit? (control bit 3) **(show-only — not a key you may set)** |
| `rtc_pending` | bool | — | — | LIVE: has the RTC's interrupt flip-flop set? (cleared by control bit 4) **(show-only — not a key you may set)** |
| `current_level` | int | — | — | LIVE: the current interrupt level (control bits 0-2, ones-complement on the wire). Nothing at this level or below may interrupt while level_live **(show-only — not a key you may set)** |

