# The Drum Kit Maker window (ADR-0400, plan dsp.drum_trigger S5a): the Qt-free
# half. The hits taken from WAV files, the review of an analysed song, the
# analyser as a child process behind an interface, the folder browser and the
# clips the preview voice plays. The window itself is in ui/qt.
add_library(sonora_ui_drum_kit STATIC
  src/words.cpp
  src/audio_browser.cpp
  src/clips.cpp
  src/hit_set.cpp
  src/kit_process_runner.cpp
  src/review_model.cpp)
target_include_directories(sonora_ui_drum_kit PUBLIC include)
target_link_libraries(sonora_ui_drum_kit PUBLIC sonora_drumkit sonora_drumkit_import
  PRIVATE sonora_audiofile sonora_platform)
target_compile_features(sonora_ui_drum_kit PUBLIC cxx_std_17)

foreach(_t files review)
  add_executable(test_ui_drum_kit_${_t} tests/test_drum_kit_${_t}.cpp)
  target_link_libraries(test_ui_drum_kit_${_t} PRIVATE sonora_ui_drum_kit sonora_audiofile)
  add_test(NAME ui_drum_kit_${_t} COMMAND test_ui_drum_kit_${_t})
  set_tests_properties(ui_drum_kit_${_t} PROPERTIES LABELS ui)
endforeach()
