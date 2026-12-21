# The measurement contract (plan finisher.role_rack, S0b): the report
# schema v1 and its grids, the validator, the Measurer / RoleProfiler
# interfaces and their fakes, and fake handlers for the proposed agent tools
# (docs/protocol/ssp/v1/proposed/). A library of its own so Learn, the Mix
# Assistant and the agent tools link the contract without the analysis
# passes. A1 adds the real measurer under src/measure/.
add_library(sonora_analyze_measure STATIC
  src/measure/report_read.cpp
  src/measure/report_write.cpp
  src/measure/measure_signal.cpp
  src/measure/measure_stats.cpp
  src/measure/measure_spectrum.cpp
  src/measure/measure_core.cpp
  src/measure/spectral_measurer.cpp
  src/measure/mix_role_profiler.cpp)
target_include_directories(sonora_analyze_measure PUBLIC include)
target_include_directories(sonora_analyze_measure PRIVATE src/measure)
# The real Measurer reads loudness and the FFT from common/dsp (A1).
target_link_libraries(sonora_analyze_measure PUBLIC sonora_json PRIVATE sonora_dsp)

# The CLI's shared file/section/JSON helpers; the cmd_*.cpp files come from
# the subcommand list in CMakeLists.txt.
target_sources(sonora-analyze PRIVATE app/measure_cli.cpp)
target_link_libraries(sonora-analyze PRIVATE sonora_analyze_measure)

add_executable(test_analyze_measure_contract tests/test_measure_contract.cpp)
target_link_libraries(test_analyze_measure_contract PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_contract COMMAND test_analyze_measure_contract)

add_executable(test_analyze_measure_tools tests/test_measure_tools.cpp)
target_link_libraries(test_analyze_measure_tools PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_tools
         COMMAND test_analyze_measure_tools ${CMAKE_SOURCE_DIR}/docs/protocol/ssp/v1/proposed ${CMAKE_SOURCE_DIR}/docs/protocol/ssp/v1)

# The real measurer on synthetic signals (pink noise, a sine at a band centre,
# correlated and anti-correlated stereo, a known-LUFS tone, an EQ-boosted pair,
# known sections), every report through the contract validator.
add_executable(test_analyze_measure_lib tests/test_measure_lib.cpp)
target_include_directories(test_analyze_measure_lib PRIVATE tests)
target_link_libraries(test_analyze_measure_lib PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_lib COMMAND test_analyze_measure_lib)

add_executable(test_analyze_measure_profile tests/test_measure_profile.cpp)
target_include_directories(test_analyze_measure_profile PRIVATE tests)
target_link_libraries(test_analyze_measure_profile PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_profile COMMAND test_analyze_measure_profile)

# The three subcommands end to end: WAV files in, JSON on stdout, exit codes.
add_executable(test_analyze_measure_cli tests/test_measure_cli.cpp)
target_include_directories(test_analyze_measure_cli PRIVATE tests)
target_link_libraries(test_analyze_measure_cli PRIVATE sonora_analyze_measure sonora_audiofile)
add_test(NAME analyze_measure_cli COMMAND test_analyze_measure_cli $<TARGET_FILE:sonora-analyze>)
