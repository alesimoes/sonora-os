# The record folder at start (ADR-0204 amendment of 2026-11-15): one whose
# drive is not there leaves the engine starting in the sessions folder,
# saying so (stderr here; the same words go to clients as a Notice), and
# never makes the missing folders above it; one that can be used takes the
# start-up session and its take. Run with
# cmake -DENGINE=<path> -DDIR=<scratch dir> -P engine_record_folder_start.cmake.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}/home")
set(conf "${DIR}/engine-settings.conf")

file(WRITE "${conf}" "record_folder=${DIR}/unplugged/Takes\n")
execute_process(
  COMMAND ${CMAKE_COMMAND} -E env HOME=${DIR}/home
          "${ENGINE}" --backend fake --tracks 2 --arm-all --record 1 --no-memlock
          --settings-file "${conf}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  TIMEOUT 30)
message("${out}${err}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "exit status ${rc}: an unusable record folder must not stop the engine")
endif()
if(NOT err MATCHES "record folder ${DIR}/unplugged/Takes cannot be made")
  message(FATAL_ERROR "the fallback was not said, naming the folder")
endif()
if(NOT err MATCHES "this session is made in .* instead")
  message(FATAL_ERROR "the fallback did not say where the session went")
endif()
if(EXISTS "${DIR}/unplugged")
  message(FATAL_ERROR "the missing parent of the record folder was made")
endif()

file(MAKE_DIRECTORY "${DIR}/drive")
file(WRITE "${conf}" "record_folder=${DIR}/drive/Takes\n")
execute_process(
  COMMAND ${CMAKE_COMMAND} -E env HOME=${DIR}/home
          "${ENGINE}" --backend fake --tracks 2 --arm-all --record 1 --no-memlock
          --settings-file "${conf}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  TIMEOUT 30)
message("${out}${err}")
file(GLOB takes "${DIR}/drive/Takes/Untitled*/Audio Files/*.wav")
file(REMOVE_RECURSE "${DIR}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "exit status ${rc}: a usable record folder must start the engine")
endif()
if(err MATCHES "instead")
  message(FATAL_ERROR "a usable record folder was reported as unusable")
endif()
if(NOT takes)
  message(FATAL_ERROR "the start-up session's take is not in the record folder")
endif()
