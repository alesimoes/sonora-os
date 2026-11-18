# The audio backend seam: AudioBackend, ProcessCallback, AudioBlock. Header
# only. engine/core implements ProcessCallback; drivers/* implement
# AudioBackend; neither links the other.
add_library(sonora_backend_api INTERFACE)
target_include_directories(sonora_backend_api INTERFACE include)
target_link_libraries(sonora_backend_api INTERFACE sonora_base)

add_executable(test_select_device tests/test_select_device.cpp)
target_link_libraries(test_select_device PRIVATE sonora_backend_api)
add_test(NAME select_device COMMAND test_select_device)

add_executable(test_select_playback tests/test_select_playback.cpp)
target_link_libraries(test_select_playback PRIVATE sonora_backend_api)
add_test(NAME select_playback COMMAND test_select_playback)

add_executable(test_device_profile tests/test_device_profile.cpp)
target_link_libraries(test_device_profile PRIVATE sonora_backend_api)
add_test(NAME device_profile COMMAND test_device_profile)

add_subdirectory(conformance)

# FakeDeviceSet (ADR-0289): the device set's fake, stepped by the test, no
# thread and no clock. Test support, not the contract.
add_library(sonora_backend_fake_devices STATIC testing/src/fake_device_set.cpp)
target_include_directories(sonora_backend_fake_devices PUBLIC testing/include)
target_link_libraries(sonora_backend_fake_devices PUBLIC sonora_backend_api)

add_executable(test_fake_device_set tests/test_fake_device_set.cpp)
target_link_libraries(test_fake_device_set PRIVATE sonora_backend_fake_devices)
add_test(NAME fake_device_set COMMAND test_fake_device_set)
