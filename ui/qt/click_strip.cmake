# The click's strip in the Mix window (ADR-0355): the model over the replica's
# settings.click and the three click commands, its QML, and its test. Included
# at the end of CMakeLists.txt so it adds lines there and edits none.
sonora_ui_library(sonora_ui_clickstrip QT SOURCES
  src/click_strip_model.h src/click_strip_model.cpp)
target_link_libraries(sonora_ui_clickstrip PUBLIC sonora_ui_core)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_clickstrip)

# The strip and the chooser are listed as sources of the QML library so the
# micro-build gate maps a change to them to it and to the tests that load it.
set(SONORA_UI_CLICK_QML qml/ClickStrip.qml qml/ClickChooser.qml)
target_sources(sonora_ui_qml PRIVATE ${SONORA_UI_CLICK_QML})
set_source_files_properties(${SONORA_UI_CLICK_QML} PROPERTIES HEADER_FILE_ONLY ON)
qt_add_resources(sonora_ui_qml sonora_qml_click
  PREFIX /sonora
  FILES ${SONORA_UI_CLICK_QML}
)

# The model reads the settings and sends the three commands with the right
# arguments, refuses what it cannot take, the engine (FakeEngine) applies them
# outside undo, and the strip, the Out chooser and Main load offscreen.
add_executable(test_ui_click_strip tests/test_click_strip.cpp)
target_link_libraries(test_ui_click_strip PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_click_strip COMMAND test_ui_click_strip)
set_tests_properties(ui_click_strip PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
