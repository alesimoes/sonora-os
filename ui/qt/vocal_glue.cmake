# Vocal Glue window (ai.vocal_glue, ADR-0312/0313): the controller over
# ui/vocal_glue (Qt-free: the Harmony and Seat state machines, the analyzer
# runner, Apply), its QML in the list in CMakeLists.txt, and its test. Linux
# only: the runner spawns sonora-analyze through the POSIX child-process seam,
# as ui/tone_match does. Included at the end of CMakeLists.txt.
if(NOT SONORA_PLATFORM STREQUAL "linux")
  return()
endif()
if(NOT TARGET sonora_ui_vocal_glue)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/vocal_glue ${CMAKE_BINARY_DIR}/ui/vocal_glue)
endif()
sonora_ui_library(sonora_ui_vocalglue QT SOURCES
  src/vocal_glue_controller.h src/vocal_glue_controller.cpp
  src/vocal_glue_view_map.h src/vocal_glue_view_map.cpp)
target_link_libraries(sonora_ui_vocalglue PUBLIC sonora_ui_vocal_glue sonora_ui_tonematch sonora_ui_inserts)
target_compile_definitions(sonora_ui_vocalglue PUBLIC SONORA_UI_VOCAL_GLUE=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_vocalglue)

# The controller over a real insert chain and a scripted analyzer: Harmony from
# a key to Add as tracks (one undo step), Seat from an analysis to Apply (one
# undo step), the refusals, and the window's QML.
add_executable(test_ui_vocal_glue tests/test_vocal_glue.cpp)
target_link_libraries(test_ui_vocal_glue PRIVATE sonora_ui_qt)
add_test(NAME ui_vocal_glue COMMAND test_ui_vocal_glue)
set_tests_properties(ui_vocal_glue PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
