# The Guitar Rebuild pass (ADR-0379): fine-resolution analysis, the closed-loop
# solver against the real offline render, and the contract's JSON. Included
# from plugins/analyze/CMakeLists.txt after cmake/tonematch.cmake, whose
# renderer and isolation it reuses. app/cmd_guitar_rebuild.cpp replaces its
# stub by existing.
target_sources(sonora_analyze PRIVATE
  src/guitar_rebuild/gr_audio.cpp
  src/guitar_rebuild/gr_curves.cpp
  src/guitar_rebuild/gr_fine.cpp
  src/guitar_rebuild/gr_limits_report.cpp
  src/guitar_rebuild/gr_match.cpp
  src/guitar_rebuild/gr_metrics.cpp
  src/guitar_rebuild/gr_pipeline.cpp
  src/guitar_rebuild/gr_reference.cpp
  src/guitar_rebuild/gr_render_files.cpp
  src/guitar_rebuild/gr_render.cpp
  src/guitar_rebuild/gr_solver.cpp
  src/guitar_rebuild/gr_wide.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/guitar_rebuild)
# The proposal is the contract's type and its JSON (contracts/api, plain data
# over common/base only; tools/module-deps.allow). A forward reference: the
# root adds contracts/api after this directory.
target_link_libraries(sonora_analyze PUBLIC sonora_api sonora_spectral_match)

# Named dsp_*: the nightly's `ctest -R 'dsp_|native_'` and the CI's SONORA_DSP_QUICK
# run find them. Linux-only like the module (common/model), so not in
# `sonora_portable`. All offline and sample-count driven: no wall clock.
function(sonora_guitar_rebuild_test name source)
  add_executable(dsp_guitar_rebuild_${name} tests/${source} ${ARGN})
  target_include_directories(dsp_guitar_rebuild_${name} PRIVATE tests)
  target_link_libraries(dsp_guitar_rebuild_${name} PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp sonora_api)
  add_test(NAME dsp_guitar_rebuild_${name} COMMAND dsp_guitar_rebuild_${name})
  set_tests_properties(dsp_guitar_rebuild_${name} PROPERTIES LABELS "analyze;dsp")
endfunction()
sonora_guitar_rebuild_test(metrics test_guitar_rebuild_metrics.cpp)
sonora_guitar_rebuild_test(fine test_guitar_rebuild_fine.cpp)
sonora_guitar_rebuild_test(reference test_guitar_rebuild_reference.cpp)
sonora_guitar_rebuild_test(solver test_guitar_rebuild_solver.cpp)
sonora_guitar_rebuild_test(full_range test_guitar_rebuild_full_range.cpp)
sonora_guitar_rebuild_test(command test_guitar_rebuild_command.cpp app/cmd_guitar_rebuild.cpp)
target_include_directories(dsp_guitar_rebuild_command PRIVATE app)

add_test(NAME analyze_cli_guitar_rebuild_usage COMMAND sh -c "${_sonora_analyze_expect}" $<TARGET_FILE:sonora-analyze> guitar-rebuild)
set_tests_properties(analyze_cli_guitar_rebuild_usage PROPERTIES LABELS analyze
  ENVIRONMENT "EXPECT_RC=2;EXPECT_TEXT=usage: sonora-analyze guitar-rebuild")
