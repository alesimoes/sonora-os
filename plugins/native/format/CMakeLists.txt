# The format adapters (ADR-0011 §1.2, stage N1): each native processor as an
# LV2 bundle and a VST3 bundle, through DPF behind our own interface.
#
# - sonora_native_format: the format-neutral half (Bridge). Neutral C++17
#   (ADR-0008), tested here without any plugin format.
# - sonora_native_plugin(): what a processor's CMakeLists calls to get its
#   two bundles. The DPF glue (src/dpf/) is compiled per bundle and format,
#   because DPF describes a plugin with per-bundle macros.
#
# DPF is vendored under third_party/dpf at a pinned commit, the LV2 and VST3
# parts only (third_party/dpf/SONORA.md: commit, licence, what was left
# out). ISC, as ADR-0011 §5 allows until the owner rules on the suite's
# licence. No processor sees it: replacing it is this directory only.
#
# Edges (ADR-0011 §2.2): plugins/native/sdk. The bundle targets are created
# in each processor's directory and link that processor and this library:
# the plugins/native/<name> -> plugins/native/format edge.

add_library(sonora_native_format STATIC src/bridge.cpp src/response_publisher.cpp)
target_include_directories(sonora_native_format PUBLIC include)
target_link_libraries(sonora_native_format PUBLIC sonora_native_sdk)

# A processor of the test's own, so the adapter is tested without linking a
# real processor (format must not depend on plugins/native/<name>).
add_executable(test_native_format tests/test_bridge.cpp)
target_link_libraries(test_native_format PRIVATE sonora_native_format Threads::Threads)
# The test replaces operator new and delete with malloc and free to count
# allocations; GCC flags the free() inside the replaced delete as a
# mismatch, which it is not.
target_compile_options(test_native_format PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME native_format COMMAND test_native_format)

# The response-publish hook on a fake bundle (ADR-0272 amendment 2026-11-17).
add_executable(test_native_format_response tests/test_response_publisher.cpp)
target_link_libraries(test_native_format_response PRIVATE sonora_native_format)
target_compile_options(test_native_format_response PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)
add_test(NAME native_format_response COMMAND test_native_format_response)

# Bundles are Linux-only for now, like the host that loads them. DPF itself
# builds on Windows and macOS; turning those on is a packaging decision for
# a Windows Sonora (ADR-0008), not a code change here.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  if(WIN32 AND MSVC AND SONORA_WINDOWS_VST3)
    include(${CMAKE_CURRENT_SOURCE_DIR}/windows.cmake)
    return()
  endif()
  message(STATUS "plugins/native/format: LV2 and VST3 bundles are built on Linux only; skipped")
  function(sonora_native_plugin)
  endfunction()
  return()
endif()

set(SONORA_DPF_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/dpf CACHE INTERNAL "")
set(SONORA_FORMAT_DIR ${CMAKE_CURRENT_SOURCE_DIR} CACHE INTERNAL "")
# Where the bundles land: a host test finds them here, and `cmake --install`
# copies them to the standard search paths (lib/lv2, lib/vst3).
set(SONORA_NATIVE_LV2_DIR ${CMAKE_BINARY_DIR}/native/lv2 CACHE INTERNAL "")
set(SONORA_NATIVE_VST3_DIR ${CMAKE_BINARY_DIR}/native/vst3 CACHE INTERNAL "")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  set(SONORA_VST3_ARCH x86_64-linux CACHE INTERNAL "")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
  set(SONORA_VST3_ARCH aarch64-linux CACHE INTERNAL "")
else()
  set(SONORA_VST3_ARCH ${CMAKE_SYSTEM_PROCESSOR}-linux CACHE INTERNAL "")
endif()

