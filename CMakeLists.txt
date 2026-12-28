cmake_minimum_required(VERSION 3.16)
project(sonora LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Per compiler: MSVC does not take -Wall/-Wextra (it reads them as /Wall-like
# or unknown options).
add_compile_options(
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall>
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wextra>
  $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)

# Executables read narrow strings as UTF-8 (tools/windows-utf8.manifest).
if(MSVC)
  add_link_options("/MANIFEST:EMBED" "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/tools/windows-utf8.manifest")
endif()

# The platform selection (ADR-0008 §3). linux builds everything the appliance
# ships; neutral builds the modules that are standard C++17 only, which the
# `portable` CI job compiles on Windows with MSVC; windows is reserved.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(SONORA_PLATFORM_DEFAULT linux)
else()
  set(SONORA_PLATFORM_DEFAULT neutral)
endif()
set(SONORA_PLATFORM "${SONORA_PLATFORM_DEFAULT}" CACHE STRING
    "Platform to build for: linux or neutral (windows is reserved)")
set_property(CACHE SONORA_PLATFORM PROPERTY STRINGS linux neutral windows)
if(SONORA_PLATFORM STREQUAL "windows")
  message(FATAL_ERROR "drivers/asio and the Windows entry layer do not exist yet; "
                      "use SONORA_PLATFORM=neutral")
elseif(NOT SONORA_PLATFORM STREQUAL "linux" AND NOT SONORA_PLATFORM STREQUAL "neutral")
  message(FATAL_ERROR "SONORA_PLATFORM must be linux or neutral, not '${SONORA_PLATFORM}'")
endif()
if(SONORA_PLATFORM STREQUAL "linux")
  set(SONORA_BACKENDS_DEFAULT "jack;fake")
else()
  set(SONORA_BACKENDS_DEFAULT "fake")
endif()
set(SONORA_BACKENDS "${SONORA_BACKENDS_DEFAULT}" CACHE STRING
    "Audio backends linked into the entry layer")
message(STATUS "SONORA_PLATFORM=${SONORA_PLATFORM} SONORA_BACKENDS=${SONORA_BACKENDS}")

# The plugin package is a product of its own (owner, 2026-11-05): with this
# on, only what the native plugins and their tests need is configured
# (common/*, plugins/native), not the engine, the host, the drivers or the
# UI. tools/build-plugins.sh --package and tools/package-plugins.sh use it.
# Windows VST3 bundles (MSVC), for the Windows package only; off in the
# Portable job so it stays a test of the neutral modules.
option(SONORA_WINDOWS_VST3 "Build the native plugins as Windows VST3 bundles" OFF)
option(SONORA_PLUGINS_ONLY "Configure only the native plugin suite and what it links" OFF)
# ADR-0071: under SONORA_PLATFORM=neutral, also configure ui/qt and the modules
# it links, so the nightly's Portable job builds the Qt interface under MSVC.
# Off elsewhere; the Linux build already configures all of it.
option(SONORA_PORTABLE_UI "With SONORA_PLATFORM=neutral, also configure ui/qt" OFF)

# The RealtimeSanitizer build (tools/build-rtsan.sh, CI's rtsan job; ADR-0007,
# first 2026-10-12 update). Every SONORA_RT function is [[clang::nonblocking]]
# under this compiler, so RTSan aborts a test that allocates, locks or makes
# a blocking call inside one. -Wfunction-effects is the same rule read at
# compile time; it stays a warning because it cannot see through libstdc++
# (it infers nothing past std::__throw_length_error), and the runtime check
# is the gate.
option(SONORA_RTSAN "Build with -fsanitize=realtime (Clang 20 or later)" OFF)
if(SONORA_RTSAN)
  if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR CMAKE_CXX_COMPILER_VERSION VERSION_LESS 20)
    message(FATAL_ERROR "SONORA_RTSAN needs Clang 20 or later; this is ${CMAKE_CXX_COMPILER_ID} "
                        "${CMAKE_CXX_COMPILER_VERSION}")
  endif()
  add_compile_options(-fsanitize=realtime -fno-omit-frame-pointer -Wfunction-effects)
  add_link_options(-fsanitize=realtime)
endif()

# Any sanitizer build: SONORA_RTSAN, or -fsanitize= (/fsanitize= on MSVC) in
# the flags, as CI's TSan and ASan/UBSan jobs and the nightly asan build pass
# them. A sanitizer slows code by a factor nobody knows, so the native
# suites' wall-clock and CPU bars are reported there, not held (the measure
# harness's Suite::check_time_le); every correctness bar is held. A CMake
# define rather than the compiler's macros alone: GCC announces UBSan with
# none.
string(TOUPPER "${CMAKE_BUILD_TYPE}" SONORA_BUILD_TYPE_UPPER)
if(SONORA_RTSAN OR "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${SONORA_BUILD_TYPE_UPPER}}" MATCHES "(^| )[-/]fsanitize=")
  set(SONORA_SANITIZED ON)
else()
  set(SONORA_SANITIZED OFF)
endif()
message(STATUS "Sanitizer build (time bars reported, not held): ${SONORA_SANITIZED}")

# Every executable lands in the build root, so build/sonora-engine stays where
# tools/build-iso.sh and tools/test-engine-docker.sh look for it.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

find_package(Threads REQUIRED)

# Before any add_subdirectory(), so the root CTestTestfile picks up every
# module's tests and `ctest --test-dir build` runs them all.
enable_testing()

# Modules and the dependency graph: ADR-0007 §1. Each module exposes only its
# own include/ directory, so an include across an edge it does not link fails
# to compile. Listed by layer; a module may only link the ones above it.
add_subdirectory(common/base)
# Strict JSON for the session file and the key maps (ADR-0009 §5), layer 0.
add_subdirectory(common/json)
# The version, build id and channel (ADR-0343), and the update check's
# interfaces and fakes (ADR-0344); neutral, standard C++ only.
add_subdirectory(common/version)
add_subdirectory(common/update)
if(SONORA_PLATFORM STREQUAL "linux" OR SONORA_PORTABLE_UI)
add_subdirectory(common/midi)
# The session document (ADR-0009), layer 1 beside common/audiofile. It links
# common/midi for notes and edits (ADR-0014 §1), above it in this list.
add_subdirectory(common/model)
# Elastic audio's pure half (ADR-0136): warp maps, the quantize planner and
# the Stretcher interface; no stretcher library here.
if(EXISTS ${CMAKE_SOURCE_DIR}/common/stretch/CMakeLists.txt)
  add_subdirectory(common/stretch)
endif()
# Groove templates (ADR-0115), pure functions over the model's tempo map.
add_subdirectory(common/groove)
# Loop catalog interfaces and fakes (ADR-0163).
add_subdirectory(common/loops)
endif()
# The OS seam (ADR-0008). Linked only by modules that need an OS service.
add_subdirectory(common/platform)
# Presets of the AI tone/mix family (ADR-0330): codec, validator, library.
# Neutral: json, sha256 and the OS seam for its atomic write.
add_subdirectory(common/presets)
# The take file (BWF writer, reader, crash recovery). Standard C++ plus the
# OS seam, so the neutral build and the MSVC job compile it (ADR-0008 P2).
add_subdirectory(common/audiofile)
if((SONORA_PLATFORM STREQUAL "linux" OR SONORA_PORTABLE_UI) AND NOT SONORA_PLUGINS_ONLY)
# A session folder on disk (ADR-0015 §3, §6), layer 2 on common/model and
# common/platform: the engine's saver writes through it.
add_subdirectory(common/session_files)
endif()
# Neutral DSP for the native plugin suite and the meters (ADR-0011 §2.1),
# layer 1 on common/base.
add_subdirectory(common/dsp)
# Spectral match (ADR-0379 §5): the per-bin matching filter, on common/dsp's FFT.
add_subdirectory(common/spectral_match)
# Plucked-string synthesis (ADR-0381): AS Guitar Layer's clean layer.
add_subdirectory(common/pluck)
# Drum kits (ADR-0400): the .askit file, the kit folder, kits from WAV hits.
add_subdirectory(common/drumkit)
# Guitar cabinets as data (ADR-0417): AS Cab and its editor.
add_subdirectory(common/cabinets)
# The native plugin suite (ADR-0011): the SDK, the format adapters, the
# measurement harness, and every processor directory found under
# plugins/native (see plugins/native/README.md: adding one edits no list).
add_subdirectory(plugins/native)
if(SONORA_PLATFORM STREQUAL "linux" AND NOT SONORA_PLUGINS_ONLY)
# sonora-analyze: the offline analysis passes and the mix assistant's planner
# (ADR-0011 3.4, ADR-0046). On common/model, so Linux-only like it.
add_subdirectory(plugins/analyze)
endif()

# The neutral modules and their tests, as one target: what CI's Portable
# (MSVC) job builds, so a new test target there needs no edit to ci.yml.
sonora_define_portable_target()

# Packaging shell tests (system.install.desktop_deb): pure, temp root, fake
# id/usermod/ulimit, no sudo. Label packaging; the container test
# (tools/test-deb-container.sh) is nightly only and not a ctest.
if(UNIX)
  foreach(_pt test-install-script test-launcher-limits test-apply-update
                 test-launcher-open test-mime-package
                 test-installer-association test-kit-leak-guard)
    add_test(NAME packaging_${_pt}
             COMMAND bash ${CMAKE_SOURCE_DIR}/tools/${_pt}.sh)
    set_tests_properties(packaging_${_pt} PROPERTIES
      LABELS packaging SKIP_RETURN_CODE 77 TIMEOUT 120)
  endforeach()
endif()

# ADR-0007 §7: every test carries its module's ctest label, so a squad runs
# `ctest -L core` or `-L ui` for a quick loop. Appended, so labels a module
# sets itself ("slow", "plugins") stay. Needs CMake 3.28 (the TESTS directory
# property); older CMake builds the same tests without the module labels.
# The gate is still the unlabelled, full ctest.
function(sonora_label_module_tests dir label)
  if(CMAKE_VERSION VERSION_LESS 3.28)
    return()
  endif()
  set(_dirs "${CMAKE_CURRENT_SOURCE_DIR}/${dir}")
  while(_dirs)
    list(POP_FRONT _dirs _d)
    get_property(_tests DIRECTORY "${_d}" PROPERTY TESTS)
    foreach(_t IN LISTS _tests)
      set_property(TEST "${_t}" DIRECTORY "${_d}" APPEND PROPERTY LABELS "${label}")
    endforeach()
    get_property(_subs DIRECTORY "${_d}" PROPERTY SUBDIRECTORIES)
    list(APPEND _dirs ${_subs})
  endwhile()
endfunction()

# ADR-0071: the Qt interface and the neutral modules it links (ui/tui and
# anything POSIX stay out). sonora_portable_ui is what the nightly builds.
if(SONORA_PORTABLE_UI AND NOT SONORA_PLATFORM STREQUAL "linux" AND NOT SONORA_PLUGINS_ONLY)
  add_subdirectory(contracts/api)
  add_subdirectory(ui/keymap)
  add_subdirectory(ui/client)
  set(_ui_extra_dirs)
  add_subdirectory(ui/qt)
  # ui/qt links the stems dialog model (ADR-0223); the full build adds it below.
  if(EXISTS ${CMAKE_SOURCE_DIR}/ui/stems/CMakeLists.txt)
    # ui/qt already adds it on this path; a second add is a CMake error.
    if(NOT TARGET sonora_ui_stems)
      add_subdirectory(ui/stems)
    endif()
    list(APPEND _ui_extra_dirs ui/stems)
  endif()
  # The session library links the groove onsets and the Warp panel (ADR-0115,
  # ADR-0136); both modules are neutral.
  foreach(_d ui/groove ui/elastic)
    add_subdirectory(${_d})
    list(APPEND _ui_extra_dirs ${_d})
  endforeach()
  _sonora_collect_targets(${CMAKE_SOURCE_DIR}/ui/qt _ui_targets)
  # ui/keymap and ui/qt pull ui/edit_tools in; its test is label ui, so it must be built too.
  _sonora_collect_targets(${CMAKE_SOURCE_DIR}/ui/edit_tools _edit_tools_targets)
  list(APPEND _ui_targets ${_edit_tools_targets})
  foreach(_d ${_ui_extra_dirs})
    _sonora_collect_targets(${CMAKE_SOURCE_DIR}/${_d} _extra_targets)
    list(APPEND _ui_targets ${_extra_targets})
  endforeach()
  set(_ui_deps)
  foreach(_t ${_ui_targets})
    get_target_property(_type ${_t} TYPE)
    if(_type STREQUAL "EXECUTABLE" OR _type STREQUAL "STATIC_LIBRARY")
      list(APPEND _ui_deps ${_t})
    endif()
  endforeach()
  add_custom_target(sonora_portable_ui DEPENDS ${_ui_deps})
  sonora_label_module_tests(ui/keymap ui)
  sonora_label_module_tests(ui/client ui)
  sonora_label_module_tests(ui/qt ui)
  if(EXISTS ${CMAKE_SOURCE_DIR}/ui/stems/CMakeLists.txt)
    sonora_label_module_tests(ui/stems ui)
  endif()
endif()

# Everything below is POSIX or Qt: the neutral build stops here, and so does
# the plugins-only one.
if(NOT SONORA_PLATFORM STREQUAL "linux" OR SONORA_PLUGINS_ONLY)
  sonora_label_module_tests(common/base base)
  sonora_label_module_tests(common/json json)
  sonora_label_module_tests(common/version version)
  sonora_label_module_tests(common/update update)
  sonora_label_module_tests(common/platform platform)
  sonora_label_module_tests(common/dsp dsp)
  sonora_label_module_tests(common/spectral_match dsp)
  sonora_label_module_tests(common/pluck dsp)
  sonora_label_module_tests(common/drumkit dsp)
  sonora_label_module_tests(common/cabinets native)
  sonora_label_module_tests(plugins/native native)
  return()
endif()
add_subdirectory(contracts/api)
# audio.elastic's contract tests (ADR-0136), on contracts/api's targets.
if(EXISTS ${CMAKE_SOURCE_DIR}/contracts/api/elastic/CMakeLists.txt)
  add_subdirectory(contracts/api/elastic)
endif()
add_subdirectory(contracts/backend)
# Control surface events in, feedback out (ADR-0007 4.4, ADR-0040).
add_subdirectory(contracts/surfaces)
# The engine <-> plugin host shared-memory layout, accepted as layout 1
# (ADR-0012 §5).
add_subdirectory(contracts/plugin)
# Optional: skipped, with one status line, where lilv is not installed.
# tools/build-plugins.sh builds and tests it. Before engine/plugin_client,
# whose end-to-end tests run it when it is built.
add_subdirectory(plugins/host)
add_subdirectory(engine/core)
# Offline converters (ADR-0007 M10); the engine never links them.
add_subdirectory(interchange)
# The opt-in Claude layer (ADR-0155), on common/model; the engine never links it.
add_subdirectory(assistant)
# sonora-agent-tools, the ssp/1 MCP tool server (ai.agent_protocol, ADR-0337).
add_subdirectory(tools/agent)
add_subdirectory(drivers/support)
add_subdirectory(drivers/jack)
# ALSA direct (ADR-0053). Its logic builds and tests everywhere; libasound is optional.
add_subdirectory(drivers/alsa)
# MCU control surface over a MIDI port (ADR-0055); after contracts/api.
add_subdirectory(drivers/surfaces)
# Platform-neutral (ADR-0008): the backend engine tests run on, any OS.
add_subdirectory(drivers/fake)
# The engine's side of the plugin boundary (ADR-0012 checklist 4). Linked
# by engine/core, added above, for PluginChainRunner; it links
# common/platform PRIVATE so engine/core still cannot include a platform
# header (ADR-0007 §1).
add_subdirectory(engine/plugin_client)
# The plug-in editor service contract and its fake (ADR-0088); header-only.
add_subdirectory(engine/editor_service)
add_subdirectory(ui/keymap)
add_subdirectory(ui/tui)
# LTC sync's audio-thread tap and control-thread runner (ADR-0124 amendment
# of 2026-11-15), on drivers/ltc, which drivers/support adds; before
# engine/control, which links it.
add_subdirectory(engine/sync)
# Follower interfaces brought to the master's clock (ADR-0289).
add_subdirectory(engine/clock_domain)
add_subdirectory(engine/control)
# The audio.elastic job and its stretcher adapter (ADR-0136), on sonora_control.
if(EXISTS ${CMAKE_SOURCE_DIR}/engine/elastic/CMakeLists.txt)
  add_subdirectory(engine/elastic)
endif()
add_subdirectory(engine/app)
# The interfaces' side of the socket (M7). After engine/app: its test runs
# sonora-engine as a process, a build-order dependency, never a link.
add_subdirectory(ui/client)
# Listen on the phone (ADR-0361): a helper beside the engine, after
# ui/client and drivers/jack, which it links. Linux with JACK only.
if(SONORA_PLATFORM STREQUAL "linux" AND "jack" IN_LIST SONORA_BACKENDS)
  add_subdirectory(phone)
endif()
# Optional: skipped, with one status line, where Qt 6 is not installed (the
# engine's build container and CI). tools/build-ui.sh builds it.
add_subdirectory(ui/qt)
# time.groove's panel and command, a module of its own (ADR-0115).
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/groove/CMakeLists.txt)
  add_subdirectory(ui/groove)
