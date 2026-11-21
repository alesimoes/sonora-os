# The Sync window (Setup > Sync, ADR-0124 amendment of 2026-11-15): its
# model over api/ltc_sync.h, its QML and its test, hooked in here so the
# shared lists stay untouched. Included at the end of CMakeLists.txt.
sonora_ui_library(sonora_ui_ltc_sync QT SOURCES
  src/ltc_sync_model.h src/ltc_sync_model.cpp src/ltc_sync_hookup.h src/ltc_sync_hookup.cpp qml/SyncWindow.qml)
set_source_files_properties(qml/SyncWindow.qml PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(sonora_ui_ltc_sync PUBLIC sonora_api sonora_ui_core)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_ltc_sync)
qt_add_resources(sonora_ui_qml sonora_qml_ltc_sync PREFIX /sonora FILES qml/SyncWindow.qml)

# The model: picks follow the engine's event, apply sends the canonical
# argument, a refusal is held until the next accepted change; and the window
# loads with it.
add_executable(test_ui_ltc_sync tests/test_ltc_sync_model.cpp)
target_link_libraries(test_ui_ltc_sync PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_ltc_sync COMMAND test_ui_ltc_sync)
set_tests_properties(ui_ltc_sync PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
