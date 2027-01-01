# Recording a video

`altair_record` records the picture and the sound of a guest in files. It opens no window and
plays no sound. The same guest gives the same frames each time. The source is
`tools/record.cpp`, and the build puts the program in `build/`.

To record a game while you play it, use the screen recorder of your computer. `altair_record`
does not send keys or joystick moves to the guest.

## Make a video

You need [ffmpeg](https://ffmpeg.org) for step 2.

1. Record the guest. This example records the first 5 seconds of SOLOS on the built-in `sol20`
   machine:

   ```sh
   ./build/altair_record sol20 C000 5 out
   ```

   ```
   300 frames, 512x208, no sound

   ffmpeg -f rawvideo -pixel_format rgb24 -video_size 512x208 -framerate 60 -i "out/video.rgb" -i "out/sound.wav" -vf "scale=iw*2:ih*2:flags=neighbor:out_color_matrix=bt709" -pix_fmt yuv420p -colorspace bt709 "out/video.mp4"
   ```

2. Run the `ffmpeg` command that `altair_record` printed. It makes `out/video.mp4`.
3. Delete `out/video.rgb`. The frames are not compressed, and this example uses 96 MB.

## The arguments

```
altair_record MACHINE START SECONDS OUTDIR [PROGRAM.HEX]
```

| Argument | What it is |
|---|---|
| `MACHINE` | A built-in machine, or a machine file. It must have a video board. |
| `START` | The address where the processor starts, in hex. |
| `SECONDS` | The length of the video. |
| `OUTDIR` | The folder for `video.rgb` and `sound.wav`. |
| `PROGRAM.HEX` | An Intel HEX file to load first. Leave it out if the guest is in a ROM or on a disk. |

This example loads a guest from a HEX file. The guest plays a tone, and the video has sound:

```sh
./build/altair_record tests/media/record/tone.toml 0100 1 out tests/media/record/TONE.HEX
```

## What to know about the guest

- **Nothing types at the guest.** Each serial line and each keyboard is connected to `null`. A
  guest that waits for a key waits until the end of the video.
- **A CP/M program must start by itself.** CP/M stops at `A>` and waits for a command.
- **The `startup` commands of the machine do not run.** `START` and `PROGRAM.HEX` replace them.
- **The guest can write to a mounted disk**, as it can in `altairsim`. Use a copy of the disk
  image.
- **A machine with no crystal runs at 2 MHz.** A board makes no sound without a crystal. To
  use a different speed, set `clock_hz` in the machine file.
- **The picture must keep one size.** If the size changes, the recording stops with an error.
- **The video shows one board.** If two boards draw, it shows the board that drew first.

## How it works

A `NullDisplay` holds the picture in memory (`src/host/display_null.h`). An `Audio` service
keeps the samples of each speaker, and mixes them at the end. Time comes only from the clock of
the machine. `altair_record` takes a frame each 1/60 of a second of that time. It also gives
that time to a board that asks for the time of the host, such as the VDM-1 for its cursor.
Because of this, the speed of your computer does not change the video.

`tools/record.cpp` connects each board to these services, as `src/main.cpp` does. A new board
with a serial line or a picture needs a line there too.
