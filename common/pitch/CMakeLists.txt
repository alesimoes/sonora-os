# common/launch (ADR-0164) hooks in here while the root CMakeLists.txt is
# held by other features; it has no dependency on this module.
if(EXISTS "${CMAKE_SOURCE_DIR}/common/launch/CMakeLists.txt" AND NOT TARGET sonora_launch)
  add_subdirectory("${CMAKE_SOURCE_DIR}/common/launch" "${CMAKE_BINARY_DIR}/common/launch")
endif()

# Pitch analysis and planning (time.pitch, ADR-0143 section 3). Pure standard
# C++17, off the audio thread: YIN and pYIN trackers, note segmentation, the
# PitchPlan that produces the PitchEditSpec of contracts/api/pitch.h, and the
# PitchShifter interface with a fake. No Rubber Band, no ONNX.
#
# pitch.h is header-only, so its include directory is added by path instead of
# linking sonora_api: this directory is added from plugins/analyze's hook, in
# builds where that target may not exist.
add_library(sonora_pitch STATIC
  src/yin_tracker.cpp
  src/pyin_tracker.cpp
  src/segment.cpp
  src/plan.cpp
  src/plan_pieces.cpp
  src/fake_shifter.cpp
  # Vocal pitch editor (ADR-0360). Listed once here so the D slices fill
  # their own files without touching this one: D1 marks, D2 notes, key,
  # analysis and target contour, D3 the render.
  src/pitch_marks.cpp
  src/note_centre.cpp
  src/key_estimate.cpp
  src/voice_analysis.cpp
  src/target_contour.cpp
  src/psola_render.cpp
  src/fake_contour_shifter.cpp
  # Notes moved in time, and the editor's audition (ADR-0398).
  src/time_map.cpp
  src/time_warp.cpp
  src/onsets.cpp
  src/phrase_render.cpp
  src/tune_sidecar.cpp
  # The roots a guitar plays (ADR-0413).
  src/root_partials.cpp
  src/root_line.cpp)
target_include_directories(sonora_pitch PUBLIC include
  "${CMAKE_SOURCE_DIR}/contracts/api/include")
# The sidecar's JSON (ADR-0360 section 6). common/json is added by the root
# before plugins/analyze, which adds this directory.
target_link_libraries(sonora_pitch PUBLIC sonora_json PRIVATE sonora_dsp)
target_compile_features(sonora_pitch PUBLIC cxx_std_17)

foreach(_t tracker pyin segment plan shifter contour_fake tune_sidecar
           marks notes key target_contour psola
           time_map time_warp onsets phrase_render root_line)
  add_executable(pitch_${_t}_test tests/test_${_t}.cpp)
  target_link_libraries(pitch_${_t}_test PRIVATE sonora_pitch)
  add_test(NAME pitch_${_t} COMMAND pitch_${_t}_test)
endforeach()
# Plucked strings to listen to (common/pluck).
target_link_libraries(pitch_root_line_test PRIVATE sonora_pluck)
