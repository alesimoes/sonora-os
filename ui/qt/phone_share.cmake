# Listen on Phone (ADR-0361): the switch's model over the sonora-phone
# process, its QR code, the window, and their tests. Included at the end of
# CMakeLists.txt. Nothing here talks to the network: the helper does.
set(SONORA_UI_PHONE_QML qml/PhoneListenWindow.qml)
sonora_ui_library(sonora_ui_qr SOURCES src/qr_code.h src/qr_code.cpp)
sonora_ui_library(sonora_ui_phone QT SOURCES
  src/phone_share_model.h src/phone_share_model.cpp
  src/phone_share_host.h src/phone_share_host.cpp
  ${SONORA_UI_PHONE_QML})
set_source_files_properties(${SONORA_UI_PHONE_QML} PROPERTIES HEADER_FILE_ONLY ON)
target_link_libraries(sonora_ui_phone PUBLIC sonora_ui_qr PRIVATE sonora_platform)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_phone)
qt_add_resources(sonora_ui_qml sonora_qml_phone PREFIX /sonora FILES ${SONORA_UI_PHONE_QML})

# The QR encoder against known answers: the Reed-Solomon block of ISO/IEC
# 18004's worked example, the format and version bits, and the structure of
# the code for an address the helper prints.
add_executable(test_ui_qr_code tests/test_qr_code.cpp)
target_link_libraries(test_ui_qr_code PRIVATE sonora_ui_qr)
add_test(NAME ui_qr_code COMMAND test_ui_qr_code)

# The model with a fake process (off at start, READY, a crash turns it off,
# switching off closes stdin then kills), and the window and the Setup menu
# row in the real Main.qml.
add_executable(test_ui_phone_share tests/test_phone_share.cpp)
target_include_directories(test_ui_phone_share PRIVATE src tests)
target_link_libraries(test_ui_phone_share PRIVATE sonora_ui_qt Qt6::Test)
target_compile_definitions(test_ui_phone_share PRIVATE
  SONORA_KEYMAP_DIR="${PROJECT_SOURCE_DIR}/keymaps")
add_test(NAME ui_phone_share COMMAND test_ui_phone_share)
set_tests_properties(ui_phone_share PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
