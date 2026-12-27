# The Master button of AS Mastering (ADR-0389 section 10): the controller over
# the engine's render of the mix before the console, `sonora-analyze master2`
# and the insert's settings, published to QML as "masterConsole"
# (qml/FaceplateMastering2.qml asks for it). Where it is not built the
# faceplate works without the button. Linux only: the runner spawns the
# analyser through the POSIX child-process seam. Included after
# mix_balance.cmake, whose renderer it uses.
if(NOT SONORA_PLATFORM STREQUAL "linux" OR NOT TARGET sonora_analyze OR NOT TARGET sonora_ui_mix_balance)
  return()
endif()
sonora_ui_library(sonora_ui_masterconsole QT SOURCES
  src/master_console_runner.h src/master_console_runner.cpp
  src/master_console_controller.h src/master_console_controller.cpp
  src/master_console_wiring.h src/master_console_wiring.cpp)
target_link_libraries(sonora_ui_masterconsole PUBLIC sonora_ui_inserts sonora_ui_mix_balance sonora_ui_shell sonora_ui_session
  sonora_analyze sonora_platform)
target_compile_definitions(sonora_ui_masterconsole PUBLIC SONORA_UI_MASTER_CONSOLE=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_masterconsole)

# The controller over a real insert chain, a scripted render and analyser: one
# press to the settings, manual stages kept, Undo, the refusals, the profile.
add_executable(test_ui_master_console tests/test_master_console.cpp)
target_include_directories(test_ui_master_console PRIVATE src tests)
target_link_libraries(test_ui_master_console PRIVATE sonora_ui_qt)
add_test(NAME ui_master_console COMMAND test_ui_master_console)
set_tests_properties(ui_master_console PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
