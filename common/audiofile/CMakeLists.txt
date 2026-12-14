add_library(sonora_audiofile STATIC src/wav_writer.cpp src/wav_reader.cpp src/wav_recovery.cpp
  src/wrap_sidecar.cpp src/audio_export.cpp src/export_file.cpp src/flac_bits.cpp src/audio_import.cpp src/peak_file.cpp
  src/lossy_registry.cpp src/audio_file_reader.cpp src/mp3_reader.cpp src/minimp3_impl.cpp)

# MP3 decoding for import and reference files (ADR-0378): minimp3, CC0,
# vendored unmodified under third_party/minimp3, so every build (static,
# MSVC, the image) reads MP3 with no system library. Its warnings are its own.
target_include_directories(sonora_audiofile PRIVATE third_party/minimp3)
if(NOT MSVC)
  set_source_files_properties(src/minimp3_impl.cpp PROPERTIES COMPILE_OPTIONS "-w")
endif()

# Opus and Vorbis export (ADR-0182): optional. A codec whose libraries are not
# found is not compiled and not registered, so asking for it is refused when
# a bounce starts. The image and CI install the -dev packages.
find_package(PkgConfig QUIET)
set(SONORA_LOSSY_LIBS "")
if(PkgConfig_FOUND)
  pkg_check_modules(SONORA_OGG QUIET IMPORTED_TARGET ogg)
  pkg_check_modules(SONORA_OPUS QUIET IMPORTED_TARGET opus)
  pkg_check_modules(SONORA_VORBIS QUIET IMPORTED_TARGET vorbis vorbisenc vorbisfile)
endif()
if(SONORA_OGG_FOUND AND SONORA_OPUS_FOUND)
  target_sources(sonora_audiofile PRIVATE src/opus_encoder.cpp)
  target_compile_definitions(sonora_audiofile PRIVATE SONORA_HAVE_OPUS)
  target_link_libraries(sonora_audiofile PRIVATE PkgConfig::SONORA_OGG PkgConfig::SONORA_OPUS)
  set(SONORA_HAVE_OPUS_EXPORT TRUE)
endif()
if(SONORA_OGG_FOUND AND SONORA_VORBIS_FOUND)
  target_sources(sonora_audiofile PRIVATE src/vorbis_encoder.cpp)
  target_compile_definitions(sonora_audiofile PRIVATE SONORA_HAVE_VORBIS)
  target_link_libraries(sonora_audiofile PRIVATE PkgConfig::SONORA_OGG PkgConfig::SONORA_VORBIS)
  set(SONORA_HAVE_VORBIS_EXPORT TRUE)
endif()

# MP3 export over LAME (ADR-0263 §2, §3). LAME is LGPL: it is linked as a
# shared object only, never a static archive. AUTO turns it on when a shared
# libmp3lame is found; static-link and MSVC configurations default to OFF and
# refuse ON by name (Windows releases exclude MP3 until a LAME DLL package is
# chosen). OFF registers no factory: file=mp3 is refused, nothing written.
if(MSVC OR CMAKE_EXE_LINKER_FLAGS MATCHES "(^| )-static( |$)")
  set(_sonora_mp3_default OFF)
else()
  set(_sonora_mp3_default AUTO)
endif()
set(SONORA_MP3 "${_sonora_mp3_default}" CACHE STRING "MP3 export over a shared libmp3lame: AUTO, ON or OFF")
set_property(CACHE SONORA_MP3 PROPERTY STRINGS AUTO ON OFF)
if(NOT SONORA_MP3 MATCHES "^(AUTO|ON|OFF)$")
  message(FATAL_ERROR "SONORA_MP3 is AUTO, ON or OFF, not '${SONORA_MP3}'")
endif()
if(SONORA_MP3 STREQUAL "ON" AND NOT _sonora_mp3_default STREQUAL "AUTO")
  message(FATAL_ERROR "SONORA_MP3=ON refused: this is a static or MSVC build, and LAME "
                      "(LGPL-2.0-or-later) may only be linked as a shared library (ADR-0263 §2)")
