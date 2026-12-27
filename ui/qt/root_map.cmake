# AS Root's note map (ADR-0413): the controller over ui/root_notes (Qt-free: the
# take, the tracker's thread, the map and its lane), its QML in the list in
# CMakeLists.txt, and its test. Included at the end of CMakeLists.txt. Only where
# common/pitch is built (plugins/analyze adds it).
if(NOT TARGET sonora_pitch)
  return()
endif()
if(NOT TARGET sonora_ui_root_notes)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/root_notes ${CMAKE_BINARY_DIR}/ui/root_notes)
endif()
sonora_ui_library(sonora_ui_rootmap QT SOURCES src/root_map_controller.h src/root_map_controller.cpp)
target_link_libraries(sonora_ui_rootmap PUBLIC sonora_ui_root_notes sonora_ui_inserts)
target_compile_definitions(sonora_ui_rootmap PUBLIC SONORA_UI_ROOT_MAP=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_rootmap)

add_executable(test_ui_root_map tests/test_root_map.cpp)
target_link_libraries(test_ui_root_map PRIVATE sonora_ui_qt sonora_api_fake Qt6::Test)
add_test(NAME ui_root_window COMMAND test_ui_root_map)
set_tests_properties(ui_root_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
