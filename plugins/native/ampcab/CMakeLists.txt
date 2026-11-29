# Amp and cabinet (ADR-0011 stage N3). This slice: the `.nam` reader over
# common/dsp/neural's WaveNet kernel, its equivalence test against the NAM
# reference implementation's outputs (tests/oracle/), and the class-E cost
# measurement (tools/budget.cpp, ADR-0011 Unverified 9). The processor and
# its bundles come with the cabinet convolution.
add_library(sonora_native_ampcab_nam STATIC src/nam_file.cpp)
target_include_directories(sonora_native_ampcab_nam PUBLIC include)
target_link_libraries(sonora_native_ampcab_nam PUBLIC sonora_dsp PRIVATE sonora_json)
# Linked into shared objects: the amp's bundles (plugins/native/amp, read
# before this file, so it cannot set the property itself) and Tone Match's.
set_property(TARGET sonora_native_ampcab_nam PROPERTY POSITION_INDEPENDENT_CODE ON)

add_executable(test_native_ampcab tests/test_nam.cpp)
target_link_libraries(test_native_ampcab PRIVATE sonora_native_ampcab_nam)
add_test(NAME native_ampcab_nam
         COMMAND test_native_ampcab ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)

# The LSTM kernel (ADR-0111) against the reference's outputs, through the
# reader, on the generic and the SIMD product.
add_executable(test_native_ampcab_lstm_equiv tests/test_lstm_equiv.cpp)
target_link_libraries(test_native_ampcab_lstm_equiv PRIVATE sonora_native_ampcab_nam)
add_test(NAME native_ampcab_lstm_equiv
         COMMAND test_native_ampcab_lstm_equiv ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)

# Not a test: per-block cost of the trainer's four WaveNet sizes and of the
# LSTM sizes at q128, printed for the record (`ampcab-budget [seconds]`).
add_executable(ampcab-budget tools/budget.cpp)
target_link_libraries(ampcab-budget PRIVATE sonora_dsp)

# Capture cards (ADR-0069): the provenance record a shipped capture or IR
# needs before it enters captures/manifest.json. Build-time and load-time
# code, never reached from a `process`.
add_library(sonora_native_ampcab_cards STATIC src/capture_card.cpp
            src/capture_card_format.cpp src/card_training.cpp)
target_include_directories(sonora_native_ampcab_cards PUBLIC include)
target_link_libraries(sonora_native_ampcab_cards PRIVATE sonora_json sonora_sha256)

add_executable(test_native_ampcab_card_contract tests/test_capture_card_contract.cpp)
target_link_libraries(test_native_ampcab_card_contract PRIVATE sonora_native_ampcab_cards)
add_test(NAME native_ampcab_card_contract COMMAND test_native_ampcab_card_contract)
add_executable(test_native_ampcab_card_training tests/test_card_training.cpp)
target_link_libraries(test_native_ampcab_card_training PRIVATE sonora_native_ampcab_cards)
add_test(NAME native_ampcab_card_training COMMAND test_native_ampcab_card_training)

# The card check over brain/models/ and the capture manifest comes in its own
# file, so the slices after the contract never edit this one.
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/cards.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/cards.cmake)
endif()

# The shared tone library (owner, 2026-11-29): captures and cabinet responses
# the operator imports once per machine, content-addressed with a card,
# outside every session (shared_library.h). Control-thread code, never
# reached from a `process`. Nothing here reads the library at build time: it
# holds third-party files that are never packaged.
add_library(sonora_native_ampcab_library STATIC src/shared_library.cpp src/shared_library_check.cpp)
target_include_directories(sonora_native_ampcab_library PUBLIC include)
target_link_libraries(sonora_native_ampcab_library PRIVATE sonora_native_ampcab_nam sonora_json sonora_sha256)

# One test per area: what import accepts, stores once and refuses; and an
# entry in use (two tracks, a missing file, rename, remove).
add_executable(test_native_ampcab_library_import tests/test_shared_library_import.cpp)
target_link_libraries(test_native_ampcab_library_import PRIVATE sonora_native_ampcab_library sonora_sha256)
add_test(NAME native_ampcab_library_import
         COMMAND test_native_ampcab_library_import ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
add_executable(test_native_ampcab_library_use tests/test_shared_library_use.cpp)
target_link_libraries(test_native_ampcab_library_use PRIVATE sonora_native_ampcab_library sonora_native_amp)
add_test(NAME native_ampcab_library_use
         COMMAND test_native_ampcab_library_use ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)

# The library from a terminal, until the window's Import button exists. With
# the application, not in the plugin archive (the bundles are that product).
add_executable(sonora-tonelib tools/tonelib.cpp)
target_link_libraries(sonora-tonelib PRIVATE sonora_native_ampcab_library)
if(NOT SONORA_PLUGINS_ONLY)
  install(TARGETS sonora-tonelib RUNTIME DESTINATION bin)
endif()
