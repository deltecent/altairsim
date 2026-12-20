# PolyMorphic monitor 4.0 (`builtin:polymon40`)

The monitor ROM of the PolyMorphic Systems POLY 88. It is 1K of 8080 code for the first ROM
socket of the [processor board](../../docs/boards/polymorphic-cpu.md). Its console is the
[Video Terminal Interface](../../docs/boards/polymorphic-vti.md).

- **Load address:** `0000h`. Entry at `0000h`, the address after a reset.
- **Image:** `0000`–`03FF`, 1024 bytes, CRC32 `0BAA1A4C`.
- **RAM:** `0C00`–`0FFF`, on the processor board. The stack starts at `1000h`.
- **Interrupts:** the keyboard on VI2, the line clock on VI1 and the 8251 on VI3.

## What it does

- It clears the screen and waits for a key. It prints no prompt.
- `B` loads a tape in the byte standard, and `P` loads a tape in the Polyphase format. Type the
  name of the file, then press Return. `C` continues the search for the same file.
- `Ctrl-Z` stops the program and shows the front panel: the registers, the flags and the memory
  at the pointer.

These are the commands of the front panel:

| Key | What it does |
|---|---|
| `L`, a hex address, Return | Sets the memory pointer. |
| Two hex digits, Space | Stores the byte and moves the pointer to the next one. |
| Backspace | Moves the pointer back by one byte. |
| Return, Line Feed | Moves the pointer forward or back by 8 bytes. |
| `J`, a hex number, Return | Stores two bytes, the low byte first. |
| `I` | Sets the pointer to the address that is in memory at the pointer. |
| `S` and `P`, `H`, `D`, `B` or `A` | Sets the pointer to a saved register. |
| `X` | Runs one instruction. |
| `G` | Runs the program. |
| `T` | Goes back to the tape loader. |

If the byte at `0400` is not `FF`, the monitor calls `0400` after a reset. That address is the
second ROM socket.

## Source

The three files are copies of `POLY88.ASM`, `POLY88.HEX` and `POLY88.PRN` from the *Original
ROMs* folder for the POLY 88 on deramp.com. Only the file names are different. The listing gives
the date November 22, 1976 and the authors D. L. Faiman, D. W. Sallume and R. L. Deran.

Martin Eberhard typed the source from the printed listing in 2013. A note at the end of the
source says that the result was compared with a real POLY 88 ROM, and that it agreed. See
[`docs/roms.md`](../../docs/roms.md).
