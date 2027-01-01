# FujiNet S-100 board, Rev0 (`fujinet`)

**Status:** all four blocks are emulated: the **FujiBus pipe**, the **disk controller**, the **2SIO** and the **boot page**,
with its PHANTOM\* and power-on jump switches. Each block works with a real `fujinet-pc`. See Verification for the tests, and Limitations.
The built-in `fujinet` machine (`machines/fujinet.toml`) has the board with all four blocks on. The *User Manual* has the steps to boot
CP/M with it, in the boards chapter.

## The real hardware

The FujiNet S-100 board connects an S-100 machine to [FujiNet](https://fujinet.online). FujiNet gives the machine
disk images, a modem, a printer and network access. The board has two processors. An RP2354B answers the bus, and
an ESP32-S3 runs FujiNet. A USB serial link joins them.

The full board has four blocks: the pipe, a disk controller, a 2SIO and a boot page. DIP switches set the
addresses and turn the blocks on or off.

**No board exists yet.** Rev0 is designed and has not been built. Nothing here has been compared with hardware.

## Sources

| Source | Path | Authority |
|---|---|---|
| Hardware design, firmware and guest software, read as source files | `reference/FujiNet S-100.md` | **The oracle.** It gives the commit of each source. |

The firmware is GPL-3.0. The board here is written from the facts in the reference file, and has none of its code.

The boot page, CONFIG and the boot loader are three images from the FujiNet project, unchanged. See
[`roms/FUJI-BOOTPAGE`](../../roms/FUJI-BOOTPAGE/README.md), [`roms/FUJI-CONFIG`](../../roms/FUJI-CONFIG/README.md) and
[`roms/FUJI-LOADER`](../../roms/FUJI-LOADER/README.md). Their license is GPL-3.0.

## Register reference

### Pipe

The pipe has four I/O ports. The first one is at `A0` and must be a multiple of 4.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| base+0 | PUTC: a byte to FujiNet | GETC: the next byte of the reply. When there is none, the last byte again |
| base+1 | CONTROL, below | STATUS, below |
| base+2 | no effect | TICK: a 1 kHz counter, 8 bits |
| base+3 | no effect | `FF` |

STATUS:

| Bit | Meaning |
|---|---|
| 7 | a byte is waiting at GETC |
| 6–1 | always `010110`, so that `STATUS AND 7E` is `2C`. Software finds the board with it |
| 0 | transmit full: fewer than 2 free entries. A write is still taken while there is room |

CONTROL:

| Value | Command |
|---|---|
| `08` | FLUSH: empty both directions, and stop a LOAD |
| `10` | ROMOFF: turn the boot page off until RESET\* |
| `20`–`27` | LOAD: empty GETC, then send image 0–7 through it |
| other | no effect |

**LOAD** sends ten header bytes, then the image. The 16-bit values are low byte first.

| Bytes | Value |
|---|---|
| 0–1 | length of the image |
| 2–3 | load address |
| 4–5 | entry address |
| 6 | the first pipe port |
| 7 | high byte of the boot page address |
| 8 | console: `00` = 2SIO, `01` = 88-SIO, `02` = SIO-2 |
| 9 | flags: `01` = the page pulls PHANTOM\*, `80` = there is no such image, and the length is 0 |

Image 0 is CONFIG, at `0100`. Image 1 is the boot loader, at `4C00`. Images 2–7 do not exist. In the image, the board
replaces the five bytes after the first text `FNS1`: header bytes 6, 7 and 8, the `01` flag, and the sectors per track
of drive 0. The last one is 0 when the board does not know the disk in drive 0. The loader needs it to start a minidisk.

**The boot page** is 256 bytes at `FF00`. It answers memory reads only. A write goes to the RAM at the same address.

| Address | What it does |
|---|---|
| page+0 | loads image 0, CONFIG, and jumps to it |
| page+3 | loads image 1, the boot loader, and jumps to it |

The guest sends a FujiBus packet in a SLIP frame, and gets the reply the same way. The reference file has the
format and three test vectors.

### Disk controller

With `fdc=on`, four more ports answer at `08`. The address is fixed. The registers are those of the 88-DCDD. See
[`mits-dcdd.md`](mits-dcdd.md) for each bit. If the pipe is also at `08`, the disk controller answers.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| `08` | select a drive, 0–7. Bit 7 = no drive | status, each bit is 0 when true |
| `09` | command: step, head, write | sector position: `C0` + sector × 2. Bit 0 is 0 for the one read that starts a sector |
| `0A` | the next byte of the sector to write | the next byte of the sector |
| `0B` | no effect | `00` |

Drives 0–7 are FujiNet's disk slots 1–8. The board asks FujiNet for the size of each disk, and takes these two kinds:

| Sectors per track | The drive is |
|---|---|
| 32 | an 88-DCDD, an 8-inch drive. The 8 MB image of the FDC+ is one too, with 2048 tracks |
| 16 | an 88-MDS, a minidisk. Its head is always loaded, and its motor stops 6.4 s after the last use |

### 2SIO

With `sio=on`, four more ports answer, from `14`. The first one must be a multiple of 4. To the guest they are an 88-2SIO with
two 6850s. See [`mits-2sio.md`](mits-2sio.md) for the 6850.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| base+0 | channel A, the modem: control | status |
| base+1 | a byte to the modem | the next byte from the modem. When there is none, the last byte again |
| base+2 | channel B, the printer: control | status |
| base+3 | a byte to the printer | `00`. A printer sends nothing |

Status:

| Bit | Meaning |
|---|---|
| 7 | the interrupt flag. It follows the enable bits, but no interrupt reaches the bus |
| 5 | overrun: bytes from the modem were lost. A data read clears it |
| 1 | there is room for a byte. A byte written while it is 0 is lost |
| 0 | a byte is waiting |
| other | always 0. Carrier and CTS are bits 2 and 3, and 0 means that they are on |

Control: bits 1–0 = `11` is a master reset. It clears the control register, and loses no data. Bit 7 and bits 6–5 enable
the interrupt flag. The word format and the clock divider have no effect.

If two blocks have the same address, the disk controller answers first, then the pipe, then the 2SIO.

## How it is simulated

- **`FujiLink`** (`src/boards/fujinet-link.*`) has the rules of the link: the frames, the checksum, one request at a time,
  and the timeouts. It has no bus and no socket in it.
- **`FujiDisk`** (`src/boards/fujinet-disk.*`) has the registers of the disk controller, the tracks in memory, and the
  choice of the next request. It has no bus, no socket and no link in it.
- **`FujiSerial`** (`src/boards/fujinet-serial.*`) has the registers of the 2SIO, its queues, and the packets for FujiNet. It
  has no bus, no socket and no link in it.
- **`FujiNetBoard`** (`src/boards/fujinet.*`) has the ports, the pipe's queue of 4096 entries in each direction, and the
  endpoint. It carries the requests of `FujiDisk` and the packets of `FujiSerial` to `FujiLink`.

A port access works on memory only. All host I/O is in `pump()`, so the board never makes the processor wait for the
network.

**The disk controller** keeps 24 tracks in memory. When the guest reads the sector position, the board asks FujiNet for
the whole track, one sector for each request. A sector starts only after its time has passed and its data has arrived.
Until then the guest sees no new sector. A slow FujiNet looks like a slow disk.

- A sector that the guest writes goes to FujiNet at its 137th byte. A sector that the guest writes only in part goes
  after the next sector read, step or select. A write that fails is tried 3 more times.
- A guest and the disk controller take turns on the link when both have a request.
- A guest command that can change a mount, such as the ones that CONFIG sends, waits until each written sector is
  with FujiNet. After its reply, the board forgets all tracks and asks for the size of each disk again.
- `SHOW fuji0` lists each drive that has a disk. `SET fuji0 DEBUG=disk` prints each request to FujiNet.
- The board sends what is not with FujiNet yet at the end of altairsim, and at POWER, `DISCONNECT`, a new `CONNECT`, `fdc=off`,
  `sio=off` and RESTORE. This is the written sectors and the bytes that wait in the 2SIO. It waits at most 10 s.

**The disk controller has two clocks.** What the guest can measure runs on emulated time: the sector time, the step
time and the motor of a minidisk. Mount checks, retries and the timeouts of the link run on host time.

**The 2SIO** sends what the guest writes to FujiNet in packets. Each channel holds 1024 bytes, and also the packet that is
being filled.

| Channel | A packet ends | FujiNet replies |
|---|---|---|
| A, modem | at 64 bytes, or after a pause of 5 ms | no |
| B, printer | at 256 bytes, after a line feed, or after a pause of 50 ms | yes, in 2 s or less |

- The pauses are emulated time. `fujinet-pc` takes each packet as one whole modem command, so the place where a packet ends
  is important.
- The printer goes before the modem, and both go after the guest's requests and the sectors.
- With no FujiNet, the bytes wait. When the channel is full, status bit 1 becomes 0, and a guest that prints waits too. The board
  sends the bytes when FujiNet connects.
- From the modem, the channel holds 1024 bytes for the guest. More are lost, and the overrun bit is set. FujiNet is not told
  to wait, because the disks use the same link.
- `SHOW fuji0` gives the number of bytes that wait in each channel. `SET fuji0 DEBUG=sio` prints the size of each packet, and
  the number of bytes that came from the modem.

**The boot page.** To load CONFIG and start it, add the board with the page on, then run the page:

```
BOARDS ADD fujinet fuji0 rom=on phantom=on
RUN FF00
```

- With `phantom=on`, the board pulls PHANTOM\* for each memory read that it answers, and for nothing else. The RAM at the
  same address must have `honors_phantom` set to `read` or `all`. With `phantom=off`, two boards answer the read, and the bus
  reports it.
- A PROM board at `FF00`, such as the DBL PROM of the `default` machine, must be removed, or set `page` to another
  address. The board changes the page to match `page` and `port`.
- With `jump=on`, the first three memory reads after RESET\* or POC\* give `C3 00 <page>`, at any address. The processor
  then starts in the boot page. The board watches the bus only during these three reads, because the bus is slower
  while a board does.

**LOAD does not need FujiNet.** The images are in the board. An image is longer than the queue, so the queue is filled
again each time that the guest reads a byte.

**`config` and `loader`** name the two images. The defaults are the built-in ones. To use a newer one, give the name of
a binary file. The board reads the file when the property is set. It refuses a HEX file, and a file that would not fit
below `FFFF`.

**TICK and the timeouts run on host time.** The board has its own crystal. Guest software uses TICK to decide that
a reply is late. FujiNet answers in real time. On a machine with no speed limit, a counter in emulated time would
end the wait before the reply could arrive. TICK is calculated when the guest reads it, and it puts no deadline in the
`Clock`.

**The unit `link`** connects to a running `fujinet-pc`:

```
CONNECT fuji0:link socket:127.0.0.1:1985
```

`fujinet-pc` listens on that port when its `fnconfig.ini` has a `[BOIP]` section with `enabled=1`, as in the released
file. A `port` line in that section selects another port. If nobody answers, or if the connection is lost, the board calls again. The first wait is 250 ms. Each wait is twice as long as the
last one, up to 4 s. `SHOW fuji0` shows if FujiNet is connected.

**Idle:** a STATUS read that finds no byte counts as the guest waiting (`emptyPolls()`). It does not count after a PUTC,
because a guest that sends reads STATUS before each byte. The status registers of the 2SIO follow the same rule. A status read
also does not count while the channel is full and FujiNet is connected. The guest is then in the middle of printing.

**Properties:**

| Property | Default | On the board |
|---|---|---|
| `port` | `A0` | PIPE PORT switches |
| `connect` | `null` | none. `CONNECT` sets it |
| `fdc` | off | FDC switch: the disk controller answers at `08` |
| `sio` | off | SIO switch: the 2SIO answers |
| `sioport` | `14` | 2SIO PORT switches |
| `rom` | off | ROM switch: the boot page answers |
| `page` | `FF00` | BOOT PAGE switches |
| `phantom` | off | PHA switch |
| `jump` | off | POJ switch: power-on jump |
| `console` | `2sio` | C1 and C0 switches. Only CONFIG and the loader use it |
| `config`, `loader` | the built-in images | none. The images are in the flash memory |

**Interrupts:** none. Rev0 does not use `INT*`.

### Reset

- `Reset::PowerOn` (POC\*, cold): empties the pipe and sets TICK to 0. The disk controller forgets its tracks and mounts,
  and each head is at track 0. The 2SIO is cleared.
- `Reset::Bus` (RESET\*, warm): empties the pipe and deselects the drive. TICK, the tracks in memory, the mounts and the
  2SIO do not change.

Both stop a LOAD, turn the boot page on again after a ROMOFF, and arm the power-on jump if `jump` is on. Both keep the
connection to FujiNet.

### Snapshot

The queues, the last byte and TICK are saved. A request that FujiNet already has is not saved, and neither is a frame
that the guest has only partly sent. After RESTORE, the guest gets no reply to it and must ask again.

ROMOFF, the count of the power-on jump and the place in a LOAD are saved. The images are not. A LOAD continues with the
image of the board that is restored.

The disk registers, the position of each head, the track under the head and each sector that FujiNet does not have yet are
saved. After RESTORE, the board sends those sectors, reads the other tracks again, and checks each mount. If the
connection is still being made, the sectors wait for it. If there is no FujiNet, they are lost, and the board says so.

The two control registers of the 2SIO and the bytes that wait in both directions are saved. A printer packet that FujiNet
already has is not sent again.

A block that is off in the board that is restored takes nothing from the snapshot.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| FLUSH empties GETC at once, but keeps its place among the bytes to FujiNet | A request sent before the FLUSH is lost, or its reply arrives as the reply to the next one |
| After a timeout, the link waits up to 2 s more and drops one late reply | A late reply is taken for the reply to the next request, because only the device number identifies it |
| With no connection, requests are dropped | The queue fills, and a guest that waits for room waits forever |
| LOAD keeps its place too | A request sent before the LOAD is lost |
| ROMOFF lasts until RESET\*, and moving the switches does not end it | The page covers RAM that a guest already uses |
| The power-on jump ignores the address, and works with the boot page off | A processor that does not start at `0000` does not reach the page |
| GETC gives the last byte again when it is empty | None known |
| A written sector goes to FujiNet at its 137th byte. Status bit 0 stays low until the next sector read, step or select | The last sector that a guest writes is lost when the drive becomes idle |
| A sector written in part goes to FujiNet at the next sector read, step or select | A sector is sent before the guest has written all of it |
| A drive that is selected becomes ready when its disk becomes known | The loader selects drive 0 and waits. It never sees a disk that was mounted late |
| RESET\* deselects the drive, and keeps the tracks and the mounts | A guest after RESET finds a drive that it did not select |
| **A write that FujiNet refuses is lost, and the guest is not told.** So is a write to a read-only image, because the firmware does not use the write-protect bit | The guest sees an error that the real board never gives |
| **A sector written in part is lost if no sector read, step or select comes in time.** The time is 1.3 s with the head unloaded. On a minidisk, it is the 6.4 s of the motor | The disk has data that the real board would not have sent |
| A minidisk keeps its tracks while the guest is in the middle of a sector, also after 1.6 s | The bytes that come after the pause are lost |
| **A mount check that gets no answer in 2 s removes the disk.** Written sectors that wait are lost, and the drive is not ready until the guest selects it again ([reported to the project](https://github.com/FujiNetWIFI/fujinet-firmware/issues/3005)) | The guest keeps a disk that the real board would have removed |
| A master reset of the 2SIO loses no byte, and RESET\* does not change the 2SIO | A guest that starts its console code again loses a line that it has printed |
| **A printer packet that FujiNet refuses, or does not answer in 2 s, is lost, and the guest is not told** | The guest sees an error that the real board never gives |
| Bytes from the modem are lost when 1024 wait | A program with no flow control works here and fails on the real board |

## Limitations and deliberate departures

- **Modem commands that a person types do not work with `fujinet-pc`.** Each key becomes one packet, and `fujinet-pc` takes
  each packet as a whole command. It also prints no `OK`. This is
  [reported to the project](https://github.com/FujiNetWIFI/fujinet-firmware/issues/1906). A program that sends a whole line at a time works.
  `fujinet-pc` prints `CONNECT 115200` about 1 s after it dials, and `NO CARRIER` when the other end ends the call.
- **A guest cannot end a call with `fujinet-pc`.** `+++` and `ATH` go to the other end as data. The other end must end the call.
  After that, the guest can dial again.
- **A `fujinet-pc` from before 2027 can lose a printer packet of 256 bytes.** It answers ACK and prints nothing. The guest makes
  such a packet when it prints 256 bytes with no line feed and no pause of 50 ms. The project
  [corrected this](https://github.com/FujiNetWIFI/fujinet-firmware/issues/2976). `./fujinet -V` prints the date of a version.
- **A text of more than 1024 bytes that arrives at once is lost in part**, also when the guest reads without a pause. A server that
  sent 8000 bytes at 10 KB in a second lost none. This is
  [reported to the project](https://github.com/FujiNetWIFI/fujinet-firmware/issues/2977).
- **Packets of the 2SIO are not joined.** On the real board, a packet can grow while the link is busy. Here a pause always ends
  it.
- **Bytes that the 2SIO loses give a message to the operator**, with the number of bytes and the cause. The board prints at
  most one message in a second for each cause. No message appears for bytes that are lost while altairsim ends.
- **A written sector that is lost gives a message to the operator**, with the drive, the track, the sector and the cause.
  The real board has nobody to tell. No message appears for a sector that is lost while altairsim ends. One cause is
  [a refused write](https://github.com/FujiNetWIFI/fujinet-firmware/issues/2974), which is reported to the project.
- **CP/M with its write verify off can lose the last directory sector, as on the real board.** The BIOS of the 8-inch
  CP/M disk writes only 134 bytes to a sector of tracks 0 to 5. The directory is on track 2. If the drive is idle after
  that write, the sector is lost. The verify is on by default. It reads the sector position after each write, and the sector is
  then sent. The firmware change for [the report of this fault](https://github.com/FujiNetWIFI/fujinet-firmware/issues/2975) helps
  only a sector with all 137 bytes written.
- **A long session works here and can fail on the real board.** The firmware measures time with a 32-bit counter of
  microseconds, and two of its comparisons fail when too much time passes. altairsim counts time in 64 bits and has neither
  fault. Both are reported to the project:
  - From 36 to 72 minutes after power-on, the real board does not read a track that is not in its memory
    ([report](https://github.com/FujiNetWIFI/fujinet-firmware/issues/3003)). The fault returns every 72 minutes.
  - An 8-inch drive that stays selected, and that the guest does not use for 36 to 71 minutes, gives no more sectors
    ([report](https://github.com/FujiNetWIFI/fujinet-firmware/issues/3004)). A new select corrects it.
- **The motor of a minidisk does not stop while the board waits for FujiNet.** The real board counts that time too. With
  no speed limit, the motor would stop here before a slow sector arrives.
- **The board forgets the tracks of an idle drive only after the time has passed on both clocks.** With host time alone, a
  machine that you stop and look at would lose the track under its head.
- **A disk with another number of sectors per track is seen at once**, when a mount check finds it. In the firmware, a change
  from 32 to 16 sectors stops the link side for good ([reported to the project](https://github.com/FujiNetWIFI/fujinet-firmware/issues/2973)). The board here drops the
  old tracks instead.
- **Another disk with the same number of sectors per track can stay unseen, as on the real board.** This happens when you change
  the disk at FujiNet, such as from its web page, and not with CONFIG. The board drops old tracks only when the drive is idle
  while it is selected. If the guest selects another drive first, the old tracks stay. The guest then reads the old directory and
  writes to the new disk, and files on the new disk are lost. The board cannot tell the operator, because FujiNet does not report
  the change. This is [reported to the project](https://github.com/FujiNetWIFI/fujinet-firmware/issues/2972).
- **A mount command that takes more than 30 s has the same result**, as in the firmware. Its reply comes after the timeout, and the
  old tracks stay. The same report has it.
- **With `fdc=off`, the board does not ask FujiNet for disks.** The real board asks, so LOAD can give the sectors per track
  there. Here LOAD then gives 0.
- **Status bit 5 always reads 1.** On the real board it is 0 while the processor has interrupts on. The simulated bus has
  no PINTE line.
- **Set `clock_hz` to 2 MHz when the disks are not on the same computer as altairsim.** The real board does not stop the
  processor while it waits for FujiNet, and neither does this one. The CP/M BIOS stops its wait for a
  sector after 65,536 passes of a loop: 1.4 s at 2 MHz, but a few milliseconds with no speed limit. A FujiNet that needs
  5 ms for each sector is then too slow, and CP/M prints `Bad Sector`. The FDC+ (`fdcplus`) has the same rule.
- **The page stays on after the loader starts a disk with `phantom=on`.** This is a fault in the shipped loader,
  [reported to the project](https://github.com/FujiNetWIFI/fujinet-dbc-clients/issues/10). `OUT A1 10` in the monitor gives the RAM
  back. A 56K CP/M does not use that RAM.
- **`08` is also the address of the 88-DCDD (`dcdd`), the 88-MDS (`mds`) and the FDC+ (`fdcplus`).** A machine can have one
  of them, or `fdc=on`.
- **A reply that arrives during a LOAD comes after the image.** On the real board it can arrive in the middle of the image.
  No known software sends a request and then reads an image.
- **Start `fujinet-pc` before you run CONFIG.** A request that CONFIG sends before FujiNet is connected is
  dropped, as on the real board. CONFIG then waits 15 s for the reply, and the screen stays empty during these waits.
- **`DUMP` and `EXAMINE` use up the reads of the power-on jump**, because they read the bus, as a front panel does. RESET arms
  the jump again. While it waits, a look at memory without a bus cycle gives the next byte of the jump at every
  address. `DISASM` then shows `C3` everywhere.
- **With `sio=off`, modem data from FujiNet is dropped.**
- **The real board pulls PRDY for a short time on each access.** The board here adds no wait states. No measurement
  of that time exists.
- **GETC reads `00` before the first byte.** The sources do not give a value.
- **`A0`–`A7` is also the default of the 88-HDSK (`hdsk`).** Move one of the boards if a machine has both.
- **The board calls again only for `socket:HOST:PORT` and `telnet:HOST:PORT`.** With a tap, such as `|cap.log`, it does
  not call again. A new call would start the log file again.
- **A host name is looked up on each call**, and the machine stops during the lookup. An address such as `127.0.0.1`
  needs no lookup.
- **A `serial:` endpoint has not been tested.** The board does not set its baud rate.

## Verification

`tests/test_fujinet_link.cpp` tests the frames and the rules of the link against the test vectors in the reference
file. `tests/test_fujinet_disk.cpp` tests the disk registers, the tracks in memory and the snapshot with no bus and no
link. `tests/test_fujinet_serial.cpp` tests the registers and the packets of the 2SIO in the same way. `tests/test_fujinet.cpp` tests the ports with bus cycles: each STATUS bit, the full queue, FLUSH and its order,
TICK, RESET and POWER, the snapshot, and the calls after a lost connection. One test uses a real socket. The boot page
is checked at several addresses and ports against its own 8080 code, and each LOAD against the stored image. In one
test, an 8080 runs the page, and the test compares the RAM with the image, byte for byte. For the disk controller it
tests each request byte for byte, reads and writes sectors through the ports, and ends the machine in each way with a
sector not sent. For the 2SIO it tests each packet byte for byte, the messages about lost bytes, and a printer with
no FujiNet. It also ends the machine in each way with bytes not sent. An 8080 also runs page+3 and the loader, and boots an 8-inch disk and a minidisk that the test makes.

**A real `fujinet-pc`** (RS232 build for macOS, version `v1.6-660a91b92`) was tested by hand on 2026-12-30. An 8080 program
under CP/M sent command `C4h` to device `70h` and printed the version from the reply. The text was the same as the
output of `fujinet -V`. The test ran with no speed limit and at 2 MHz, with the same results:

| `fujinet-pc` | Result |
|---|---|
| Not running | The program stopped its wait after the 2.8 s that it counts with TICK |
| Running | The version |
| Stopped with SIGSTOP, still connected | The program stopped its wait after 2.8 s. After SIGCONT, the next request got the version |
| Ended, then started again | The board connected again, and the next request got the version |

CONFIG was tested by hand with the same `fujinet-pc` on the same day, on the `default` machine with `phantom=on`:

| Test | Result |
|---|---|
| `RUN FF00`, DBL PROM removed | CONFIG showed the eight hosts of `fnconfig.ini`, 0.45 s after `RUN` |
| `/TEST.DSK` put in drive slot 3 from CONFIG | The web page of `fujinet-pc` showed it. CONFIG showed it again after both programs were started again |
| `page=FE00` beside the DBL PROM | CONFIG ran and named page `FE00h`. After ROMOFF, the RAM at `FE00` had its own bytes. The DBL PROM did not change |
| `jump=on`, RESET, run from `0000` | CONFIG ran, with no speed limit and at 2 MHz |
| `console` set to `2sio`, `88sio` and `sio2` | CONFIG used each console. The serial boards were `2sio`, `sio` and `gsio` |
| `fujinet-pc` not running | The screen stayed empty for 45 s. CONFIG then showed all slots as `Empty` |
| `fujinet-pc` stopped while CONFIG ran, then started again | A key got its screen after 15 s or 30 s. After the start, CONFIG worked again without a RESET |

The disk controller was tested by hand with the same `fujinet-pc` on the same day, on the `default` machine with
`phantom=on`, `fdc=on`, and `dsk0` and `prom0` removed. The disks were an 8-inch CP/M disk, a minidisk and the 8 MB disk.
All three gave the same result in each test, unless the table says which disk was used:

| Test | Result |
|---|---|
| Boot from CONFIG, then `DIR`, with no speed limit and at 2 MHz | CP/M started from slot 1 |
| RESET, then page+3 | CP/M started. After a new start of `fujinet-pc`, the loader waits, because no slot is mounted. CONFIG's Boot mounts them |
| `SAVE`, `PIP`, `ERA`, `REN`, then altairsim ended | The image was the same, byte for byte, as the image that `dcdd` or `mds` made with the same commands |
| Boot again and read the files. The same image on `dcdd` or `mds` | Both read the right data |
| altairsim ended while `fujinet-pc` was stopped with SIGSTOP for 1 s | altairsim waited, and the last sectors reached the image |
| A second 8-inch disk in slot 2 | `DIR B:` and a `PIP` to `B:` worked |
| Another disk put in slot 2 with CONFIG | `DIR B:` showed the new disk |
| `DIR B:`, then `DIR A:`, then another disk put in slot 2 from the web page, 8-inch | `DIR B:` showed the old disk, also after `Ctrl-C`. `SAVE 40 B:X.COM` wrote over 80 sectors of a file on the new disk, with no error. See Limitations |
| The same, with a second `DIR B:` just before the change | After 8 s, `DIR B:` showed the new disk, and `SAVE` changed no other file |
| The 8 MB disk in slot 1 and an 8-inch disk in slot 3 | `DIR C:` showed the 8-inch disk |
| `fujinet-pc` stopped with SIGSTOP for 0.7 s during a `TYPE`, 8-inch | The text was complete |
| Stopped for 9 s, 8-inch | `Bdos Err On A: Bad Sector`. After SIGCONT, `Ctrl-C` and a new `TYPE` gave the complete text |
| Ended during a `TYPE`, then started again, 8-inch | The board connected again, with no disks. RESET and CONFIG's Boot started CP/M again |
| Slot 1 mounted read-only, then `SAVE`, 8-inch | CP/M printed no error. `fujinet-pc` refused each write, the file was not there, and altairsim printed the lost sectors |
| The page at `FF00` after a boot | Still there. The shipped loader writes ROMOFF to `A3`. With `A1` in its place, the RAM came back |

A delay was then added to each reply of `fujinet-pc`. With no speed limit, CP/M started with 1 ms for each sector, and gave
`Bad Sector` with 5 ms. At 2 MHz, it started with 5, 20 and 40 ms, the longest delay in the test. See Limitations.

The 2SIO was tested by hand with the same `fujinet-pc` on the same day, on the `default` machine with `sio=on`. `PRNTEST` and
`MDMTEST` are the test programs of the FujiNet project. The other programs were written for these tests. Each test ran
with no speed limit and at 2 MHz, with the same results unless the table says so:

| Test | Result |
|---|---|
| `PRNTEST` | The web page of `fujinet-pc` gave the line |
| A text of 6400 bytes to the printer | The page had the same text, byte for byte |
| A last line with no line feed, then altairsim ended at once | The page had the line |
| `MDMTEST` with a TCP echo server | `MDMTEST PASS`. The server had the 64 bytes, and then `+++ATH`. See Limitations |
| `MDMTEST` with a port that nobody answers | `MDMTEST FAIL 3`: no echo came |
| 8000 bytes from the server at 10 KB in a second | All of them. The server ended the call, and a second call worked |
| 800 bytes from the server, read after 3 s | All of them |
| 5000 bytes, read after 3 s | The first 1024, then the overrun bit. The message to the operator gave the number of the other bytes |
| 20,000 bytes at once, read without a pause | 1040 bytes at 2 MHz, 1173 with no speed limit. The message gave the number of the other bytes |
| CP/M from slot 1. One program reads a file, sends it to the echo server, compares it, prints it and writes it to a second file | The page, the server and the second file all had the same 12,800 bytes. `DIR` and a `PIP` copy worked after it |
| `fujinet-pc` stopped with SIGSTOP for 1 s while the guest printed 19,200 bytes | The guest waited. The page had the whole text |
| Stopped for 5 s | One message said that a line was lost, because its answer came too late. The page had the whole text |
| Ended, then started again. With no speed limit, it ended before the print started | The guest waited. The new page had all that the guest printed after `fujinet-pc` ended |

These tests were run by hand on 2027-01-01 with a newer `fujinet-pc`, version `v1.6-faaacb747`. Each test ran with no speed
limit and at 2 MHz, with the same results. The two tests with the write verify off ran at 2 MHz only:

| Test | Result |
|---|---|
| 2048 bytes of all values to the printer, with three packets of 256 bytes | The page had the same bytes |
| 2048 bytes with no line feed, in eight packets of 256 bytes | The page had the same bytes |
| Boot from CONFIG, `DIR`, `ERA`, `SAVE`, `PIP`, `REN`, 8-inch | The image was the same, byte for byte, as the image that `dcdd` made with the same commands |
| BIOS write verify turned off. A program writes to a new file and waits for a key, 8-inch | The last sector, on track 13, reached the image. With the older rule, this sector was lost |
| BIOS write verify turned off, then `SAVE`, 8-inch | The last sector of directory track 2 was lost when the drive became idle, and altairsim said so. See Limitations |

## References

- `reference/FujiNet S-100.md`
- <https://github.com/FujiNetWIFI/fujinet-firmware>
