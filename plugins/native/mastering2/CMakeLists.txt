# AS Mastering (org.sonora.mastering2, ADR-0389): the mastering flow as one
# console of fourteen stages, each one of the suite's processors behind the
# Stage seam. The older console is plugins/native/mastering, untouched.
set(_m2_stages
  sonora_native_utility sonora_native_eq sonora_native_deesser sonora_native_bass_mono
  sonora_native_passiveeq sonora_native_mixbus sonora_native_multiband sonora_native_saturator
  sonora_native_transient sonora_native_imager sonora_native_clip sonora_native_limiter)

add_library(sonora_native_mastering2 STATIC
  src/profile.cpp src/routes.cpp src/stage.cpp src/table.cpp)
target_include_directories(sonora_native_mastering2 PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_mastering2 PUBLIC sonora_native_sdk sonora_dsp
  PRIVATE sonora_json ${_m2_stages})

# One executable per behaviour area, reaching src/ for the routes; labelled
# `native` by the root's sonora_label_module_tests.
foreach(_t contract)
  add_executable(test_native_mastering2_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_mastering2_${_t} PRIVATE src tests)
  target_link_libraries(test_native_mastering2_${_t} PRIVATE sonora_native_mastering2 sonora_dsp ${_m2_stages})
  add_test(NAME native_mastering2_${_t} COMMAND test_native_mastering2_${_t})
endforeach()
