# neural-render (ADR-0321 §2): the seeded data generator and the kernel runner
# of the neural training pipeline. Offline tool and its library; never part of
# a plugin, and training itself (Python) is not in CMake at all (training/).
add_library(sonora_native_neural_render STATIC
  src/signals.cpp src/render.cpp src/model_run.cpp)
target_include_directories(sonora_native_neural_render PUBLIC include)
target_link_libraries(sonora_native_neural_render PUBLIC
  sonora_native_sdk sonora_dsp_measure sonora_native_tube sonora_native_ampcab_nam
  PRIVATE sonora_json)

add_executable(neural-render app/main.cpp)
target_link_libraries(neural-render PRIVATE sonora_native_neural_render sonora_json)

add_executable(test_native_neural_render tests/test_render.cpp)
target_link_libraries(test_native_neural_render PRIVATE sonora_native_neural_render)
add_test(NAME native_neural_render
         COMMAND test_native_neural_render ${CMAKE_SOURCE_DIR}/plugins/native/ampcab/tests/data)

# "AS Neural Tube" against the tube stage it learned (ADR-0322):
# ESR, third-octave levels, THD, a golden, class E. The held-out signals come
# from the job's "test" set (a seeded generator, not a recording). Regenerate
# the golden, deliberately and with the reason in the commit, with
#   test_native_neural_selfcapture JOB CAPTURE GOLDEN --write-golden
add_executable(test_native_neural_selfcapture tests/test_selfcapture.cpp)
target_link_libraries(test_native_neural_selfcapture PRIVATE sonora_native_neural_render)
add_test(NAME native_neural_selfcapture
         COMMAND test_native_neural_selfcapture ${CMAKE_SOURCE_DIR}/training/signals/tube_drive.json
                 ${CMAKE_SOURCE_DIR}/plugins/native/ampcab/captures/sonora-tube-drive.nam
                 ${CMAKE_SOURCE_DIR}/plugins/native/ampcab/tests/data/sonora-tube-drive.golden.f32)
# Holds a median wall time per block to the class E figure: alone, or the
# other tests' load is what gets measured (382 us under ctest -j16).
set_property(TEST native_neural_selfcapture APPEND PROPERTY LABELS timing)
set_tests_properties(native_neural_selfcapture PROPERTIES RUN_SERIAL TRUE)
