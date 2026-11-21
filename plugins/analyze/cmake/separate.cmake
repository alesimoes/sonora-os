# Source separation, `sonora-analyze separate` and `models --licences`
# (ADR-0328). Included by plugins/analyze/CMakeLists.txt after cmake/models.cmake;
# app/cmd_separate.cpp and app/cmd_models.cpp are picked up by the app loop there.
#
# The classical fallback (HPSS) is common/stems; the model backend runs through
# the ADR-0066 runner, which is ONNX Runtime only when SONORA_WITH_ONNX found it.
target_sources(sonora_analyze PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/../src/models/manifest_args.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/separation/hpss_backend.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/separation/model_backend.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/separation/rate_convert.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/separation/separation_report.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../src/separation/separation_select.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_LIST_DIR}/../src/separation)
target_link_libraries(sonora_analyze PUBLIC sonora_json PRIVATE sonora_stems sonora_dsp)

# The repository manifest beside the binary (like the mastering rules), so the
# commands find it without a flag; the install puts it in share/.
add_custom_command(TARGET sonora-analyze POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:sonora-analyze>/data/models
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/../native/models/manifest.json
          $<TARGET_FILE_DIR:sonora-analyze>/data/models/manifest.json)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../native/models/manifest.json
        DESTINATION share/sonora/analyze/models)

add_executable(test_analyze_separation ${CMAKE_CURRENT_LIST_DIR}/../tests/test_separation.cpp)
target_link_libraries(test_analyze_separation PRIVATE sonora_analyze sonora_sha256 sonora_dsp)
target_compile_definitions(test_analyze_separation PRIVATE
  SONORA_MANIFEST_PATH="${CMAKE_CURRENT_SOURCE_DIR}/../native/models/manifest.json")
add_test(NAME analyze_separation COMMAND test_analyze_separation)
set_tests_properties(analyze_separation PROPERTIES LABELS analyze)

# The commands are compiled into the tests so exit codes run without a subprocess.
add_executable(test_analyze_separate_cli
  ${CMAKE_CURRENT_LIST_DIR}/../tests/test_separate_cli.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../app/cmd_separate.cpp
  ${CMAKE_CURRENT_LIST_DIR}/../app/cmd_models.cpp)
target_include_directories(test_analyze_separate_cli PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../app)
target_link_libraries(test_analyze_separate_cli PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_sha256 sonora_dsp)
add_test(NAME analyze_separate_cli COMMAND test_analyze_separate_cli)
set_tests_properties(analyze_separate_cli PROPERTIES LABELS analyze)

if(SONORA_ONNX_FOUND)
  add_executable(test_analyze_separate_ort
    ${CMAKE_CURRENT_LIST_DIR}/../tests/test_separate_ort.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../app/cmd_separate.cpp)
  target_include_directories(test_analyze_separate_ort PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../app)
  target_link_libraries(test_analyze_separate_ort PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_sha256 sonora_dsp)
  add_test(NAME analyze_separate_ort COMMAND test_analyze_separate_ort)
  set_tests_properties(analyze_separate_ort PROPERTIES LABELS analyze)
endif()

sonora_analyze_cli_test(analyze_cli_separate_usage 2 "usage: sonora-analyze separate" separate)
sonora_analyze_cli_test(analyze_cli_models_usage 2 "usage: sonora-analyze models" models)
