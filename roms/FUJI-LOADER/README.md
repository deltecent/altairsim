# FujiNet S-100 boot loader (`builtin:fuji-loader`)

The program that boots drive 0 of the [FujiNet S-100 board](../../docs/boards/fujinet-s100.md). The board keeps it as
image 1 and sends it to the guest.

- **Load address:** `4C00h`. Entry at `4C00h`.
- **Image:** 514 bytes, CRC32 `26F678C2`.
- **Disk:** an 88-DCDD, or the disk controller of the FujiNet board, at `08h`.

It loads the first program of the disk as the MITS disk boot loader does, and jumps to `0000h`.

The text `FNS1` marks the place of five bytes that the board changes when it sends the image: the pipe address, the
boot page, the console, the flags and the sectors on a track of drive 0.

The `fujinet` board loads this image by itself. Do not mount it on a `memory` board.

**Known fault:** with PHANTOM\* on, the loader tries to turn the boot page off, but it writes to the wrong port. See
[`fujinet-dbc-clients` issue 10](https://github.com/FujiNetWIFI/fujinet-dbc-clients/issues/10).

## Source

`FUJI-LOADER.BIN` is `pico/roms/loader-s100.bin` from
[`fujinet-firmware`](https://github.com/FujiNetWIFI/fujinet-firmware) at commit `312685c9`, byte for byte. Its git blob is
`fde7e9e29506cde1ab647961f19dc939f8de0fb8`. The FujiNet project built it from `s100/client/loader.asm` in
[`fujinet-dbc-clients`](https://github.com/FujiNetWIFI/fujinet-dbc-clients) at commit `93f4a901`.

The license is GPL-3.0. See [`LICENSE-FUJINET`](../../LICENSE-FUJINET).
