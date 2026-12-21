# PolyMorphic Systems processor board (POLY 88 and System 88)

**Type:** `polycpu`

**Status:** done as the Rev C board: the 8080, the memory, the ports, the interrupt encoder, the line clock, single step and the 8251. The cassette interface boards are not modeled (see *Limitations*).

## The real hardware

This is the processor board of the POLY 88 and the System 88, by PolyMorphic Systems (Interactive Products Corporation, Goleta and later Santa Barbara, California). The first version is from 1976. This file describes Rev C, from December 1977.

One S-100 board holds these parts:

- An 8080A with a 16.5888 MHz crystal. The clock is one ninth of that, 1.8432 MHz.
- Three sockets for 1K ROMs, and 512 bytes of RAM.
- An 8251 USART and an MM5307 baud rate generator. Two small interface boards at the rear of the chassis share the 8251. One is for a cassette recorder and one is for a printer.
- A 74148 encoder for the eight vectored interrupt lines.
- A latch that the 50 or 60 Hz line sets on each cycle.
- A single-step circuit.

Solder pads set the options. One jumper selects `0000`, `8000` or `E000` for the 4K of memory. The 16 ports move with it.

## Sources

| Source | Path | Authority |
|---|---|---|
| Distilled emulation reference | `reference/PolyMorphic Systems 8080 CPU.md` | The memory map, the ports, the baud table, the encoder, single step, the jumpers and the conflicts |
| Schematic Rev C, drawing 90014 (1977) | `CPU Schematic Rev C.pdf` | Decides each conflict between the other sources |
| *Central Processor Unit Theory of Operation*, part 810112 (1977) | `CPU_Theory_of_Operation.pdf` | The rate table, the vectors, the line clock and the owner's options |
| Two programming notes (1976 and undated) | `MemoryIntsUarts.pdf`, `Memory_Functions_of_the_Poly_88_CPU.pdf` | The 8251 sequences, jumper K, and the memory disable |
| Monitor 4.0, source and listing | `roms/POLYMON40/` | What a guest does with the board |
| Polex 3.11, source and listing | `roms/POLEX311/` | What a guest does with `memory_disable` and `phantom` |
| Bootmod 1.2, source and listing | `roms/BOOTMOD/` | What a guest does with the third socket |
| Disk ROMs 7.5, source and listing | `roms/POLYDISK75-2/` | What a guest does with VI5 and all three sockets |
| ROMs 8.1, source and listing | `roms/POLYMON81/`, `roms/POLYDISK81-2/`, `roms/POLYDISK81-1/` | The set for the double-density controllers. It boots from the 5.25" one, `polydd` |
| Helper Monitor 1.2, source and listing | `roms/HELPRMON/` | What a guest does with the `printer` unit and its own routine for VI3 |
| Intel 8251 data sheet | `reference/Intel 8251 USART.md` | The serial chip |

Figure 14 of the *Theory* reverses the data and status ports of the 8251. It also reverses the pads for `8000` and `E000`. The schematic decides both, and monitor 4.0 agrees with it on the ports.

## Register reference

The addresses below are for the default `base` of `0000`. With `base = 8000`, add `8000` to an address and `80` to a port. With `base = E000`, add `E000` and `E0`.

| Memory | What it is |
|---|---|
| `0000`-`03FF` | ROM socket 1 |
| `0400`-`07FF` | ROM socket 2 |
| `0800`-`0BFF` | ROM socket 3 |
| `0C00`-`0DFF` | RAM, 512 bytes |
| `0E00`-`0FFF` | The same RAM again |

| Port | OUT (write) | IN (read) |
|---|---|---|
| `00`, `02` | 8251 transmit data | 8251 received data |
| `01`, `03` | 8251 mode, SYNC characters and command | 8251 status |
| `04`-`07` | The latch (below) | `FF` |
| `08`-`0B` | Clears the line clock. The data does not matter | `FF` |
| `0C`-`0F` | Arms single step. The data does not matter | `FF` |

**The latch, port `04`.** A reset sets it to 0.

| Bit | Function |
|---|---|
| 7, 6 | Not used |
| 5 | 1 removes the onboard memory. It has an effect only with `memory_disable = true` |
| 4 | Selects the device on the 8251: 0 is `cassette`, 1 is `printer` |
| 3-0 | The baud rate code |

| Code | Rate at ×1 | ×16 | ×64 | Code | Rate at ×1 | ×16 | ×64 |
|---|---|---|---|---|---|---|---|
| 0 | off | off | off | 8 | 14400 | 900 | 225 |
| 1 | 800 | 50 | 12.5 | 9 | 19200 | 1200 | 300 |
| 2 | 1200 | 75 | 18.75 | A | 28800 | 1800 | 450 |
| 3 | 1760 | 110 | 27.5 | B | 38400 | 2400 | 600 |
| 4 | 2152 | 134.5 | 33.62 | C | 57600 | 3600 | 900 |
| 5 | 2400 | 150 | 37.5 | D | 76800 | 4800 | 1200 |
| 6 | 4800 | 300 | 75 | E | 115200 | 7200 | 1800 |
| 7 | 9600 | 600 | 150 | F | 153600 | 9600 | 2400 |

