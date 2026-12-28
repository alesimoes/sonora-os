# The Drum Kit Maker (ADR-0400): the controller over ui/drum_kit (Qt-free:
# the hit files, the song under review and the analyser seam), its QML in the
# list in CMakeLists.txt, and its test. Included at the end of CMakeLists.txt.
if(NOT TARGET sonora_ui_drum_kit)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/drum_kit ${CMAKE_BINARY_DIR}/ui/drum_kit)
endif()
sonora_ui_library(sonora_ui_drumkit QT SOURCES
  src/drum_kit_controller.h src/drum_kit_controller.cpp src/drum_kit_kits.cpp src/drum_kit_view.cpp
  src/drum_kit_wiring.h src/drum_kit_wiring.cpp)
target_link_libraries(sonora_ui_drumkit PUBLIC sonora_ui_drum_kit sonora_ui_inserts sonora_ui_session
  sonora_ui_shell sonora_platform PRIVATE sonora_drumkit_factory)
target_compile_definitions(sonora_ui_drumkit PUBLIC SONORA_UI_DRUM_KIT=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_drumkit)

# The controller with a scripted analyser and a scripted engine: hit files to
# a saved and loaded kit, a song analysed, reviewed and saved, and the
# window's own QML.
add_executable(test_ui_drum_kit tests/test_drum_kit.cpp)
target_link_libraries(test_ui_drum_kit PRIVATE sonora_ui_qt)
add_test(NAME ui_drum_kit COMMAND test_ui_drum_kit)
set_tests_properties(ui_drum_kit PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
