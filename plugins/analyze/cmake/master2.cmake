# The Master button of AS Mastering (ADR-0389 section 10): measures, rules,
# the render that finds the loudness, the report and the command.
target_sources(sonora_analyze PRIVATE
  src/master2/decide.cpp
  src/master2/measure.cpp
  src/master2/reason_text.cpp
  src/master2/report.cpp
  src/master2/run.cpp
  src/master2/spectrum.cpp)
target_link_libraries(sonora_analyze PUBLIC sonora_native_mastering2)

sonora_tonematch_test(master2_rules test_master2_rules.cpp)
sonora_tonematch_test(master2_run test_master2_run.cpp app/cmd_master2.cpp app/master2_codec.cpp)
target_include_directories(test_analyze_master2_run PRIVATE app)

sonora_analyze_cli_test(analyze_cli_master2_usage 2 "usage: sonora-analyze master2" master2)
sonora_analyze_cli_test(analyze_cli_master2_target 2 "out of range" master2 mix.wav --target-lufs -40)
sonora_analyze_cli_test(analyze_cli_master2_missing 1 "nothing.wav" master2 nothing.wav)
