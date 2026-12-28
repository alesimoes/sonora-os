# Kits for AS Drum Trigger (ADR-0400). `drum-kit import` is complete; the
# extractor (analyze, audition, build) adds its sources and tests here.
target_link_libraries(sonora-analyze PRIVATE sonora_drumkit_import)

function(sonora_drum_kit_cli_test name rc text)
  sonora_analyze_cli_test(${name} ${rc} "${text}" drum-kit ${ARGN})
  set_property(TEST ${name} PROPERTY LABELS analyze)
endfunction()
sonora_drum_kit_cli_test(analyze_cli_drum_kit_usage 2 "usage: sonora-analyze drum-kit import")
sonora_drum_kit_cli_test(analyze_cli_drum_kit_import_usage 2 "usage: sonora-analyze drum-kit import" import --name x)
sonora_drum_kit_cli_test(analyze_cli_drum_kit_import_missing 1 "nothing-here.wav"
  import --name x --snare nothing-here.wav --out ${CMAKE_CURRENT_BINARY_DIR}/never.askit)
sonora_drum_kit_cli_test(analyze_cli_drum_kit_analyze_stub 1 "drum-kit analyze: not implemented" analyze)
