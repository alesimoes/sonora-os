# The Master Assistant (ADR-0318): diagnosis, chain search, verification and
# the command. Included from plugins/analyze/CMakeLists.txt after tonematch,
# whose renderer, CMA-ES and test helper it reuses (generalised, not copied).
# app/cmd_master.cpp replaces its stub by existing.
target_sources(sonora_analyze PRIVATE
  src/master/master_analyser.cpp
  src/master/master_curve.cpp
  src/master/master_excerpt.cpp
  src/master/master_notes.cpp
  src/master/master_pipeline.cpp
  src/master/master_renderer.cpp
  src/master/master_rules_seed.cpp
  src/master/master_searcher.cpp
  src/master/master_space.cpp)
# The pass's own headers, reachable by name, not part of the contract.
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/master)
# The renderer drives the processors a Master can hold, as the host does.
find_package(Threads REQUIRED)
target_link_libraries(sonora_analyze PUBLIC sonora_native_multiband sonora_native_imager Threads::Threads)

sonora_tonematch_test(master_analysis test_master_analysis.cpp)
target_compile_definitions(test_analyze_master_analysis PRIVATE
  RULES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json")
# One executable, one ctest entry per case (the argument): each takes seconds
# of real rendering, and together they would pass the minute a suite may take.
add_executable(test_analyze_master_search tests/test_master_search.cpp)
target_include_directories(test_analyze_master_search PRIVATE tests)
target_link_libraries(test_analyze_master_search PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp)
foreach(_case 1 2 3 4 5 6 7 determinism cancel)
  add_test(NAME analyze_master_search_${_case} COMMAND test_analyze_master_search ${_case})
  set_tests_properties(analyze_master_search_${_case} PROPERTIES LABELS analyze)
endforeach()
# The rule table is the search's second seed: the tests load the shipped file.
target_compile_definitions(test_analyze_master_search PRIVATE
  RULES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json")
# The plan bar of PR-D, one ctest entry per case (the argument, as above);
# `long4` (the full budget on 4-minute mixes) is run by hand, not a ctest entry.
add_executable(test_analyze_master_search_bar tests/test_master_search_bar.cpp)
target_include_directories(test_analyze_master_search_bar PRIVATE tests)
target_link_libraries(test_analyze_master_search_bar PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp)
target_compile_definitions(test_analyze_master_search_bar PRIVATE
  RULES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json")
foreach(_case space rules_seed fake_seed fake_race wide work dense_apply)
  add_test(NAME analyze_master_search_bar_${_case} COMMAND test_analyze_master_search_bar ${_case})
  set_tests_properties(analyze_master_search_bar_${_case} PROPERTIES LABELS analyze)
endforeach()
# When the search ends, what it prunes, and the low end (a fake world, no audio).
sonora_tonematch_test(master_search_stop test_master_search_stop.cpp)
# The Master CPU table equals the processors' quality.json (master_cpu.h).
sonora_tonematch_test(master_cpu test_master_cpu.cpp)
target_compile_definitions(test_analyze_master_cpu PRIVATE NATIVE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../native")
sonora_tonematch_test(master_plan test_master_plan.cpp)
# The command's source is compiled into its test (as tonematch's).
sonora_tonematch_test(master_command test_master_command.cpp app/cmd_master.cpp)
target_include_directories(test_analyze_master_command PRIVATE app)
target_compile_definitions(test_analyze_master_command PRIVATE
  RULES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/data/mastering_rules.json")

# The binary's own messages with the exit code.
sonora_analyze_cli_test(analyze_cli_master_usage 2 "usage: sonora-analyze master" master)
sonora_analyze_cli_test(analyze_cli_master_target 2 "custom target out of range" master mix.wav --target-lufs -40)
sonora_analyze_cli_test(analyze_cli_master_missing 1 "nothing.wav" master nothing.wav --quick)