The mode word of the 8251 selects the factor. Synchronous mode uses the ×1 column.

**Interrupts.** VI7 is the highest.

| Line | Vector | Use |
|---|---|---|
| VI7 | RST 0, `0000` | The same address as a reset |
| VI6 | RST 1, `0008` | |
| VI5 | RST 2, `0010` | The sector interrupt of the `polysd` board |
| VI4 | RST 3, `0018` | |
| VI3 | RST 4, `0020` | The 8251, through jumper K |
| VI2 | RST 5, `0028` | The keyboard of the `polyvti` board |
| VI1 | RST 6, `0030` | The line clock |
| VI0 | RST 7, `0038` | The same address as single step |

## How it is simulated

`PolyCpuBoard` is a `Cpu8080Board` that also answers bus cycles, as the Vector Graphic ZCB does.

- **Decodes** a memory read in its 4K, its 16 ports, and each interrupt acknowledge. A read comes from the board, whatever another board does (`readsOnBoard()`).
- **A memory write is not decoded.** It goes out to the bus, and the RAM takes its copy in `snoop()`. `latchesWrite()` tells the bus that the byte was stored, so `DEPOSIT` does not report it as lost.
- **The encoder feeds the 8080 directly.** The board gives its core the level on the INT pin (`Cpu8080::setIntPin()`), and bus pin 73 does not reach the core. `viRst()` gives `SHOW BUS IRQ` the reversed vectors.
- **The encoder has no latch.** The board reads the eight lines at the acknowledge. If no line is low by then, the vector is RST 7.
- **Single step.** A write to port `0C` turns the encoder off and counts the opcode fetches that follow. The second fetch raises the INT pin, and the vector is RST 7. The end of the acknowledge turns the encoder on again.
- **Line clock.** A `HostTicker` at `line_hz`. With a crystal set, a tick is due after a number of T-states, so a run is repeatable. With `clock_hz = 0`, the ticker follows emulated time (`followEmulatedWhenFree()`). A tick comes every `hz / line_hz` T-states, which is 2 MHz / 60 by default, and host time fires none. The disk ROM counts these ticks while the `polysd` disk turns in T-states, so the two must use the same time (issue #1025).
- **Serial.** One `Intel8251`. `LineSelect` is a `ByteStream` that joins the two units to the chip. The selected unit gets the bytes and the modem lines, and the other unit sees its lines drop. Rate code 0 stops the clock of the chip.
- **The 8251 interrupt** is RxRDY, TxRDY or SYNDET. TxEMPTY is not in the gate on Rev C.
- **DMA:** none.

Properties, after those of every 8080 board:

| Property | Default | Meaning |
|---|---|---|
| `base` | `0000` | The address of the 4K (pad J, R or S). The ports follow it |
| `line_hz` | `60` | The frequency of the AC line, 50 or 60 |
| `clock_interrupt` | `vi1` | The interrupt line of the line clock (pad A): `none` or `vi0` to `vi7` |
| `serial_interrupt` | `vi3` | Jumper K: `vi3` or `none` |
| `memory_disable` | `false` | Trace HH is cut and pad H is connected, so latch bit 5 removes the memory |
| `phantom` | `false` | A wire from pad J to bus pin 67: the board pulls `PHANTOM*` when its own memory is addressed |

Each `[[board.socket]]` table has `at` and `mount`. `at` is the base of one of the three sockets. An empty socket reads `FF`.

The units `cassette` and `printer` take `connect`.

### Reset

- `Reset::PowerOn` (POC*, cold): clears the latch and the single-step circuit, and resets the 8251 and the 8080. The processor starts at `0000`. Power also fills the RAM with a fixed random pattern.
- `Reset::Bus` (RESET*, warm): the same, but the RAM and a pending line clock request stay.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| VI7 is the highest, and VI*n* gives RST 7-*n* | The keyboard of the `polyvti` runs the wrong service routine. This order is the reverse of the MITS 88-VI |
| Pin 73 is not connected | A board strapped to `int` interrupts a guest that cannot be interrupted that way |
| The data port of the 8251 is the even one | Monitor 4.0 reads the status as data |
| The second opcode fetch after port `0C` interrupts | `X` in monitor 4.0 stops in the monitor, or runs two instructions |
| Single step masks all eight lines | The line clock takes the interrupt, and `X` runs a different number of instructions |
| Only a write to port `08` clears the line clock | The interrupt comes again at once, or a reset loses it |
| The RAM repeats at `0E00` | The stack of monitor 4.0 starts at `1000` and has no RAM |
| A write to the board also goes to the bus | A memory board at `0000` does not get the copy. `phantom = true` stops the copy |
| The base moves the memory and the ports together | A guest for `E000` finds no 8251 |
| Rate code 0 stops the serial clock | A tape moves before the guest selects a rate |

## Limitations and deliberate departures

- **There are no cassette interface boards.** The `cassette` unit carries the bytes that the interface board gives to the 8251. A tape is a file of those bytes, not a recording of the sound. `TAPE` commands do not work on it.
- **Both directions run at the rate of the latch.** On the real board, the receive clock comes from the interface board.
- **The speed select of the cassette is ignored.** It is bit 0 of the latch, and it tells the interface board which tape format to use. Here the same file loads in either format.
- **Synchronous mode works on whole characters.** A line in altairsim carries bytes, so hunt mode compares characters and not bits. A line that starts in the middle of a character cannot occur. An idle transmitter sends nothing, where the chip sends SYNC characters.
- **External sync never ends a hunt.** No board drives the SYNDET pin. Monitor 4.0 uses internal sync.
- **A serial port of the host keeps its last settings in synchronous mode,** because a host port is asynchronous.
- **The board is Rev C.** On a Rev F board, latch bit 6 does the work of bit 5. No schematic of Rev F is in hand, so it is not modeled. On the 1976 board, TxEMPTY also interrupts.
- **The line clock does not come from bus pin 55.** The board makes the clock itself, from `line_hz`. The `polyvti` board can drive that pin on real hardware.
- **A DMA board can take the bus.** On the real board, the HOLD input of the 8080 is grounded, and other masters use a request and a grant on other pins. Those pins are not modeled.
- **The option that connects pin 73 to the 8080 is not offered.** PolyMorphic's software does not work after that change.
- **The interrupt synchronizer (drawing 130527) has no setting.** It corrects a timing fault that this model does not have.
- **Jumper K must be off for monitors 2.0 and 2.2.** Use `serial_interrupt = none`. Neither monitor is in the ROM library, and neither was tried.
- **The base address is a setting, but the start address is not.** The processor starts at `0000` at each base. A machine with `base = E000` must have a boot ROM at `0000` on another board.

## Verification

`tests/test_polycpu.cpp` drives real bus cycles. It checks these facts:

- The memory and the ports at each base, a write that also reaches a memory board, and latch bit 5 with and without `memory_disable`.
- Every vector, the priority order, a request that goes away before the acknowledge, and a request on pin 73 that is ignored.
- The line clock, the count and the mask of single step, the two devices, the baud rate, and rate code 0.
- Synchronous mode: the order of the control writes, the hunt with one and two SYNC characters, SYNDET, and its interrupt.
- Both resets, power, the snapshot round trip, and the property and socket checks.

The last sections run the real monitor 4.0 with a `polyvti`. They use its front panel, its single step and its `G` command. They load a tape in the byte standard and a tape in the PolyPhase format, and a tape with a bad checksum.

Two of PolyMorphic's own tapes were loaded by hand and are not in the repository. `SMD.CAS` loads as `B` and as `P`. `BASIC.CAS` loads as `P` on the `poly88` machine. It starts BASIC version A00, and a one-line program gives the correct answer.

The tests also run Polex 3.11 from the second socket, with `memory_disable`, `phantom` and 62K of RAM. They use its `FI`, `DU`, `TE`, `HL`, `EX` and `PO` commands. They also check that no write to the onboard RAM reaches the memory board.

The tests run Bootmod 1.2 from the third socket, with Polex in the second. `BO` boots a made-up sector from a `tarbell` board. By hand, `BO` booted CP/M 2.2 from deramp.com's POLY 88 disks on the `dcdd`, `tarbell`, `vgmdc`, `mdsa` and `mdsad` boards.

The tests run the Helper Monitor 1.2 from the second socket, with the default settings and 56K of RAM. They use its `K`, `D`, `N`, `B`, `H`, `G` and `L` commands. `H` and `L` read the `printer` unit. `BASIC.CAS` was loaded by hand with `L`, and BASIC starts.

`tests/test_polysd.cpp` runs the version 7.5 disk ROMs from the second and third sockets, with a `polysd` board and the `polyvti` at `1800`. Exec starts and reads and writes its disk.

Nothing here was compared with a real POLY 88.

## References

- `reference/PolyMorphic Systems 8080 CPU.md`, the distilled emulation reference.
- `reference/PolyMorphic Systems POLY 88.md`, the machine around it, and `reference/Polex.md`, a modern ROM that needs `memory_disable` and `phantom`.
- `roms/POLYMON40/README.md`, the monitor and its commands.
- `roms/POLEX311/README.md`, Polex and its commands.
- `roms/BOOTMOD/README.md`, the disk boot module for Polex.
- `roms/HELPRMON/README.md`, the Helper Monitor and its commands.
- `machines/poly88.toml`, the machine. It also has 56K of RAM, which the POLY 88 was not supplied with.
- `machines/poly8813.toml`, the machine with disks, and `docs/boards/polymorphic-sd.md`, its disk controller.
- `machines/poly8813dd.toml`, the machine with the 8.1 ROMs, and `docs/boards/polymorphic-dd.md`, its disk controller.
- `docs/boards/polymorphic-vti.md`, the screen and the keyboard.
- `docs/boards/vector-zcb.md`, the nearest board.
