# Drum kits (ADR-0400): the `.askit` file, the folder of kits, the hit
# document, and kits made from WAV hits. Neutral (ADR-0008 section 1).
#
# sonora_drumkit is what the plugin links: JSON and the OS seam, no audio
# decoder. sonora_drumkit_import adds the file readers and the anchor.
add_library(sonora_drumkit STATIC
  src/kit.cpp src/kit_json.cpp src/kit_file.cpp src/kit_library.cpp
  src/hit_doc.cpp src/hit_doc_json.cpp)
target_include_directories(sonora_drumkit PUBLIC include)
target_link_libraries(sonora_drumkit PRIVATE sonora_json sonora_platform)
# Linked into the LV2 and VST3 bundles, which are shared objects.
set_property(TARGET sonora_drumkit PROPERTY POSITION_INDEPENDENT_CODE ON)

add_library(sonora_drumkit_import STATIC src/hit_import.cpp)
target_link_libraries(sonora_drumkit_import PUBLIC sonora_drumkit PRIVATE sonora_audiofile sonora_dsp)

# dsp_*: the nightly's Portable (MSVC) job runs `ctest -R 'dsp_|native_'`.
foreach(t contract library hit_doc)
  add_executable(test_dsp_drumkit_${t} tests/test_drumkit_${t}.cpp)
  target_link_libraries(test_dsp_drumkit_${t} PRIVATE sonora_drumkit)
  add_test(NAME dsp_drumkit_${t} COMMAND test_dsp_drumkit_${t})
endforeach()
add_executable(test_dsp_drumkit_import tests/test_drumkit_import.cpp)
target_link_libraries(test_dsp_drumkit_import PRIVATE sonora_drumkit_import sonora_audiofile sonora_dsp)
add_test(NAME dsp_drumkit_import COMMAND test_dsp_drumkit_import)

# The synthesised factory kit (factory.h).
add_subdirectory(factory)
