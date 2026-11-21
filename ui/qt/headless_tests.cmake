# Every test registered in ui/qt runs on Qt's offscreen platform, so a test
# that forgot the property cannot pop a window on the developer's desktop
# (owner, 2026-11-21). Appended last, after every include() above has
# registered its tests; APPEND keeps each test's own ENVIRONMENT.
get_property(_sonora_ui_tests DIRECTORY PROPERTY TESTS)
foreach(_t IN LISTS _sonora_ui_tests)
  set_property(TEST ${_t} APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
unset(_sonora_ui_tests)
