# PolyMorphic Systems Single Density Disk Controller — the 5.25" controller of the System 88

Sources, all from deramp.com:

- [Single Density FDC Schematic.pdf](#): drawing **104011 Rev E**, *Schematic, Disk Controller*, drawn
  June 28, 1977, one sheet.
- `DISK75.ASM`: the two disk ROMs, version 7.5 (parts 035025B and 035030B), disassembled by Martin
  Eberhard in 2016.

This is the first disk controller for the POLY 88 and the System 88. It has no processor, no ROM and no
controller chip. The 8080 moves every byte. A 6852 changes bytes to bits, and an 8255 holds the control
lines. It runs up to three Shugart SA400 drives with **10 hard sectors** on each track. No manual for
the board is in hand. "⚠ Derived" marks a value worked out here from the part values.

The chips have their own files: [Motorola 6852](Motorola%206852.md) and [Intel 8255A](Intel%208255.md).
The later controllers are in
[Double Density Disk Controllers](PolyMorphic%20Systems%20Double%20Density%20Disk%20Controllers.md).

**Emulated** as the `polysd` board (`docs/boards/polymorphic-sd.md`), on the `poly8813` machine. The disk
image holds the data bytes alone, and the board makes the sync, the header and the checksum of section 7.

---

## 1. Quick reference for emulation

| Item | Value | Source |
|---|---|---|
| Ports | 20h–2Fh, fixed. There is no address jumper | schematic, IC18 |
| Memory | None | schematic |
| Interrupt | VI5 (bus pin 9), open collector, from the 8255 | schematic, IC16 |
| Reset | **POC* (pin 99) only.** The board does not use RESET* | schematic, IC7 |
| Wait states, DMA | None | schematic |
| Crystal | 4 MHz | schematic, Y1 |
| Bit time | 8 µs, 125 kHz. FM | ⚠ Derived: 4 MHz ÷ 2 ÷ 16 |
| Byte time | 64 µs | ⚠ Derived; `DISK75.ASM` uses the same value |
| Drives | 1 to 3. Number 0 selects no drive | schematic, IC9; `DISK75.ASM` |
| Disk | 35 tracks, 10 sectors, 256 bytes of data, one side | `DISK75.ASM` |

---

## 2. Ports

IC18 is a 74LS138. It needs A7 = 0, A6 = 0, A5 = 1 and A4 = 0. A3 selects the chip. **A2 is not
decoded**, so each chip appears twice.

| Port | Copy at | Read | Write |
|---|---|---|---|
| 20 | 22, 24, 26 | 6852 status | 6852 control 1 |
| 21 | 23, 25, 27 | 6852 receive FIFO | 6852 C2, C3, sync code or transmit FIFO |
| 28 | 2C | 8255 port A | 8255 port A |
| 29 | 2D | 8255 port B | 8255 port B |
| 2A | 2E | 8255 port C | 8255 port C |
| 2B | 2F | (8255 control, not readable) | 8255 control |

The 6852 gets only A0, so it also ignores A1.

### 8255

`DISK75` writes mode word **86h**: group A in mode 0 with port A an output, and **group B in mode 1 with
port B an input**. The free lines of port C are outputs.

| Line | Signal | Function |
|---|---|---|
| PA1, PA0 | drive select | 01 = DS1, 10 = DS2, 11 = DS3, 00 = none |
| PA7–PA2 | | Not drawn |
| PB3–PB0 | SC3–SC0 | Sector number, 0 to 9 |
| PB4 | TR0+ | 1 = the head is at track 0 |
| PB5 | WPRT+ | 1 = the disk is write protected |
| PB7, PB6 | ground | Always 0 |
| PC0 | INT+ | INTR B, to VI5 |
| PC1 | | IBF B. Not drawn, but software can read it |
| PC2 | SCTR− | STB* B, the sector pulse. A bit set or reset of PC2 changes INTE B |
| PC3 | MTRON | 1 = motor on |
| PC4 | WCMD+ | 1 = write. It takes effect at the next sector pulse |
| PC5 | RCMD+ | 1 = read. It takes effect at the end of the next sector pulse |
| PC6 | DS− (pin 18) | Step direction: 1 = in, toward the higher tracks |
| PC7 | STEP | 1 = step pulse |

The sector pulse latches port B. A read of port 29 clears the interrupt and IBF. Because of the latch,
port 29 gives track 0 and write protect **as they were at the last sector pulse**.

### 6852

| Pin | Connection |
|---|---|
| RESET* | CLR−, from POC* |
| RS | A0 |
| CTS* | Low while the write gate is on |
| DCD* | Low while the read gate is on |
| Rx CLK, Rx Data | The data separator |
| Tx CLK | IC15, 125 kHz |
| Tx Data | The FM write circuit |
| IRQ*, TUF, SM/DTR* | Not drawn. **The 6852 makes no interrupt** |

---

## 3. Sector pulse and sector number

1. Each hole makes a short pulse, HOLE+, from one half of IC5 (74221).
2. The end of HOLE+ starts the other half of IC5, for about 15 ms (⚠ Derived: 0.7 × 21.5 kΩ × 1 µF).
   ITIME− is low for that time.
3. Sector holes are 20 ms apart at 300 rpm. A hole inside the 15 ms is the index hole.
4. **A sector hole** adds 1 to IC6, a 74LS160 decade counter, and makes SCTR− low.
5. **The index hole** loads 9 into IC6, and SCTR− stays high. The next sector hole is **sector 0**.

The counter runs only from the holes. The index hole has no status bit and no interrupt. After a power-on
or a drive change, the number is wrong until the first index hole.

---

## 4. Read gate and write gate (IC22, 74LS109)

| Gate | Goes on | Goes off |
|---|---|---|
| Read | At the end of a sector pulse, with RCMD = 1 | **At once**, when RCMD goes to 0 |
| Write | At the end of a sector pulse, with WCMD = 1 | **At the end of the next sector pulse**, with WCMD = 0. POC* also clears it |

The write gate drives WGATE− on the drive and CTS* on the 6852. Because CTS* holds TDRA at 0, a guest
can turn WCMD on early and then wait for TDRA. The first byte goes out after the sector pulse.

After the last byte, the gate stays on until the next sector pulse, and the 6852 sends underflow
characters. `DISK75` has Tx Sync = 0, so these are FFh.

---

## 5. Drive connector (SA400)

All signals are active low.

| Pin | Signal | | Pin | Signal |
|---|---|---|---|---|
| 8 | IX/SR (index and sector) | | 20 | STEP |
| 10 | DS1 | | 22 | WDAT |
| 12 | DS2 | | 24 | WGATE |
| 14 | DS3 | | 26 | TR0 |
| 16 | MTRON | | 28 | WPRT |
| 18 | DS (direction) | | 30 | RDAT |

The four inputs have pull-ups. With no drive selected, track 0 and write protect read 0 and there are
no sector pulses.

A clock pulse starts each bit cell. A data pulse is in the second half for a 1. The 6852 sends the least
significant bit first.

---

## 6. How `DISK75` uses the board

**Setup** (`COLD`):

| Port | Value | Effect |
|---|---|---|
| 2B | 86 | 8255 modes |
| 28, 2A | 00 | No drive, all lines off |
| 20, 21 | 0B, 18 | C2: 8 bits, no parity, two-byte transfer, ones on underflow |
| 20, 21 | 40, 0C | C3: clear TUF and CTS*, two sync characters, internal sync |
| 20, 21 | 80, E6 | Sync Code E6h |
| 20 | C0 | Select the data FIFO |

Values 04h to 0Fh at port 2B set or reset one bit of port C, from INTE B (04 off, 05 on) to STEP
(0E off, 0F on).

- **Interrupts.** Monitor 4.0 sends VI5 through `SRA2` (0C12h). The routine reads port 29 and compares
  the sector number with the one *before* the sector that it wants.
- **Motor timeout.** A counter falls by 1 at each sector interrupt that is not the wanted one. At zero,
  the ROM deselects the drive and stops the motor.
- **Step.** STEP goes on and off at once, and the ROM then waits for three sector times.
- **Track 0.** At the first use of a drive, the ROM steps in 35 times. It then steps out until PB4 = 1.
- **Not ready.** With no sector interrupts, the 60 Hz clock ends the wait. The error code is 0106h.
- **No disk at the start.** The ROM prints `(Error 0306)`, and not 0106. The routine that reads the
  directory changes the code. The *System 88 User's Manual* gives its meaning: "I can't read the
  directory-no disk or door open".

| Error code | Meaning |
|---|---|
| 0101 | Bad command parameters |
| 0102 | Bad preamble |
| 0103 | Checksum error |
| 0104 | Verify error |
| 0105 | Write protected |
| 0106 | Not ready |

---

## 7. The sector, as the ROM writes and reads it

**⚠ Open.** This comes from `DISK75.ASM`. Exec 96 boots, reads and writes with this format on the
`polysd` board, but the board was made from the same source. Bootmod 1.2, a modern ROM, reads the same sync characters, two
header bytes, data and checksum ([Polex](Polex.md) §11). No PolyMorphic document for the format was checked. A
disk image in hand (`EXEC961.PM`, 89,600 bytes = 35 × 10 × 256) holds the data bytes alone.

| Bytes | Written |
|---|---|
| 10 | 00h |
| 2 | E6h, the sync characters |
| 1 | Sector number with bit 7 = 1 |
| 1 | Track number |
| 256 | Data |
| 2 | Checksum, low byte first |

- **Checksum.** Add the data as 128 words of 16 bits, low byte first, without the carry. The checksum is
  the ones' complement of the sum. The sector and track bytes are not in it.
- **Check on a read.** The track byte must match. The first byte must be the sector number with bit 7 = 1.
- ⚠ The ROM also accepts a first byte that is equal to the **track number**. The author of the
  disassembly suggests a newly formatted disk. The reason is not known.
- The ROM waits up to 1.436 ms after the sector pulse for the first two bytes.

---

## Quirks worth carrying

- **⚠ Q1. The front-panel RESET does not reset the board.** Only POC* does. A motor that is on stays on
  until the ROM writes port 2B.
- **⚠ Q2. Track 0 and write protect are latched** at the sector pulse. They do not follow the drive.
- **⚠ Q3. The index hole makes no interrupt.** A guest sees 10 interrupts for each turn, not 11.
- **⚠ Q4. The two gates end in different ways.** Read ends at once. Write ends at a sector pulse.
- **⚠ Q5. The 6852 interrupt is not connected.** The enable bits in the 6852 have no effect on the bus.
- **⚠ Q6. The drive number in port A is binary,** not one bit for each drive. There is no drive 4.
- **⚠ Q7. Ports repeat.** 22h–27h and 2Ch–2Fh also answer, so no other board can decode them.
- **⚠ Q8. `BOOTMOD` finds the board by a read of port 20 that is not FFh.** See [Polex](Polex.md) §11.
