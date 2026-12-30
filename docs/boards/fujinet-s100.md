# FujiNet S-100 board, Rev0 (`fujinet`)

**Status:** partial. The **FujiBus pipe** and the **boot page**, with its PHANTOM\* and power-on jump switches, are done.
The disk controller and the 2SIO are not emulated yet. See Limitations.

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
of drive 0. The last one is always 0 here, which means not known.

**The boot page** is 256 bytes at `FF00`. It answers memory reads only. A write goes to the RAM at the same address.

| Address | What it does |
|---|---|
| page+0 | loads image 0, CONFIG, and jumps to it |
| page+3 | loads image 1, the boot loader, and jumps to it |

The guest sends a FujiBus packet in a SLIP frame, and gets the reply the same way. The reference file has the
format and three test vectors.

## How it is simulated

- **`FujiLink`** (`src/boards/fujinet-link.*`) has the rules of the link: the frames, the checksum, one request at a time,
  and the timeouts. It has no bus and no socket in it.
- **`FujiNetBoard`** (`src/boards/fujinet.*`) has the four ports, a queue of 4096 entries in each direction, and the
  endpoint.

The board decodes I/O reads and writes at its four ports. A port access works on the queues only. All host I/O is in
`pump()`, so the board never makes the processor wait for the network.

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
CONNECT fuji0:link socket:127.0.0.1:1995
```

`fujinet-pc` listens on that port when its `fnconfig.ini` has a `[BOIP]` section with `enabled=1`. If nobody answers, or
if the connection is lost, the board calls again. The first wait is 250 ms. Each wait is twice as long as the
last one, up to 4 s. `SHOW fuji0` shows if FujiNet is connected.

**Idle:** a STATUS read that finds no byte counts as the guest waiting (`emptyPolls()`). It does not count after a PUTC,
because a guest that sends reads STATUS before each byte.

**Properties:**

| Property | Default | On the board |
|---|---|---|
| `port` | `A0` | PIPE PORT switches |
| `connect` | `null` | none. `CONNECT` sets it |
| `rom` | off | ROM switch: the boot page answers |
| `page` | `FF00` | BOOT PAGE switches |
| `phantom` | off | PHA switch |
| `jump` | off | POJ switch: power-on jump |
| `console` | `2sio` | C1 and C0 switches. Only CONFIG and the loader use it |
| `config`, `loader` | the built-in images | none. The images are in the flash memory |

**Interrupts:** none. Rev0 does not use `INT*`.

### Reset

- `Reset::PowerOn` (POC\*, cold): empties the pipe and sets TICK to 0.
- `Reset::Bus` (RESET\*, warm): empties the pipe. TICK continues.

Both stop a LOAD, turn the boot page on again after a ROMOFF, and arm the power-on jump if `jump` is on. Both keep the
connection to FujiNet.

### Snapshot

The queues, the last byte and TICK are saved. A request that FujiNet already has is not saved, and neither is a frame
that the guest has only partly sent. After RESTORE, the guest gets no reply to it and must ask again.

ROMOFF, the count of the power-on jump and the place in a LOAD are saved. The images are not. A LOAD continues with the
image of the board that is restored.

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

## Limitations and deliberate departures

- **The disk controller at `08` and the 2SIO at `14` are missing.** The boot loader starts, but it finds no disk.
- **A reply that arrives during a LOAD comes after the image.** On the real board it can arrive in the middle of the image.
  No known software sends a request and then reads an image.
- **Start `fujinet-pc` before you run CONFIG.** A request that CONFIG sends before FujiNet is connected is
  dropped, as on the real board. CONFIG then waits 15 s for the reply, and the screen stays empty during these waits.
- **`DUMP` and `EXAMINE` use up the reads of the power-on jump**, because they read the bus, as a front panel does. RESET arms
  the jump again. While it waits, a look at memory without a bus cycle gives the next byte of the jump at every
  address. `DISASM` then shows `C3` everywhere.
- **Modem data from FujiNet is dropped**, because there is no 2SIO to give it to.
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

`tests/test_fujinet_link.cpp` tests the frames and the rules of the link against the test vectors in the reference file.
`tests/test_fujinet.cpp` tests the ports with bus cycles: each STATUS bit, the full queue, FLUSH and its order, TICK,
RESET and POWER, the snapshot, and the calls after a lost connection. One test uses a real socket. The boot page is
checked at several addresses and ports against its own 8080 code, and each LOAD against the stored image. In one test,
an 8080 runs the page, and the test compares the RAM with the image, byte for byte.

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

The disk image was not started, because the disk controller is missing.

## References

- `reference/FujiNet S-100.md`
- <https://github.com/FujiNetWIFI/fujinet-firmware>
