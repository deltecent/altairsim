# FujiNet S-100 boot page (`builtin:fuji-bootpage`)

The 256 bytes that the [FujiNet S-100 board](../../docs/boards/fujinet-s100.md) puts at its boot page address. The
code is 8080 code.

- **Load address:** `FF00h`, with the FujiNet pipe at `A0h`. The board changes the page to match its switches.
- **Entry:** `FF00h` loads image 0, [CONFIG](../FUJI-CONFIG/README.md). `FF03h` loads image 1, the
  [boot loader](../FUJI-LOADER/README.md).
- **Image:** 256 bytes, CRC32 `B5481F0D`.
- **RAM:** none. The code uses no stack and no variables.

`bootpage-s100.sites` lists the bytes that the board changes. For a `page` line, add the difference between the page
switches and `FFh`. For a `pipe` line, add the difference between the pipe switches and `A0h`.

The `fujinet` board loads this image by itself. Do not mount it on a `memory` board, because the code needs the
ports of the FujiNet board.

## Source

`FUJI-BOOTPAGE.BIN` is `pico/roms/bootpage-s100.bin` from
[`fujinet-firmware`](https://github.com/FujiNetWIFI/fujinet-firmware) at commit `312685c9`, byte for byte. Its git blob is
`ac716871c99cad5b5acc784a1680376a4297c11a`. The FujiNet project built it from `s100/client/bootpage.asm` in
[`fujinet-dbc-clients`](https://github.com/FujiNetWIFI/fujinet-dbc-clients) at commit `93f4a901`.

The license is GPL-3.0. See [`LICENSE-FUJINET`](../../LICENSE-FUJINET).