# The N1 checkpoint's two outside judges (ADR-0011 §1.2): lv2lint and
# Steinberg's VST3 validator, run on every bundle when installed. The
# sonora-plugins image has both (tools/Dockerfile.plugins), and
# tools/build-plugins.sh sets SONORA_REQUIRE_PLUGIN_VALIDATORS so CI fails
# rather than skipping them; a developer's machine without them still builds.
find_program(SONORA_LV2LINT lv2lint)
find_program(SONORA_VST3_VALIDATOR validator)
option(SONORA_REQUIRE_PLUGIN_VALIDATORS "Fail the configure step when lv2lint or the VST3 validator is missing" OFF)
if(SONORA_REQUIRE_PLUGIN_VALIDATORS AND (NOT SONORA_LV2LINT OR NOT SONORA_VST3_VALIDATOR))
  message(FATAL_ERROR "plugins/native/format: SONORA_REQUIRE_PLUGIN_VALIDATORS is ON and lv2lint "
                      "or the VST3 validator is missing (tools/Dockerfile.plugins builds both)")
endif()

# Every bundle target, so tests can depend on all of them at once.
add_custom_target(sonora_native_bundles ALL)

# Drives a bundle binary as a host would, where DPF's wrappers meet the
# audio thread (the RT audit of PR #40): processing without activation must
# not allocate, an oversized VST3 block is refused, and parameters set from
# another thread do not race. Run per bundle below, and by the sanitizer
# jobs. ENABLE_EXPORTS: the bundle must bind to the driver's counting
# operator new.
add_executable(sonora_native_bundle_driver tests/linux/bundle_driver.cpp
  tests/linux/driver_vst3.cpp tests/linux/driver_vst3_bus.cpp tests/linux/driver_lv2.cpp
  tests/linux/driver_lv2_state.cpp tests/linux/driver_lv2_heard.cpp)
target_include_directories(sonora_native_bundle_driver SYSTEM PRIVATE ${SONORA_DPF_DIR}/distrho/src)
target_link_libraries(sonora_native_bundle_driver PRIVATE ${CMAKE_DL_LIBS} Threads::Threads sonora_plugin_protocol)
set_target_properties(sonora_native_bundle_driver PROPERTIES ENABLE_EXPORTS ON)
# The default burst is unchanged for every plugin that does not opt in.
add_test(NAME native_format_burst COMMAND sonora_native_bundle_driver --scenario burst)
target_compile_options(sonora_native_bundle_driver PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-mismatched-new-delete>)

