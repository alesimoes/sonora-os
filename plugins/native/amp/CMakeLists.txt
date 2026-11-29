# Amp (ADR-0011 stage N3 section 4.3, ADR-0111 sections 5-6): a NAM-format
# capture, WaveNet or LSTM (common/dsp/neural), behind one NeuralModel
# interface, resampled when the session is not at the capture's rate,
# timed against class E at load and normalised from its metadata. The
# capture is a file slot ("model", .nam) read by ampcab's reader, which is
# neutral C++ (sonora_json), so the slot exists in every build.
add_library(sonora_native_amp STATIC src/amp.cpp src/loader.cpp src/chain.cpp src/model.cpp src/timing_clock.cpp)
target_include_directories(sonora_native_amp PUBLIC include)
target_link_libraries(sonora_native_amp PUBLIC sonora_native_sdk sonora_dsp PRIVATE sonora_native_ampcab_nam sonora_platform_thread_clock)

add_library(sonora_native_amp_suite STATIC tests/suite.cpp tests/suite_load.cpp)
target_link_libraries(sonora_native_amp_suite PUBLIC sonora_native_amp sonora_dsp_measure sonora_native_ampcab_nam)
target_compile_definitions(sonora_native_amp_suite PRIVATE
    SONORA_AMP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/../ampcab/tests/data")

sonora_native_quality_test(amp)

# The load-time timing's clock (amp_timing_clock.h): a preempted thread is not
# a capture over budget, a real cost still is, and the wall-clock fallback.
add_executable(test_native_amp_timing_clock tests/test_timing_clock.cpp)
target_link_libraries(test_native_amp_timing_clock PRIVATE sonora_native_amp sonora_native_ampcab_nam)
add_test(NAME native_amp_timing_clock COMMAND test_native_amp_timing_clock)


# The LV2 and VST3 bundles, stereo and mono. The capture is the "model" file
# slot (amp.h): the bundle driver's state scenario loads two of the suite's
# small test networks and proves the slot through the audio. PROOF_FILE: with
# no capture the amp is a gain at 48 kHz and keeps no signal memory, so the
# driver's reset proofs run with a network loaded (format/tests/linux/
# proof_file.h); nothing is waived. The .nam reader reaches the bundle through
# sonora_native_amp; ampcab's CMakeLists, read after this one, makes it
# position-independent.
set(_amp_data ${CMAKE_CURRENT_SOURCE_DIR}/../ampcab/tests/data)
sonora_native_plugin(amp FACTORY make_amp DISPLAY "Sonora Amp" UID SNam MONO_UID SMam
  LV2_CATEGORY "lv2:SimulatorPlugin" VST3_CATEGORIES "Fx|Distortion" FILES SLOT_ID model SLOT_KIND nam
  SLOT_FILES ${_amp_data}/tiny.nam ${_amp_data}/mixed.nam PROOF_FILE ${_amp_data}/tiny.nam)
