# PCGET and PCPUT for System 88 (Exec): the Exec file calls

**Source:** Mike Douglas, `PCGET.ASM` 1.1 (01/11/18), `PCPUT.ASM` and `ReadMe.pdf`, on deramp.com,
`downloads/polymorphic/poly-8813 and 8810/software/PCGET and PCPUT (System-88)/`. The `.GO`, `.PRN`
and `BINLOAD` files in that folder were not read.

PCGET copies a file from a PC to an Exec disk over the printer serial port with XMODEM. PCPUT copies
a file the other way. This file records only how the two programs use Exec and the disk PROMs. That
is the interface of a program that makes or reads an Exec file. The XMODEM and 8251 code is not
recorded.

The sections marked **Tested** were run under altairsim on `poly8813` with `EXEC961.PM` (Exec 96,
11/23/82), while the host bridge utilities in `hostbridge/exec/` were written (issue #1028). They are
not in the PCGET source.

## 1. The program

| Item | Value |
|---|---|
| Load and start address | `3200h` (`USER`). The file starts with two `JMP start`: the entry and the re-entry. |
| Stack | Exec's own. **Tested:** SP = `0FF6h` at the entry, in the processor board's RAM. |
| Exit | Put SP back to the value at the entry, then `RET` to Exec. PCGET does `JMP CONOUT` with A = CR, and the `RET` of CONOUT returns to Exec. |
| Command line | `CMPTR` (`2DC7h`) holds a pointer to the text after the command name. It ends in CR. **Tested:** Exec keeps the case that was typed. |
| Ctrl-Y | `PVEC` (`2D93h`) holds the address that Ctrl-Y runs. PCGET saves it, puts its own exit there, and puts it back at the exit. |
| Top of memory | PCGET writes and reads each page up from its buffer, and stops at the first page that does not change, or at `F800h`. |

## 2. The entry points

| Name | Address | Use |
|---|---|---|
| `Dio` | `0406h` | Disk I/O, in the PROM. B = 0 writes, B = 1 reads. C = the drive (the low 4 bits of FDE byte 0). HL = the first sector. DE = the memory. A = the number of sectors. CY = an error, and DE = its code. A write is checked by a read. |
| `Msg` | `040Ch` | Print the string at HL. A NUL ends it. CR starts a new line. |
| `Err` | `040Fh` | Show the error code in DE, and go to Exec. |
| `Gover` | `0415h` | Load and run the overlay whose 4-character name is in the 4 bytes after the `CALL`. |
| `R1we` | `0427h` | Print a prompt, then read a line from the keyboard. |
| `HEXC` | `03AAh` | Read a hex value to HL. |
| `Deout` | `03D1h` | Print DE in hex. |
| `CONOUT` | `0C24h` | Print the character in A (the console output vector). |

## 3. The Gfid overlay

`Gfid` finds a file in the directory, and enters or replaces a directory entry (an FDE). Exec keeps
the directory, its checksum and its free space. A program that uses `Gfid` does not write the
directory itself.

| A | HL | DE | Does |
|---|---|---|---|
| `40h` | the name in text | the FDE buffer (PCGET has 44 bytes) | Find the name. |
| `01h` | the FDE buffer | | Enter the FDE as a new file. |
| `81h` | the FDE buffer | | Replace the FDE of the file. |

CY = an error, and DE = its code. **Error `0300h` from `40h` is "no such file".** For it, the FDE
buffer still holds the parsed name and the first free sector. PCGET writes its new file there.

The FDE of a file that is there:

| Byte | Contents |
|---|---|
| 0 | the drive, in the low 4 bits |
| 1 | the flags and the length of the name: `20h` new, `40h` system, `80h` deleted. The low 5 bits are the length, 1 to 31. |
| 2 | the name, then a 2-character extension |
| after the extension | four words: the first sector, the number of sectors, the load address, the start address |

PCGET finds the extension as FDE + 2 + (byte 1 AND `1Fh`). To close the file, it sets byte 1 to
(byte 1 AND `1Fh`) OR `20h`, writes the number of sectors and the two addresses, and calls `Gfid`
with `01h` or `81h`.

**Tested.** These are results from altairsim. They are not in the source.

- ⚠ **For a name that is not there, the FDE has a different form.** `ABC.TX` gives `01 04 03 'ABC'
  'TX'` and then the first free sector. Byte 1 is one more than the length, and byte 2 is the
  length. PCGET's code works on this form without a change: the file is entered with the right name.
- The text of a name ends at a space or a CR. HL after the call points at that character.
- ⚠ **A name is found only in its own case.** `arise.go` does not find `ARISE.GO`. Exec's own files
  have both cases, for example `Asmb.GO`.
- An extension of 3 characters, such as `.TXT`, gives error `0502h`.
- A name with no extension is parsed with byte 0 = `81h` and the extension bytes 0.
- A drive is written `<2>NAME.EX`. Exec prints it as `<1<NAME.EX` in its messages, and `Gfid` takes
  that form too.

## 4. A new file and a file that is there

- An Exec file is one run of whole 256-byte sectors, from the sector in its FDE.
- PCGET buffers the whole file in memory, and then writes it with one `Dio` call.
- A new file goes at the first free sector. Error `0101h` from `Dio` there means that the disk is
  full. PCGET shows it as `0505h`.
- **A file that is there is written in its old place.** PCGET writes it only if the new file has
  the same number of sectors or fewer. A file that is there keeps its load and start address.

## 5. Text and the two addresses

From the ReadMe and the source:

- A text line ends in CR, not CR LF. A NUL ends the text and fills the rest of the last sector.
  ⚠ PCGET drops each LF and changes a ^Z to NUL. A PC file with LF line ends, and no CR, loses its
  line ends.
- PCPUT stops a text file at its first NUL, and adds an LF after each CR.
- Each file has a load address and a start address in its FDE. A program has its own. Text has 0
  and 0. A relocatable file has a start address of 0, and its load address is the offset of its
  relocation bit map.

PCGET's extension table (a file with an extension that is not in the table is binary, with both
addresses 0):

