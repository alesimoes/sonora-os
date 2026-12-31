# AS Loudness, the loudness and stereo monitor (ADR-0354): the interface's
# analysis and the models LoudnessMonitorWindow.qml binds to, under
# src/loudness/. Two libraries: the Qt-free core (scope reader, goniometer
# geometry, correlation ballistics, history, histogram, dynamics, alarms,
# which tests link without a display) and the Qt models over it. The QML
# files and the goniometer item (slice C) are listed in CMakeLists.txt with
# the other QML. Included before headless_tests.cmake.
sonora_ui_library(sonora_ui_loudness_core SOURCES
  src/loudness/monitor_types.h
  src/loudness/scope_reader.h src/loudness/scope_reader.cpp
  src/loudness/goniometer_geometry.h src/loudness/goniometer_geometry.cpp
  src/loudness/correlation_ballistics.h src/loudness/correlation_ballistics.cpp
  src/loudness/loudness_history.h src/loudness/loudness_history.cpp
  src/loudness/loudness_histogram.h src/loudness/loudness_histogram.cpp
  src/loudness/dynamics_history.h src/loudness/dynamics_history.cpp
  src/loudness/loudness_alarms.h src/loudness/loudness_alarms.cpp)

# The Reference view's Qt-free half (ADR-0419): the references, their sidecar
# and the figures from the engine's spectra.
sonora_ui_library(sonora_ui_reference SOURCES
  src/loudness/reference_types.h
  src/loudness/reference_analysis.h src/loudness/reference_analysis.cpp
  src/loudness/reference_jobs.h src/loudness/reference_jobs.cpp
  src/loudness/reference_library.h src/loudness/reference_library.cpp
  src/loudness/reference_store.h src/loudness/reference_store.cpp
  src/loudness/reference_session.h src/loudness/reference_session.cpp
  src/loudness/balance_curves.h src/loudness/balance_curves.cpp
  src/loudness/balance_shares.h src/loudness/balance_shares.cpp)
find_package(Threads REQUIRED)
target_link_libraries(sonora_ui_reference PUBLIC sonora_api sonora_spectral_match
  PRIVATE sonora_audiofile sonora_json Threads::Threads)

sonora_ui_library(sonora_ui_loudness QT SOURCES
  src/loudness/monitor_source_model.h src/loudness/monitor_source_model.cpp
  src/loudness/loudness_monitor_model.h src/loudness/loudness_monitor_model.cpp
  src/loudness/loudness_monitor_binding.cpp
  src/loudness/alarm_settings_qt.h src/loudness/alarm_settings_qt.cpp
  src/loudness/balance_model.h src/loudness/balance_model.cpp
  src/loudness/reference_hookup.h src/loudness/reference_hookup.cpp)
target_link_libraries(sonora_ui_loudness PUBLIC sonora_ui_loudness_core sonora_ui_core
  sonora_ui_reference PRIVATE sonora_ui_session sonora_ui_shell)
target_link_libraries(sonora_ui_qml PUBLIC sonora_ui_loudness)

# The pure pieces, each with known signals and an injected clock: no display,
# no wall-clock.
foreach(_t scope_reader goniometer_geometry correlation_ballistics loudness_histogram
           dynamics_history loudness_alarms)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_loudness_core)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
endforeach()
unset(_t)

# The references, the sidecar and the figures: no display, no thread.
foreach(_t reference_library reference_store balance_curves)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_reference)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
endforeach()
unset(_t)

# The models over a scripted engine: the selector and its refusals, and the
# monitor's frame feed, source switches, reset and alarms.
foreach(_t monitor_source_model loudness_monitor_model)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
  set_tests_properties(ui_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
unset(_t)

# The window (slice C): the QML over the model, and the goniometer item.
foreach(_t loudness_monitor_window goniometer_item reference_view)
  add_executable(test_ui_${_t} tests/test_${_t}.cpp)
  target_link_libraries(test_ui_${_t} PRIVATE sonora_ui_qt Qt6::Test)
  add_test(NAME ui_${_t} COMMAND test_ui_${_t})
  set_tests_properties(ui_${_t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
unset(_t)
