# Interchange (ADR-0007 section 4.5, M10): other formats to and from the
# native session, offline, in the short-lived sonora-convert process. Layer 3
# on common/model, common/midi and common/session_files. Nothing here is
# reachable from the audio thread, and engine/core never links it.
add_library(sonora_interchange STATIC
  src/aaf_import.cpp
  src/aaf_map.cpp
  src/aaf_map_util.cpp
  src/aaf_place.cpp
  src/aaf_stereo.cpp
  src/aaf_mix.cpp
  src/aaf_rational.cpp
  src/convert.cpp
  src/essence_lookup.cpp
  src/foreign_import.cpp
  src/mxf_essence.cpp
  src/session_io.cpp
  src/smf_export.cpp
  src/smf_import.cpp
)
target_include_directories(sonora_interchange PUBLIC include)
target_link_libraries(sonora_interchange PUBLIC sonora_model sonora_midi sonora_session_files sonora_audiofile)

add_executable(sonora-convert app/main.cpp)
target_link_libraries(sonora-convert PRIVATE sonora_interchange)

# Golden sessions in and out, an SMF round trip, and the command line.
add_executable(test_interchange tests/test_interchange.cpp)
target_link_libraries(test_interchange PRIVATE sonora_interchange)
target_compile_definitions(test_interchange PRIVATE
  SONORA_MODEL_FIXTURES="${CMAKE_SOURCE_DIR}/common/model/tests/fixtures")
add_test(NAME interchange COMMAND test_interchange)

# AAF contract: the neutral document, the reader seam and the importer's errors.
add_executable(test_aaf_contract tests/test_aaf_contract.cpp)
target_link_libraries(test_aaf_contract PRIVATE sonora_interchange)
target_include_directories(test_aaf_contract PRIVATE tests)
add_test(NAME aaf_contract COMMAND test_aaf_contract)

