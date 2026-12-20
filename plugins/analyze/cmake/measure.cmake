# The measurement contract (plan finisher.role_rack, S0b): the report
# schema v1, its validator, the Measurer / RoleProfiler interfaces and their
# fakes. A library of its own so Learn, the Mix Assistant and the agent tools
# link the contract without the analysis passes. A1 adds the real measurer
# under src/measure/.
add_library(sonora_analyze_measure STATIC src/measure/measure_report.cpp)
target_include_directories(sonora_analyze_measure PUBLIC include)
target_link_libraries(sonora_analyze_measure PUBLIC sonora_json)

add_executable(test_analyze_measure_contract tests/test_measure_contract.cpp)
target_link_libraries(test_analyze_measure_contract PRIVATE sonora_analyze_measure)
add_test(NAME analyze_measure_contract COMMAND test_analyze_measure_contract)
