# SD2DD: make a double density Exec disk

`SD2DD` copies a System 88 disk from the single density drive 1 to the 5.25" double density
drive 1. It is a guest program for a PolyMorphic machine that has both disk controllers: the
`polysd` board and the `polydd` board.

| File | What it is |
|---|---|
| `SD2DD.ASM` | The 8080 source. It assembles with DRI `ASM`. It is written to also assemble with PolyMorphic's MACRO-88. |
| `SD2DD.HEX` | The program, made by `ASM` from `SD2DD.ASM`. It loads at 3200. |
| `SD2DD.PRN` | The `ASM` listing. |

## What it does

1. It waits for the double density controller to finish its self test.
2. It reads the 350 sectors of the single density disk, 25 sectors at a time, with the DIO
   routine of the version 7.5 disk ROMs.
3. It writes the sectors to sectors 0-349 of the double density disk.
4. It writes zeros to sectors 350-1399.
5. It reads back each group of 25 sectors and compares it with what it wrote. It prints one dot
   for each group.
6. It prints `Done: 1400 sectors written and checked` and goes back to Exec.

The double density routines follow DIO5 in the version 8.1 ROM 035115
(`roms/POLYDISK81-1/source/V81035115.ASM`).

If an error occurs, SD2DD stops and Exec shows the error. An error from the double density
controller is 01xx, where xx is the controller's code. Exec gives some of these codes as a
message. For example, 0102 shows as `Hard error! Preamble bad!`. Code 0107 means that there is
no double density controller. If a group does not read back the same, SD2DD prints the first
sector number of the group.

**The double density disk must have two sides.** SD2DD always writes 1400 sectors. With `sides=1`, the
controller gives error 0101 after sector 699.

**Format the double density disk first.** SD2DD writes sectors, but it does not format a disk. A
sector with no header gives error 0102. In altairsim, an image file of 358,400 bytes is a
formatted disk.

## Make a double density disk in altairsim

1. Make an empty image of 358,400 bytes. On macOS or Linux:

   ```sh
   head -c 358400 /dev/zero > exec-dd.pm
   ```

   On Windows:

   ```bat
   fsutil file createnew exec-dd.pm 358400
   ```

2. Start the `poly8813` machine:

   ```sh
   altairsim poly8813
   ```

3. Press `Ctrl-E` to get the monitor.
4. Mount the single density Exec disk, add the double density controller, and mount the empty
   image:

   ```
   MOUNT sd0:drive0 "EXEC961.PM"
   BOARDS ADD polydd dd0
   MOUNT dd0:drive0 "exec-dd.pm"
   ```

5. Start the machine from the reset:

   ```
   RESET
   RUN 0
   ```

6. Wait for the Exec `$` prompt. Then press `Ctrl-E` again.
7. Load SD2DD and set the processor to its start address:

   ```
   LOAD "SD2DD.HEX"
   SET REG PC=3200
   RUN
   ```

8. Wait for `Done: 1400 sectors written and checked` and the Exec `$` prompt.

`exec-dd.pm` now holds the Exec disk in sectors 0-349 and zeros in sectors 350-1399.

The `EXEC961.PM` disk is in `tests/media/polymorphic/`. The `polydd` tests run these steps
(`tests/test_polydd.cpp`, the SD2DD sections).

## On a real System 88

SD2DD runs the same way on a System 88 that has the version 7.5 disk ROMs, the single density
controller and the 5.25" double density controller. The double density disk must be formatted.
Load `SD2DD.HEX` at 3200 and start it there. This was not tried on a real machine.
