# The Preferences file at start (ADR-0204): a value out of range stops
# sonora-engine before it opens anything, naming the file and the value; a
# valid file starts it. Run with
# cmake -DENGINE=<path> -DDIR=<scratch dir> -P engine_settings_refusal.cmake.
# --no-memlock: a CI runner's locked-memory limit would otherwise refuse the
# valid run for a reason that is not under test.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
set(conf "${DIR}/engine-settings.conf")

file(WRITE "${conf}" "autosave_interval_s=60\nbackup_count=5000\n")
execute_process(
  COMMAND "${ENGINE}" --backend fake --dir "${DIR}/session" --tracks 2 --arm-all
          --record 1 --no-memlock --settings-file "${conf}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  TIMEOUT 30)
message("${out}${err}")
if(NOT rc EQUAL 2)
  message(FATAL_ERROR "exit status ${rc}: want 2, a refused start")
endif()
if(NOT err MATCHES "engine-settings.conf: backup count 5000 is outside 0 \\(none\\) to 1000")
  message(FATAL_ERROR "the refusal did not name the file and the value")
endif()
if(EXISTS "${DIR}/session")
  message(FATAL_ERROR "the refused engine made its session folder")
endif()

file(WRITE "${conf}" "autosave_interval_s=0\nbackup_count=3\nautomatch_ms=400\n")
execute_process(
  COMMAND "${ENGINE}" --backend fake --dir "${DIR}/session" --tracks 2 --arm-all
          --record 1 --no-memlock --settings-file "${conf}"
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err
  TIMEOUT 30)
message("${out}${err}")
file(REMOVE_RECURSE "${DIR}")
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "exit status ${rc}: a valid file must start the engine")
endif()
