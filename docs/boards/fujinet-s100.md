# FujiNet S-100 board, Rev0 (`fujinet`)

**Status:** partial. The **FujiBus pipe** is done. The boot page, the power-on jump, the disk controller and the
2SIO are not emulated yet. See Limitations.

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

## Register reference

The pipe has four I/O ports. The first one is at `A0` and must be a multiple of 4.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| base+0 | PUTC: a byte to FujiNet | GETC: the next byte of the reply. When there is none, the last byte again |
| base+1 | CONTROL: `08` = FLUSH. Other values have no effect | STATUS, below |
| base+2 | no effect | TICK: a 1 kHz counter, 8 bits |
| base+3 | no effect | `FF` |

STATUS:

| Bit | Meaning |
|---|---|
| 7 | a byte is waiting at GETC |
| 6–1 | always `010110`, so that `STATUS AND 7E` is `2C`. Software finds the board with it |
| 0 | transmit full: fewer than 2 free entries. A write is still taken while there is room |

The guest sends a FujiBus packet in a SLIP frame, and gets the reply the same way. The reference file has the
format and three test vectors.

## How it is simulated

- **`FujiLink`** (`src/boards/fujinet-link.*`) has the rules of the link: the frames, the checksum, one request at a time,
  and the timeouts. It has no bus and no socket in it.
- **`FujiNetBoard`** (`src/boards/fujinet.*`) has the four ports, a queue of 4096 entries in each direction, and the
  endpoint.

The board decodes I/O reads and writes at its four ports. A port access works on the queues only. All host I/O is in
`pump()`, so the board never makes the processor wait for the network.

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

**Properties:** `port` (the PIPE PORT switches) and `connect` (`CONNECT` sets it).

**Interrupts:** none. Rev0 does not use `INT*`.

### Reset

- `Reset::PowerOn` (POC\*, cold): empties the pipe and sets TICK to 0.
- `Reset::Bus` (RESET\*, warm): empties the pipe. TICK continues.

Both keep the connection to FujiNet.

### Snapshot

The queues, the last byte and TICK are saved. A request that FujiNet already has is not saved, and neither is a frame
that the guest has only partly sent. After RESTORE, the guest gets no reply to it and must ask again.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| FLUSH empties GETC at once, but keeps its place among the bytes to FujiNet | A request sent before the FLUSH is lost, or its reply arrives as the reply to the next one |
| After a timeout, the link waits up to 2 s more and drops one late reply | A late reply is taken for the reply to the next request, because only the device number identifies it |
| With no connection, requests are dropped | The queue fills, and a guest that waits for room waits forever |
| GETC gives the last byte again when it is empty | None known |

## Limitations and deliberate departures

- **Only the pipe is emulated.** The boot page, PHANTOM\*, the power-on jump, the disk controller at `08` and the 2SIO at
  `14` are missing. CONTROL commands `10` (ROMOFF) and `20`–`27` (LOAD) have no effect.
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
RESET and POWER, the snapshot, and the calls after a lost connection. One test uses a real socket.

**A real `fujinet-pc`** (RS232 build for macOS, version `v1.6-660a91b92`) was tested by hand on 2026-12-30. An 8080 program
under CP/M sent command `C4h` to device `70h` and printed the version from the reply. The text was the same as the
output of `fujinet -V`. The test ran with no speed limit and at 2 MHz, with the same results:

| `fujinet-pc` | Result |
|---|---|
| Not running | The program stopped its wait after the 2.8 s that it counts with TICK |
| Running | The version |
| Stopped with SIGSTOP, still connected | The program stopped its wait after 2.8 s. After SIGCONT, the next request got the version |
| Ended, then started again | The board connected again, and the next request got the version |

## References

- `reference/FujiNet S-100.md`
- <https://github.com/FujiNetWIFI/fujinet-firmware>
