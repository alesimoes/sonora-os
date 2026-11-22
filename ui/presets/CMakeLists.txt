# Preset strip (ai.presets_agent F1/F2, ADR-0330): the Qt-free half. to_plan
# turns a preset into one Compound like Tone Match's Apply; PresetStrip is the
# model of the widget the five AI windows mount (ui/qt binds it). Standard
# C++17 over common/presets, common/model and the analyzer's profiles.
add_library(sonora_ui_presets STATIC
  include/sonora/ui_presets/preset_apply.h
  include/sonora/ui_presets/preset_strip.h
  include/sonora/ui_presets/profile_catalog.h
  src/preset_apply.cpp
  src/preset_strip.cpp)
target_include_directories(sonora_ui_presets PUBLIC include)
target_link_libraries(sonora_ui_presets PUBLIC sonora_presets sonora_model sonora_analyze)
target_compile_features(sonora_ui_presets PUBLIC cxx_std_17)

foreach(_t apply strip)
  add_executable(test_ui_presets_${_t} tests/test_ui_presets_${_t}.cpp)
  target_link_libraries(test_ui_presets_${_t} PRIVATE sonora_ui_presets)
  add_test(NAME ui_presets_${_t} COMMAND test_ui_presets_${_t})
  set_tests_properties(ui_presets_${_t} PROPERTIES LABELS ui)
endforeach()
