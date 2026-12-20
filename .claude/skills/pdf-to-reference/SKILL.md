---
name: pdf-to-reference
description: Turn a scanned period manual or data sheet (a PDF) into a distilled reference/*.md — extract the text locally with pdftotext and tesseract, view only the tables and figures that the text cannot settle, write the distillation, and add the two mandatory catalog rows in reference/README.md and docs/sources.md. Use when asked to read a PDF and add it to reference/, convert or distill a manual or data sheet, or document a board from its scan.
---

# Distill a PDF into `reference/<name>.md`

The deliverable is a **text-only distillation** of a period scan: register maps, port
addresses, status/control bit tables, geometry and timing, boot sequences, and the quirks
that bite an implementer. Not a summary of the manual — what a developer would reopen the
scan for.

**The scan itself stays untracked.** `.gitignore` allows `reference/*.md` and nothing else
under `reference/`. Never `git add` the PDF. Work on a branch off `master`; `work-task` and
`ship-change` still own the gates.

## 1. Extract the text on this machine

**A page that the Read tool opens is sent to the API as a whole image, and it stays in the
conversation.** Text extraction and OCR run here and send nothing. Do this first, for every PDF:

```sh
.claude/skills/pdf-to-reference/pdf-text.sh "X.pdf" "$SCRATCH/x"
```

`$SCRATCH` is the session's scratchpad directory. The script needs poppler and tesseract, both
from Homebrew. It writes one file for each PDF page:

| File | What it is |
|---|---|
| `layer/pNNN.txt` | The PDF's own text layer. Empty for a plain scan. |
| `ocr/pNNN.txt` | tesseract's reading of the page. |
| `diff/pNNN.txt` | The numbers that are in one reading only (`<` layer, `>` OCR). Empty when there is no text layer. |
| `summary.tsv` | One line for each page: word counts, words in doubt, numbers that differ. |

It prints the pages with few words (a figure or a blank page), the pages with poor OCR, and the
pages where 10 or more numbers differ. No text layer is not a reason to read pages as images. Work
from the OCR text.

Work out the **page offset** early (PDF page N ↔ printed page N−k, from the footer) and cite
*printed* page numbers in the `.md`.

## 2. Decide what to read

Read the contents page in the text, then list the sections in the plan. **Mark what to skip:**

- a ROM listing or a program that `roms/` or `reference/` already has
- a chip that has its own `reference/*.md`
- programming tutorials, parts lists and assembly steps, except for a fact about the hardware

Search a skipped section for such facts. Do not read it through.

**The plan also names the pages to view as images, and their count.** If the work needs more,
stop and say so.

Keep the output of every command short, because it also stays in the conversation:

- Search the text files, then print the lines you need.
- Cut a catalog row: `grep -n 'name' docs/sources.md | cut -c1-200`.
- Never print a whole `.PRN` listing or a whole board document.

## 3. Read a table: text first, then a crop

**Every register address, bit position, command code and switch setting in the `.md` is either
the same in two independent readings, or was seen on the page image.** OCR flips the characters
that a register map depends on (0/O, 1/l/I, 8/B).

1. Read the table in `layer/` and in `ocr/`.
2. View a **crop** of the table when the two readings differ, when the columns are lost, or when
   there is only one reading. x, y, w and h are percentages of the page:

   ```sh
   .claude/skills/pdf-to-reference/pdf-text.sh --crop "X.pdf" 83 0 10 100 50 "$SCRATCH/t.png"
   ```

3. View a whole page only for a figure, a schematic, or a page that OCR cannot read. A crop of
   the full page (`0 0 100 100`) does this.

Never open a range of pages with the Read tool. Two readings that agree can still both be wrong,
so a value that looks impossible gets a crop too.

Watch for a scan that is **incomplete without saying so** (the 88-SIO "Rev 0 & 1" scan has no
Rev 1 section), and for **handwritten marginalia** — a previous owner's corrections are
evidence, not noise. Mark them as marginalia, and say whether they won. OCR drops or garbles
handwriting, so look at a page where the text breaks off or has stray characters.

## 4. When the manual contradicts itself

It will. Record **both readings**, say **which one won**, and say **what settled it**. The
tiebreaker order:

1. **The manual's own shipped software** — driver listings, sample programs, boot PROMs. They
   ran on the hardware; the paragraph did not.
2. A period artifact we already have — a monitor ROM, a tape, a disk image, disassembled.
3. Arithmetic that closes (a bit rate that divides to the quoted byte time).
4. Another manual in `reference/`, when the same chip is documented twice.

Settle a conflict from the manual and the files in the repository. Run the simulator only when
they leave it open, and only for that conflict.

Never average two readings, and never quietly pick one. Mark every unresolved conflict ⚠.

## 5. Write `reference/<basename>.md`

Same basename as the PDF (spaces are fine; the catalog links percent-encode them). Shape,
following the existing files (`reference/88-VI-RTC.md` is a good model):

```
# <Vendor> <Model> — <what it is>

Source: [<exact pdf filename>](#)          <- the `#` is a placeholder URL

<one paragraph: vendor, date, page count, what the board/chip is, what this file omits>
<say plainly if it is **Not emulated**>

## 1. Quick reference for emulation      <- a table an implementer can work from
## 2..n  <sections: port map, register/bit tables, sequences, geometry, timing, interrupts,
         hardware/parts identification, shipped software>
## Quirks worth carrying                 <- the ⚠ list; last section
```

Plain-text Markdown tables, no images, no source paths outside the repo. Chip-level detail
that a *separate* chip already covers (a 6850, an MSM5832, an 8253) is **deferred to that
file by link**, not duplicated — split a chip out into its own `reference/*.md` if the board
manual is the only place it is documented.

## 6. Catalog — MANDATORY, both files

A distillation that is not indexed is invisible. Both rows, in the same commit:

- **`reference/README.md`** — a row in the section that fits (add a new `## <section>` only
  if none does), `| [Title](Percent%20Encoded%20Name.md) | what it covers |`. One dense
  paragraph: what the thing is, the numbers that matter, the ⚠ traps, and whether it is
  emulated.
- **`docs/sources.md`** — a manifest row in `## The manifest`:
  `| \`file.pdf\` | what it is (title, ©/date, page count, **how it was read**, such as "OCR text,
  tables checked on the page image", provenance URL + fetch date, notable scan defects) |
  authoritative for (the `.md` path, the source files or board docs it backs, the key facts,
  the ⚠ traps) |`.
- If the conversion cost you a **"paid for once" lesson**, add it to `## Traps, paid for
  once` in `docs/sources.md` too.

## 7. Provenance — ask, do not invent

Authorized sources: **deramp.com**, **altairclone.com**, **s100computers.com**; bitsavers for
vendor data sheets; **righto.com** only for silicon die reverse-engineering. Period manuals
and first-hand artifacts only — **never read another emulator's source** (SIMH/AltairZ80
included) to learn how hardware works.

If the PDF arrived in `~/Downloads` with no stated origin, read its download record first:
`mdls -name kMDItemWhereFroms "X.pdf"`. If that is empty, **ask Patrick for the URL** before
filling the manifest. Do not guess a path, and do not write "origin unknown" when a
question would settle it.

## 8. Finish

- `git status` shows only the three tracked files. The PDF is **not** added.
- `reference/` is not compiled and no test covers it — there is nothing to build or run.
  Verification is the spot-check: every number in the `.md` traceable to the page it came
  from.
- Report how many crops and whole pages were viewed, against the count in the plan.
- Stop for the maintainer's review (`work-task`), then `ship-change`.
