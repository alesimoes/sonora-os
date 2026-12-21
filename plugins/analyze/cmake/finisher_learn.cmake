# Learn's measuring half (sonora/analyze/finisher_learn.h): a layer-1 role
# profile report, validated, reduced to the input of the Finisher's pure
# resolve (plugins/native/finisher, sonora_native_finisher_learn).
add_library(sonora_analyze_finisher_learn STATIC
  src/finisher_learn/finisher_learn.cpp
  src/finisher_learn/stored_target_profiler.cpp
  src/finisher_learn/learn_manifest.cpp
  src/finisher_learn/learn_tool.cpp)
target_include_directories(sonora_analyze_finisher_learn PUBLIC include)
target_link_libraries(sonora_analyze_finisher_learn PUBLIC sonora_analyze_measure sonora_native_finisher_learn sonora_json)

add_executable(test_analyze_finisher_learn tests/test_finisher_learn.cpp)
target_link_libraries(test_analyze_finisher_learn PRIVATE sonora_analyze_finisher_learn)
add_test(NAME analyze_finisher_learn COMMAND test_analyze_finisher_learn)

# `sonora-analyze finisher-learn` (plan finisher.role_rack L1): the tool step
# that reads role stems and writes learn_* values; the app/ file is added by
# the subcommand list in CMakeLists.txt.
target_link_libraries(sonora-analyze PRIVATE sonora_analyze_finisher_learn)

add_executable(test_analyze_finisher_learn_tool tests/test_finisher_learn_tool.cpp)
target_include_directories(test_analyze_finisher_learn_tool PRIVATE tests)
target_link_libraries(test_analyze_finisher_learn_tool PRIVATE sonora_analyze_finisher_learn)
add_test(NAME analyze_finisher_learn_tool COMMAND test_analyze_finisher_learn_tool)
