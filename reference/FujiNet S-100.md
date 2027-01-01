# FujiNet S-100 board, Rev0

Sources (read 2026-12-30, at these commits):
- Hardware: [`deltecent/fujinet-hardware`](https://github.com/deltecent/fujinet-hardware/tree/master/S-100/FujiNet-S100-Rev0)
  `95c7f020`, folder `S-100/FujiNet-S100-Rev0` (README, `docs/s100_card.h`, `docs/s100_glue.h`, `tools/audit/bus_logic.py`).
- Firmware: [`FujiNetWIFI/fujinet-firmware`](https://github.com/FujiNetWIFI/fujinet-firmware/tree/master/pico/s100)
  `312685c9`, folders `pico/s100`, `pico/common`, `pico/roms`, `lib/device/rs232`, `lib/printer-emulator` and `lib/media/disk`.
  Read again 2027-01-01 at `91ba5597`: `pico/s100` and the RS232 printer.
- Guest software: [`FujiNetWIFI/fujinet-dbc-clients`](https://github.com/FujiNetWIFI/fujinet-dbc-clients)
  `48fbb6fc`, folders `s100` and `common`.

**Licensing:** the firmware and the guest software are GPL-3.0. The hardware is CERN-OHL-W-2.0. altairsim is
MIT. This file states behavior and copies no code. Write altairsim code from this file.

**No board exists yet.** Rev0 is routed and has not been built. The firmware has run only in emulation. Every
number here comes from source files, and none is a measurement.

The board has an RP2354B that answers the bus and an ESP32-S3 that runs FujiNet. A USB serial link joins
them. On a PC, `fujinet-pc` takes the place of the ESP32-S3, and a TCP connection takes the place of USB.

## 1. The four blocks

| Block | Size | Default | Set by | Enable switch |
|---|---|---|---|---|
| Pipe | 4 I/O ports | `A0h` | PIPE PORT, A2-A7 | always on |
| 2SIO | 4 I/O ports | `14h` | 2SIO PORT, A2-A7 | SIO |
| Disk controller | 4 I/O ports | `08h` | fixed | FDC |
| Boot page | 256 bytes, read-only | `FF00h` | BOOT PAGE, A8-A15 | ROM |

OPTIONS switches, 1 to 8: FDC, SIO, ROM (boot page), PHA (drive PHANTOM\*), POJ (power-on jump), C0, C1, spare.

Console type, C1 C0: `00` = 2SIO at `10h`, `01` = 88-SIO at `00h`, `10` = IMSAI SIO-2 at `02h`. The board does
not use the console itself. It passes the type to the boot images. Type 3 (BDOS) is used only by `CONFIG.COM`.

The defaults are the firmware's. A new board can arrive with all switches off.

### Decode equations

```
PIPE     = (sINP | sOUT) & !sINTA & A2-A7 == pipe switches
SIO      = (sINP | sOUT) & !sINTA & A2-A7 == SIO switches & SIO enabled
FDC      = (sINP | sOUT) & !sINTA & A2-A7 == 000010b & FDC enabled
PAGE     = sMEMR & !sINTA & ((ROM_ON & A8-A15 == page switches) | POJ_ARMED)
PHANTOM* = low while PAGE & PHA
```

If two I/O blocks have the same address, FDC wins, then the pipe, then the SIO.

- Every decoded cycle pulls PRDY until the RP2354B answers. On a write, the firmware samples the data
  bus 300 ns or more after it sees the cycle. **The board does not hold the processor while it waits for FujiNet.** Each register has an answer
  for "not yet".
- `INT*` is connected to the RP2354B through a jumper and is not used in Rev0. The board never interrupts.

## 2. The pipe

| Port | Read | Write |
|---|---|---|
| +0 | GETC: the next reply byte. When empty, the last byte again | PUTC: a byte toward FujiNet |
| +1 | STATUS | CONTROL |
| +2 | TICK: a free-running 1 kHz counter, 8 bits | no effect |
| +3 | `FFh` | no effect |

**An older layout exists.** Before 2026-11-25 (firmware PR #2530), PUTC was at +2, and CONTROL and TICK were at +3.
Software built for that layout does not work with this one.

STATUS bits:

| Bit | Meaning |
|---|---|
| 7 | A byte is waiting at GETC |
| 6-1 | Signature `0 1 0 1 1 0`. `STATUS & 7Eh == 2Ch` finds the board |
| 0 | Transmit full: fewer than 2 free entries. Advice only; a write is still taken while there is room |

CONTROL commands. Any other value has no effect.

| Value | Command |
|---|---|
| `08h` | FLUSH: empty both directions, and stop a LOAD |
| `10h` | ROMOFF: turn the boot page off until RESET\* |
| `20h`-`27h` | LOAD image 0-7: empty GETC, then stream the image into it |

- Each direction holds 4096 entries. A write to a full queue is lost.
- FLUSH and LOAD empty GETC at once. The toward-FujiNet direction handles them in order, after the bytes
  written before them.
- TICK counts from power-on of the RP2354B, from its own crystal. Guest software uses it for reply timeouts
  (3000 ms for each byte in the `fujinet-dbc-clients` code).

### LOAD stream

Ten header bytes, then the image: length (16 bits), load address (16), entry address (16), pipe base, page high
byte, console type, flags. The 16-bit values are low byte first. Flag `01h` = the page uses PHANTOM\*. Flag
`80h` = no such image, with length 0.

If the image contains the text `FNS1`, the five bytes after the first `FNS1` are replaced as they stream: pipe
base, page high byte, console type, flags (`01h` = PHANTOM\*), and the sectors per track of drive 0 (0 = unknown).

| Image | File in `pico/roms` | Bytes | Load and entry |
|---|---|---|---|
| 0, CONFIG | `config-s100.bin` | 19,660 | `0100h` |
| 1, boot loader | `loader-s100.bin` | 514 | `4C00h` |

## 3. FujiBus

A packet, before framing:

| Offset | Field |
|---|---|
| 0 | Device |
| 1 | Command. In a reply, `06h` = ACK and `15h` = NAK |
| 2-3 | Length of the whole packet, header included, low byte first |
| 4 | Checksum |
| 5 | First parameter descriptor |
| 6... | More descriptors, then the parameter values, then the payload |

- **Checksum:** add all bytes with the checksum byte as 0. After each addition, add the carry back in.
- **Descriptor:** bit 7 = another descriptor follows. Bits 2-0 give the parameters: 0 = none, 1-4 = that many
  8-bit values, 5 = one 16-bit, 6 = two 16-bit, 7 = one 32-bit. Values are low byte first. The RP2354B firmware
  rejects more than 16 descriptors.
- **Framing (SLIP):** `C0h` starts and ends a frame. Inside it, `C0h` is sent as `DB DC` and `DBh` as `DB DD`.
  An escape with another second byte is dropped, both bytes.
- **A frame is valid** when it has at least 6 bytes, the length and the checksum are correct, and the descriptors and
  their values fit in the packet.

Test vectors:

| Packet | Frame |
|---|---|
| Get the extended adapter configuration, device `70h`, command `C4h` | `C0 70 C4 06 00 3B 00 C0` |
| ACK from device `70h`, no data | `C0 70 06 06 00 7C 00 C0` |
| NAK from device `70h` | `C0 70 15 06 00 8B 00 C0` |

The reply to command `C4h` has a payload of 240 bytes. The FujiNet version is text at payload offset 125, up to
15 characters.

| Device | Number |
|---|---|
| FujiNet | `70h` |
| Disks, slots 1-8 | `31h`-`38h` |
| Printer | `40h` |
| Serial (modem) | `50h` |
| Network | `71h`-`78h` |
| The board itself (requests from FujiNet) | `FFh` |

### Link rules

There is one link for the guest, the disks, the printer and the modem.

1. At most one request is outstanding.
2. A guest frame is sent only when it is complete and its length and checksum are correct. A bad frame is dropped.
   Bytes before the first `C0h` are dropped. The limit is 2304 bytes, framed, and a longer frame is dropped. The
   `C0h` that ends a frame, good or bad, does not start the next one. Two `C0h` in a row count as one.
3. A reply is matched by its device number. A reply from another device, or one that nobody waits for, is dropped.
4. Timeouts: 30 s for a guest request, 2 s for a request of the board's own. After a timeout, the link waits up to
   2 s more and drops one late reply. Only then does it send again.
5. FLUSH drops a partly sent guest frame and an unread reply. If a guest request is outstanding, its reply is
   dropped when it comes. The link stays busy until then, and FLUSH does not change the timeout.
6. A guest reply is held until the last one has been put into GETC. No new guest request is sent before that.
7. A guest request to device `50h` gets no reply frame, and the link does not wait.
8. A valid frame from FujiNet addressed to `FFh` is answered with a NAK from `FFh`.
9. With no connection, a complete guest frame is dropped. The guest times out.
10. When the connection is lost or made, the request in progress is dropped and every mount is unknown again.

**Modem bytes arrive raw, between frames.** Bytes outside a frame are modem data. So is everything from a `C0h`
that does not become a valid frame: the `C0h` and the bytes after it go to the modem, and the next `C0h` can start
a frame. Two `C0h` in a row make the first one modem data. If no request is outstanding, bytes after a lone `C0h`
are held for at most 50 ms. More than 2304 bytes after a `C0h` are too long for a reply, and they go to the modem too.

**Order of work when the link is free:** a request of the board's own, then guest and disk in turn (after a guest
request, a disk read or write goes first), then the printer, the modem, and last the mount checks.

**Commands that can change a mount**, sent to device `70h`: `F8 E9 D7 E7 D8 F1 E2 E6 D6 D9`. The board sends one only
when no written sector is waiting, and it forgets all disk data after the reply.

## 4. Disk controller

The registers match the 88-DCDD and the FDC+ serial drive. See [`FDC+ Manual.md`](FDC%2B%20Manual.md) and
`docs/boards/mits-dcdd.md`. Port +3 reads `00h`.

### Disks

Drive N is device `31h` + N. Sectors are 137 bytes, and the block number is track x sectors per track + sector.

| Command | Number | Request | Reply payload |
|---|---|---|---|
| Read | `52h` | one 32-bit block number | 137 bytes |
| Write | `57h` | one 32-bit block number, then 137 bytes | none |
| Status | `53h` | none | 4 bytes; byte 0 bit 3 = write-protected |
| Geometry (PERCOM) | `4Eh` | none | 8 bytes or more |

PERCOM bytes: 0 = tracks, 1 = step rate, 2-3 = sectors per track, 4 = sides less 1, 5 = density, 6-7 = sector size.
**The 16-bit values are high byte first.** The board takes a disk only if the sector size is 137 and there are 16 or 32
sectors per track. A track count of 0 means 2048 tracks.

FujiNet takes a `.dsk` as an Altair image only at these sizes:

| Bytes | Tracks | Sectors |
|---|---|---|
| 337,568 or 337,664 | 77 | 32 |
| 76,720 or 76,800 | 35 | 16 (minidisk) |
| 8,978,432 | 2048 | 32 (FDC+ 8 MB) |

A drive with 16 sectors per track is a minidisk. The Rev0 firmware does not use the write-protect bit.

### Timing

Only the sector rate and the step time are real time. Sector data is ready as soon as the guest reads it.

| | 8-inch | Minidisk |
|---|---|---|
| Sector time | 5208 us | 12500 us |
| Step time | 10500 us; 260 us if the old or new track is above 76 | 50000 us |
| Idle time before cached tracks are dropped | 1.3 s, head unloaded | 1.6 s |
| Motor off (drive deselected) | none | 6.4 s |

A minidisk does not drop its tracks while a sector is being written. The motor does not wait for the sector.

The idle times count only for the selected drive. The tracks of a drive that is not selected stay in memory. A mount check that finds
the same size does not drop them.

### Behavior

- Status after a select, with a disk mounted: `E5h`, then bit 6 low on track 0, and bit 5 low while the processor has
  interrupts on (PINTE). A minidisk also has the head loaded.
- With no drive or no disk, status and sector position read `FFh`. If a mount becomes known while the drive is
  selected, the drive becomes ready then.
- Sector position (`09h`): `C0h` + sector x 2, with bit 0 low for the one read that starts a sector. A new sector
  comes only after its time has passed **and** its data has arrived from FujiNet. Until then bit 0 is high. This is
  how a slow network looks to the guest.
- The read that returns bit 0 low is followed by "read data ready" (status bit 7 low). Bit 7 goes high after the
  137th byte.
- A written sector is sent to FujiNet at its 137th byte. Data after that byte is dropped. Status bit 0 (enter new write data)
  stays low until the next read of sector position, or a step or a select.
- A sector with fewer than 137 bytes written is sent after that read, step or select. It is lost if the tracks are dropped
  first, or if the motor of a minidisk stops first.
- Before `91ba5597`, a whole sector also waited for the read, step or select.
- A step raises the "move head" and "head" bits until the step time ends. The track number stops at 0, and at 4095.
- RESET\* deselects the drive. Tracks in memory and mounts stay.

### Track memory

The board keeps 24 tracks and reads whole tracks, one sector for each request. It sends waiting reads before
writes. After a failed read it waits 200 ms, and checks the mount. A failed write is tried 3 more times, and then
**the sector is lost with no error to the guest**. A mount check goes out at most once a second for each drive.

## 5. 2SIO

Two 6850s, polled only. +0 and +1 are channel A, the modem. +2 and +3 are channel B, the printer.

- Status: bit 0 = byte received, bit 1 = room to send, bit 5 = overrun, bit 7 = the interrupt flag. **Carrier (bit 2) and
  CTS (bit 3) are always 0**, which means asserted. Bit 7 follows the enable bits, but no interrupt reaches the bus.
- Each direction holds 1024 bytes. The baud rate and the word format have no effect.
- To FujiNet, the packet that is being filled is beside the 1024 bytes. A byte written with bit 1 = 0 is lost.
- With no connection, the bytes wait, and bit 1 goes to 0 when the queue is full.
- From FujiNet, a byte that comes when 1024 wait is lost, and bit 5 is set. FujiNet is not told to wait. A read of the
  data register clears bit 5.
- A data read with no byte waiting gives the last byte again.
- A master reset (control bits 1-0 = `11`) clears the control register. Bytes in the queues stay, and so does bit 5.
- RESET* does not change the 2SIO.
- Modem: `57h` to device `50h`, up to 64 bytes, sent when 64 bytes wait or 5 ms after the last one. No reply.
  `fujinet-pc` takes one packet as one whole modem command. Its check for `+++` is compiled out (`lib/device/rs232/modem.cpp`,
  `#ifdef OBSOLETE`), so a guest cannot end a call.
- Printer: `57h` to device `40h`, up to 256 bytes, sent at 256 bytes, after a line feed, or 50 ms after the last byte.
  FujiNet replies ACK or NAK. A packet that gets NAK or no reply in 2 s is dropped, and the guest is not told.
  Before firmware `4d5340bd`, FujiNet kept the length in one byte, and a packet of 256 bytes got ACK and printed nothing.

## 6. Boot page and power-on jump

- Page +0 loads image 0 (CONFIG) and jumps to it. Page +3 loads image 1 (the loader). The page uses no stack and
  no variables in RAM. If there is no such image, it halts.
- The page is stored for page `FFh` and pipe `A0h`. `pico/roms/bootpage-s100.sites` lists the bytes to change.
  Add the difference between the switch setting and `FFh`, or `A0h`, to each byte listed.
- RESET\* or POC\* turns the page on again, if the ROM switch is on, and empties the pipe.
- **Power-on jump:** with POJ on, the first three memory reads after RESET\*, at any address, return `C3h`, `00h` and
  the page high byte. PHANTOM\* is needed to keep RAM off the bus during those reads.
- Writes to the page are not decoded. PHANTOM\* is pulled for reads only, and a write goes to RAM below.
- The loader boots drive 0 as the MITS DBL does, and jumps to `0000h`. With PHANTOM\* on, it first tries to turn the page
  off, but it writes to pipe +3, the old CONTROL port. Reported as
  [`fujinet-dbc-clients` #10](https://github.com/FujiNetWIFI/fujinet-dbc-clients/issues/10).

## 7. `fujinet-pc`

The RS232 build answers the same protocol over TCP. It listens when its `fnconfig.ini` has:

```
[BOIP]
enabled=1
host=127.0.0.1
port=1985
```

The default port is 1985 (`lib/config/fnConfig.h`). The project's S-100 test scripts (`pico/s100/run.sh`) use 1995.

It takes one client at a time. The TCP stream has the same bytes as the USB link, with no extra framing.

The nightly release has `fnconfig.ini`, `data/` and `SD/` in the folder of the program. Start the program from that
folder. In the supplied `fnconfig.ini`, `[BOIP]` is on, `host` is `localhost` and `port` is empty, which gives 1985. The port opens about
1 s after the start. `fujinet -V` prints the version, and `-u URL` sets the address of the web page.

## 8. Not known

- How the board behaves on a real bus. Nothing has been measured.
- How long PRDY is held in practice.
- Whether a later revision will use interrupts.
- **The AltairZ80 device is not a reference for the bus side.** It uses the firmware's register code, but it has no
  power-on jump, does not model PHANTOM\*, and can stall the processor for the network.
- `lib/bus/s100spi` and `lib/device/s100spi` in the firmware are an older, unused design. They are not this board.
