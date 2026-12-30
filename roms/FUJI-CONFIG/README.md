# FujiNet CONFIG for the S-100 board (`builtin:fuji-config`)

CONFIG is FujiNet's setup program. It sets the network, the hosts and the disk slots. The
[FujiNet S-100 board](../../docs/boards/fujinet-s100.md) keeps it as image 0 and sends it to the guest.

- **Load address:** `0100h`. Entry at `0100h`.
- **Image:** 19,660 bytes, CRC32 `096D0F6A`.
- **Console:** an 88-2SIO at `10h`, an 88-SIO at `00h` or an IMSAI SIO-2 at `02h`. The board tells CONFIG which one.

The text `FNS1` marks the place of five bytes that the board changes when it sends the image: the pipe address, the
boot page, the console, the flags and the sectors on a track of drive 0.

The `fujinet` board loads this image by itself. Do not mount it on a `memory` board.

## Source

`FUJI-CONFIG.BIN` is `pico/roms/config-s100.bin` from
[`fujinet-firmware`](https://github.com/FujiNetWIFI/fujinet-firmware) at commit `312685c9`, byte for byte. Its git blob is
`6f49dc1a177ecd62da3e6ef0f16f8791942db97b`.

The FujiNet project built it from `src/s100/` in [`fujinet-config`](https://github.com/FujiNetWIFI/fujinet-config), with
[`fujinet-lib`](https://github.com/FujiNetWIFI/fujinet-lib). Firmware
[pull request 2530](https://github.com/FujiNetWIFI/fujinet-firmware/pull/2530) names the versions: `fujinet-config` pull
requests 261 and 398 (commit `d8590cce`), and `fujinet-lib` pull request 116 with the same change of the pipe ports.
The image was not built again here.

The license is GPL-3.0. See [`LICENSE-FUJINET`](../../LICENSE-FUJINET).
