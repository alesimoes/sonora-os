# AS Root's note map (ADR-0413): the Qt-free half. The raw take of a track, the
# root tracker on a thread of its own behind an interface, the map with its
# edits, and the map as the automation lane of the plug-in's `note`. The window
# (QML and its QObject) is in ui/qt, the only place Qt lives.
find_package(Threads REQUIRED)
add_library(sonora_ui_root_notes STATIC
  include/sonora/ui_root_notes/root_map.h
  include/sonora/ui_root_notes/root_lane.h
  include/sonora/ui_root_notes/root_take.h
  include/sonora/ui_root_notes/root_finder.h
  src/root_map.cpp src/root_lane.cpp src/root_take.cpp src/root_finder.cpp)
target_include_directories(sonora_ui_root_notes PUBLIC include)
target_link_libraries(sonora_ui_root_notes PUBLIC sonora_model sonora_pitch PRIVATE sonora_audiofile Threads::Threads)
target_compile_features(sonora_ui_root_notes PUBLIC cxx_std_17)

foreach(_t map lane take)
  add_executable(test_ui_root_notes_${_t} tests/test_root_${_t}.cpp)
  target_link_libraries(test_ui_root_notes_${_t} PRIVATE sonora_ui_root_notes sonora_audiofile)
  add_test(NAME ui_root_notes_${_t} COMMAND test_ui_root_notes_${_t})
  set_tests_properties(ui_root_notes_${_t} PROPERTIES LABELS ui)
endforeach()
