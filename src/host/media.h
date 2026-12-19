#pragma once
//
// MediaFile -- the host file under any medium (DESIGN.md 7.3, 7.7).
//
// A disk and a tape have NOTHING in common as media: one is a geometry you can
// address at random, the other is a position on a strip that only moves forward.
// But as a HOST FILE they are the same thing, exactly: a byte range, a
// write-protect flag, and a sync. That is what this is -- and it is the only place
// in the program that opens one.
//
// So the layering is:
//
//     DiskImage / TapeImage      what the bytes MEAN   (the board's business)
//     MediaFile                  where the bytes ARE   (the host's business)
//
// A board holds a DiskImage or a TapeImage; it asks openMedia() for the file and
// never sees a file handle, a path grammar, or an ifstream. That is the same rule
// ByteStream enforces for serial lines, for the same reasons: cross-platform,
// scriptable, and testable with no filesystem in sight (MemoryMedia, below, is the
// ScriptedStream of the disk world).
//
// BUFFERED, WITH DIRTY WRITE-BACK. The whole image is read at MOUNT and written
// back at sync(). An 8 MB FDC+ image is 8 MB of RAM, and the machine it is
// emulating had 64K -- the asymmetry is not close enough to matter, and the
// alternative is a seek per sector.

#include <cstdint>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace altair {

class MediaFile {
public:
    virtual ~MediaFile() = default;

    virtual uint64_t size() const = 0;
    virtual bool     readOnly() const = 0;

    // DID WE PROTECT IT FOR YOU? A file the host will not let us write is a
    // write-protected disk, and that is a perfectly ordinary disk -- so it
    // MOUNTS, read-only, rather than being refused. (Patrick, 2026-07-12.)
    //
    // But it mounts read-only when the operator did not ASK for read-only, and a
    // difference between what was typed and what happened must never be silent: CP/M
    // will spend an afternoon writing to it and every write will bounce. So the board
    // that mounted it SAYS SO -- via drainLog(), which is exactly what drainLog() is
    // for and why it is on Board and no longer on the memory card.
    virtual bool readOnlyForced() const { return false; }

    // IS size() ONLY THE LENGTH OF THE FILE? True when nothing DECLARED the size. A floppy
    // controller does not care: it finds the format from the length. A flash card's image can
    // be shorter than the card, so for a card the length says nothing about the real size, and
    // a card board must refuse such a medium (requireCardGeometry, host/cardimg.h).
    virtual bool sizeIsFileLength() const { return false; }

    // Both are all-or-nothing: a partial read is a failure, not a short count.
    // A sector is a unit; half of one is not a smaller sector, it is a bad disk.
    virtual bool readAt(uint64_t off, uint8_t* buf, size_t n) = 0;

    // MAY EXTEND THE MEDIUM. Recording past the end of a tape is a real thing a real
    // cassette does. A SOFT-SECTOR disk never does it -- DiskImage bounds every access
    // against the declared geometry first, so a write can never reach the XMODEM pad at
    // the end of a .DSK, let alone past it. A HARD-SECTOR disk is the one exception: it
    // carries no geometry, so a blank or short image FORMATS by growing, and DiskImage
    // lets it (extendsOnWrite) up to the controller's reach. (See disk.h.)
    virtual bool writeAt(uint64_t off, const uint8_t* buf, size_t n) = 0;

    // Push the dirty bytes at the host. Called on UNMOUNT and on shutdown; a board
    // may call it whenever it likes.
    virtual void sync() = 0;

    // SHRINK (or grow) THE MEDIUM. False if this medium cannot -- which is the
    // default, and the honest answer for anything fixed.
    //
    // A TAPE that re-encodes itself needs it: recording four hundred bytes over a tape
    // that held four thousand rewrites the file SHORTER, and without a truncate the tail
    // of the old recording survives past the end and the next mount decodes it back as
    // trailing garbage. writeAt() may extend a medium but has no way to end one.
    //
    // A SOFT-SECTOR DISK needs it when the guest's Write Track changes a track's size:
    // DiskImage moves the bytes after the track and resizes the medium to match, because
    // the next mount reads the layout from the size (disk.h, setTrackFormat). Every
    // other disk access is bounded by the geometry and never reaches this.
    virtual bool resize(uint64_t) { return false; }