endif()
# The Split into stems dialog model (ADR-0223).
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/stems/CMakeLists.txt AND NOT TARGET sonora_ui_stems)
  add_subdirectory(ui/stems)
endif()
# tempo.edit detect (ADR-0114).
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/beat/CMakeLists.txt)
  add_subdirectory(ui/beat)
endif()
# The Tone Match window's Qt-free half (ADR-0309); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/tone_match/CMakeLists.txt AND NOT TARGET sonora_ui_tone_match)
  add_subdirectory(ui/tone_match)
endif()
# The Mix Balance window's Qt-free half (ADR-0315); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/mix_balance/CMakeLists.txt AND NOT TARGET sonora_ui_mix_balance)
  add_subdirectory(ui/mix_balance)
endif()
# The Master Assistant window's Qt-free half (ADR-0318); needs the Tone Match half above.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/master_assistant/CMakeLists.txt AND NOT TARGET sonora_ui_master_assistant)
  add_subdirectory(ui/master_assistant)
endif()
# The Vocal Glue window's Qt-free half (ADR-0312/0313); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/vocal_glue/CMakeLists.txt AND NOT TARGET sonora_ui_vocal_glue)
  add_subdirectory(ui/vocal_glue)
endif()
# The Guitar Rebuild window's Qt-free half (ADR-0379); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/guitar_rebuild/CMakeLists.txt AND NOT TARGET sonora_ui_guitar_rebuild)
  add_subdirectory(ui/guitar_rebuild)
