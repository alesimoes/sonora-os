# Every test registered in ui/qt that does not choose a Qt platform itself
# runs on the offscreen platform, so one that forgot cannot pop a window on
# the developer's desktop (owner, 2026-11-21). A test that sets its own
# QT_QPA_PLATFORM is left alone: ui_render needs xcb on a private Xvfb
# (tests/with-xvfb.sh) for its OpenGL path, and offscreen would override it.
# Appended last, after every include() above has registered its tests.
get_property(_sonora_ui_tests DIRECTORY PROPERTY TESTS)
foreach(_t IN LISTS _sonora_ui_tests)
  get_test_property(${_t} ENVIRONMENT _sonora_env)
  if(NOT _sonora_env MATCHES "(^|;)QT_QPA_PLATFORM=")
    set_property(TEST ${_t} APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endforeach()
unset(_sonora_ui_tests)
unset(_sonora_env)
