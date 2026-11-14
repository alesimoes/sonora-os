# logic.live_loops (ADR-0224): the launcher integration contract's test.
# Included by the deferred hook in common/launch/CMakeLists.txt, in the root's
# scope, so every path is absolute. The contract is header-only: the test
# needs engine/control's include directory and sonora_launch, not the whole
# of sonora_control. Moves into engine/control/CMakeLists.txt when that file
# frees; the root's directory labels do not see it, so it sets "control".
add_executable(launch_controller_contract_test
  "${CMAKE_SOURCE_DIR}/engine/control/tests/launch_controller_contract_test.cpp")
target_include_directories(launch_controller_contract_test PRIVATE
  "${CMAKE_SOURCE_DIR}/engine/control/include")
target_link_libraries(launch_controller_contract_test PRIVATE sonora_launch)
add_test(NAME launch_controller_contract COMMAND launch_controller_contract_test)
set_tests_properties(launch_controller_contract PROPERTIES LABELS "control;launch")

# The engine's LaunchController (ADR-0224 sections 3 and 4): record to cells
# over the session's punch takes, bounce to the arrangement over the
# document. A library of its own beside sonora_control until
# engine/control/CMakeLists.txt frees, when its sources join that target.
add_library(sonora_launch_control STATIC
  "${CMAKE_SOURCE_DIR}/engine/control/src/launch_bounce.cpp"
  "${CMAKE_SOURCE_DIR}/engine/control/src/launch_controller_impl.cpp")
target_link_libraries(sonora_launch_control PUBLIC sonora_control sonora_launch)

add_executable(launch_record_bounce_test
  "${CMAKE_SOURCE_DIR}/engine/control/tests/launch_record_bounce_test.cpp")
target_link_libraries(launch_record_bounce_test PRIVATE sonora_launch_control)
add_test(NAME launch_record_bounce COMMAND launch_record_bounce_test)
set_tests_properties(launch_record_bounce PROPERTIES LABELS "control;launch")
