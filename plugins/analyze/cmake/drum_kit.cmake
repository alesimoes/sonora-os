# Kits for AS Drum Trigger (ADR-0400): `drum-kit import`, and the extractor
# behind analyze, audition and build.
set(_drum_kit ${CMAKE_CURRENT_LIST_DIR}/../src/drum_kit)
target_sources(sonora_analyze PRIVATE
  ${_drum_kit}/analyze.cpp
  ${_drum_kit}/build.cpp
  ${_drum_kit}/composite.cpp
  ${_drum_kit}/cut.cpp
  ${_drum_kit}/detect.cpp
  ${_drum_kit}/kit_audio.cpp
  ${_drum_kit}/piece_separator.cpp
  ${_drum_kit}/score.cpp)
target_include_directories(sonora_analyze PUBLIC ${_drum_kit})
target_link_libraries(sonora_analyze PUBLIC sonora_drumkit PRIVATE sonora_audiofile sonora_dsp)

target_sources(sonora-analyze PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../app/drum_kit_extract_cli.cpp)
target_link_libraries(sonora-analyze PRIVATE sonora_drumkit_import)

foreach(_area detect composite score command)
  add_executable(test_analyze_drum_kit_${_area} ${CMAKE_CURRENT_LIST_DIR}/../tests/test_drum_kit_${_area}.cpp)
  target_include_directories(test_analyze_drum_kit_${_area} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../tests)
  target_link_libraries(test_analyze_drum_kit_${_area} PRIVATE sonora_analyze sonora_audiofile sonora_dsp)
  add_test(NAME dsp_drum_kit_${_area} COMMAND test_analyze_drum_kit_${_area})
  set_tests_properties(dsp_drum_kit_${_area} PROPERTIES LABELS analyze)
endforeach()

function(sonora_drum_kit_cli_test name rc text)
  sonora_analyze_cli_test(${name} ${rc} "${text}" drum-kit ${ARGN})
  set_property(TEST ${name} PROPERTY LABELS analyze)
endfunction()
sonora_drum_kit_cli_test(analyze_cli_drum_kit_usage 2 "usage: sonora-analyze drum-kit import")
sonora_drum_kit_cli_test(analyze_cli_drum_kit_import_usage 2 "usage: sonora-analyze drum-kit import" import --name x)
sonora_drum_kit_cli_test(analyze_cli_drum_kit_import_missing 1 "nothing-here.wav"
  import --name x --snare nothing-here.wav --out ${CMAKE_CURRENT_BINARY_DIR}/never.askit)
sonora_drum_kit_cli_test(analyze_cli_drum_kit_analyze_usage 2 "usage: sonora-analyze drum-kit import" analyze)
sonora_drum_kit_cli_test(analyze_cli_drum_kit_build_missing 1 "nothing-here.json"
  build --hits nothing-here.json --name x --out ${CMAKE_CURRENT_BINARY_DIR}/never.askit)