    // THE TRANSPORT STOPPED -- finish the medium, and say whether it worked.
    //
    // sync() is called on EVERY BYTE the guest records: Uart1602::writeData flushes
    // its stream after each one, and for a tape that flush is a sync. That is right
    // and cheap for a byte image -- it is a memcpy and a patched write of a few
    // bytes, and it means a crash mid-recording costs you nothing.
    //
    // It is not cheap for a medium that must RE-ENCODE ITSELF. An audio tape's file
    // bytes are a function of the whole byte stream, so a per-byte sync would
    // re-modulate the entire recording per byte and rewrite a multi-megabyte WAV
    // each time -- quadratic in both CPU and host I/O, on a path that today costs
    // nothing. So such a medium makes sync() a dirty mark and does the real work
    // here, at the points where the operator actually stopped the transport:
    // UNMOUNT, REWIND, and letting go of the RECORD button.
    //
    // It returns a bool and takes an `err` BECAUSE THE WORK CAN FAIL and a
    // destructor cannot report that -- the same reasoning that puts an explicit
    // sync() on the UNMOUNT path instead of leaving it to ~HostFile().
    //
    // The default is the whole of the contract for anything that does not re-encode:
    // committing IS syncing, and it always succeeds as far as this layer can tell.
    virtual bool commit(std::string&) {
        sync();
        return true;
    }

    // What the operator typed: the path. Reported by SHOW.
    virtual const std::string& describe() const = 0;
};

// ---------------------------------------------------------------------------
// THE ONE SEAM (DESIGN.md 7.7).
//
// The same shape as resolveEndpoint()/Sio2Board::setResolver(): the program's
// entry point installs the resolver, and everything below it -- boards included --
// knows only that it can ask for a path and get a medium back. Installed in BOTH
// src/main.cpp and tests/main.cpp, deliberately with the SAME resolver, so the
// tests exercise the configuration a user will actually run.
//
// A test that wants a disk without a filesystem installs its own for the duration
// and hands back a MemoryMedia. That is the point of the seam, and the only
// legitimate reason to move it.
// ---------------------------------------------------------------------------
using MediaResolver =
    std::function<std::unique_ptr<MediaFile>(const std::string& path, bool readOnly,
                                             std::string& err)>;

void setMediaResolver(MediaResolver r);

// Null and `err` set on anything that will not open. Never a silent empty medium:
// an operator who mistypes a path has a disk that is *missing*, not blank, and a
// blank disk that boots to nothing is ten minutes of confusion.
std::unique_ptr<MediaFile> openMedia(const std::string& path, bool readOnly, std::string& err);

// ---------------------------------------------------------------------------
// OPERATOR-FACING MEDIA MESSAGES.
//
// sync() is void and, for a local file, it essentially never fails -- so this file
// has always let a write-back fail in silence. A NETWORK medium (TnfsMedia) breaks
// that assumption: a server that goes away makes every per-sector sync() fail, and
// the operator, told nothing, keeps working while writes pile up unsent in RAM.
// That must not be silent -- it is the same rule that makes a forced read-only mount
// SAY SO (see readOnlyForced above).
//
// But a sync() failure has no board at its call site the way a MOUNT does (a disk
// board calls img->sync() per sector and throws the result away), so it cannot be
// narrated through Board::drainLog() the way forced-read-only is. This is the channel
// for it: a medium posts a line here, and Machine::drainBoardLog() drains it
// alongside the boards' own -- the same global-seam shape as setMediaResolver above,
// and idempotent to threading in the same way (the emulation loop and the monitor
// share a thread). Lines carry the medium's own name (the tnfs:// URL), so they
// identify themselves without a board id.
void                     logMediaMessage(std::string line);
std::vector<std::string> drainMediaLog();

// The real one -- the host filesystem. This is what both mains install.
std::unique_ptr<MediaFile> openHostFile(const std::string& path, bool readOnly, std::string& err);

// Write a fresh host file, truncating any that is there. For a verb that PRODUCES a file
// rather than mounting one -- EXTRACT's per-program .TAPs. Unlike openMedia() this is not
// behind the resolver (there is nothing to slurp and no board to hold it); it is the plain
// host write the monitor's SAVE does, factored so a card can produce a file too.
bool writeHostFile(const std::string& path, const std::vector<uint8_t>& data, std::string& err);

