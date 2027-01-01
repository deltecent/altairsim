# A `~` IN A PATH: the home folder when a person types it, an ordinary character in a file
# (docs/config.md, issue #1101).
#
# One machine file is started from its own folder and from the folder above, because that was
# the whole bug: from its own folder the file's directory is "", which the program read as
# "somebody typed this". It needs real launch folders, so it is not a unit test. HOME is a
# folder of the test's own, so a `~` that is expanded by mistake FINDS the file there.
#
# Expects: -DSIM=<altairsim> -DBIN=<binary dir>
set(work "${BIN}/tilde-work")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}/home/x" "${work}/top/h/x")

# HOME for POSIX, USERPROFILE for Windows.
function(launch dir status_var out_var)
  execute_process(
    COMMAND ${CMAKE_COMMAND} -E env "HOME=${work}/home" "USERPROFILE=${work}/home"
            "${SIM}" ${ARGN}
    WORKING_DIRECTORY "${dir}"
    OUTPUT_VARIABLE   out
    ERROR_VARIABLE    err
    RESULT_VARIABLE   status
    TIMEOUT           30
  )
  string(REPLACE "\\" "/" out "${out}${err}")
  set(${status_var} "${status}" PARENT_SCOPE)
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(fail why)
  message(FATAL_ERROR "tilde: ${why}")
endfunction()

set(head "[machine]\nname = \"t\"\nbase = \"default\"\n")
file(WRITE "${work}/home/a.rom" "HOMEROM")
file(WRITE "${work}/home/b.toml" "${head}")

# ---- 1. in a file: refused, with the reason, from both folders ----
file(WRITE "${work}/top/h/log.toml"  "${head}startup = []\n[console]\nlog = \"~/log.txt\"\n")
file(WRITE "${work}/top/h/line.toml" "${head}startup = [\"CONNECT sio0:b out:~/line.txt\"]\n")
file(WRITE "${work}/top/h/unit.toml"
     "${head}startup = []\n[[board]]\nid = \"sio0\"\n  [board.unit.b]\n  connect = \"out:~/unit.txt\"\n")
file(WRITE "${work}/top/h/rom.toml"
     "${head}startup = []\n[[board]]\ntype = \"memory\"\nid = \"m9\"\n"
     "  [[board.region]]\n  type = \"rom\"\n  at = 0xE000\n  mount = \"~/a.rom\"\n")
file(WRITE "${work}/top/h/base.toml" "[machine]\nbase = \"~/b.toml\"\n")
file(WRITE "${work}/top/h/s.cmd" "CONNECT sio0:b out:~/script.txt\n")
file(WRITE "${work}/top/h/m.toml" "${head}startup = []\n")

foreach(case log line rom base unit)
  foreach(from h top)
    if(from STREQUAL "h")
      launch("${work}/top/h" status out ${case}.toml -x "SHOW MACHINE")
    else()
      launch("${work}/top" status out h/${case}.toml -x "SHOW MACHINE")
    endif()
    if(NOT out MATCHES "cannot open|no such file")
      fail("${case}.toml from ${from}/: a ~ in a file was not refused (status ${status})\n${out}")
    endif()
    if(status EQUAL 0)
      fail("${case}.toml from ${from}/: refused, but the exit status is 0\n${out}")
    endif()
    # A unit's `connect` setter has no note to add: the chip is not the board.
    if(NOT case STREQUAL "unit" AND NOT out MATCHES "'~' is an ordinary character")
      fail("${case}.toml from ${from}/: the error does not say why\n${out}")
    endif()
  endforeach()
endforeach()
launch("${work}/top/h" status out m.toml -s s.cmd)
if(NOT out MATCHES "'~' is an ordinary character")
  fail("a ~ in a script beside the launch folder was not refused\n${out}")
endif()
foreach(f log line unit script)
  if(EXISTS "${work}/home/${f}.txt")
    fail("a ~ in a file reached the home folder (${f}.txt)")
  endif()
endforeach()

# ---- 2. typed: the home folder, from both folders ----
foreach(from h top)
  if(from STREQUAL "h")
    set(dir "${work}/top/h")
    set(file m.toml)
  else()
    set(dir "${work}/top")
    set(file h/m.toml)
  endif()
  launch("${dir}" status out ${file}
         -x "CONNECT sio0:b out:~/connect-${from}.txt"
         -x "SET sio0:a connect=null|~/tap-${from}.txt"
         -x "SET CONSOLE log=~/log-${from}.txt"
         -x "BOARDS ADD hostbridge hb8 port=40 hostdir=~/x"
         -x "BOARDS ADD hostbridge hb9 port=42"
         -x "SET hb9 hostdir=~/x"
         -x "BOARDS ADD memory m9"
         -x "REGION ADD m9 type=rom at=E000 mount=~/a.rom"
         -x "CONFIG SAVE ~/saved-${from}.toml")
  if(NOT status EQUAL 0)
    fail("a typed ~ failed from ${from}/\n${out}")
  endif()
  foreach(f connect tap log)
    if(NOT EXISTS "${work}/home/${f}-${from}.txt")
      fail("a typed ~ from ${from}/ did not reach the home folder (${f})\n${out}")
    endif()
  endforeach()

  # What is saved has no `~`, so the saved file loads.
  file(READ "${work}/home/saved-${from}.toml" saved)
  string(REGEX MATCHALL "= \"[^\"\n]*~/[^\"\n]*\"" tildes "${saved}")
  if(tildes)
    fail("CONFIG SAVE wrote a ~ that the file cannot use: ${tildes}")
  endif()
  launch("${work}" status out home/saved-${from}.toml -x "SHOW hb8" -x "SHOW hb9")
  if(NOT status EQUAL 0)
    fail("the saved machine does not load\n${out}")
  endif()
  string(REGEX MATCHALL "hostdir_root +[^\n]*/home/x" roots "${out}")
  list(LENGTH roots n)
  if(NOT n EQUAL 2)
    fail("hostdir=~/x is not the home folder's x for both boards\n${out}")
  endif()
endforeach()

# ---- 3. BOARDS ADD roots a relative path at the machine's folder, as SET does ----
launch("${work}/top" status out h/m.toml
       -x "BOARDS ADD hostbridge hb9 port=40 hostdir=x" -x "SHOW hb9")
if(NOT out MATCHES "hostdir_root +[^\n]*/top/h/x")
  fail("BOARDS ADD ... hostdir=x does not start from the machine's folder\n${out}")
endif()

file(REMOVE_RECURSE "${work}")
message(STATUS "tilde: the home folder when typed, an ordinary character in a file.")