# sonora_native_plugin(<name> FACTORY <fn> DISPLAY <name> UID <4 chars>
#                      MONO_UID <4 chars> LV2_CATEGORY <uri>
#                      VST3_CATEGORIES <list> [TIMEPOS] [SIDECHAIN])
#
# Builds, from sonora_native_<name>, two layouts in each format (ADR-0011
# N1): sonora-<name>.lv2 and .vst3, stereo (2 in, 2 out), and
# sonora-<name>-mono.lv2 and .vst3 (1 in, 1 out), each with the TTL DPF
# generates from the parameter table and the JSON descriptor. A host puts
# the mono build on a mono track; nothing is replicated or summed for it.
# <fn> is the processor's factory in namespace sonora::native, declared in
# sonora/native/<name>.h. <uid> and <mono uid> are the VST3 class IDs'
# plugin words: never change one, saved sessions find the plugin by it.
# DATA: the processor keeps what it learned (sdk state_data.h); asked at save.
# FILES: the processor has file slots (sdk files.h); each is a filename-path
# state (plugin.cpp, ADR-0029 section 6 amendment). LINK <targets>: libraries
# the factory lives in, when it is not sonora_native_<name> itself.
# MEMORYLESS: with its defaults the processor keeps no signal memory (the
# utility's gain and routing), so the driver's "a burst left state that
# reset() cleared" proof is waived for it (bundle_driver.cpp).
# STATE_PARAMS: "<Descriptor index>=<value>" pairs the driver sets before
# its reset checks, for a processor whose defaults keep no signal memory.
# PROOF_FILE <path>: loaded into slot SLOT_ID before the driver's reset
# checks, so they run with that file (the amp: a small test network in
# place of its built-in capture); the checks are not waived.
# PASSTHROUGH_MONO: see below (bundle_driver --passthrough).
# TELEMETRY: the processor publishes through native::Telemetry; the LV2 driver
# then checks the host hand-over lands (--telemetry 1).
# SIDECHAIN: the processor takes a key (Descriptor::sidechain), and each
# layout gets a key input with as many channels as its main input.
option(SONORA_INSTALL_EXPERIMENTAL "Install bundles marked EXPERIMENTAL" OFF)
function(sonora_native_plugin name)
  cmake_parse_arguments(P "TIMEPOS;SIDECHAIN;EXPERIMENTAL;FILES;MEMORYLESS;TELEMETRY;WIDEN;PASSTHROUGH_MONO;KEY_ALWAYS;RESET_REFERENCE;DATA" "FACTORY;DISPLAY;UID;MONO_UID;LV2_CATEGORY;VST3_CATEGORIES;SLOT_ID;SLOT_KIND;PROOF_FILE;BURST_TONE_HZ;KEY_PARAM" "LINK;STATE_PARAMS;SLOT_FILES" ${ARGN})
  foreach(uid "${P_UID}" "${P_MONO_UID}")
    string(LENGTH "${uid}" uid_len)
    if(NOT uid_len EQUAL 4)
      message(FATAL_ERROR "sonora_native_plugin(${name}): UID and MONO_UID must be 4 characters")
    endif()
  endforeach()
  # The learned data is one more plugin state: only a bundle with file state
  # has any (DistrhoPluginInfo.h.in), so DATA alone would be silently lost.
  if(P_DATA AND NOT P_FILES)
    message(FATAL_ERROR "sonora_native_plugin(${name}): DATA needs FILES")
  endif()
  if(P_UID STREQUAL P_MONO_UID)
    message(FATAL_ERROR "sonora_native_plugin(${name}): UID and MONO_UID must differ")
  endif()

  # A plugin is a shared object: everything linked into it is
  # position-independent. Code generation for the arithmetic is unchanged,
  # so the golden files still hold.
  foreach(dep sonora_base sonora_json sonora_dsp sonora_native_sdk sonora_native_format
              sonora_native_${name} ${P_LINK})
    set_property(TARGET ${dep} PROPERTY POSITION_INDEPENDENT_CODE ON)
  endforeach()

  set_property(GLOBAL APPEND PROPERTY SONORA_NATIVE_PLUGINS ${name})
  if(P_SIDECHAIN)
    set_property(GLOBAL PROPERTY SONORA_NATIVE_${name}_SIDECHAIN 1)
  endif()
  # The stereo layout keeps the names, URI and class ID it shipped with in
  # PR #40; the mono one is "-mono" beside it.
  _sonora_native_bundle(${name} "" 2 "${P_UID}" "${P_DISPLAY}")
  _sonora_native_bundle(${name} "-mono" 1 "${P_MONO_UID}" "${P_DISPLAY} (mono)")
endfunction()

