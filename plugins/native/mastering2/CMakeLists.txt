# AS Mastering (org.sonora.mastering2, ADR-0389): the mastering flow as one
# console of fourteen stages, each one of the suite's processors behind the
# Stage seam. The older console is plugins/native/mastering, untouched.
set(_m2_stages
  sonora_native_utility sonora_native_eq sonora_native_deesser sonora_native_bass_mono
  sonora_native_passiveeq sonora_native_mixbus sonora_native_multiband sonora_native_saturator
  sonora_native_transient sonora_native_imager sonora_native_clip sonora_native_limiter)

add_library(sonora_native_mastering2 STATIC
  src/audition.cpp src/console.cpp src/hit_weight.cpp src/input_check.cpp src/leveller.cpp src/low_end.cpp
  src/profile.cpp src/routes.cpp src/safe_imager.cpp src/stage.cpp src/table.cpp src/two_band_limiter.cpp)
target_include_directories(sonora_native_mastering2 PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_mastering2 PUBLIC sonora_native_sdk sonora_dsp
  PRIVATE sonora_json ${_m2_stages})

# One executable per behaviour area, reaching src/ for the routes; labelled
# `native` by the root's sonora_label_module_tests.
foreach(_t contract console output low_end limiter image)
  add_executable(test_native_mastering2_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_mastering2_${_t} PRIVATE src tests)
  target_link_libraries(test_native_mastering2_${_t} PRIVATE sonora_native_mastering2 sonora_dsp ${_m2_stages})
  add_test(NAME native_mastering2_${_t} COMMAND test_native_mastering2_${_t})
endforeach()

# Against quality.json and the golden files (ADR-0389 section 9: rendered by
# the first build). Long renders and a hundred zipper sweeps: slow.
add_library(sonora_native_mastering2_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_mastering2_suite PUBLIC sonora_native_mastering2 sonora_dsp_measure)
sonora_native_quality_test(mastering2)
set_tests_properties(native_mastering2 PROPERTIES LABELS slow)

# EXPERIMENTAL: built, not installed, until the CPU is measured inside class D
# (ADR-0011 section 3.5, ADR-0389 section 9).
sonora_native_plugin(mastering2 FACTORY make_mastering2 DISPLAY "AS Mastering" UID SNm2 MONO_UID SMm2
  LV2_CATEGORY "lv2:DynamicsPlugin" VST3_CATEGORIES "Fx|Dynamics|Mastering" EXPERIMENTAL TELEMETRY
  # The learned profile. The state proof hears two corridors through stage 5,
  # which is off in a new console: 21 is s05_on.
  FILES SLOT_ID profile SLOT_KIND files STATE_PARAMS "21=1"
  SLOT_FILES ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/profile_a.json ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/profile_b.json)