endif()
# The AS Guitar Layer window's Qt-free half (ADR-0381); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/guitar_layer/CMakeLists.txt AND NOT TARGET sonora_ui_guitar_layer)
  add_subdirectory(ui/guitar_layer)
endif()
# The Drum Kit Maker's Qt-free half (ADR-0400); ui/qt adds it first where Qt is found.
if(TARGET sonora_drumkit AND NOT TARGET sonora_ui_drum_kit)
  add_subdirectory(ui/drum_kit)
endif()
# AS Root's note map, the Qt-free half (ADR-0413); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/root_notes/CMakeLists.txt AND TARGET sonora_pitch AND NOT TARGET sonora_ui_root_notes)
  add_subdirectory(ui/root_notes)
endif()
# The Sync Tracks window's Qt-free half (ADR-0353); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/sync_tracks/CMakeLists.txt AND NOT TARGET sonora_ui_sync_tracks)
  add_subdirectory(ui/sync_tracks)
endif()
# The Mix Agent panel's Qt-free half (ai.agent_protocol U1); ui/qt adds it first where Qt is found.
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/agent/CMakeLists.txt AND NOT TARGET sonora_ui_agent)
  add_subdirectory(ui/agent)
endif()
# The preset strip's Qt-free half (ADR-0330, ai.presets_agent F1/F2).
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/presets/CMakeLists.txt)
  add_subdirectory(ui/presets)
