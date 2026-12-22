# RUN ... UNTIL AND TIMEOUT, FROM A MACHINE FILE, WITH NOBODY AT THE KEYBOARD (#1041).
#
# The case the feature is for: boot CP/M, wait for A>, start a SUBMIT job, wait for the A>
# after its last line, and QUIT. stdin is an empty file, so the console's input has ENDED
# before the guest starts -- the arrangement in which a plain RUN stops with `input ended`.
#
# Each TYPE comes after the guest is at its prompt, so no key is typed ahead, and none is
# lost: the BIOS's cold start and R both clear the 6850's receive register, and a key that
# was waiting there is gone. Without UNTIL these tests need a sacrificial first byte.
#
# The SUBMIT job proves the "and then waits for a key" half. The CCP prints A> before
# each of its two lines, and UNTIL "A>" must not stop there: if it did, STAT's output
# would be missing.
#
# Expects: -DSIM=<altairsim> -DSRC=<source dir> -DBIN=<binary dir>

set(work "${BIN}/run-until-work")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")

# A copy of the tracked floppy: CP/M writes T.SUB and $$$.SUB to drive A.
file(COPY "${SRC}/tests/media/cpm/cpm22b23-56k.dsk" DESTINATION "${work}")

# A CP/M text file: CR/LF line ends and a Ctrl-Z after the last line.
string(ASCII 26 ctrlz)
file(WRITE "${work}/T.SUB" "DIR SUBMIT.COM\r\nSTAT\r\n${ctrlz}")
file(WRITE "${work}/empty.txt" "")

function(machine_file name startup)
  file(WRITE "${work}/${name}"
"[machine]
base    = \"default\"
startup = [${startup}]

[[board]]
id = \"dsk0\"
  [[board.drive]]
  unit  = 0
  mount = \"cpm22b23-56k.dsk\"
")
endfunction()

function(run_sim file out_var rc_var)
  execute_process(
    COMMAND           "${SIM}" "${file}"
    WORKING_DIRECTORY "${work}"
    INPUT_FILE        "${work}/empty.txt"
    OUTPUT_VARIABLE   out
    ERROR_VARIABLE    out
    RESULT_VARIABLE   rc
    TIMEOUT           90
  )
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${rc_var} "${rc}" PARENT_SCOPE)
endfunction()

function(expect_contains out why)
  math(EXPR last "${ARGC} - 1")
  foreach(i RANGE 2 ${last})
    string(FIND "${out}" "${ARGV${i}}" hit)
    if(hit LESS 0)
      message(FATAL_ERROR "run-until: ${why}\n  '${ARGV${i}}' is not in the output.\n"
                          "--- output ---\n${out}")
    endif()
  endforeach()
endfunction()

# ---- 1. The SUBMIT job runs to its end, and the program exits 0. ----------------------------
machine_file(job.toml [=[
  "RUN FF00 UNTIL \"A>\" TIMEOUT=30",
  "TYPE \"R T.SUB\\r\"",
  "RUN UNTIL \"A>\" TIMEOUT=30",
  "TYPE \"SUBMIT T\\r\"",
  "RUN UNTIL \"A>\" TIMEOUT=60",
  "QUIT",
]=])
run_sim("${work}/job.toml" out rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "run-until: the job exited ${rc}, not 0.\n--- output ---\n${out}")
endif()
expect_contains("${out}" "the SUBMIT job ran both lines, and UNTIL stopped after the last"
                "R: T.SUB -> T.SUB"
                "A>DIR SUBMIT.COM"
                "A: SUBMIT   COM"
                "A>STAT"
                "R/W, Space:"
                "UNTIL \"A>\" matched -- the guest waits for a key"
                "startup> QUIT")
string(FIND "${out}" "input ended" hit)
if(NOT hit LESS 0)
  message(FATAL_ERROR "run-until: a RUN with UNTIL stopped at the end of input.\n${out}")
endif()

# ---- 2. A text that never comes: TIMEOUT stops the run, and the exit status is 1. -----------
machine_file(never.toml [=["RUN FF00 UNTIL \"NEVER\" TIMEOUT=2", "QUIT"]=])
run_sim("${work}/never.toml" out rc)
if(NOT rc EQUAL 1)
  message(FATAL_ERROR "run-until: a timeout exited ${rc}, not 1.\n--- output ---\n${out}")
endif()
expect_contains("${out}" "the timeout says what did not match, and QUIT still runs"
                "timeout after 2 s -- UNTIL \"NEVER\" did not match"
                "startup> QUIT")

# ---- 3. The count after the stop is the whole run, not its last 2000-instruction slice. ----
# LXI B,0; loop: DCX B; MOV A,B; ORA C; JNZ loop; DI; HLT -- 1 + 4 * 65,536 + 2 instructions.
execute_process(
  COMMAND         "${SIM}" -x "DEPOSIT 100 01 00 00 0B 78 B1 C2 03 01 F3 76" -x "RUN 100"
  INPUT_FILE      "${work}/empty.txt"
  OUTPUT_VARIABLE out
  ERROR_VARIABLE  out
  TIMEOUT         30
)
expect_contains("${out}" "RUN counts every instruction of the run" "262147 instructions,")

message(STATUS "run-until: the SUBMIT job ran unattended, a timeout exits 1, the count is whole")