| Extension | Kind | Load and start |
|---|---|---|
| `OV` | an overlay, binary | `2000h` |
| `GO` | a program, binary | `3200h` |
| `PS` | a printer driver, binary | `3000h` |
| `TX` `ED` `HF` `AS` `BS` | text: text, editor definitions, help, assembler source, BASIC | 0 |

## 6. Exec commands used with these programs

**Tested** under altairsim:

- `SAVE` writes memory to a file. It asks, in this order: `From address =`, `Start address =`,
  `Load address =`, `# of sectors (1-7F) =`, `File name (1 to 31 characters) =`. The numbers are hex.
  The ReadMe gets PCGET onto a disk this way, after a small loader puts it in memory.
- `DELETE NAME.EX` marks a file deleted. Its sectors are not free until `PACK`.
- `PACK` moves the files together and frees the deleted sectors.
- `LIST` stops at a `.` after each screen of names, and waits for a key.
- ⚠ A program that `Asmb` (Macro-88 5.1) wrote ran only when its extension was typed (`hello.GO`).
  `hello` alone gave `(Cmdf abort)I can't find that file`. A file of the same name that `SAVE` wrote
  ran by its name alone. The cause is not known.
- `SAVE` takes a drive in the file name: `<2>R` writes `R.GO` to drive 2.
- A program on another drive runs with the drive before its name: `<2>HDIR`. Its own file calls go
  to drive 1 unless a name has a drive.
- `ENABLE` turns on the system commands, and the prompt becomes `$$`. `INIT` is one of them. It asks
  `Which drive?`, takes a digit and CR, prints `(Cleaning disk)`, then asks
  `Disk name (up to 8 characters)?`. The result is an empty disk: the name at bytes 1-8 of sector 0,
  the next free sector 4, and no files. Without `ENABLE`, `INIT` gives `I can't find that file`.
  `IMAGE`, `DNAME` and `DUMP` are in the same group of commands. They were not tried.
- ⚠ `LIST NAME.EX` with a file name gives a false message, `Disk directory destroyed!` or
  `DIO says: Bad parameters!`. This happened on the disk as shipped, and the disk did not change.
  `LIST` takes a drive (`LIST <2>`) or nothing.
