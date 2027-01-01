# THE VIDEO RECORDER: tools/record.cpp makes the frames and the sound of a guest, the same
# ones each time.
#
# A frame is checked by its SIZE and by comparison with other frames, and not by a stored
# picture. What a board draws is the unit tests' business (tests/framecheck.h). This asks if
# the recorder took the right number of frames, at the right times, and if the sound is there.
#
# Expects: -DRECORD=<altair_record> -DSRC=<source dir> -DWORK=<scratch dir>

cmake_minimum_required(VERSION 3.20)

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(record status_var out_var)
  execute_process(COMMAND "${RECORD}" ${ARGN}
                  WORKING_DIRECTORY "${WORK}"
                  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out TIMEOUT 60)
  set(${status_var} "${rc}" PARENT_SCOPE)
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(expect_size file want)
  file(SIZE "${file}" got)
  if(NOT got EQUAL want)
    message(FATAL_ERROR "${file}: ${got} bytes, and it must have ${want}")
  endif()
endfunction()

# Frame `n` of a video, as hex digits.
function(frame out_var file bytes n)
  math(EXPR at "${bytes} * ${n}")
  file(READ "${file}" hex OFFSET ${at} LIMIT ${bytes} HEX)
  set(${out_var} "${hex}" PARENT_SCOPE)
endfunction()

# ---- sol20: the picture, and that two runs are the same ----
foreach(run a b)
  record(rc out sol20 C000 1 ${run})
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "sol20: status ${rc}\n${out}")
  endif()
endforeach()

math(EXPR vdm "512 * 208 * 3")
math(EXPR want "${vdm} * 60")
expect_size("${WORK}/a/video.rgb" ${want})

foreach(f video.rgb sound.wav)
  file(SHA256 "${WORK}/a/${f}" one)
  file(SHA256 "${WORK}/b/${f}" two)
  if(NOT one STREQUAL two)
    message(FATAL_ERROR "sol20: two runs gave a different ${f}")
  endif()
endforeach()

# The VDM-1's cursor changes each half second of host time, which the recorder makes from its
# frame count. So the cursor is different in frames 20 and 50, and the same in 20 and 25.
frame(f20 "${WORK}/a/video.rgb" ${vdm} 20)
frame(f25 "${WORK}/a/video.rgb" ${vdm} 25)
frame(f50 "${WORK}/a/video.rgb" ${vdm} 50)
if(NOT f20 STREQUAL f25)
  message(FATAL_ERROR "sol20: frames 20 and 25 are different, and nothing changed")
endif()
if(f20 STREQUAL f50)
  message(FATAL_ERROR "sol20: the cursor did not blink between frames 20 and 50")
endif()

# zsh takes a bare `*` as a file pattern, so the filter in the command must be in quotes.
if(NOT out MATCHES "-vf \"scale=[^\"]*\"")
  message(FATAL_ERROR "sol20: the ffmpeg command has a filter with no quotes\n${out}")
endif()

# ---- edacvs: the sound. The tone starts after a quarter of a second. ----
set(media "${SRC}/tests/media/record")
record(rc out "${media}/tone.toml" 0100 1 tone "${media}/TONE.HEX")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "tone: status ${rc}\n${out}")
endif()

# 48000 samples of 2 bytes, after a header of 44.
expect_size("${WORK}/tone/sound.wav" 96044)
file(READ "${WORK}/tone/sound.wav" before OFFSET 44 LIMIT 19200 HEX)      # 0 to 0.2 s
file(READ "${WORK}/tone/sound.wav" after OFFSET 48044 LIMIT 48000 HEX)    # 0.5 to 1 s
if(before MATCHES "[1-9a-f]")
  message(FATAL_ERROR "tone: there is sound before the program makes any")
endif()
if(NOT after MATCHES "[1-9a-f]")
  message(FATAL_ERROR "tone: the sound is missing\n${out}")
endif()

# The program changes the color of the screen when the tone starts, at frame 15.
math(EXPR vdp "284 * 243 * 3")
math(EXPR want "${vdp} * 60")
expect_size("${WORK}/tone/video.rgb" ${want})
frame(f10 "${WORK}/tone/video.rgb" ${vdp} 10)
frame(f20 "${WORK}/tone/video.rgb" ${vdp} 20)
if(f10 STREQUAL f20)
  message(FATAL_ERROR "tone: the color of the screen did not change")
endif()

# ---- what it refuses ----
record(rc out altmon F800 0.1 none)
if(NOT rc EQUAL 1 OR NOT out MATCHES "no board drew a picture")
  message(FATAL_ERROR "altmon has no video board: status ${rc}\n${out}")
endif()
record(rc out altmon F800 0.1 none "${WORK}/missing.hex")
if(NOT rc EQUAL 1 OR NOT out MATCHES "cannot open")
  message(FATAL_ERROR "a HEX file that is not there: status ${rc}\n${out}")
endif()
record(rc out sol20 C000)
if(NOT rc EQUAL 2 OR NOT out MATCHES "usage:")
  message(FATAL_ERROR "too few arguments: status ${rc}\n${out}")
endif()

message(STATUS "record: the frames and the sound are right")