endif()
if(NOT SONORA_MP3 STREQUAL "OFF")
  find_path(SONORA_LAME_INCLUDE_DIR lame.h PATH_SUFFIXES lame)
  # Only the shared object is looked for, so a static archive beside it can
  # never be picked.
  find_library(SONORA_LAME_LIBRARY
    NAMES "${CMAKE_SHARED_LIBRARY_PREFIX}mp3lame${CMAKE_SHARED_LIBRARY_SUFFIX}")
  if(SONORA_LAME_INCLUDE_DIR AND SONORA_LAME_LIBRARY)
    target_sources(sonora_audiofile PRIVATE src/mp3_encoder.cpp)
    target_compile_definitions(sonora_audiofile PRIVATE SONORA_HAVE_MP3)
    target_include_directories(sonora_audiofile PRIVATE "${SONORA_LAME_INCLUDE_DIR}")
    target_link_libraries(sonora_audiofile PRIVATE "${SONORA_LAME_LIBRARY}")
    set(SONORA_HAVE_MP3_EXPORT TRUE)
  elseif(SONORA_MP3 STREQUAL "ON")
    message(FATAL_ERROR "SONORA_MP3=ON but no shared libmp3lame was found (install libmp3lame-dev)")
  endif()
endif()
message(STATUS "Lossy export: opus=${SONORA_HAVE_OPUS_EXPORT} vorbis=${SONORA_HAVE_VORBIS_EXPORT} "
               "mp3=${SONORA_HAVE_MP3_EXPORT} (SONORA_MP3=${SONORA_MP3})")
target_include_directories(sonora_audiofile PUBLIC include)
# common/platform for the take file's exclusive, close-on-exec create and its
# periodic sync (ADR-0008 Â§3; ADR-0009 Consequences).
target_link_libraries(sonora_audiofile PUBLIC sonora_base PRIVATE sonora_platform)

add_executable(test_wav_writer tests/test_wav_writer.cpp)
target_link_libraries(test_wav_writer PRIVATE sonora_audiofile)
add_test(NAME wav_writer COMMAND test_wav_writer)

add_executable(test_wav_reader tests/test_wav_reader.cpp)
target_link_libraries(test_wav_reader PRIVATE sonora_audiofile)
add_test(NAME wav_reader COMMAND test_wav_reader)

# A child process started while a take is open does not inherit it
# (ADR-0008 V3: OS-specific tests live in tests/posix, built if(UNIX)).
if(UNIX)
  # Needs the POSIX create_exclusive, not the unsupported stub's.
  if(SONORA_PLATFORM STREQUAL "linux")
    add_executable(test_wav_writer_cloexec tests/posix/test_wav_writer_cloexec.cpp)
    target_link_libraries(test_wav_writer_cloexec PRIVATE sonora_audiofile sonora_platform)
    add_test(NAME wav_writer_cloexec COMMAND test_wav_writer_cloexec)
  endif()

  # A file-size limit stands in for a full disk (RLIMIT_FSIZE).
  add_executable(test_wav_writer_full_disk tests/posix/test_wav_writer_full_disk.cpp)
  target_link_libraries(test_wav_writer_full_disk PRIVATE sonora_audiofile)
  add_test(NAME wav_writer_full_disk COMMAND test_wav_writer_full_disk)
endif()

# A take whose engine died before closing it gets the length on disk
# (session-format.md, "Crash recovery"); a finished or foreign file is left
# as it is.
add_executable(test_wav_recovery tests/test_wav_recovery.cpp)
target_link_libraries(test_wav_recovery PRIVATE sonora_audiofile)
add_test(NAME wav_recovery COMMAND test_wav_recovery)

# A loop take's wrap list next to its file (ADR-0016 §2).
add_executable(test_wrap_sidecar tests/test_wrap_sidecar.cpp)
target_link_libraries(test_wrap_sidecar PRIVATE sonora_audiofile)
add_test(NAME wrap_sidecar COMMAND test_wrap_sidecar)

# Delivery files (interchange.audio.export): BWF, WAV, AIFF and FLAC at 16,
# 24 and 32-bit float read back by parsers that share no code with the
# writers, bext fields, dither statistics, rate conversion. Portable.
add_executable(test_audio_export tests/test_audio_export.cpp)
target_link_libraries(test_audio_export PRIVATE sonora_audiofile)
add_test(NAME audio_export COMMAND test_audio_export)

