# The clock domain (ADR-0289 §2, §7; plan drivers.multi_interface S2): a
# follower interface's ring, resampler and drift servo, brought to the clock
# master's period. Reads the DeviceSet it is given and nothing else; the
# session binding (S4) and the backend (S5) build on it.
add_library(sonora_clock_domain STATIC
  src/follower_ring.cpp
  src/sinc_resampler.cpp
  src/drift_servo.cpp
  src/follower_input.cpp
  src/clock_domain.cpp
)
target_include_directories(sonora_clock_domain PUBLIC include)
target_link_libraries(sonora_clock_domain PUBLIC sonora_backend_api sonora_base)

# On the FakeDeviceSet, stepped by frames: no thread, no clock.
foreach(t drift lock xrun hardening)
  add_executable(test_clock_domain_${t} tests/test_${t}.cpp)
  target_link_libraries(test_clock_domain_${t} PRIVATE sonora_clock_domain sonora_backend_fake_devices)
  add_test(NAME clock_domain_${t} COMMAND test_clock_domain_${t})
endforeach()

# The audit's denormal regression reads the thread's flush-to-zero state.
target_link_libraries(test_clock_domain_hardening PRIVATE sonora_dsp)

# Prints the resampler's share of a core; not a test (it measures time).
add_executable(bench_clock_domain_resampler tests/bench_resampler.cpp)
target_link_libraries(bench_clock_domain_resampler PRIVATE sonora_clock_domain)
