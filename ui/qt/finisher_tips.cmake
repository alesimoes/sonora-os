# The Finisher's tips panel: the controller over the insert chains' telemetry
# and plugins/analyze's tips engine (sonora/analyze/finisher_tips.h), its QML
# (qml/FinisherTipsPanel.qml, in the list in CMakeLists.txt) and its tests.
# Only where plugins/analyze is configured (Linux): elsewhere the window's
# `finisherTips` property stays null and the panel never shows.
if(NOT TARGET sonora_analyze_finisher_tips)
  return()
endif()
sonora_ui_library(sonora_ui_finishertips QT SOURCES
  src/finisher_tips_controller.h src/finisher_tips_controller.cpp)
target_link_libraries(sonora_ui_finishertips PUBLIC sonora_ui_inserts sonora_analyze_finisher_tips)
target_compile_definitions(sonora_ui_finishertips PUBLIC SONORA_UI_FINISHER_TIPS=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_finishertips)

# Collection from a real insert chain and fake telemetry: which plug-ins take
# part, master against tracks, the language, the throttle and the hold.
add_executable(test_ui_finisher_tips tests/test_finisher_tips.cpp)
target_link_libraries(test_ui_finisher_tips PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_finisher_tips COMMAND test_ui_finisher_tips)
set_tests_properties(ui_finisher_tips PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The panel's QML against the controller: the pill, the rows, Show.
add_executable(test_ui_finisher_tips_panel tests/test_finisher_tips_panel.cpp)
target_link_libraries(test_ui_finisher_tips_panel PRIVATE sonora_ui_qt Qt6::Test)
add_test(NAME ui_finisher_tips_panel COMMAND test_ui_finisher_tips_panel)
set_tests_properties(ui_finisher_tips_panel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")
