# Guitar Rebuild window (ADR-0379): the controller over ui/guitar_rebuild
# (Qt-free: the state machine, the analysis seam, Apply as mix.plan.apply
# members), its QML in the list in CMakeLists.txt, and its test. Included at
# the end of CMakeLists.txt.
if(NOT TARGET sonora_ui_guitar_rebuild)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/guitar_rebuild ${CMAKE_BINARY_DIR}/ui/guitar_rebuild)
endif()
sonora_ui_library(sonora_ui_guitarrebuild QT SOURCES
  src/guitar_rebuild_controller.h src/guitar_rebuild_controller.cpp
  src/guitar_rebuild_view_map.h src/guitar_rebuild_view_map.cpp
  src/guitar_rebuild_bounce.h src/guitar_rebuild_wiring.h src/guitar_rebuild_wiring.cpp)
target_link_libraries(sonora_ui_guitarrebuild PUBLIC sonora_ui_guitar_rebuild sonora_ui_tonematch sonora_ui_inserts
  sonora_ui_mix_balance sonora_ui_shell sonora_audiofile)
target_compile_definitions(sonora_ui_guitarrebuild PUBLIC SONORA_UI_GUITAR_REBUILD=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_guitarrebuild)

# The controller over a real insert chain and a scripted analyser: Analyse to
# Apply (one mix.plan.apply, sent only after the checks), the engine's answers,
# Undo only while it is the last step, the refusals, and the window's QML.
add_executable(test_ui_guitar_rebuild tests/test_guitar_rebuild.cpp)
target_link_libraries(test_ui_guitar_rebuild PRIVATE sonora_ui_qt sonora_api_fake)
add_test(NAME ui_guitar_rebuild COMMAND test_ui_guitar_rebuild)
set_tests_properties(ui_guitar_rebuild PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
