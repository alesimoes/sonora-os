# Missing audio files (ADR-0301): the model over api/missing_media.h, the
# file side of Locate, the list dialog, and their test; hooked in here so
# the shared lists stay untouched. Included at the end of CMakeLists.txt.
sonora_ui_library(sonora_ui_missing_media QT SOURCES
  src/missing_media_model.h src/missing_media_model.cpp
  src/missing_media_files.h src/missing_media_files.cpp
  qml/MissingMediaDialog.qml)
set_source_files_properties(qml/MissingMediaDialog.qml PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(sonora_ui_missing_media PUBLIC sonora_api sonora_model)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_missing_media)
qt_add_resources(sonora_ui_qml sonora_qml_missing_media PREFIX /sonora FILES qml/MissingMediaDialog.qml)

# The model against the fake engine: the event becomes entries, Skip is UI
# state only, Locate sends RelinkSource (copying a file from outside the
# session in), Undo Locate sends the old path back, refusals are held; the
# Edit scene hatches the clips of a missing source; the dialog loads.
add_executable(test_ui_missing_media tests/test_missing_media.cpp)
target_link_libraries(test_ui_missing_media PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_missing_media COMMAND test_ui_missing_media)
set_tests_properties(ui_missing_media PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