endif()
# The elastic audio editor and its command (ADR-0136).
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/elastic/CMakeLists.txt)
  add_subdirectory(ui/elastic)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/tce/CMakeLists.txt)
  add_subdirectory(ui/tce)
endif()

# Module labels (see sonora_label_module_tests above). The neutral modules
# are labelled here too; the early return above covers the neutral build.
sonora_label_module_tests(common/base base)
sonora_label_module_tests(common/json json)
sonora_label_module_tests(common/version version)
sonora_label_module_tests(common/update update)
sonora_label_module_tests(common/platform platform)
sonora_label_module_tests(common/dsp dsp)
sonora_label_module_tests(common/spectral_match dsp)
sonora_label_module_tests(common/pluck dsp)
sonora_label_module_tests(common/drumkit dsp)
sonora_label_module_tests(common/cabinets native)
sonora_label_module_tests(plugins/native native)
sonora_label_module_tests(common/audiofile audiofile)
sonora_label_module_tests(common/midi midi)
sonora_label_module_tests(common/model model)
sonora_label_module_tests(common/groove model)
sonora_label_module_tests(common/loops model)
sonora_label_module_tests(common/session_files session_files)
sonora_label_module_tests(common/presets presets)
sonora_label_module_tests(contracts/api contracts)
sonora_label_module_tests(contracts/backend contracts)
sonora_label_module_tests(contracts/surfaces contracts)
sonora_label_module_tests(contracts/plugin contracts)
sonora_label_module_tests(plugins/host pluginhost)
sonora_label_module_tests(engine/core core)
sonora_label_module_tests(engine/plugin_client plugin_client)
sonora_label_module_tests(engine/editor_service control)
sonora_label_module_tests(engine/control control)
sonora_label_module_tests(engine/sync drivers)
sonora_label_module_tests(engine/clock_domain core)
sonora_label_module_tests(engine/app app)
sonora_label_module_tests(drivers/support drivers)
sonora_label_module_tests(drivers/jack drivers)
sonora_label_module_tests(drivers/fake drivers)
sonora_label_module_tests(drivers/alsa drivers)
sonora_label_module_tests(drivers/clock drivers)
sonora_label_module_tests(drivers/ltc drivers)
sonora_label_module_tests(drivers/surfaces drivers)
sonora_label_module_tests(interchange interchange)
sonora_label_module_tests(assistant assistant)
sonora_label_module_tests(tools/agent agent)
sonora_label_module_tests(plugins/analyze analyze)
sonora_label_module_tests(ui/keymap ui)
sonora_label_module_tests(ui/tui ui)
sonora_label_module_tests(ui/client ui)
if(TARGET sonora_phone_core)
  sonora_label_module_tests(phone phone)
