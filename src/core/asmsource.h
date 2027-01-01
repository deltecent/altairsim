#pragma once
//
// Source from memory (DESIGN.md 10.3.3): 8080 machine code in, a file that Digital
// Research ASM assembles back to the same bytes out. SAVE FORMAT=ASM is the front end.
//
// A listing (SAVE FORMAT=PRN) decodes every byte as an instruction, so a table or a text
// comes out as instructions that nobody wrote. This separates the two by TRACING: start at
// the entry addresses, follow each jump and call, and write every byte that the trace did
// not reach as a DB. What the trace could not follow is in the result, because a missing
// entry address looks exactly like a large table and only the operator can tell them apart.
//
// No bus, no board, no monitor: bytes and names in, text and facts out.

#include "core/symbols.h"

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace altair {

struct AsmSource {
    std::string text;            // the file, with CR LF line ends

    size_t codeBytes = 0;        // bytes written as instructions
    std::vector<std::pair<uint16_t, uint16_t>> data;   // first-last of each run of DBs

    // A PCHL jumps to an address that is in a register, so the trace ends there. `calls`
    // holds each CALL or RST that leads to it: when a subroutine changes its own return
    // address, those are the places to look for the address that is missing from the trace.
    struct Computed {
        uint16_t addr = 0;
        std::vector<uint16_t> calls;
    };
    std::vector<Computed> pchl;
    std::vector<uint16_t> hlt;           // a HLT also ends a path
    std::vector<uint16_t> undocumented;  // reached as code, which is usually a sign of data

    std::vector<std::string> unusedNames;  // symbols that ASM would refuse
};

// `bytes` is the memory from `lo`; it must not run past FFFF. Each entry must be inside it.
AsmSource writeAsmSource(uint16_t lo, std::span<const uint8_t> bytes,
                         const std::vector<uint16_t>& entries, const SymbolTable& syms);

// True for a word that ASM keeps for itself: an instruction, a directive, a register or an
// operator. It cannot be a label. `word` is in upper case.
bool isAsmReserved(const std::string& word);

} // namespace altair
