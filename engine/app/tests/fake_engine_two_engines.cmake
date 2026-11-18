# Two sonora-engine --backend fake started together on one session folder:
# one records, the other is refused with a reason. Without the folder lock
# the second ran crash recovery over the first one's open takes. --record
# opens no control socket, so the socket cannot be what refuses it. Run with
# cmake -DENGINE=<path> -DDIR=<scratch dir> -P fake_engine_two_engines.cmake.
#
# Two COMMANDs make a pipeline, so both start at once; each records for 3 s,
# far longer than either takes to reach the lock. Each writes to its own
# log, so the one refused first closing the pipe cannot SIGPIPE the other.
# --settings-file "": the defaults, not the user's engine-settings.conf (a
# capture device named there is absent on CI and on other hosts).
# --no-memlock: what is under test is the folder lock, and a CI runner's
# locked-memory limit would otherwise refuse both engines and skip it.
file(REMOVE_RECURSE "${DIR}")
file(REMOVE "${DIR}.a.log" "${DIR}.b.log")
set(run "\"$0\" --backend fake --dir \"$1\" --tracks 2 --arm-all --record 3 --no-memlock --settings-file \"\" >\"$2\" 2>&1")
execute_process(
  COMMAND sh -c "${run}" "${ENGINE}" "${DIR}" "${DIR}.a.log"
  COMMAND sh -c "${run}" "${ENGINE}" "${DIR}" "${DIR}.b.log"
  RESULTS_VARIABLE rcs
  TIMEOUT 30)
file(READ "${DIR}.a.log" a)
file(READ "${DIR}.b.log" b)
message("${a}")
message("${b}")
file(REMOVE_RECURSE "${DIR}")
file(REMOVE "${DIR}.a.log" "${DIR}.b.log")
list(SORT rcs)
if(NOT rcs STREQUAL "0;1")
  message(FATAL_ERROR "exit statuses ${rcs}: want one engine to record and one refused")
endif()
if(NOT "${a}${b}" MATCHES "another engine is using [^\n]*; one session takes one engine")
  message(FATAL_ERROR "the refused engine did not say why")
endif()
# Two tracks recorded; the inputs are the engine's capacity (ADR-0271), so
# all 18 of the fake interface's channels are connected.
if(NOT "${a}${b}" MATCHES "RESULT files=2 connected=18 ")
  message(FATAL_ERROR "the engine that held the folder did not record")
endif()
