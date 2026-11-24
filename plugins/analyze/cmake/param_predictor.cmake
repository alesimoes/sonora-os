# The tone parameter predictor (ADR-0310): the warm-start seam, its fakes and
# the contract test, plus the ONNX predictor runtime and its CLI glue. The
# runtime goes through the manifest's ModelRunner (cmake/models.cmake), so it
# builds with or without ONNX Runtime; without it the stub runner refuses to
# open a model and the search runs unchanged. Included from
# plugins/analyze/CMakeLists.txt after models.cmake and tonematch.cmake.
add_executable(test_analyze_param_predictor_contract tests/test_param_predictor_contract.cpp)
target_link_libraries(test_analyze_param_predictor_contract PRIVATE sonora_analyze)
add_test(NAME analyze_param_predictor_contract COMMAND test_analyze_param_predictor_contract)
set_tests_properties(analyze_param_predictor_contract PROPERTIES LABELS analyze)

target_sources(sonora_analyze PRIVATE
  src/predictor/param_predictor_ort.cpp
  src/predictor/warm_start_cli.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/predictor)

# The runtime without ONNX Runtime (a scripted runner), the real searcher
# reading the warm start, and (only with ONNX Runtime) the parity test on a
# hand-encoded graph. sonora_tonematch_test labels them `analyze`.
sonora_tonematch_test(predictor_ort test_predictor_ort.cpp)
target_link_libraries(test_analyze_predictor_ort PRIVATE sonora_sha256)
sonora_tonematch_test(tonematch_warm_start test_tonematch_warm_start.cpp)
target_link_libraries(test_analyze_tonematch_warm_start PRIVATE sonora_sha256)
if(SONORA_ONNX_FOUND)
  sonora_tonematch_test(predictor_ort_parity test_predictor_ort_parity.cpp)
  target_link_libraries(test_analyze_predictor_ort_parity PRIVATE sonora_sha256)
endif()
