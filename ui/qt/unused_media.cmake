# Remove unused audio, the session trash and remove unused tracks (ADR-0358):
# the two models over api/unused_media.h, their host, the dialogs, and their
# test. Included at the end of CMakeLists.txt.
set(SONORA_UI_UNUSED_QML
  qml/UnusedMediaLayer.qml qml/UnusedMediaDialog.qml
  qml/SessionTrashDialog.qml qml/RemoveUnusedTracksConfirm.qml)
sonora_ui_library(sonora_ui_unused_media QT SOURCES
  src/unused_media_link.h src/unused_media_link.cpp
  src/unused_media_rows.h src/unused_media_rows.cpp
  src/unused_media_model.h src/unused_media_model.cpp
  src/session_trash_model.h src/session_trash_model.cpp
  src/unused_media_host.h src/unused_media_host.cpp
  ${SONORA_UI_UNUSED_QML})
set_source_files_properties(${SONORA_UI_UNUSED_QML} PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(sonora_ui_unused_media PUBLIC sonora_api sonora_ui_shell sonora_ui_session)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_unused_media)
qt_add_resources(sonora_ui_qml sonora_qml_unused_media PREFIX /sonora FILES ${SONORA_UI_UNUSED_QML})

# Against the fake engine: pages, more/unlisted, every refusal and the partial
# io_error, restore, the Empty Trash question, the menu hidden without the
# capability, and which tracks Remove Unused Tracks offers.
add_executable(test_ui_unused_media tests/test_unused_media.cpp)
target_link_libraries(test_ui_unused_media PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_unused_media PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_unused_media COMMAND test_ui_unused_media)
set_tests_properties(ui_unused_media PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
