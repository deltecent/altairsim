# The Host Bridge utilities for PolyMorphic Exec

`R.GO`, `W.GO` and `HDIR.GO` copy files between the host and an Exec disk on a PolyMorphic
System 88. `SIMCLK.GO` sets the processor's clock rate from Exec.

```
HDIR [pattern]                    what is on the host: size, date, name
R <hostfile> [execfile | <d>]     host -> Exec     R notes.txt     R notes.txt <2>
R <pattern> [<d>]                                  R *.TX          R SRC/*.AS <2>
W <execfile> [hostfile] [B|T]     Exec -> host     W notes.TX      W <2>FOO.GO foo.bin
SIMCLK [hz]                       set or show the clock rate: SIMCLK 0   SIMCLK 1843200
```

They talk to the `hostbridge` board at port `B0`. The built-in `poly8813` and `poly8813dd`
machines have it, as `hb0`. Its folder is the folder that you started `altairsim` in. The
board is described in `docs/boards/hostbridge.md`. These programs are not in the release
package.

## What is in here

| | |
|---|---|
| `R.ASM` `W.ASM` `HDIR.ASM` `SIMCLK.ASM` | the sources. 8080, DRI `ASM` syntax, `ORG 3200H`. |
| `R.HEX` `W.HEX` `HDIR.HEX` `SIMCLK.HEX` | what `ASM` made from them |
| `R.PRN` `W.PRN` `HDIR.PRN` `SIMCLK.PRN` | the assembler listings |

`tests/media/polymorphic/HOSTBRIDGE.PM` is a single-density Exec disk with the four `.GO` files
on it, and nothing else. Put it in drive 2, next to an Exec system disk in drive 1.

## Rules

- **Type the drive before the program name** when the program is on drive 2: `<2>R notes.txt`.
- **A file goes to drive 1 unless its name has a drive.** `R notes.txt <2>` puts `notes.TX` on
  drive 2. `<2>` alone keeps the name that R makes from the host name.
- **R makes the Exec name from the host name.** The name keeps its case, and is cut to 31
  characters. The extension is the text after the last `.`, in upper case, cut to 2 characters.
  `SRC/notes.txt` becomes `notes.TX`.
- **The extension selects the kind of file.** `TX` `ED` `HF` `AS` `BS` are text. `GO` (load
  address `3200`), `OV` (`2000`) and `PS` (`3000`) are programs. Any other extension is binary,
  with address 0.
- **Text changes on the way.** R turns each LF or CR LF into CR, stops at a `Ctrl-Z`, and ends
  the file with a NUL. W stops at the first NUL and turns each CR into CR LF. `B` and `T` after
  the W command select the mode instead of the extension.
- **R replaces a file only if the new one is not bigger.** A file on the disk keeps its place and
  its addresses. For a bigger one, `DELETE` the file first, then use R again.
- **R holds the whole file in memory.** The limit is 47K.
- **Use only two clock rates on `poly8813`: `SIMCLK 0` (flat out) and `SIMCLK 1843200`.** The
  version 7.5 disk ROMs time the disk with the processor. At another rate, the next disk access
  gives an error, and Exec can then load no program. `SIMCLK` cannot be loaded either, so
  set the rate again at the monitor: `SET cpu0 clock_hz=1843200`.

## How the programs work

The programs use Exec's own calls for all disk work, as Mike Douglas's PCGET and PCPUT do:

- The `Gfid` overlay finds a directory entry, adds one, or replaces one. Exec keeps the
  directory, its checksum and its free space.
- The `Dio` routine of the disk ROM reads and writes the sectors.
- The only ports the programs use are `B0` and `B1`.

`reference/PolyMorphic Systems PCGET PCPUT.md` has the calls and the Exec facts found while
these programs were written.

## Assemble a program

Assemble with the host `ASM`. The source must have CR LF line ends, or `ASM` makes an empty
`.HEX`:

```
ASM R.ASM -o R.HEX -l R.PRN
```

## Make the tools disk

Exec's own commands make the disk, so no disk image is edited by hand. The `exechb` suite in
`tests/test_exec_hostbridge.cpp` does these steps with the committed `.HEX` files. It fails if
the disk it makes is not the same as `tests/media/polymorphic/HOSTBRIDGE.PM`. When a `.ASM`
changes, assemble it, run `./build/altair_tests exechb`, and copy the new disk that the failure
names into `tests/media/polymorphic/`.

To make a disk by hand, boot Exec with a zero-filled image of 89,600 bytes in drive 2:

1. Type `ENABLE`. The prompt becomes `$$`. `ENABLE` turns on the system commands, and `INIT`
   is one of them.
2. Type `INIT`. At `Which drive?`, type `2` and press Enter. At
   `Disk name (up to 8 characters)?`, type `HOSTBRDG` and press Enter.
3. Press `Ctrl-E` to go to the monitor. Type `FILL 3200-F7FF 00`, then
   `LOAD hostbridge/exec/R.HEX`. The monitor prints the address range of the file. Type `RUN`.
4. Type `SAVE`. Give `3200` for the from, start and load addresses. For the number of sectors,
   give the number in the table below. For the file name, give `<2>R`.
5. Do steps 3 and 4 again for `W`, `HDIR` and `SIMCLK`.

| Program | Sectors |
|---|---|
| `R` | 9 |
| `W` | 6 |
| `HDIR` | 3 |
| `SIMCLK` | 2 |

The number of sectors is the number of 256-byte pages from `3200` to the end of the range that
`LOAD` prints.

`LIST <2>` then shows the four files.
