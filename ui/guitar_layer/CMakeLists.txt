# AS Guitar Layer window (ADR-0381, docs/design/guitar-layer.md): the Qt-free
# half. The review state and its edits, the analysis and render seam (an
# interface, a fake and the child-process runner on Guitar Rebuild's bus
# render), and placing the render as the members of one mix.plan.apply. The
# window itself (QML and its QObject) is in ui/qt, the only place Qt lives.
add_library(sonora_ui_guitar_layer STATIC
  include/sonora/ui_guitar_layer/layer_runner.h
  include/sonora/ui_guitar_layer/layer_process_runner.h
  include/sonora/ui_guitar_layer/layer_model.h
  include/sonora/ui_guitar_layer/layer_apply.h
  src/layer_model.cpp
  src/layer_apply.cpp
  src/layer_process_runner.cpp)
target_include_directories(sonora_ui_guitar_layer PUBLIC include)
target_link_libraries(sonora_ui_guitar_layer PUBLIC sonora_ui_guitar_rebuild sonora_model sonora_api sonora_platform)
target_compile_features(sonora_ui_guitar_layer PUBLIC cxx_std_17)

foreach(_t model apply runner)
  add_executable(test_ui_guitar_layer_${_t} tests/test_layer_${_t}.cpp)
  target_include_directories(test_ui_guitar_layer_${_t} PRIVATE ${CMAKE_SOURCE_DIR}/common/model/tests)
  target_link_libraries(test_ui_guitar_layer_${_t} PRIVATE sonora_ui_guitar_layer sonora_api_fake)
  add_test(NAME ui_guitar_layer_${_t} COMMAND test_ui_guitar_layer_${_t})
  set_tests_properties(ui_guitar_layer_${_t} PROPERTIES LABELS ui)
endforeach()
