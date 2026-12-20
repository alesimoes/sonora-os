# The measurement contract (plan finisher.role_rack, S0b): the report
# schema v1 and its grids, the validator, the Measurer / RoleProfiler
# interfaces and their fakes, and fake handlers for the proposed agent tools
# (docs/protocol/ssp/v1/proposed/). A library of its own so Learn, the Mix
# Assistant and the agent tools link the contract without the analysis
# passes. A1 adds the real measurer under src/measure/.
add_library(sonora_analyze_measure STATIC
  src/measure/report_read.cpp
  src/measure/report_write.cpp)
target_include_directories(sonora_analyze_measure PUBLIC include)
target_link_libraries(sonora_analyze_measure PUBLIC sonora_json)

add_executable(test_analyze_measure_contract tests/test_measure_contract.cpp)
target_link_libraries(test_analyze_measure_contract PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_contract COMMAND test_analyze_measure_contract)

add_executable(test_analyze_measure_tools tests/test_measure_tools.cpp)
target_link_libraries(test_analyze_measure_tools PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_tools
         COMMAND test_analyze_measure_tools ${CMAKE_SOURCE_DIR}/docs/protocol/ssp/v1/proposed)
