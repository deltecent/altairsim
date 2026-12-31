# SAVE FORMAT=ASM WRITES SOURCE THAT ASM.COM ASSEMBLES TO THE SAME BYTES (issue #1083).
#
# The unit suite `asmsource` checks what the writer writes. This checks what it is FOR: the
# CP/M disk's own ASM takes the file with no error, and gives back the program.
#
# save-asm.asm has every documented 8080 opcode, and the cases that are easy to write wrong:
#   - text after a CALL, which the subroutine skips with a PCHL (so the trace needs an entry
#     address there), and a table that holds C3, CD and a quote;
#   - a jump into the middle of an instruction;
#   - an undocumented opcode that a jump goes to;
#   - LXI values that are also the addresses of labels;
#   - two labels with one address.
#
# The steps, all in one CP/M session:
#   1. ASM assembles save-asm.asm. LOAD puts the .HEX in memory.
#   2. SAVE writes ONE.ASM with no symbols, then TWO.ASM with the names from the .PRN.
#   3. ASM assembles both. Each .HEX must be the same file as the first one.
#   4. SYMBOLS LOAD of TWO.PRN and one more SAVE must give TWO.ASM again: no name is lost.
#
# Expects: -DSIM=<altairsim> -DSRC=<source dir> -DBIN=<binary dir>

cmake_minimum_required(VERSION 3.20)

set(work "${BIN}/save-asm-work")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
file(COPY_FILE "${SRC}/tests/media/cpm/cpm22b23-56k.dsk" "${work}/work.dsk")
file(COPY_FILE "${SRC}/tests/acceptance/save-asm.asm" "${work}/ORIG.ASM")

set(id 1)
set(rpc "{\"jsonrpc\":\"2.0\",\"id\":0,\"method\":\"initialize\",\"params\":{}}\n{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n")
function(call tool args)
  set(rpc "${rpc}{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"tools/call\",\"params\":{\"name\":\"${tool}\",\"arguments\":${args}}}\n" PARENT_SCOPE)
  math(EXPR id "${id} + 1")
  set(id "${id}" PARENT_SCOPE)
endfunction()
macro(monitor text)
  call(monitor "{\"command\":\"${text}\"}")
endmacro()
macro(cpm text)
  call(run "{\"input\":\"${text}\\r\",\"until\":\"\\nA>\",\"timeout_ms\":60000}")
endmacro()
macro(assemble name)
  cpm("R ${name}.ASM")
  cpm("ASM ${name}")
  cpm("W ${name}.HEX")
  cpm("W ${name}.PRN")
  cpm("ERA ${name}.*")
endmacro()

monitor("MOUNT dsk0:drive0 work.dsk")
call(run "{\"from\":65280,\"until\":\"A>\",\"timeout_ms\":20000}")
cpm("ERA LADDER.COM")   # room on the disk
assemble(ORIG)
monitor("LOAD ORIG.HEX")
monitor("SAVE ONE.ASM 4000-41C8 ENTRY=4000,4020")
monitor("SYMBOLS LOAD ORIG.PRN")
monitor("SAVE TWO.ASM 4000-41C8 ENTRY=START,RESUME")
assemble(ONE)
assemble(TWO)
monitor("LOAD TWO.HEX")
monitor("SYMBOLS CLEAR")
monitor("SYMBOLS LOAD TWO.PRN")
monitor("SAVE THREE.ASM 4000-41C8 ENTRY=START,RESUME")
file(WRITE "${work}/in.jsonl" "${rpc}")

execute_process(
  COMMAND           "${SIM}" -m default --mcp
  WORKING_DIRECTORY "${work}"
  INPUT_FILE        "${work}/in.jsonl"
  OUTPUT_VARIABLE   out
  ERROR_VARIABLE    err
  RESULT_VARIABLE   rc
  TIMEOUT           120
)
file(WRITE "${work}/mcp.log" "${out}\n--- stderr ---\n${err}")

function(fail why)
  message(FATAL_ERROR "save-asm: ${why}\n  transcript: ${work}/mcp.log")
endfunction()

if(NOT rc EQUAL 0)
  fail("altairsim exited ${rc}, expected 0")
endif()

# Each SAVE must find the same code: all of the program but the text, the undocumented opcode
# and the tables.
string(REGEX MATCHALL "337 of 457 bytes are code\\. DB: 4007-401F 416A-41C8" reports "${out}")
list(LENGTH reports n)
if(NOT n EQUAL 3)
  fail("${n} of 3 SAVE reports show 337 of 457 bytes as code")
endif()

# ASM puts an error letter in column 1 of the .PRN and still writes a .HEX.
foreach(f ORIG ONE TWO)
  foreach(ext HEX PRN)
    if(NOT EXISTS "${work}/${f}.${ext}")
      fail("ASM wrote no ${f}.${ext}")
    endif()
  endforeach()
  file(READ "${work}/${f}.PRN" prn)
  if(prn MATCHES "\n([A-Z] [^\r\n]*)")
    fail("ASM found an error in ${f}.ASM: ${CMAKE_MATCH_1}")
  endif()
  if(NOT prn MATCHES "\n 41C9 ")
    fail("${f}.PRN does not get to the end of the program at 41C9")
  endif()
endforeach()

file(READ "${work}/ORIG.HEX" orig)
foreach(f ONE TWO)
  file(READ "${work}/${f}.HEX" hex)
  if(NOT hex STREQUAL orig)
    fail("${f}.ASM does not assemble to the original bytes: compare ${f}.HEX with ORIG.HEX")
  endif()
endforeach()

# The \r goes because file(READ) drops it on Windows and keeps it on the others.
file(READ "${work}/TWO.ASM" two)
string(REPLACE "\r" "" lines "${two}")
foreach(want "\nSTART:\tCALL\tPRINT\n" "\tJPE\tBDOS\n" "\tLXI\tH,4000H\n"
             "\nODD:\tDB\t08H\nTABLE:\tDB\t")
  string(FIND "${lines}" "${want}" at)
  if(at LESS 0)
    fail("TWO.ASM does not have: ${want}")
  endif()
endforeach()
file(READ "${work}/THREE.ASM" three)
if(NOT three STREQUAL two)
  fail("a name was lost: THREE.ASM, from the listing of TWO.ASM, is not the same as TWO.ASM")
endif()