endif()
sonora_label_module_tests(ui/qt ui)
sonora_label_module_tests(ui/groove ui)
sonora_label_module_tests(ui/stems ui)
sonora_label_module_tests(ui/beat ui)
sonora_label_module_tests(ui/tone_match ui)
sonora_label_module_tests(ui/mix_balance ui)
sonora_label_module_tests(ui/master_assistant ui)
sonora_label_module_tests(ui/vocal_glue ui)
sonora_label_module_tests(ui/guitar_rebuild ui)
sonora_label_module_tests(ui/guitar_layer ui)
if(TARGET sonora_ui_drum_kit)
  sonora_label_module_tests(ui/drum_kit ui)
endif()
if(TARGET sonora_ui_root_notes)
  sonora_label_module_tests(ui/root_notes ui)
endif()
sonora_label_module_tests(ui/sync_tracks ui)
sonora_label_module_tests(ui/agent ui)
sonora_label_module_tests(ui/presets ui)
sonora_label_module_tests(ui/smart_controls ui)
# One literal line per elastic module: tools/check-test-labels.sh greps for it.
if(EXISTS ${CMAKE_SOURCE_DIR}/common/stretch/CMakeLists.txt)
  sonora_label_module_tests(common/stretch model)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/contracts/api/elastic/CMakeLists.txt)
  sonora_label_module_tests(contracts/api/elastic contracts)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/engine/elastic/CMakeLists.txt)
  sonora_label_module_tests(engine/elastic control)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/elastic/CMakeLists.txt)
  sonora_label_module_tests(ui/elastic ui)
endif()
if(EXISTS ${CMAKE_SOURCE_DIR}/ui/tce/CMakeLists.txt)
  sonora_label_module_tests(ui/tce ui)
endif()

# The desktop .deb/.tgz (ADR-0290): only the full Linux build reaches here.
include(${CMAKE_SOURCE_DIR}/cmake/SonoraPackaging.cmake)
