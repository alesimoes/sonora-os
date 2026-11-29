# The Finisher's tips engine (sonora/analyze/finisher_tips.h): snapshots of
# the master's and the tracks' Finisher telemetry in, prioritised
# suggestions out. A library of its own, apart from sonora_analyze, so the
# interface links only this and the profile data (no analysis pass, no
# ONNX). The rules (data/finisher_tips.json) are compiled in as bytes, so
# the interface needs no file beside it; edited data re-runs CMake.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/data/finisher_tips.json _tips_hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," FINISHER_TIPS_BYTES "${_tips_hex}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/finisher_tips.json)
configure_file(src/finisher_tips/embedded_rules.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/finisher_tips_rules.cpp @ONLY)

add_library(sonora_analyze_finisher_tips STATIC
  src/finisher_tips/tips.cpp
  src/finisher_tips/tip_rules.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/finisher_tips_rules.cpp)
target_include_directories(sonora_analyze_finisher_tips PUBLIC include)
target_link_libraries(sonora_analyze_finisher_tips PUBLIC sonora_native_finisher_data sonora_json)

# Without audio: rules as data, blame, the track's own tips, ordering, the
# two languages, refusals, a snapshot from telemetry values.
add_executable(test_analyze_finisher_tips tests/test_finisher_tips.cpp)
target_link_libraries(test_analyze_finisher_tips PRIVATE sonora_analyze_finisher_tips)
target_compile_definitions(test_analyze_finisher_tips PRIVATE
  FINISHER_TIPS_JSON="${CMAKE_CURRENT_SOURCE_DIR}/data/finisher_tips.json")
add_test(NAME analyze_finisher_tips COMMAND test_analyze_finisher_tips)
