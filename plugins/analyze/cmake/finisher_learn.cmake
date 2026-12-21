# Learn's measuring half (sonora/analyze/finisher_learn.h): a layer-1 role
# profile report, validated, reduced to the input of the Finisher's pure
# resolve (plugins/native/finisher, sonora_native_finisher_learn).
add_library(sonora_analyze_finisher_learn STATIC src/finisher_learn/finisher_learn.cpp)
target_include_directories(sonora_analyze_finisher_learn PUBLIC include)
target_link_libraries(sonora_analyze_finisher_learn PUBLIC sonora_analyze_measure sonora_native_finisher_learn)

add_executable(test_analyze_finisher_learn tests/test_finisher_learn.cpp)
target_link_libraries(test_analyze_finisher_learn PRIVATE sonora_analyze_finisher_learn)
add_test(NAME analyze_finisher_learn COMMAND test_analyze_finisher_learn)
