# PolyMorphic Systems POLY 88 Volume II — monitor 4.0, its system RAM and the POLYFORMAT tape

Source: [System_Volume_II_1976.pdf](#), from deramp.com

*POLY 88 Microcomputer System, Volume II: Operation and Software*, © 1976 IPC (PolyMorphic Systems),
132 PDF pages. It is the software half of the manual for the [POLY 88](PolyMorphic%20Systems%20POLY%2088.md).
It describes monitor 4.0: the operation, the RAM that programs share with it, the interrupts and the tape
format. It ends with the listing of the monitor, a tape dump program and one factory modification.

**Emulated.** Monitor 4.0 is `builtin:polymon40`, and the `poly88` machine starts it. The key commands are in
`roms/POLYMON40/README.md`, and the full listing is in `roms/POLYMON40/`. All 139 symbols in the manual's
symbol table have the same address there. This file omits the listing, and the tutorial on numbers and 8080
instructions (pp. 1–51). For the instructions, see
[Intel 8080/8085 Assembly Language Programming](Intel%208080-8085%20Assembly%20Language%20Programming.md).

Page numbers are the printed ones. A page with no number is given as a PDF page. "The code" means the code of
monitor 4.0. Conflicts are marked ⚠, and the code decides each one. A fact marked *(tested)* was also seen on the
`poly88` machine.

**The scan has gaps and pages out of order:**

- P. 67 belongs after p. 56 (erratum 1). The scan has it there.
- The glossary starts on p. 86 and continues on p. 91. Pp. 87–90 are between the two parts.
- ⚠ Item 4 of Appendix A is missing. Page 76 has only a page header.
- ⚠ P. 93 refers to Appendix H, which is not in the scan.
- ⚠ Sheet 1 of drawing 105252 is missing (§10).

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| ROM | 0000h–03FFh, first socket |
| RAM | 0C00h–0DFFh, repeated at 0E00h–0FFFh. The stack starts at 1000h. |
| System variables | 0C00h–0C7Fh. Version 4.0 uses them up to 0C69h. |
| Free onboard RAM | from 0C6Ah (listing). The manual keeps 0C6Ah–0C7Fh for later versions (p. 90). |
| Screen | F800h–FBFFh. A program can change the address in RAM. |
| Keyboard | port F8h, interrupt VI2. Bit 7 must be 0. |
| 8251 | ports 00h and 01h, interrupt VI3 (jumper K connected) |
| Line clock | VI1. `OUT 8` clears it. |
| Single step | `OUT 0Ch`, vector 0038h |
| Second ROM | if the byte at 0400h is not FFh, the monitor calls 0400h with interrupts off |
| Tape, `B` | asynchronous, 300 baud, 8 bits, no parity, 2 stop bits |
| Tape, `P` | synchronous, 2400 baud, sync characters E6h E6h |

---

## 2. Installation of monitor 4.0 (Appendix A)

A machine with an older monitor needs these changes:

1. Set the video board to F800h.
2. Connect jumper K, which puts the 8251 on VI3. Owners of older monitors cut this trace.
3. Connect pad A to the VI1 pad with a wire, for the line clock. The figure shows a Rev 0.2 processor board.
4. (Missing from the scan.)
5. Make sure that the keyboard sends 0 in bit 7. If it does not, ground pad B on the VTI. VTI boards from version 1.0
   do not have pad B.

Older monitors cleared bit 7 of each key. Monitor 4.0 keeps it, so that a program can read 8-bit codes.
A keyboard that sends 1 in bit 7 cannot operate the monitor, because `C2h` is not `B`.

---

## 3. Memory map (Appendix E)

| Range | Use |
|---|---|
| 0000–03FF | monitor 4.0 |
| 0400–07FF, 0800–0BFF | the other two ROM sockets |
| 0C00–0DFF | system RAM, repeated at 0E00–0FFF |
| 1000–1FFF | system expansion |
| 2000–3FFF | the smallest user RAM, usually an 8K board |
| 4000 and up | more user RAM |
| F000–F7FF | more video boards or other memory-mapped I/O |
| F800–FBFF | the system screen |
| FF00–FFFF | memory-mapped I/O ports |

### System variables (p. 90, with the addresses from the listing)

| Address | Name | Bytes | Use |
|---|---|---|---|
| 0C00 | `TIMER` | 4 | line clock count, low byte first |
| 0C04 | `TANI` | 4 | "time at next interrupt". Version 4.0 does not use it. |
| 0C08 | `TBUFF` | 2 | 8251 transmit flag and byte, for programs that write a tape |
| 0C0A | `RBUFF` | 2 | 8251 receive flag and byte |
| 0C0C | `KBUFF` | 2 | keyboard flag and byte |
| 0C0E | `POS` | 2 | cursor position, a screen address |
| 0C10–0C1D | `SRA1`–`SRA5`, `WAKEUP`, `SRA7` | 2 each | addresses of the interrupt routines (§5) |
| 0C1E | `SCEND` | 1 | high byte of the address after the screen: FCh |
| 0C1F | `SCRHM` | 1 | high byte of the start of the screen: F8h |
| 0C20–0C47 | `WH0`–`WH9` | 4 each | the wormholes (§4) |
| 0C48 | `SCND2`, `SCRH2`, `POS2` | 1, 1, 2 | end, start and cursor of a second screen. Version 4.0 does not use them. |
| 0C4C | `SCND3`, `SCRH3`, `POS3` | 1, 1, 2 | the same for a third screen |
| 0C50 | `WINDOW` | 2 | memory pointer of the front panel |
| 0C52 | `SAVPC` | 2 | temporary copy of the PC for `G` and `X` |
| 0C54 | `FNAME` | 8 | name of the file to load |
| 0C5C | `RNAME` | 8 | start of the last record header: name |
| 0C64 | `RRN` | 2 | record number |
| 0C66 | `RLEN` | 1 | length |
| 0C67 | `RADR` | 2 | address |
| 0C69 | `RTYPE` | 1 | type |

**A reset writes 22 bytes only**, 0C16h–0C2Bh: `SRA4`, `SRA5`, `WAKEUP`, `SRA7`, the two screen bytes and `WH0`–`WH2`.

- The monitor clears the screen next, which sets `POS`. A ROM at 0400h runs before that, so it finds `POS` not set.
- ⚠ Nothing sets the three flags, `SRA1`–`SRA3` or `WH3`–`WH9`. At power-on they hold whatever the RAM holds. If the
  keyboard flag is 0, the monitor reads one key that nobody typed.

---

## 4. Wormholes: the I/O vectors (pp. 68–73, 93)

A wormhole is four bytes of RAM: a `CALL` to a driver, then a `RET`. A program calls the wormhole, and the driver moves one
character in A. To change the device, write the address of a new driver at the wormhole address + 1. The addresses are
the same for each version of the monitor, so a program must use them and not the ROM addresses.

| Name | Address | Use | Set at reset to |
|---|---|---|---|
| `WH0` | 0C20 | console input | `KI` (006A), the keyboard |
| `WH1` | 0C24 | console output | `DSPLY` (007F), the screen |
| `WH2` | 0C28 | system input, a tape | `USRTI` (0078), the 8251 |
| `WH3` | 0C2C | system output, a tape | — |
| `WH4` | 0C30 | second system input | — |
| `WH5` | 0C34 | second system output | — |
| `WH6` | 0C38 | text input | — |
| `WH7` | 0C3C | text output, a printer | — |
| `WH8` | 0C40 | not defined, input | — |
| `WH9` | 0C44 | not defined, output | — |

A driver can change only A (p. 93). In the code, `KI` and `USRTI` change the flags too.

**`KI` and `USRTI`** wait until the flag byte is 0. They then set the flag to FFh and return the byte after it. They do not change
bit 7.

**`DSPLY`** writes a character at the cursor:

| Code | Action |
|---|---|
| 09h | moves the cursor to the next column that is a multiple of 8 |
| 0Bh | moves the cursor to the top left |
| 0Ch | clears the screen |
| 0Dh | moves the cursor to the start of the next line |
| 18h | clears the current line. ⚠ The table on p. 71 omits it. P. 94 and the code have it. |
| 7Fh | moves the cursor back by one and deletes the character |
| other codes below 20h | nothing. This includes line feed and backspace. |
| 20h–7Eh | prints the character |
| 80h–9Fh | prints a Greek character |
| A0h–FFh | prints the same character as 20h–7Fh |

- ⚠ **P. 71 reverses bit 7 of the screen RAM.** It says that 1 gives graphics. The code sets bit 7 to 1 for each
  character, which agrees with the [VTI](PolyMorphic%20Systems%20Video%20Terminal%20Interface.md).
- `DSPLY` cannot print graphics. Write those to the screen RAM.
- The cursor is FFh in screen RAM. A cleared position is 7Fh, the empty graphics block, and not a space.
- `DSPLY` returns through `IORET`, so it **turns interrupts on**.
- There is no test for a delete at the top left. The cursor goes to F7FFh, below the screen.

---

## 5. Interrupts (Appendix J)

Each vector pushes PSW, B, D and H, then jumps to the address in a table in RAM.

| Line | RST | Use | Monitor 2.0 | Monitor 2.2 | Monitor 4.0 | Routine at reset |
|---|---|---|---|---|---|---|
| VI0 | 7 | single step | — | — | 0C1C `SRA7` | `SAVE` (0117) |
| VI1 | 6 | line clock | 1030 | 0FFC | 0C1A `WAKEUP` | `IORET` (0064) |
| VI2 | 5 | keyboard | — | — | 0C18 `SRA5` | `KSR` (010D) |
| VI3 | 4 | 8251 | 1020 | 0FF9 | 0C16 `SRA4` | `USRTSR` (0054) |
| VI4 | 3 | | 1018 | 0FF6 | 0C14 `SRA3` | not set |
| VI5 | 2 | | 1010 | 0FF3 | 0C12 `SRA2` | not set |
| VI6 | 1 | | 1008 | 0FF0 | 0C10 `SRA1` | not set |
| VI7 | 0 | the same as a reset | | | | |

⚠ The comments in the listing number the lines of `SRA1`–`SRA5` one too high (`SRA4` is "VI4"). The labels of the vectors and
this table are right.

- **End of a routine:** jump to `IORET` (0064h). It restores the registers, turns interrupts on and returns.
- **Input routine:** put the flag address in HL and the byte in A, then jump to `IOPUT` (0060h). It sets the flag to 0,
  stores the byte and continues into `IORET`.
- **Flags:** for input, 0 means that the buffer has a new byte. The dump program in §9 uses 0 in `TBUFF` to mean that the buffer
  is empty.
- **The keyboard has no queue.** A new key replaces one that the program has not read.
- **Line clock:** the vector always goes to `TIME` (0040h). It does `OUT 8` and adds 1 to the four bytes of `TIMER`. When the count
  becomes 0, it jumps to the address in `WAKEUP`. To get a delay, store a negative count. There is no table entry that gets each tick.
- **8251:** `USRTSR` reads the status and takes a byte only if RxRDY is 1. It does not clear a TxRDY request.

**Single step (p. 98):** `X` restores the registers, does `EI`, `OUT 0Ch` and `RET`. The circuit counts the `RET` and one instruction of
the program, then interrupts. The circuit is in [the processor board file](PolyMorphic%20Systems%208080%20CPU.md) §7.

An `RST 7` instruction (FFh) in a program also goes to the front panel. It works as a breakpoint.

---

## 6. POLYFORMAT: the tape record (Appendix D)

A file is a series of records with the same name. Multi-byte values have the low byte first.

| Field | Bytes | Contents |
|---|---|---|
| sync | see below | E6h |
| SOH | 1 | 01h |
| name | 8 | filled with spaces |
| record number | 2 | |
| length | 1 | 1 to 255, and 0 means 256 |
| address | 2 | load or start address |
| type | 1 | see below |
| header checksum | 1 | the sum of the 14 header bytes and this byte is 0, modulo 256. Sync and SOH are not included. |
| data | length | types 0, 1 and 4 only |
| data checksum | 1 | the sum of the data and this byte is 0 |

| Type | Name | Monitor 4.0 |
|---|---|---|
| 00h | absolute binary | loads the data at the address |
| 01h | comment | prints the data on the screen |
| 02h | end | stops the tape |
| 03h | auto-execute | stops the tape and jumps to the address |
| 04h | data, for a program | prints the name and the record number, and loads nothing |

**Number of sync characters.** ⚠ P. 82 says exactly 16. The dump program (§9) writes 64, and PolyMorphic's `BASIC.CAS` has 31.
The loader needs only one E6h immediately before the 01h *(tested in byte mode)*. In synchronous mode, the 8251 needs two more to
find the start of a character.

⚠ **The five example headers on p. 83 have wrong checksums.** Each header is for the name `HI`:

| Example | Printed | Correct |
|---|---|---|
| data | 8E | 4E |
| comment | E9 | A9 |
| absolute binary | 77 | F7 |
| auto-execute | 2E | EE |
| end | EA | AA |

The checksum rule on p. 85 is right. The dump program, the loader and the records of `BASIC.CAS` agree with it. The data checksums
of the two complete examples are right too. Monitor 4.0 stops with `?` at the printed comment header *(tested)*.

### What the loader does (02F3h–037Eh)

1. It writes 96h to the 8251: receiver on, DTR on (the motor), and hunt.
2. It reads until it finds E6h and then 01h. It reads the 14 header bytes and the checksum.
3. If the header checksum is wrong, it prints `?`, stops the tape and waits for a command.
4. If the name is different, it prints the name and the record number, and goes to step 1.
5. It does the action for the type. After a good binary record, it prints the name and the record number.
6. If the data checksum is wrong, it prints `?` and stops. The bad data is already in memory.

⚠ The text and the flowchart (PDF p. 88) are different from the code:

- P. 85 says that the loader ignores a bad header. The code stops.
- P. 67 says that the loader prints the name of each record. It does not do this for comment, end and auto-execute records.
- The flowchart sends `C` to the step that reads a name. `C` keeps the old name, as p. 67 says.

More facts from the code:

- `C` does not set up the 8251. It works only after `B` or `P`.
- The checksum of a comment is not checked.
- The loader does not use the length to skip a record. It searches for E6h 01h in the data of that record too.
- An auto-execute program starts with A = 0 and interrupts on. The stack still holds the return address of the loader.
- A file name is not changed to upper case. A delete is stored as a character of the name, so a typing error cannot be
  corrected.

### 8251 setup bytes

| Port | `P`, Polyphase | `B`, byte standard |
|---|---|---|
| 04h | 05h | 06h |
| 01h | AA, 40, 0C, E6, E6, 00 | AA, 40, CE, 00 |

AAh is a filler, in case the 8251 expects a sync character. 40h is the internal reset. The last 00h leaves the 8251 idle.

---

## 7. Front panel (Appendices B and C)

The commands are in `roms/POLYMON40/README.md`. This section has the display and the saved registers.

- Each register pair shows 8 bytes of memory, from the address − 3 to the address + 4. The up arrow is below the byte at the address.
- The flags line shows `C`, `M` and `Z` for carry, sign and zero, or a blank. ⚠ P. 81 prints `CNZ`. The code and the screen have `M`
  *(tested)*.
- The memory window shows 64 bytes, from `WINDOW` − 32. The right arrow is at the fifth row, and the byte at the pointer is the
  first one in that row.
- A hex number before any command stores its last two digits at the pointer. The command is then done.
- A key that is not a command updates the display. P. 80 recommends `U`.

The saved registers are on the stack of the program, from the lowest address:

| Offset | Contents | Command |
|---|---|---|
| 0 | PC | `SP` |
| 2 | SP | none |
| 4 | HL | `SH` |
| 6 | DE | `SD` |
| 8 | BC | `SB` |
| 10 | flags, then A | `SA` |
| 12 | PC, as the interrupt pushed it | |

- `SP` selects the **program counter**, not the stack pointer.
- The front panel cannot change the stack pointer. `G` and `X` discard the saved value.
- `G` and `X` use the PC at offset 0, not the one at offset 12.
- ⚠ P. 65 says that the PC is at the `HLT` after the sample program stops. It is at the next address, 0C8Ch *(tested)*.
- ⚠ P. 78 prints `BX` for the backspace key. It is `BS`, `Ctrl-H`.

The sample program fills the screen with each low address byte. It loads at 0C80h (p. 60):
`21 00 F8 75 23 7C FE FC C2 83 0C 76 C3 8B 0C`.

---

## 8. Routines in the ROM

PolyMorphic does not promise these addresses for later versions (pp. 66–68).

| Address | Name | Function |
|---|---|---|
| 0006 | — | `CALL 6` returns its own return address in HL, for code that can run at any address |
| 007F | `DSPLY` | prints A |
| 0100 | `MOVE` | copies from HL to DE. ⚠ BC is the **negative** of the count. The comment on listing page 1 says the count. |
| 02AD | `SETUP` | writes the byte after the `CALL` to port 4, and the next bytes to port 1, up to and including a 00h |
| 037F | `HEXO8` | prints 8 bytes from DE in hex, then a new line |
| 0381 | `D2` | the same for B bytes |
| 038D | `CROUT` | prints a new line |
| 0392 | `CLEAR` | clears the screen |
| 0397 | `BLK` | prints a space |
| 039C | `TABBER` | prints a tab |
| 03A1 | `LCFLD` | reads a key, and subtracts 20h from a code of 60h or more |
| 03AA | `HEXC` | reads a hex number into HL. The digit count is in C. ⚠ The key that ends it is in **B**. Listing page 1 says A. |
| 03D1 | `DEOUT` | prints DE in hex |
| 03D6 | `BYTE` | prints A in hex |
| 03DF | `HEXO` | prints the low half of A in hex |

⚠ Listing page 1 says that the hex routines print through `WH1`. They call `DSPLY`, so a new driver in `WH1` does not get their output.
`HEXC` does use `WH1`.

---

## 9. SMD, the Small Dumper for 4.0 (PDF pp. 123–128)

SMD writes a part of memory to tape as absolute binary records and an end record. The document has the date 12/30/76 and the listing
12/29/76. It loads at 0C6Ah, starts there, and ends at 0D9Ch.

1. Type `B` or `P` in upper case, then the name and Return.
2. Type the first address, a comma, the address after the last byte, and Return.

It prints the address of each record and clears the screen when it finishes. `C6A,D9D` makes it copy itself.

For each record:

1. It writes 21h to the 8251: transmitter on, RTS on.
2. It waits for a count of 8F00h, about 0.48 s at 1.8432 MHz without interrupts.
3. It writes 64 sync characters, 01h, the header and the data, with the two checksums.
4. It writes three 00h bytes to push the last data byte out, then writes 00h to the control port.

The setup bytes are those of §6. The first record number is 0. Only its low byte counts, so it repeats after 256 records.

- ⚠ **If the length is a multiple of 256, SMD writes 256 bytes too many** *(tested)*. `C80,D80` makes two records of 256 bytes.
- ⚠ Its end record has one data byte and a checksum *(tested)*. P. 84 says that no data follows. The loader has stopped by then.
- ⚠ The document says to check for C9h at 0D99h, to see if the stack has damaged the program. That byte is 0Dh. The C9h is at 0D9Ch.
- SMD puts its own routine in `SRA4`. The `T` command does not restore it, so reset the machine before you load a tape.
- The stack has 99 bytes before it reaches SMD, because the RAM repeats.

---

## 10. Drawing 105252: processor board change, revisions up to 0.3 (PDF pp. 130–132)

1. Cut the trace from pin 6 of port 1 to pin 6 of port 2.
2. Connect pin 6 of port 2 to IC30 pin 5.

After the change, port 1 is for the printer cable only and port 2 is for the cassette cable only. IC30 is the latch at port 04h. Pin 6 of
the cassette socket is the speed select in the later design ([processor board](PolyMorphic%20Systems%208080%20CPU.md) §5). The
drawing does not give the purpose or a date. Drawing 105251 in the [Cassette Interface](PolyMorphic%20Systems%20Cassette%20Interface.md) §7 is the
matching change to the cassette board.

---

## Quirks worth carrying

- ⚠ The example header checksums on p. 83 are wrong. The rule on p. 85 is right.
- ⚠ The number of sync characters is not fixed at 16.
- ⚠ A bad header stops the loader. The manual says that it is ignored.
- ⚠ P. 71 reverses bit 7 of the screen RAM. 1 is a character.
- ⚠ The front panel command `SP` selects the program counter.
- ⚠ `MOVE` takes a negative count, and `HEXC` returns the last key in B.
- ⚠ SMD writes 256 bytes too many for a length that is a multiple of 256.
- A reset does not set the keyboard flag, so the first key can be a random byte from the RAM.
- `DSPLY` turns interrupts on.
- Keyboard bit 7 must be 0.
