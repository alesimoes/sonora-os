# True-peak limiter (ADR-0011 N0).
add_library(sonora_native_limiter STATIC src/limiter.cpp src/limiter_response.cpp)
target_include_directories(sonora_native_limiter PUBLIC include)
target_link_libraries(sonora_native_limiter PUBLIC sonora_native_sdk PRIVATE sonora_dsp)

add_library(sonora_native_limiter_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_limiter_suite PUBLIC sonora_native_limiter sonora_dsp_measure)

sonora_native_quality_test(limiter)
# Slow: the stress set at every rate and ceiling. See common/dsp/CMakeLists.txt.
set_tests_properties(native_limiter PROPERTIES LABELS slow)

# The LV2 and VST3 bundles (ADR-0011 N1).
sonora_native_plugin(limiter FACTORY make_limiter DISPLAY "AS Limiter" UID SNlm MONO_UID SMlm
  LV2_CATEGORY "lv2:LimiterPlugin" VST3_CATEGORIES "Fx|Dynamics" TELEMETRY)

# The limiter as a host loads a saved insert (look-ahead needs a re-activation).
# The format layer exists only where bundles do (../CMakeLists.txt).
if(TARGET sonora_native_format)
  add_executable(test_native_limiter_host_load tests/test_host_load.cpp)
  target_link_libraries(test_native_limiter_host_load PRIVATE sonora_native_limiter sonora_native_format sonora_dsp)
  add_test(NAME native_limiter_host_load COMMAND test_native_limiter_host_load)
endif()

# AS Clip into AS Limiter as the Main bus runs them: block-size invariance,
# no one-sample gain step, and the bounce's load path (needs the format layer).
if(TARGET sonora_native_format)
  add_executable(test_native_clip_limiter_chain tests/test_clip_limiter_chain.cpp)
  target_link_libraries(test_native_clip_limiter_chain PRIVATE sonora_native_limiter sonora_native_clip
    sonora_native_format sonora_dsp_measure)
  add_test(NAME native_clip_limiter_chain COMMAND test_native_clip_limiter_chain)
endif()
