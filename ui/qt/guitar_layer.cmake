# AS Guitar Layer window (ADR-0381): the controller over ui/guitar_layer
# (Qt-free: the review model, the analysis and render seam, the placing
# members), its QML in the list in CMakeLists.txt, and its test. Included at
# the end of CMakeLists.txt, after guitar_rebuild.cmake whose bus-render seam
# it reuses.
if(NOT TARGET sonora_ui_guitar_layer)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/guitar_layer ${CMAKE_BINARY_DIR}/ui/guitar_layer)
endif()
sonora_ui_library(sonora_ui_guitarlayer QT SOURCES
  src/guitar_layer_controller.h src/guitar_layer_controller.cpp
  src/guitar_layer_wiring.h src/guitar_layer_wiring.cpp)
target_link_libraries(sonora_ui_guitarlayer PUBLIC sonora_ui_guitar_layer sonora_ui_guitarrebuild sonora_ui_inserts
  sonora_ui_mix_balance sonora_ui_shell sonora_audiofile)
target_compile_definitions(sonora_ui_guitarlayer PUBLIC SONORA_UI_GUITAR_LAYER=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_guitarlayer)

# The controller over a real document and a scripted analyser: Analyze, a
# muted note, Render, one mix.plan.apply placing the layer, the engine's
# answers, Undo only while it is the last step; and the window's QML.
add_executable(test_ui_guitar_layer tests/test_guitar_layer.cpp)
target_link_libraries(test_ui_guitar_layer PRIVATE sonora_ui_qt sonora_api_fake)
add_test(NAME ui_guitar_layer COMMAND test_ui_guitar_layer)
set_tests_properties(ui_guitar_layer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