# File > Import > Session's library call: support list, refusals, fixtures.
add_executable(test_foreign_import tests/test_foreign_import.cpp)
target_link_libraries(test_foreign_import PRIVATE sonora_interchange)
target_compile_definitions(test_foreign_import PRIVATE
  SONORA_AAF_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/aaf"
  SONORA_PTX_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/ptx/tests/fixtures")
add_test(NAME interchange_foreign_import COMMAND test_foreign_import)
set_tests_properties(interchange_foreign_import PROPERTIES SKIP_RETURN_CODE 77)

add_executable(test_essence_lookup tests/test_essence_lookup.cpp)
target_link_libraries(test_essence_lookup PRIVATE sonora_interchange)
target_include_directories(test_essence_lookup PRIVATE src)
add_test(NAME essence_lookup COMMAND test_essence_lookup)

# AAF mapper on hand-built documents: 25 fps, transition, filler, missing UMID,
# overlap refused.
add_executable(test_aaf_map tests/test_aaf_map.cpp)
target_link_libraries(test_aaf_map PRIVATE sonora_interchange)
target_include_directories(test_aaf_map PRIVATE src)
add_test(NAME aaf_map COMMAND test_aaf_map)

# MXF OP-Atom PCM reader, no libaaf needed.
add_executable(test_mxf_essence tests/test_mxf_essence.cpp)
target_link_libraries(test_mxf_essence PRIVATE sonora_interchange)
target_include_directories(test_mxf_essence PRIVATE src)
add_test(NAME mxf_essence COMMAND test_mxf_essence)
set_tests_properties(mxf_essence PROPERTIES LABELS interchange)

# The mix half: fader, pan, mute, solo, automation, clip gain lines, curves,
# stereo and missing media, on hand-built documents.
add_executable(test_aaf_mix_map tests/test_aaf_mix_map.cpp)
target_link_libraries(test_aaf_mix_map PRIVATE sonora_interchange)
target_include_directories(test_aaf_mix_map PRIVATE src)
add_test(NAME aaf_mix_map COMMAND test_aaf_mix_map)

# Pro Tools stereo tracks (two mono slots) fold into one 2-channel track.
add_executable(test_aaf_stereo_pairs tests/test_aaf_stereo_pairs.cpp)
target_link_libraries(test_aaf_stereo_pairs PRIVATE sonora_interchange)
target_include_directories(test_aaf_stereo_pairs PRIVATE src)
add_test(NAME aaf_stereo_pairs COMMAND test_aaf_stereo_pairs)

# libaaf (GPL-2.0-or-later) reads the AAF container. Optional and never fetched: with
# the option off, sonora-convert says so and exits 1 instead of importing
# nothing. The library is found, not built, so the offline build stays offline.
option(SONORA_WITH_LIBAAF "Read AAF files through libaaf" OFF)
if(SONORA_WITH_LIBAAF)
  find_path(LIBAAF_INCLUDE_DIR libaaf.h)
  find_library(LIBAAF_LIBRARY aaf)
  if(NOT LIBAAF_INCLUDE_DIR OR NOT LIBAAF_LIBRARY)
    message(FATAL_ERROR "SONORA_WITH_LIBAAF is ON but libaaf was not found")
  endif()
  target_sources(sonora_interchange PRIVATE src/aaf_libaaf_reader.cpp)
  target_include_directories(sonora_interchange PRIVATE ${LIBAAF_INCLUDE_DIR})
  target_link_libraries(sonora_interchange PUBLIC ${LIBAAF_LIBRARY})

  add_executable(test_aaf_libaaf tests/test_aaf_libaaf.cpp)
  target_link_libraries(test_aaf_libaaf PRIVATE sonora_interchange)
  target_compile_definitions(test_aaf_libaaf PRIVATE
    SONORA_AAF_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  add_test(NAME aaf_libaaf COMMAND test_aaf_libaaf)

  # Fixture import path: skipped (exit 77) while MC_Fades.aaf is not committed.
  add_executable(test_aaf_fixture tests/test_aaf_fixture.cpp)
  target_link_libraries(test_aaf_fixture PRIVATE sonora_interchange)
  target_include_directories(test_aaf_fixture PRIVATE src)
  target_compile_definitions(test_aaf_fixture PRIVATE
    SONORA_AAF_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/aaf")
  add_test(NAME aaf_fixture COMMAND test_aaf_fixture)
  set_tests_properties(aaf_fixture PROPERTIES SKIP_RETURN_CODE 77)
else()
  target_sources(sonora_interchange PRIVATE src/aaf_reader_off.cpp)
endif()

# OMF import (ADR-0160), read-only.
add_subdirectory(omf)
add_subdirectory(aaf_export)
add_subdirectory(ptx)

# sonora-convert dispatches .omf: run_convert needs the OMF importer, and
# sonora_omf already links sonora_interchange (a static cycle is legal).
target_link_libraries(sonora_interchange PUBLIC sonora_omf)
# ptx glue (convert_ptx.cpp) needs the mapper and media copy.
target_sources(sonora_interchange PRIVATE src/convert_ptx.cpp)
target_link_libraries(sonora_interchange PUBLIC sonora_ptx_map sonora_ptx_media)
if(TARGET sonora_ptx_libptformat)
  target_compile_definitions(sonora_interchange PRIVATE SONORA_WITH_LIBPTFORMAT=1)
  target_link_libraries(sonora_interchange PUBLIC sonora_ptx_libptformat)
endif()

add_executable(test_omf_convert tests/test_omf_convert.cpp)
target_link_libraries(test_omf_convert PRIVATE sonora_interchange)
add_test(NAME omf_convert COMMAND test_omf_convert)
set_tests_properties(omf_convert PROPERTIES LABELS interchange)

if(NOT TARGET sonora_ptx_libptformat)
  target_compile_definitions(test_interchange PRIVATE SONORA_PTX_READER_OFF=1)
endif()
