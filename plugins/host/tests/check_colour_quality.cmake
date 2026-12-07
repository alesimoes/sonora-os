# cmake -DHOST=... -DBUNDLE=... -DCID=vst3:<32 hex> -DHEADER=colour_quality_ids.h -P
# Probes one colour bundle: its class id is in the header's row, and the
# ParamID of that row is its Quality, with four steps and "off" last, so the
# normalised 1.0 the migration writes is off.
# Regexes, not string(JSON): the tree's minimum CMake is 3.16.
execute_process(COMMAND ${HOST} --probe ${CID} --bundle ${BUNDLE}
                OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "probe of ${CID} failed (${rc}):\n${out}")
endif()
file(READ ${HEADER} h)
string(REPLACE "vst3:" "" cid "${CID}")

# A row ends "<stereo cid>", "<mono cid>", <ParamID>}.
if(NOT h MATCHES "\"${cid}\"(, \"[0-9A-F]+\")?, ([0-9]+)}")
  message(FATAL_ERROR "class id ${cid} is not in colour_quality_ids.h")
endif()
set(id ${CMAKE_MATCH_2})

if(NOT out MATCHES "\"key\":\"${id}\",\"symbol\":\"Quality\"[^}]*\"steps\":4,\"labels\":\\[([^]]*)\\]")
  message(FATAL_ERROR "ParamID ${id} is not a four-step Quality in:\n${out}")
endif()
if(NOT CMAKE_MATCH_1 MATCHES "\"off \\(no latency\\)\"$")
  message(FATAL_ERROR "Quality's last label is not off: ${CMAKE_MATCH_1}")
endif()
message(STATUS "${cid}: Quality is ParamID ${id}, off last, as colour_quality_ids.h")
