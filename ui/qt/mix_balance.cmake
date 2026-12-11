# Mix Balance window (ai.mix_balance, ADR-0315): the controller over
# ui/mix_balance (Qt-free: the state machine, the analyzer runner, Apply), its
# QML in the list in CMakeLists.txt, and its test. Linux only: the runner
# spawns sonora-analyze through the POSIX child-process seam, as ui/beat does.
# Included at the end of CMakeLists.txt.
if(NOT SONORA_PLATFORM STREQUAL "linux")
  return()
endif()
if(NOT TARGET sonora_ui_mix_balance)
  add_subdirectory(${CMAKE_SOURCE_DIR}/ui/mix_balance ${CMAKE_BINARY_DIR}/ui/mix_balance)
endif()
sonora_ui_library(sonora_ui_mixbalance QT SOURCES
  src/mix_balance_controller.h src/mix_balance_controller.cpp
  src/mix_balance_view_map.h src/mix_balance_view_map.cpp
  src/mix_balance_bounce_host.h src/mix_balance_bounce_host.cpp)
# The shell: the pre-fader renders go out as mix.bounce through its engine.
target_link_libraries(sonora_ui_mixbalance PUBLIC sonora_ui_mix_balance sonora_ui_tonematch sonora_ui_inserts
  sonora_ui_shell)
target_compile_definitions(sonora_ui_mixbalance PUBLIC SONORA_UI_MIX_BALANCE=1)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_mixbalance)

# The controller over a real insert chain, a scripted render and analyzer:
# Analyse to Apply, Apply as one undo step, the refusals, and the window's QML.
add_executable(test_ui_mix_balance tests/test_mix_balance.cpp)
target_link_libraries(test_ui_mix_balance PRIVATE sonora_ui_qt)
add_test(NAME ui_mix_balance COMMAND test_ui_mix_balance)
set_tests_properties(ui_mix_balance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# Apply over a ReplicaDocument and an engine that can refuse: "applied" only
# after the engine's Ok, a refusal as a held notice.
add_executable(test_ui_mix_balance_engine tests/test_mix_balance_engine.cpp)
target_link_libraries(test_ui_mix_balance_engine PRIVATE sonora_ui_qt)
add_test(NAME ui_mix_balance_engine COMMAND test_ui_mix_balance_engine)
set_tests_properties(ui_mix_balance_engine PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
                     FAIL_REGULAR_EXPRESSION "Binding loop")

# The pre-fader renders over FakeEngine's wire: mix.bounce tap=prefader per
# track, its events kept from the Bounce window, an old engine refused.
add_executable(test_ui_mix_balance_bounce_host tests/test_mix_balance_bounce_host.cpp)
target_link_libraries(test_ui_mix_balance_bounce_host PRIVATE sonora_ui_qt)
add_test(NAME ui_mix_balance_bounce_host COMMAND test_ui_mix_balance_bounce_host)
set_tests_properties(ui_mix_balance_bounce_host PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