// ---------------------------------------------------------------------------
// The host file. Slurped at open, written back at sync.
//
// THE FILE MUST EXIST. `MOUNT dcdd0:drive0 cmp22.dsk` with the name spelt wrong is
// a typo, and creating an empty file for it would turn a typo into a disk that
// formats clean and boots to nothing. Making blank media is a separate verb --
// `MOUNT ... CREATE` (monitor) / `create = true` (TOML), which writes an empty file
// with writeHostFile() and then mounts it -- and it is deliberately not this one.
// ---------------------------------------------------------------------------
class HostFile : public MediaFile {
public:
    ~HostFile() override;

    uint64_t size() const override { return bytes_.size(); }
    bool     readOnly() const override { return readOnly_; }
    bool     readOnlyForced() const override { return forced_; }
    bool     sizeIsFileLength() const override { return true; }
    bool     readAt(uint64_t off, uint8_t* buf, size_t n) override;
    bool     writeAt(uint64_t off, const uint8_t* buf, size_t n) override;
    bool     resize(uint64_t n) override;
    void     sync() override;
    const std::string& describe() const override { return path_; }

    bool dirty() const { return dirtyLo_ < dirtyHi_; }

private:
    friend std::unique_ptr<MediaFile> openHostFile(const std::string&, bool, std::string&);
    HostFile() = default;

    std::string          path_;
    std::vector<uint8_t> bytes_;
    bool                 readOnly_ = false;
    bool                 forced_   = false;  // the host would not let us write it

    // WHAT CHANGED, NOT WHETHER ANYTHING DID -- and the difference was 100 MB of host
    // writes to save 1.8 KB of guest file.
    //
    // This used to be a `bool dirty_`, and sync() rewrote the WHOLE IMAGE from byte zero
    // with an ofstream(trunc). The floppy controller syncs after EVERY SECTOR (it has to:
    // a disk you pulled out mid-write must not lose what was already committed), so one
    // 128-byte CP/M record cost an 8,978,432-byte file rewrite. `LOAD R` -- fourteen
    // records -- moved well over a hundred megabytes. CP/M spent seventeen seconds doing
    // a second of work, and none of it was emulation: it was `write(2)`.
    //
    // A half-open byte range [lo, hi) instead. A sector write dirties 137 bytes and syncs
    // 137 bytes, in place, with the file opened once and kept open. The durability
    // guarantee is exactly what it was -- what has been written is on the host disk when
    // sync() returns -- and it now costs what it should.
    uint64_t dirtyLo_ = 0;
    uint64_t dirtyHi_ = 0;

    // The size the file has ON THE HOST. It only ever differs from bytes_.size() for a
    // TAPE, which grows as it records -- and a file that grew cannot be patched in place,
    // so that case (and only that case) still rewrites.
    uint64_t onDisk_ = 0;

    // Opened lazily on the first sync and HELD. Reopening per sync was 821 of 4,000
    // profile samples sitting in open(2), which is a lot of work to do for a file whose
    // name has not changed.
    std::fstream out_;
};

// ---------------------------------------------------------------------------
// A medium made of nothing. The ScriptedStream of the disk world.
//
// NO BOARD TEST SHOULD TOUCH THE FILESYSTEM: a test that writes a temp file to
// check a sector write is testing the operating system, is slow, and fails on a
// read-only checkout. This holds the image in a vector, and the test asserts on
// the vector afterwards.
// ---------------------------------------------------------------------------
class MemoryMedia : public MediaFile {
public:
    // `forced` is "the HOST would not let us write this", as distinct from "the
    // operator asked for read-only" -- the one distinction readOnlyForced() exists to
    // draw, and one a test medium could not express until it had this.
    MemoryMedia(std::string name, std::vector<uint8_t> bytes, bool readOnly = false,
                bool forced = false)
        : name_(std::move(name)), bytes_(std::move(bytes)), readOnly_(readOnly),
          forced_(forced) {}

    uint64_t size() const override { return bytes_.size(); }
    bool     readOnly() const override { return readOnly_; }
    bool     readOnlyForced() const override { return forced_; }
    bool     readAt(uint64_t off, uint8_t* buf, size_t n) override;
    bool     writeAt(uint64_t off, const uint8_t* buf, size_t n) override;
    bool     resize(uint64_t n) override;
    void     sync() override { ++syncs_; }
    const std::string& describe() const override { return name_; }

    // What the guest actually wrote, and whether it was ever flushed.
    const std::vector<uint8_t>& bytes() const { return bytes_; }
    int syncs() const { return syncs_; }

private:
    std::string          name_;
    std::vector<uint8_t> bytes_;
    bool                 readOnly_ = false;
    bool                 forced_   = false;
    int                  syncs_    = 0;
};

} // namespace altair
