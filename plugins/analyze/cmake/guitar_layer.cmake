# AS Guitar Layer (ADR-0381): note detection on a distorted guitar, the clean
# plucked layer (common/pluck) shaped toward a target with the fizz rule, and
# the render's files. Included from plugins/analyze/CMakeLists.txt;
# app/cmd_guitar_layer.cpp replaces its stub by existing. Never on an audio
# thread.
target_sources(sonora_analyze PRIVATE
  src/guitar_layer/gl_articulation.cpp
  src/guitar_layer/gl_audio.cpp
  src/guitar_layer/gl_detect.cpp
  src/guitar_layer/gl_filters.cpp
  src/guitar_layer/gl_onsets.cpp
  src/guitar_layer/gl_pitch.cpp
  src/guitar_layer/gl_render.cpp
  src/guitar_layer/gl_render_files.cpp
  src/guitar_layer/gl_shape.cpp
  src/guitar_layer/gl_spectrum.cpp
  src/guitar_layer/gl_synth.cpp)
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/guitar_layer)
target_link_libraries(sonora_analyze PUBLIC sonora_api sonora_pluck sonora_pitch PRIVATE sonora_audiofile sonora_dsp)

# Named dsp_*: the nightly's `ctest -R 'dsp_|native_'` and the CI's
# SONORA_DSP_QUICK run find them. Linux-only like the module (common/model),
# so not in `sonora_portable`; dsp_pluck_synth (common/pluck) is. All offline
# and sample-count driven: timing is printed, never gated.
add_library(sonora_guitar_layer_fixture STATIC tests/guitar_layer/fixture_gen.cpp)
target_include_directories(sonora_guitar_layer_fixture PUBLIC tests/guitar_layer)
target_link_libraries(sonora_guitar_layer_fixture PUBLIC sonora_analyze sonora_pluck sonora_native_saturator)
function(sonora_guitar_layer_test name)
  add_executable(dsp_guitar_layer_${name} tests/guitar_layer/test_guitar_layer_${name}.cpp)
  target_link_libraries(dsp_guitar_layer_${name} PRIVATE sonora_guitar_layer_fixture sonora_api_fake sonora_audiofile)
  add_test(NAME dsp_guitar_layer_${name} COMMAND dsp_guitar_layer_${name})
  set_tests_properties(dsp_guitar_layer_${name} PROPERTIES LABELS "analyze;dsp")
endfunction()
sonora_guitar_layer_test(detect)
sonora_guitar_layer_test(shape)
sonora_guitar_layer_test(files)

add_test(NAME analyze_cli_guitar_layer_usage COMMAND sh -c "${_sonora_analyze_expect}" $<TARGET_FILE:sonora-analyze> guitar-layer)
set_tests_properties(analyze_cli_guitar_layer_usage PROPERTIES LABELS analyze
  ENVIRONMENT "EXPECT_RC=2;EXPECT_TEXT=usage: sonora-analyze guitar-layer")
