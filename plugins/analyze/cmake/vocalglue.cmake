# The vocalglue pass (ADR-0312/0313): sources, the pitch shifter and the
# tests. Included from plugins/analyze/CMakeLists.txt. app/cmd_vocalglue.cpp
# replaces its stub by existing (the stub's CLI test goes with it).
target_sources(sonora_analyze PRIVATE
  src/vocalglue/harmony_render.cpp
  src/vocalglue/key_scale.cpp
  src/vocalglue/note_segmenter.cpp
  src/vocalglue/pyin_track.cpp
  src/vocalglue/shifter_provider.cpp
  src/vocalglue/vg_audio.cpp
  src/vocalglue/vibrato.cpp)
# The pass's own headers, reachable by name, not part of the contract.
target_include_directories(sonora_analyze PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/vocalglue)
# vocal_glue.h takes common/pitch's PitchShifter; the notes come from its YIN.
target_link_libraries(sonora_analyze PUBLIC sonora_pitch PRIVATE sonora_audiofile)

# The real pitch shifter is engine/pitch's Rubber Band one (GPL-2.0-or-later,
# compatible with this GPL-3.0-or-later program), compiled from the same
# source file: one implementation, two users. Without Rubber Band the harmony
# command refuses to render (common/pitch has only the fake) and the render
# test reports a skip, never a pass.
set(SONORA_VG_RUBBERBAND 0)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(SONORA_VG_RB QUIET IMPORTED_TARGET rubberband)
  if(SONORA_VG_RB_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/engine/pitch/src/rubberband_shifter.cpp")
    set(SONORA_VG_RUBBERBAND 1)
  endif()
endif()
if(SONORA_VG_RUBBERBAND)
  message(STATUS "sonora-analyze vocalglue: Rubber Band ${SONORA_VG_RB_VERSION}; harmony render on")
  target_sources(sonora_analyze PRIVATE "${CMAKE_SOURCE_DIR}/engine/pitch/src/rubberband_shifter.cpp")
  target_include_directories(sonora_analyze PRIVATE "${CMAKE_SOURCE_DIR}/engine/pitch/src")
  target_link_libraries(sonora_analyze PRIVATE PkgConfig::SONORA_VG_RB)
else()
  message(STATUS "sonora-analyze vocalglue: Rubber Band not found; harmony render off")
endif()
set_source_files_properties(src/vocalglue/shifter_provider.cpp
  PROPERTIES COMPILE_DEFINITIONS SONORA_VG_RUBBERBAND=${SONORA_VG_RUBBERBAND})

# One test per area, labelled `analyze`; SONORA_DSP_QUICK=1 shortens them.
function(sonora_vocalglue_test name source)
  add_executable(test_analyze_${name} tests/${source} ${ARGN})
  target_include_directories(test_analyze_${name} PRIVATE tests)
  target_link_libraries(test_analyze_${name} PRIVATE sonora_analyze sonora_audiofile sonora_json sonora_dsp sonora_pitch)
  add_test(NAME analyze_${name} COMMAND test_analyze_${name})
  set_tests_properties(analyze_${name} PROPERTIES LABELS analyze SKIP_RETURN_CODE 77)
endfunction()

sonora_vocalglue_test(vocalglue_key test_vocalglue_key.cpp)
sonora_vocalglue_test(vocalglue_harmony test_vocalglue_harmony.cpp)
sonora_vocalglue_test(vocalglue_pyin test_vocalglue_pyin.cpp)
sonora_vocalglue_test(vocalglue_vibrato test_vocalglue_vibrato.cpp)
sonora_vocalglue_test(vocalglue_command test_vocalglue_command.cpp app/cmd_vocalglue.cpp)
target_include_directories(test_analyze_vocalglue_command PRIVATE app)
# Wall-clock by nature: serial, with the `timing` label.
sonora_vocalglue_test(vocalglue_budget test_vocalglue_budget.cpp)
set_tests_properties(analyze_vocalglue_budget PROPERTIES LABELS "analyze;timing" RUN_SERIAL TRUE)

# The binary's own usage text with its exit code (the unit test sees the code).
sonora_analyze_cli_test(analyze_cli_vocalglue_usage 2 "usage: sonora-analyze vocalglue" vocalglue)
sonora_analyze_cli_test(analyze_cli_vocalglue_seat 1 "seat: not implemented" vocalglue seat)
