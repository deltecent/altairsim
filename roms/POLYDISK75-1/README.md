# PolyMorphic disk ROM 7.5, the half at 0800 (`builtin:polydisk75-1`)

The second half of the two disk ROMs of the PolyMorphic Systems System 88, version 7.5, part 035030B.
It is 1K of 8080 code for the third ROM socket of the
[processor board](../../docs/boards/polymorphic-cpu.md).

- **Load address:** `0800h`.
- **Image:** `0800`–`0BFF`, 1024 bytes, CRC32 `9F7570E2`.

It does nothing without the other half. See [`polydisk75-2`](../POLYDISK75-2/README.md) for what the
two ROMs do, what they need, and the source of both.