# One layout, as an LV2 and a VST3 bundle. Reads the caller's P_* values.
function(_sonora_native_bundle name suffix channels uid display)
  set(b ${name}${suffix})  # the bundle's own name: eq, eq-mono
  set(gen ${CMAKE_CURRENT_BINARY_DIR}/dpf${suffix})
  set(SONORA_NAME ${name})
  set(SONORA_VARIANT "${channels} channel(s)")
  set(SONORA_LV2_URI "urn:sonora:native:${b}")
  set(SONORA_FACTORY ${P_FACTORY})
  set(SONORA_DISPLAY_NAME "${display}")
  set(SONORA_UID ${uid})
  # WIDEN: the stereo layout's descriptor says "widen": true, so the engine
  # may run it fed mono on a mono track it makes stereo (ADR-0367).
  set(widen_args)
  if(P_WIDEN AND channels EQUAL 2)
    set(widen_args --widen 1)
  endif()
  set(SONORA_LV2_CATEGORY ${P_LV2_CATEGORY})
  set(SONORA_VST3_CATEGORIES ${P_VST3_CATEGORIES})
  set(SONORA_CHANNELS ${channels})
  if(P_SIDECHAIN)
    set(SONORA_SIDECHAIN_CHANNELS ${channels})
  else()
    set(SONORA_SIDECHAIN_CHANNELS 0)
  endif()
  if(P_FILES)
    set(SONORA_FILE_STATE 1)
  else()
    set(SONORA_FILE_STATE 0)
  endif()
  if(P_DATA)
    set(SONORA_DATA_STATE 1)
  else()
    set(SONORA_DATA_STATE 0)
  endif()
  if(P_TIMEPOS)
    set(SONORA_TIMEPOS 1)
  else()
    set(SONORA_TIMEPOS 0)
  endif()
  configure_file(${SONORA_FORMAT_DIR}/src/dpf/DistrhoPluginInfo.h.in ${gen}/DistrhoPluginInfo.h @ONLY)
  configure_file(${SONORA_FORMAT_DIR}/src/dpf/entry.cpp.in ${gen}/entry.cpp @ONLY)

  set(dpf_sources ${SONORA_DPF_DIR}/distrho/DistrhoPluginMain.cpp)
  # DPF's own code is third-party: its warnings are not ours to fix.
  set_source_files_properties(${dpf_sources} PROPERTIES COMPILE_OPTIONS "-w")

  foreach(fmt lv2 vst3)
    string(TOUPPER ${fmt} FMT)
    set(t sonora-${b}-${fmt})
    add_library(${t} MODULE ${dpf_sources} ${SONORA_FORMAT_DIR}/src/dpf/plugin.cpp ${gen}/entry.cpp)
    # SONORA_DPF_QUIET: no fprintf from DPF's wrappers on the audio thread
    # (third_party/dpf/SONORA.md, patch 6). The bundle-files generator
    # below keeps DPF's messages.
    target_compile_definitions(${t} PRIVATE DISTRHO_PLUGIN_TARGET_${FMT} SONORA_DPF_QUIET)
    target_include_directories(${t} PRIVATE ${gen})
    target_include_directories(${t} SYSTEM PRIVATE ${SONORA_DPF_DIR}/distrho)
    target_link_libraries(${t} PRIVATE ${P_LINK} sonora_native_${name} sonora_native_format)
    # Only the format's entry points are exported; lv2lint's symbol check
    # holds us to it.
    set_target_properties(${t} PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden
                          VISIBILITY_INLINES_HIDDEN ON POSITION_INDEPENDENT_CODE ON)
    add_dependencies(sonora_native_bundles ${t})
  endforeach()

  # Clang links the RTSan runtime into executables only; a bundle built
  # under SONORA_RTSAN takes __rtsan_* from the host that loads it, so it
  # cannot promise to have no undefined symbols.
  if(SONORA_RTSAN)
    set(no_undefined)
  else()
    set(no_undefined -Wl,--no-undefined)
  endif()

  set(lv2_bundle ${SONORA_NATIVE_LV2_DIR}/sonora-${b}.lv2)
  set_target_properties(sonora-${b}-lv2 PROPERTIES
    OUTPUT_NAME sonora-${b}_dsp
    LIBRARY_OUTPUT_DIRECTORY ${lv2_bundle})
  target_link_options(sonora-${b}-lv2 PRIVATE
    -Wl,--version-script=${SONORA_FORMAT_DIR}/src/dpf/lv2.version ${no_undefined})

  set(vst3_bundle ${SONORA_NATIVE_VST3_DIR}/sonora-${b}.vst3)
  set_target_properties(sonora-${b}-vst3 PROPERTIES
    OUTPUT_NAME sonora-${b}
    LIBRARY_OUTPUT_DIRECTORY ${vst3_bundle}/Contents/${SONORA_VST3_ARCH})
  target_link_options(sonora-${b}-vst3 PRIVATE
    -Wl,--version-script=${SONORA_FORMAT_DIR}/src/dpf/vst3.version ${no_undefined})

  # The generated files (ADR-0011 §2.4, one table): the LV2 TTL, by DPF's
  # exporter, and the JSON descriptor the Sonora UI builds the editor from
  # (§2.6), in both bundles. Built into a small executable from the same
  # sources rather than dlopen()ing the bundle: no platform loader in the
  # build, and it runs under the sanitizers like everything else.
  set(gen_t sonora-${b}-bundle-files)
  add_executable(${gen_t} ${dpf_sources} ${SONORA_FORMAT_DIR}/src/dpf/plugin.cpp ${gen}/entry.cpp
                 ${SONORA_FORMAT_DIR}/src/dpf/bundle_files.cpp)
  target_compile_definitions(${gen_t} PRIVATE DISTRHO_PLUGIN_TARGET_LV2)
  target_include_directories(${gen_t} PRIVATE ${gen})
  target_include_directories(${gen_t} SYSTEM PRIVATE ${SONORA_DPF_DIR}/distrho)
  target_link_libraries(${gen_t} PRIVATE ${P_LINK} sonora_native_${name} sonora_native_format)
  set_target_properties(${gen_t} PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
  add_custom_command(TARGET sonora-${b}-lv2 POST_BUILD
    COMMAND $<TARGET_FILE:${gen_t}> --lv2 sonora-${b}_dsp ${widen_args} --descriptor ${lv2_bundle}/descriptor.json
    WORKING_DIRECTORY ${lv2_bundle}
    COMMENT "Generating the TTL and descriptor of sonora-${b}.lv2"
    VERBATIM)
  add_dependencies(sonora-${b}-lv2 ${gen_t})
  add_custom_command(TARGET sonora-${b}-vst3 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${vst3_bundle}/Contents/Resources
    COMMAND $<TARGET_FILE:${gen_t}> ${widen_args} --descriptor ${vst3_bundle}/Contents/Resources/descriptor.json
    COMMENT "Generating the descriptor of sonora-${b}.vst3"
    VERBATIM)
  add_dependencies(sonora-${b}-vst3 ${gen_t})

  # The bundle binaries under the driver above. Named native_format_* so the
  # TSan job, which skips the single-threaded native_* tests, runs these.
  # "late" is the VST3 automation timing DPF gives (ADR-0011 Amendment 2),
  # held as a test so a change in it is seen.
  set(drive $<TARGET_FILE:sonora_native_bundle_driver>)
  math(EXPR inputs "${SONORA_CHANNELS} + ${SONORA_SIDECHAIN_CHANNELS}")
  # A bundle with file state has an event output port too: --state 1.
  set(state_args --state ${SONORA_FILE_STATE})
  set(memoryless_args)
  if(P_MEMORYLESS)
    set(memoryless_args --memoryless 1)
  endif()
  # STATE_PARAMS "<Descriptor index>=<plain value>" ...: the driver sets
  # them on every instance (bundle_driver.cpp, g_state_params).
  foreach(sp ${P_STATE_PARAMS})
    list(APPEND memoryless_args --state-param ${sp})
  endforeach()
  # PROOF_FILE <path>: a file the driver loads into the slot (SLOT_ID) before
  # its reset proofs, for a processor whose signal memory is in its file
  # (tests/linux/proof_file.h).
  if(P_PROOF_FILE)
    list(APPEND memoryless_args --proof-file ${P_PROOF_FILE} --slot-id ${P_SLOT_ID} --uri ${SONORA_LV2_URI})
  endif()
  # BURST_TONE_HZ <hz>: the reset proofs' burst is a continuous sine (see
  # g_burst_tone_hz), for a processor that needs a tone to hold any state.
  if(P_BURST_TONE_HZ)
    list(APPEND memoryless_args --burst-tone ${P_BURST_TONE_HZ})
  endif()
  # KEY_PARAM "<Descriptor index>=<plain value>": what makes it act on its key,
  # for a processor whose switch is not "External key". KEY_ALWAYS: it has no
  # switch and never keys from its own input (driver_vst3_bus.cpp, vst3_nokey).
  if(P_KEY_PARAM)
    list(APPEND memoryless_args --key-param ${P_KEY_PARAM})
  endif()
  if(P_KEY_ALWAYS)
    list(APPEND memoryless_args --key-always 1)
  endif()
  # RESET_REFERENCE: it eases in from a reset, so the setup scenario compares
  # with an instance that was reset too (driver_common.h).
  if(P_RESET_REFERENCE)
    list(APPEND memoryless_args --reset-reference 1)
  endif()
  # PASSTHROUGH_MONO: the mono layout copies its input whatever the
  # parameters are (a side-signal processor), so the late scenario may find
  # no audible parameter there (driver_vst3.cpp, g_passthrough).
  if(P_PASSTHROUGH_MONO AND channels EQUAL 1)
    list(APPEND memoryless_args --passthrough 1)
  endif()
  list(APPEND state_args ${memoryless_args})
  if(P_TELEMETRY)
    list(APPEND state_args --telemetry 1)
  endif()
  add_test(NAME native_format_lazy_lv2_${b}
           COMMAND ${drive} --lv2 $<TARGET_FILE:sonora-${b}-lv2> --bundle ${lv2_bundle}/
                   --inputs ${inputs} --outputs ${SONORA_CHANNELS} ${state_args} --scenario lazy)
  # options:set between two run() calls (bundle_driver.cpp, lv2_options).
  add_test(NAME native_format_options_lv2_${b}
           COMMAND ${drive} --lv2 $<TARGET_FILE:sonora-${b}-lv2> --bundle ${lv2_bundle}/
                   --inputs ${inputs} --outputs ${SONORA_CHANNELS} ${state_args} --scenario options)
  # The class E gate below applies to the LV2 bundle too: "options" compares
  # a burst with a fresh instance, and a capture refused on a busy machine
  # plays the dry input, which carries no state (failed so under the micro
  # build's parallel ctest, 2026-11-29).
  if(b MATCHES "^(tubeneural|amp(-mono)?$)")
    foreach(t native_format_lazy_lv2_${b} native_format_options_lv2_${b})
      set_property(TEST ${t} APPEND PROPERTY LABELS timing)
      set_tests_properties(${t} PROPERTIES RUN_SERIAL TRUE)
    endforeach()
  endif()
  if(P_FILES)
    # The file the state names, through state:mapPath and the Worker.
    # SLOT_KIND json|nam|files / SLOT_ID <id>: the slot is a JSON shape or a .nam
    # network, not a WAV.
    set(slot_args)
    if(P_SLOT_ID)
      list(APPEND slot_args --slot-id ${P_SLOT_ID})
    endif()
    if(P_SLOT_KIND)
      list(APPEND slot_args --slot-kind ${P_SLOT_KIND})
    endif()
    # SLOT_FILES <a> <b>: the two files a "nam" slot is driven with.
    foreach(sf ${P_SLOT_FILES})
      list(APPEND slot_args --slot-file ${sf})
    endforeach()
    # DATA: the scenario also restores and saves what was learned.
    if(P_DATA)
      list(APPEND slot_args --data 1)
    endif()
    add_test(NAME native_format_state_lv2_${b}
             COMMAND ${drive} --lv2 $<TARGET_FILE:sonora-${b}-lv2> --bundle ${lv2_bundle}/
                     --inputs ${inputs} --outputs ${SONORA_CHANNELS} --state 1 --uri ${SONORA_LV2_URI}
                     ${memoryless_args} ${slot_args} --scenario state)
    # The amp compares renders of captures the same gate times at load.
    if(b MATCHES "^amp(-mono)?$")
      set_property(TEST native_format_state_lv2_${b} APPEND PROPERTY LABELS timing)
      set_tests_properties(native_format_state_lv2_${b} PROPERTIES RUN_SERIAL TRUE)
    endif()
  endif()
  # "nokey": an inactive or missing key bus is no key, not a silent one
  # (bridge.h). "wide": an over-wide bus prints nothing from process().
  # "setup": setupProcessing() between two process() calls (vst3_setup).
  set(scenarios lazy oversize threads late wide setup)
  if(P_SIDECHAIN)
    list(APPEND scenarios nokey)
  endif()
  foreach(scenario ${scenarios})
    add_test(NAME native_format_${scenario}_vst3_${b}
             COMMAND ${drive} --vst3 $<TARGET_FILE:sonora-${b}-vst3> ${memoryless_args} --scenario ${scenario})
    # The capture's load-time timing gate (class E) refuses it on a busy
    # machine, so the bundle plays another render: alone, with the timing
    # label (see the same note in plugins/host/CMakeLists.txt).
    # The amp bundle too: its proofs run with a network loaded (PROOF_FILE), and
    # setupProcessing() times it again, so under the real-time sanitizer's
    # parallel ctest the re-activated instance was refused where the fresh one
    # was not (native_format_setup_vst3_amp, 2026-11-29; 6 of 6 pass alone).
    if(b MATCHES "^(tubeneural|amp(-mono)?$)")
      set_property(TEST native_format_${scenario}_vst3_${b} APPEND PROPERTY LABELS timing)
      set_tests_properties(native_format_${scenario}_vst3_${b} PROPERTIES RUN_SERIAL TRUE)
    endif()
  endforeach()

  if(SONORA_LV2LINT)
    add_test(NAME native_lv2lint_${b}
             COMMAND ${SONORA_LV2LINT} -I ${lv2_bundle}/ ${SONORA_LV2_URI})
    set_tests_properties(native_lv2lint_${b} PROPERTIES LABELS plugins)
  endif()
  if(SONORA_VST3_VALIDATOR)
    add_test(NAME native_vst3_validator_${b} COMMAND ${SONORA_VST3_VALIDATOR} ${vst3_bundle})
    set_tests_properties(native_vst3_validator_${b} PROPERTIES LABELS plugins)
  endif()

  # EXPERIMENTAL: built and tested, not installed, until the processor holds
  # its ADR-0011 3.5 CPU class (a processor over its class does not ship).
  if(NOT P_EXPERIMENTAL OR SONORA_INSTALL_EXPERIMENTAL)
    install(DIRECTORY ${lv2_bundle} DESTINATION lib/lv2)
    install(DIRECTORY ${vst3_bundle} DESTINATION lib/vst3)
    # install(DIRECTORY) copies the .so as built; only install(TARGETS) honours
    # CPACK_STRIP_FILES, and lintian rejects an unstripped binary in the .deb.
    get_filename_component(_vst3_name ${vst3_bundle} NAME)
    get_filename_component(_lv2_name ${lv2_bundle} NAME)
    install(CODE "
      if(CMAKE_INSTALL_DO_STRIP)
        file(GLOB_RECURSE _so
             \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/lib/vst3/${_vst3_name}/*.so\"
             \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/lib/lv2/${_lv2_name}/*.so\")
        foreach(f \${_so})
          execute_process(COMMAND \"${CMAKE_STRIP}\" \"\${f}\")
        endforeach()
      endif()")
  endif()

  # For the host tests and the validators (plugins/host/CMakeLists.txt):
  # where the bundles are, and the VST3 class ID the host loads by.
  # DPF builds the 16-byte ID from four 32-bit words, "DPF " "clas" <uid>
  # <brand>, stored in host byte order: on little-endian Linux each word's
  # characters come out reversed.
  string(SUBSTRING "${uid}" 0 1 c0)
  string(SUBSTRING "${uid}" 1 1 c1)
  string(SUBSTRING "${uid}" 2 1 c2)
  string(SUBSTRING "${uid}" 3 1 c3)
  string(HEX "${c3}${c2}${c1}${c0}" uid_hex)
  string(TOUPPER "2046504473616C63${uid_hex}61726E53" cid)
  set_property(GLOBAL PROPERTY SONORA_NATIVE_${b}_VST3_ID "vst3:${cid}")
  set_property(GLOBAL PROPERTY SONORA_NATIVE_${b}_LV2_URI "${SONORA_LV2_URI}")
endfunction()