# RF64 for a BWF/WAV export past the 32-bit sizes (ADR-0119): the size limit is
# lowered through the private OutFile so no test writes 4 GiB.
add_executable(test_audio_export_rf64 tests/test_audio_export_rf64.cpp)
target_link_libraries(test_audio_export_rf64 PRIVATE sonora_audiofile)
add_test(NAME audio_export_rf64 COMMAND test_audio_export_rf64)

# Import: any WAV to the session rate, as a BWF copy (ui.editing.import).
add_executable(test_audio_import tests/test_audio_import.cpp)
target_link_libraries(test_audio_import PRIVATE sonora_audiofile)
add_test(NAME audio_import COMMAND test_audio_import)

# MP3 through the decoding seam (ADR-0378): garbage, empty and mislabelled
# files refused with a reason and no destination left behind, everywhere. With
# LAME present, a tone is encoded with a LAME tag and imported back: the
# length is the source's exactly, the best alignment lag is zero, a truncated
# copy is refused, and a rate conversion keeps the length.
add_executable(test_audio_import_mp3 tests/test_audio_import_mp3.cpp)
target_link_libraries(test_audio_import_mp3 PRIVATE sonora_audiofile)
if(SONORA_HAVE_MP3_EXPORT)
  target_compile_definitions(test_audio_import_mp3 PRIVATE SONORA_HAVE_LAME)
  target_link_libraries(test_audio_import_mp3 PRIVATE "${SONORA_LAME_LIBRARY}")
  target_include_directories(test_audio_import_mp3 PRIVATE "${SONORA_LAME_INCLUDE_DIR}")
endif()
add_test(NAME audio_import_mp3 COMMAND test_audio_import_mp3)

# The overview file beside a take: multi-resolution min/max, built off the
# audio thread (ui.editing.waveform).
add_executable(test_peak_file tests/test_peak_file.cpp)
target_link_libraries(test_peak_file PRIVATE sonora_audiofile)
add_test(NAME peak_file COMMAND test_peak_file)

# The lossy codec seam (ADR-0182): an unavailable codec is refused at the
# start of a bounce with its name, a rejected licence cannot register, and a
# fake encoder runs through open, write and finish. Portable.
add_executable(test_lossy_registry tests/test_lossy_registry.cpp)
target_link_libraries(test_lossy_registry PRIVATE sonora_audiofile)
add_test(NAME lossy_registry COMMAND test_lossy_registry)

# Encode a sine, decode it with the library, check rate, duration and level;
# a codec that is not registered fails at the start. The decode checks run only
# for codecs this build carries.
add_executable(test_lossy_export tests/test_lossy_export.cpp)
target_link_libraries(test_lossy_export PRIVATE sonora_audiofile)
if(SONORA_HAVE_OPUS_EXPORT)
  target_compile_definitions(test_lossy_export PRIVATE SONORA_HAVE_OPUS)
  target_link_libraries(test_lossy_export PRIVATE PkgConfig::SONORA_OGG PkgConfig::SONORA_OPUS)
endif()
if(SONORA_HAVE_VORBIS_EXPORT)
  target_compile_definitions(test_lossy_export PRIVATE SONORA_HAVE_VORBIS)
  target_link_libraries(test_lossy_export PRIVATE PkgConfig::SONORA_VORBIS)
endif()
add_test(NAME lossy_export COMMAND test_lossy_export)

# MP3 (ADR-0263): a tone encoded CBR and VBR, every frame header walked by a
# parser that shares no code with LAME, then decoded with LAME's own decoder
# for length and level; out-of-range requests refused by name. Built only when
# SONORA_MP3 found LAME, so the MSVC/portable build (OFF) has no such test.
if(SONORA_HAVE_MP3_EXPORT)
  add_executable(test_lossy_mp3 tests/test_lossy_mp3.cpp)
  target_link_libraries(test_lossy_mp3 PRIVATE sonora_audiofile "${SONORA_LAME_LIBRARY}")
  target_include_directories(test_lossy_mp3 PRIVATE "${SONORA_LAME_INCLUDE_DIR}")
  add_test(NAME lossy_mp3 COMMAND test_lossy_mp3)
endif()
