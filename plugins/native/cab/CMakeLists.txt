# Cabinet (ADR-0011 stage N3, section 4.3): a response convolved by
# common/dsp's zero-latency partitioned convolver, loaded off the audio
# thread. The response is a file slot of the plugin state (cab.h).
add_library(sonora_native_cab STATIC src/cab.cpp src/cab_builtin.cpp src/cab_voices.cpp src/cab_cuts.cpp
            src/cab_response.cpp src/cab_curve.cpp)
target_include_directories(sonora_native_cab PUBLIC include)
target_link_libraries(sonora_native_cab PUBLIC sonora_native_sdk PRIVATE sonora_dsp sonora_native_cab_model)

# AS Amp plays it too (its own and older responses), in shared objects.
set_property(TARGET sonora_native_cab PROPERTY POSITION_INDEPENDENT_CODE ON)

# The cabinets made of parts (ADR-0417), one file a part: AS Cab's shapes, and
# the cabinet and the load of AS Amp's heads. A library of its own so the amp
# does not link the cabinet processor. Its headers are in src/: they are for
# these two, not a plugin's public face.
add_library(sonora_native_cab_model STATIC
            src/cab_model.cpp src/cab_field.cpp src/cab_load.cpp src/cab_stage.cpp src/cab_resample.cpp
            src/speaker_coils.cpp
            src/speakers/broad_75.cpp src/speakers/warm_25.cpp src/speakers/forward_60.cpp src/speakers/tight_20.cpp
            src/speakers/bell_15.cpp src/speakers/solid_100.cpp
            src/boxes/slant_4x12.cpp src/boxes/straight_4x12.cpp src/boxes/oversize_4x12.cpp src/boxes/combo_2x12.cpp
            src/boxes/closed_2x12.cpp
            src/mics/dynamic.cpp src/mics/ribbon.cpp src/mics/large_dynamic.cpp src/mics/condenser.cpp)
target_include_directories(sonora_native_cab_model PUBLIC include src)
target_link_libraries(sonora_native_cab_model PUBLIC sonora_native_sdk sonora_dsp sonora_cabinets)
# It ends in both bundles, and sonora_native_plugin does not reach it.
set_property(TARGET sonora_native_cab_model PROPERTY POSITION_INDEPENDENT_CODE ON)

add_library(sonora_native_cab_suite STATIC tests/suite.cpp tests/suite_voices.cpp tests/suite_parts.cpp)
target_link_libraries(sonora_native_cab_suite PUBLIC sonora_native_cab sonora_dsp_measure Threads::Threads
                      PRIVATE sonora_dsp sonora_cabinets)

sonora_native_quality_test(cab)

add_executable(test_native_cab_stage tests/test_cab_stage.cpp)
target_link_libraries(test_native_cab_stage PRIVATE sonora_native_cab sonora_native_cab_model sonora_cabinets)
add_test(NAME native_cab_stage COMMAND test_native_cab_stage)

# One test a part.
foreach(part IN ITEMS slant_broad:slant cab_straight:straight cab_oversize:oversize cab_combo_2x12:combo212
                      cab_closed212:closed212 mic_dynamic:mic_dynamic mic_ribbon:mic_ribbon
                      mic_large_dynamic:mic_large_dynamic mic_condenser:mic_condenser)
  string(REPLACE ":" ";" part "${part}")
  list(GET part 0 file)
  list(GET part 1 name)
  add_executable(test_native_cab_${name} tests/test_${file}.cpp)
  target_link_libraries(test_native_cab_${name} PRIVATE sonora_native_cab_model)
  add_test(NAME native_cab_${name} COMMAND test_native_cab_${name})
endforeach()

add_executable(test_native_cab_load tests/test_cab_load.cpp)
target_link_libraries(test_native_cab_load PRIVATE sonora_native_cab_model)
add_test(NAME native_cab_load COMMAND test_native_cab_load)

# The WAV reader is common/audiofile's. The neutral (Portable) build now
# compiles that library, but the plugin bundles and the file test stay
# Linux's until the Windows job has run them (unverified under MSVC).
if(TARGET sonora_audiofile AND SONORA_PLATFORM STREQUAL "linux")
  add_library(sonora_native_cab_file STATIC src/cab_file.cpp)
  # AS Amp's bundles link it too.
  set_property(TARGET sonora_native_cab_file PROPERTY POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(sonora_native_cab_file PUBLIC sonora_native_cab PRIVATE sonora_audiofile)
  add_executable(test_native_cab_file tests/test_cab_file.cpp)
  target_link_libraries(test_native_cab_file PRIVATE sonora_native_cab_file sonora_dsp_measure)
  add_test(NAME native_cab_file COMMAND test_native_cab_file)

  # The bundles are shared objects and the reader's own libraries are linked
  # into them privately, so sonora_native_plugin does not reach them: they
  # must be position-independent too (the ASan link failed without it).
  set_property(TARGET sonora_audiofile sonora_platform PROPERTY POSITION_INDEPENDENT_CODE ON)

  # The LV2 and VST3 bundles (ADR-0011 N1, ADR-0029 section 6 amendment): the
  # response is a file slot, carried in the plugin state as a path. The
  # factory is in cab_file, which has the WAV reader. Not MEMORYLESS any
  # more: with no file the bundle plays the built-in response (cab.h), whose
  # 60 ms are signal memory, so the driver's reset proofs run on it.
  sonora_native_plugin(cab FACTORY make_cab_plugin DISPLAY "AS Cab" UID SNcb MONO_UID SMcb
    LV2_CATEGORY "lv2:SimulatorPlugin" VST3_CATEGORIES "Fx|Distortion" FILES LINK sonora_native_cab_file)
endif()
