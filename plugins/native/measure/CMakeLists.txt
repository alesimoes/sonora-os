# The measurement harness (ADR-0011 §3.1): a library the processor suites
# use, and the sonora-dsp-measure executable (app/) that runs them.
# Edges: common/dsp, the SDK (§2.2), and common/json to read quality.json
# and write reports; that one is not in §2.2's table and is proposed in
# this PR. Golden files are 32-bit float WAVs read and written here, so
# common/audiofile (a BWF take writer) is not needed.
add_library(sonora_dsp_measure STATIC
  src/analysis.cpp
  src/calibrate.cpp
  src/check_level.cpp
  src/checks.cpp
  src/drive.cpp
  src/render.cpp
  src/signals.cpp
  src/spice.cpp
  src/spice_circuit.cpp
  src/spice_fet.cpp
  src/spice_noise.cpp
  src/spice_opto.cpp
  src/suite.cpp
  src/wav.cpp
)
target_include_directories(sonora_dsp_measure PUBLIC include)
target_link_libraries(sonora_dsp_measure PUBLIC sonora_native_sdk sonora_dsp sonora_json)
# measure::sanitized_build() (the root CMakeLists.txt sets SONORA_SANITIZED).
if(SONORA_SANITIZED)
  target_compile_definitions(sonora_dsp_measure PRIVATE SONORA_SANITIZED=1)
else()
  target_compile_definitions(sonora_dsp_measure PRIVATE SONORA_SANITIZED=0)
endif()

# The time-bar policy itself: held in an uninstrumented build, reported under
# a sanitizer, correctness held in both.
add_executable(test_measure_time_bars tests/test_time_bars.cpp)
target_link_libraries(test_measure_time_bars PRIVATE sonora_dsp_measure)
add_test(NAME measure_time_bars
  COMMAND test_measure_time_bars ${CMAKE_CURRENT_SOURCE_DIR}/tests/time_bars_quality.json)

file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/dsp-reports)

# One ctest per processor: its suite against its quality.json and golden
# files, writing build/dsp-reports/<name>.json. CPU is not measured here:
# shared CI runners say nothing about the reference machine (§3.5).
# TIMING: the suite holds a wall-clock bar timed sequentially (a worst block
# against a period, or against a quiet run measured before it), so it runs
# alone under `ctest -j` (RUN_SERIAL) and carries the "timing" label. The
# interleaved ratio every suite holds (check_denormals) needs neither.
function(sonora_native_quality_test name)
  cmake_parse_arguments(_q "TIMING" "" "" ${ARGN})
  add_test(NAME native_${name}
    COMMAND sonora-dsp-measure --processor ${name}
            --quality ${CMAKE_CURRENT_SOURCE_DIR}/quality.json
            --golden ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden
            --report ${CMAKE_BINARY_DIR}/dsp-reports)
  if(_q_TIMING)
    set_property(TEST native_${name} PROPERTY RUN_SERIAL TRUE)
    set_property(TEST native_${name} APPEND PROPERTY LABELS timing)
  endif()
endfunction()

# The drive harness and the colour plugins' default-mode bars (plan
# plugins.valve_drive, slice H): the processors' libraries are linked by name,
# they are defined later in the tree. One suite, four processors, reports in
# build/dsp-reports/valve_harness_<name>.json. A case that fails today in the
# default mode is a printed "KNOWN FAILING until PR-n" line, never a red test.
add_executable(test_valve_harness tests/test_valve_harness.cpp)
target_link_libraries(test_valve_harness PRIVATE sonora_dsp_measure
  sonora_native_tube sonora_native_saturator sonora_native_tape sonora_native_mixbus)
add_test(NAME native_valve_harness
  COMMAND test_valve_harness ${CMAKE_BINARY_DIR}/dsp-reports
          ${CMAKE_CURRENT_SOURCE_DIR}/../tube/quality.json
          ${CMAKE_CURRENT_SOURCE_DIR}/../saturator/quality.json
          ${CMAKE_CURRENT_SOURCE_DIR}/../tape/quality.json
          ${CMAKE_CURRENT_SOURCE_DIR}/../mixbus/quality.json)
