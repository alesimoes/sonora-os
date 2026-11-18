# cmake -DHOST=... -DBUNDLE=... -DCID=vst3:<32 hex> -DHEADER=tuner_vst3.h -P
# Probes one tuner bundle and checks tuner_vst3.h against what the plugin's
# own controller reports: the class id, the Key and Scale ParamIDs, their
# step counts (normalised = plain / max), and the labels the controller gives
# the values the session key sends (Key 9 is "A", Scale 1 "major", 2 "minor";
# the host asks for label k at normalised k / max, vst3_host.cpp).
# Regexes, not string(JSON): the tree's minimum CMake is 3.16.
execute_process(COMMAND ${HOST} --probe ${CID} --bundle ${BUNDLE}
                OUTPUT_VARIABLE out RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "probe of ${CID} failed (${rc}):\n${out}")
endif()
file(READ ${HEADER} h)

string(REPLACE "vst3:" "" cid "${CID}")
string(FIND "${h}" "\"${cid}\"" at)
if(at EQUAL -1)
  message(FATAL_ERROR "class id ${cid} is not in tuner_vst3.h")
endif()

function(header_value name out_var)
  if(NOT h MATCHES "${name} = ([0-9]+)")
    message(FATAL_ERROR "${name} not found in tuner_vst3.h")
  endif()
  set(${out_var} ${CMAKE_MATCH_1} PARENT_SCOPE)
endfunction()

# ParamID `id` must be titled `title`, take max + 1 steps, and name value
# `plain` `label`.
function(check_param id title max plain label)
  if(NOT out MATCHES "\"key\":\"${id}\",\"symbol\":\"${title}\"[^}]*\"steps\":([0-9]+),\"labels\":\\[([^]]*)\\]")
    message(FATAL_ERROR "ParamID ${id} is not ${title} in:\n${out}")
  endif()
  set(steps ${CMAKE_MATCH_1})
  set(raw "${CMAKE_MATCH_2}")
  math(EXPR want "${max} + 1")
  if(NOT steps EQUAL want)
    message(FATAL_ERROR "${title}: ${steps} steps, tuner_vst3.h says max ${max}")
  endif()
  string(REPLACE "\",\"" ";" labels "${raw}")
  string(REPLACE "\"" "" labels "${labels}")
  list(GET labels ${plain} got)
  if(NOT got STREQUAL label)
    message(FATAL_ERROR "${title} ${plain}/${max} reads \"${got}\", not \"${label}\"")
  endif()
endfunction()

header_value(kKeyParamId key_id)
header_value(kScaleParamId scale_id)
header_value(kKeyMax key_max)
header_value(kScaleMax scale_max)
check_param(${key_id} Key ${key_max} 9 A)
check_param(${scale_id} Scale ${scale_max} 1 major)
check_param(${scale_id} Scale ${scale_max} 2 minor)
message(STATUS "${cid}: Key ${key_id} (0..${key_max}), Scale ${scale_id} (0..${scale_max}) as tuner_vst3.h")
