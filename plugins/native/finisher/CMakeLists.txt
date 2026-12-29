# AS Finisher: the adaptive last stage of the master, built on Tonal
# Trim's blocks (ADR-0333), and the code its per-track variant shares
# (plugins/native/finisher_track, configured after this directory).
#
# Three layers, so each is tested without the next:
#   _core  the audio-thread engine (neutral C++17, no JSON, no host);
#   _data  profiles: data files and their parser (offline code; the data is
#          compiled in). The tips engine that reads the telemetry is in
#          plugins/analyze (finisher_tips), where the interface may reach it;
#   the SDK processor on top of both.
#
# Today's engine is the Classic one (plan finisher.role_rack, section 00):
# its code (src/classic, include/sonora/finisher/classic) and its profile
# data (data/classic, a copy, never shared with a later engine's files) are
# frozen, edited only for security or crash fixes, so the mixes made with
# it keep their sound. The headers' old paths forward to classic/.
add_library(sonora_native_finisher_core STATIC
  src/classic/hold.cpp
  src/classic/config.cpp
  src/classic/stages.cpp
  src/classic/ceiling.cpp
  src/classic/loudness_match.cpp
  src/classic/low_cut.cpp
  src/classic/core.cpp)
target_include_directories(sonora_native_finisher_core PUBLIC include)
target_link_libraries(sonora_native_finisher_core PUBLIC sonora_native_tonaltrim_core sonora_dsp)

# data/classic/*.json as byte arrays in a generated source; edited data re-runs CMake.
function(_finisher_embed out_var path)
  file(READ ${path} _hex HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _bytes "${_hex}")
  set(${out_var} "${_bytes}" PARENT_SCOPE)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${path})
endfunction()
_finisher_embed(FINISHER_PROFILES_MASTER_BYTES ${CMAKE_CURRENT_SOURCE_DIR}/data/classic/profiles_master.json)
_finisher_embed(FINISHER_PROFILES_TRACK_BYTES ${CMAKE_CURRENT_SOURCE_DIR}/data/classic/profiles_track.json)
configure_file(src/classic/embedded_data.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/embedded_data.cpp @ONLY)
# The Modern seed: data/*.json, its own copy (ADR-0356 section 11).
_finisher_embed(FINISHER_SEED_MASTER_BYTES ${CMAKE_CURRENT_SOURCE_DIR}/data/profiles_master.json)
_finisher_embed(FINISHER_SEED_TRACK_BYTES ${CMAKE_CURRENT_SOURCE_DIR}/data/profiles_track.json)
configure_file(src/modern/seed_data.cpp.in ${CMAKE_CURRENT_BINARY_DIR}/seed_data.cpp @ONLY)

add_library(sonora_native_finisher_data STATIC
  src/classic/profile.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/embedded_data.cpp
  src/modern/seed.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/seed_data.cpp
  src/modern/profile_schema2.cpp
  src/modern/role_profiles.cpp)
target_include_directories(sonora_native_finisher_data PUBLIC include PRIVATE src)
# The role profiles name path kinds (path_kinds.h), which live in _paths; the
# directory defines it below, CMake resolves the name at generation.
target_link_libraries(sonora_native_finisher_data PUBLIC sonora_native_finisher_core sonora_native_finisher_paths
                      sonora_json)

# The Modern parallel paths (ADR-0356 section 11; plan finisher.role_rack
# S1): the runner, the per-profile bank, the macros and the catalogue of
# path kinds. Neutral and kernel-free: tested against the fake factory.
add_library(sonora_native_finisher_paths STATIC
  src/modern/path_runner.cpp
  src/modern/path_bank.cpp
  src/modern/macros.cpp
  src/modern/path_kinds.cpp
  src/modern/glue.cpp)
target_include_directories(sonora_native_finisher_paths PUBLIC include)
target_link_libraries(sonora_native_finisher_paths PUBLIC sonora_native_sdk sonora_dsp sonora_json)

# Learn (plan finisher.role_rack S3): the bias resolve and the parameter
# writes, neutral and report-free (plugins/analyze reduces a report to its
# input; the dependency runs analyze -> native, never back).
add_library(sonora_native_finisher_learn STATIC src/modern/learn.cpp)
target_include_directories(sonora_native_finisher_learn PUBLIC include)
target_link_libraries(sonora_native_finisher_learn PUBLIC sonora_native_sdk sonora_native_finisher_data sonora_dsp)

# The Modern tonal stage (plan finisher.role_rack S2b): a role profile's HPF
# and taste sections, designed per profile on the control thread and run by
# a fixed bank on the audio thread. Neutral; the schema-2 header reaches
# sonora_json's header only.
# The Master's Tone and Trim (ADR-0356 section 17) are here too: two matched
# sections and a gain, nothing but sonora_dsp.
add_library(sonora_native_finisher_tonal STATIC src/modern/tonal_profile.cpp src/modern/taste_layer.cpp
  src/modern/tone.cpp src/modern/trim.cpp src/modern/high_cut.cpp src/modern/air.cpp src/modern/notes.cpp
  src/modern/band_width.cpp)
target_include_directories(sonora_native_finisher_tonal PUBLIC include)
# The Track's band Width (ADR-0356 s.19) runs AS Bass Mono's side crossover
# (side_crossover.h, public for this reuse).
target_link_libraries(sonora_native_finisher_tonal PUBLIC sonora_dsp sonora_json sonora_native_bass_mono)

# The real factory, the one place that links the existing kernels (no new
# DSP). Directories after this one define some of them; CMake resolves the
# names at generation.
# The Master's Loudness stage (loudness.h) is here too: it builds the clip
# kernel through the factory and reads the clip's parameter indices.
add_library(sonora_native_finisher_paths_native STATIC src/modern/path_factory_native.cpp src/modern/loudness.cpp)
target_include_directories(sonora_native_finisher_paths_native PUBLIC include)
target_link_libraries(sonora_native_finisher_paths_native
  PUBLIC sonora_native_finisher_paths
  PRIVATE sonora_native_compressor sonora_native_eq sonora_native_saturator sonora_native_transient
          sonora_native_gate sonora_native_deesser sonora_native_reverb sonora_native_bass_mono
          sonora_native_stereo_lock sonora_native_multiband sonora_native_utility sonora_native_tubeneural
          sonora_native_tape sonora_native_mixbus
  PUBLIC sonora_native_clip)

# Both variants' processor class and tables. The file slot and the level
# match are Tonal Trim's.
add_library(sonora_native_finisher STATIC src/processor.cpp src/master_tail.cpp src/param_tables.cpp)
target_include_directories(sonora_native_finisher PUBLIC include PRIVATE src)
target_link_libraries(sonora_native_finisher
  PUBLIC sonora_native_sdk sonora_native_finisher_core sonora_native_finisher_data sonora_native_tonaltrim_target
         sonora_native_finisher_paths_native sonora_native_finisher_learn sonora_native_finisher_tonal
  PRIVATE sonora_dsp)

# One executable per behaviour area; labelled `native` by the root's
# sonora_label_module_tests(plugins/native native). The signal helpers and
# CHECK macros are Tonal Trim's.
set(_finisher_test_includes ${CMAKE_CURRENT_SOURCE_DIR}/tests ${CMAKE_CURRENT_SOURCE_DIR}/../tonaltrim/tests)
foreach(_t spectral balance open stereo dynamics determinism level nonfinite low_cut)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher_core)
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

add_executable(test_native_finisher_profiles tests/test_profiles.cpp)
target_include_directories(test_native_finisher_profiles PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_profiles PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_profiles COMMAND test_native_finisher_profiles)
target_compile_definitions(test_native_finisher_profiles PRIVATE
  FINISHER_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

# The profile-pro contract (ADR-0356): ids, defaults, state version 2, the
# old state, the track profiles' dropped `side`.
add_executable(test_native_finisher_contract tests/test_contract.cpp)
target_include_directories(test_native_finisher_contract PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_contract PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_contract COMMAND test_native_finisher_contract)

# The master profiles against published spectral slopes, through audio
# synthesised in the test; the track profiles' limits against fundamentals.
add_executable(test_native_finisher_profile_validation tests/test_profile_validation.cpp)
target_include_directories(test_native_finisher_profile_validation PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_profile_validation PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_profile_validation COMMAND test_native_finisher_profile_validation)

# The profiles differ from one another (ADR-0356 decision 9: the shape gate
# and the rendered difference), and every profile, master and track, reaches
# its slope through the core.
foreach(_t profile_distinction profile_slopes)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# The processors as a host drives them: no allocation in process(), the
# telemetry frame, the descriptor's ids, non-finite input. Both variants.
add_executable(test_native_finisher_rt tests/test_rt.cpp)
target_include_directories(test_native_finisher_rt PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_rt PRIVATE sonora_native_finisher sonora_json)
add_test(NAME native_finisher_rt COMMAND test_native_finisher_rt)

# prepare() again and reset() forget everything: what the format drivers'
# options, setup and state scenarios check, held at the processor.
add_executable(test_native_finisher_reprepare tests/test_reprepare.cpp)
target_include_directories(test_native_finisher_reprepare PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_reprepare PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_reprepare COMMAND test_native_finisher_reprepare)

# No boost below 60 Hz, every profile, both variants (ADR-0356 section 9).
add_executable(test_native_finisher_sub_guard tests/test_sub_guard.cpp)
target_include_directories(test_native_finisher_sub_guard PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_sub_guard PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_sub_guard COMMAND test_native_finisher_sub_guard)

# Target on File with no file loaded is the profile, fresh or switched live.
add_executable(test_native_finisher_target_file tests/test_target_file.cpp)
target_include_directories(test_native_finisher_target_file PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_target_file PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_target_file COMMAND test_native_finisher_target_file)

# The Classic freeze (plan finisher.role_rack, section 00): every shipped
# profile renders as the build before the freeze did, and its saved states
# load as they did. The fixtures in tests/golden/ came from that build.
foreach(_t classic_golden classic_state)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  target_compile_definitions(test_native_finisher_${_t} PRIVATE
    FINISHER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden"
    FINISHER_CLASSIC_GOLDEN="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden/classic_render.txt")
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# Analyze: the held correction is static, saved and reopened the same
# (ADR-0356 section 20).
add_executable(test_native_finisher_hold tests/test_hold.cpp)
target_include_directories(test_native_finisher_hold PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_hold PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_hold COMMAND test_native_finisher_hold)

# The Classic profiles are compiled from data/classic only, never from the
# files a later engine reads.
add_executable(test_native_finisher_classic_isolation tests/test_classic_isolation.cpp)
target_include_directories(test_native_finisher_classic_isolation PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_classic_isolation PRIVATE sonora_native_finisher)
target_compile_definitions(test_native_finisher_classic_isolation PRIVATE
  FINISHER_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME native_finisher_classic_isolation COMMAND test_native_finisher_classic_isolation)

# ADR-0356 sections 11-14 (plan finisher.role_rack, S0): the engine
# selector and state v3, Modern-as-Classic until its stages ship, the
# schema-2 profile rules and the path factory's fake.
foreach(_t engine profile_schema2)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  target_compile_definitions(test_native_finisher_${_t} PRIVATE
    FINISHER_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    FINISHER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# The Modern path runner against the fake factory (alignment to the
# sample, no comb, silence = the base, mono/stereo, block size, non-finite),
# the bank's engine and macro gating, and the macros' state.
foreach(_t paths path_bank path_macros)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  target_compile_definitions(test_native_finisher_${_t} PRIVATE
    FINISHER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# ADR-0356 section 15 (plan finisher.role_rack C1): the status block's
# lock-free channel, never torn while the audio side publishes.
add_executable(test_native_finisher_status tests/test_status.cpp)
target_include_directories(test_native_finisher_status PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_status PRIVATE sonora_native_finisher Threads::Threads)
add_test(NAME native_finisher_status COMMAND test_native_finisher_status)
# Learn: bias limits, notch exclusion, recording vs generic taste, idempotence,
# at-target = no write, Classic refuses, and the processor's use of the slots.
add_executable(test_native_finisher_learn tests/test_learn.cpp)
target_include_directories(test_native_finisher_learn PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_learn PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_learn COMMAND test_native_finisher_learn)

# A phrase after a long stretch of bleed is not pulled down (the level match
# and the core's analysis hold through near-silence), and steady pink keeps
# its loudness.
add_executable(test_native_finisher_onset_after_bleed tests/test_onset_after_bleed.cpp)
target_include_directories(test_native_finisher_onset_after_bleed PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_onset_after_bleed PRIVATE sonora_native_finisher sonora_dsp)
add_test(NAME native_finisher_onset_after_bleed COMMAND test_native_finisher_onset_after_bleed)

# ADR-0356 section 18: the Classic seams' defaults pinned to the frozen
# constants, the quiet floor set and restored, no allocation through it.
add_executable(test_native_finisher_quiet_floor tests/test_quiet_floor.cpp)
target_include_directories(test_native_finisher_quiet_floor PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_quiet_floor PRIVATE sonora_native_finisher sonora_dsp)
add_test(NAME native_finisher_quiet_floor COMMAND test_native_finisher_quiet_floor)

# Every path kind built from the real kernels: every value lands on a
# parameter the kernel has, the latency fits the base's, the output is
# finite, and the sum with the base has no notch at 50-400 Hz.
add_executable(test_native_finisher_path_kinds tests/test_path_kinds.cpp)
target_include_directories(test_native_finisher_path_kinds PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_path_kinds PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_path_kinds COMMAND test_native_finisher_path_kinds)

# The first role profiles (plan finisher.role_rack S2): the seed's order and
# the `role` choice, the schema-2 and sub-60 Hz rules per role, the CPU gate
# (on / eco / gated), prepare() for every role, and Classic never seeing any
# of it.
add_executable(test_native_finisher_roles tests/test_roles.cpp)
target_include_directories(test_native_finisher_roles PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_roles PRIVATE sonora_native_finisher)
target_compile_definitions(test_native_finisher_roles PRIVATE
  FINISHER_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME native_finisher_roles COMMAND test_native_finisher_roles)

# The controls the 2026-12-27 audit read as dead, each on the signal it is
# for: Open on a muffled source, Dynamics on a burst, and the Track's macros
# on the roles that have a path for them (and on no other).
add_executable(test_native_finisher_controls_answer tests/test_controls_answer.cpp)
target_include_directories(test_native_finisher_controls_answer PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_controls_answer PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_controls_answer COMMAND test_native_finisher_controls_answer)

# The Modern tonal stage (plan finisher.role_rack S2b): per role the
# measured response against the profile's curve and the A.9 rails; role and
# recording-entry changes without a click, Classic and role None untouched.
foreach(_t modern_tonal_response modern_tonal_switch)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# The default track-name to role map (data/roles_default.json) against the
# seed: every role it names exists, every role has a way in (plan S2c, G4).
add_executable(test_native_finisher_role_map tests/test_role_map.cpp)
target_include_directories(test_native_finisher_role_map PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_role_map PRIVATE sonora_native_finisher)
target_compile_definitions(test_native_finisher_role_map PRIVATE
  FINISHER_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_test(NAME native_finisher_role_map COMMAND test_native_finisher_role_map)

# The Master's glue stage and `dense` profile (plan S8): off = identical,
# zero latency, no click on a change, aliasing, Classic untouched.
add_executable(test_native_finisher_glue tests/test_glue.cpp)
target_include_directories(test_native_finisher_glue PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_glue PRIVATE sonora_native_finisher)
target_compile_definitions(test_native_finisher_glue PRIVATE
  FINISHER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
add_test(NAME native_finisher_glue COMMAND test_native_finisher_glue)

# The Master's Loudness stage (ADR-0356 section 16; plan 11d): the stage on
# the real clip kernel (identity at 0, gated, no allocation, no click, mono
# and stereo, the curve's rules) and the processor around it (louder and
# denser through the whole chain, monotone, Classic and Modern-at-0 to the
# bit, state). And ADR-0356 section 17: the Tone stage alone (response,
# glides, gate, curve rules) and the Tone and Trim through the processor.
foreach(_t modern_loudness_stage modern_loudness_render modern_tone_stage modern_tone_render modern_trim)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  target_compile_definitions(test_native_finisher_${_t} PRIVATE
    FINISHER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# ADR-0356 section 19 (plan finisher.role_rack 11h, PR B): the Air, high
# cut, Notes and Width params pinned (ids, indices, ranges, defaults, absent
# values, not automatable), states saved before them, Classic and Modern at
# their defaults to the bit, the latency unchanged for every role.
add_executable(test_native_finisher_air_width_contract tests/test_air_width_contract.cpp)
target_include_directories(test_native_finisher_air_width_contract PRIVATE ${_finisher_test_includes})
target_link_libraries(test_native_finisher_air_width_contract PRIVATE sonora_native_finisher)
target_compile_definitions(test_native_finisher_air_width_contract PRIVATE
  FINISHER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/golden")
add_test(NAME native_finisher_air_width_contract COMMAND test_native_finisher_air_width_contract)

# ADR-0356 section 19 (plan 11h, PR C): the stages' DSP. Responses against
# the matched / LR4 formulas within 0.05 dB at 44.1, 48 and 96 kHz, slopes,
# limits, glides, bypass to the bit, faults; and through the processors.
foreach(_t air_notes_response band_width air_width_render)
  add_executable(test_native_finisher_${_t} tests/test_${_t}.cpp)
  target_include_directories(test_native_finisher_${_t} PRIVATE ${_finisher_test_includes})
  target_link_libraries(test_native_finisher_${_t} PRIVATE sonora_native_finisher)
  add_test(NAME native_finisher_${_t} COMMAND test_native_finisher_${_t})
endforeach()

# tools/session-to-profile.py on a small synthetic session (the owner's
# session is never copied into the repository). Python is optional: the
# Portable job without it skips the test, it is not a build requirement.
find_package(Python3 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME native_finisher_session_to_profile
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_session_to_profile.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/session-to-profile.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/synthetic_session.json)
else()
  # Reported as "Not Run (Disabled)", not silently absent.
  add_test(NAME native_finisher_session_to_profile COMMAND ${CMAKE_COMMAND} -E true)
  set_tests_properties(native_finisher_session_to_profile PROPERTIES DISABLED TRUE)
endif()

# tools/build-rack-session.py and tools/rack-acceptance.py (plan
# finisher.role_rack G4) on a 3-track backup the test builds itself.
if(Python3_Interpreter_FOUND)
  add_test(NAME native_finisher_rack_session
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rack_session.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/build-rack-session.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/rack-acceptance.py)
else()
  add_test(NAME native_finisher_rack_session COMMAND ${CMAKE_COMMAND} -E true)
  set_tests_properties(native_finisher_rack_session PROPERTIES DISABLED TRUE)
endif()

# tools/rack_mix_reference.py through build-rack-session.py --mix-reference
# (plan 11g): pan, folded volume lanes, extra tracks; synthetic sessions only.
if(Python3_Interpreter_FOUND)
  add_test(NAME native_finisher_rack_mix_reference
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rack_mix_reference.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/build-rack-session.py)
else()
  add_test(NAME native_finisher_rack_mix_reference COMMAND ${CMAKE_COMMAND} -E true)
  set_tests_properties(native_finisher_rack_mix_reference PROPERTIES DISABLED TRUE)
endif()

# tools/rack-finish-solve (plan finisher.role_rack 11h, 5.6): fits Air, high cut,
# notes and guitar width from a measured compare; fakes only, no engine.
if(Python3_Interpreter_FOUND)
  add_test(NAME native_finisher_rack_finish_solve
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rack_finish_solve.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools)
else()
  add_test(NAME native_finisher_rack_finish_solve COMMAND ${CMAKE_COMMAND} -E true)
  set_tests_properties(native_finisher_rack_finish_solve PROPERTIES DISABLED TRUE)
endif()

# tools/rack-loud-solve.py (plan 11d M4): secant step, clamp, stop rule, table
# and verdict on fake LUFS(loud) curves; no engine.
if(Python3_Interpreter_FOUND)
  add_test(NAME native_finisher_rack_loud_solve
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rack_loud_solve.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/rack-loud-solve.py)
else()
  add_test(NAME native_finisher_rack_loud_solve COMMAND ${CMAKE_COMMAND} -E true)
  set_tests_properties(native_finisher_rack_loud_solve PROPERTIES DISABLED TRUE)
endif()

# tools/rack_levels.py (plan 11f): the closed-loop per-role level balance on a
# fake world; tools/rack-role-levels.py and its engine side on a fake engine.
if(Python3_Interpreter_FOUND)
  add_test(NAME native_finisher_rack_levels
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rack_levels.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/rack_levels.py)
  add_test(NAME native_finisher_rack_levels_cli
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rack_levels_cli.py
                   ${CMAKE_CURRENT_SOURCE_DIR}/../../../tools/rack-role-levels.py)
else()
  foreach(_t native_finisher_rack_levels native_finisher_rack_levels_cli)
    add_test(NAME ${_t} COMMAND ${CMAKE_COMMAND} -E true)
    set_tests_properties(${_t} PROPERTIES DISABLED TRUE)
  endforeach()
endif()

# The paths' CPU per kind (ADR-0011 3.5), a tool like the core's bench.
add_executable(bench_native_finisher_paths tests/bench_paths.cpp)
target_include_directories(bench_native_finisher_paths PRIVATE ${_finisher_test_includes})
target_link_libraries(bench_native_finisher_paths PRIVATE sonora_native_finisher)
add_test(NAME native_finisher_paths_bench_smoke COMMAND bench_native_finisher_paths --smoke)

# The ADR-0011 3.5 CPU figure is a tool run by hand (wall clock); ctest only
# keeps it building and running.
add_executable(bench_native_finisher tests/bench_finisher.cpp)
target_include_directories(bench_native_finisher PRIVATE ${_finisher_test_includes})
target_link_libraries(bench_native_finisher PRIVATE sonora_native_finisher_core sonora_native_tonaltrim_core
                      sonora_native_finisher_tonal)
add_test(NAME native_finisher_bench_smoke COMMAND bench_native_finisher --smoke)

add_library(sonora_native_finisher_suite STATIC tests/suite.cpp)
target_link_libraries(sonora_native_finisher_suite PUBLIC sonora_native_finisher sonora_dsp_measure)

sonora_native_quality_test(finisher)

# Installed (not EXPERIMENTAL): the harness's code-path CPU figure (ADR-0011
# 3.5: per-block minimum of five renders, `sonora-dsp-measure --processor
# finisher --cpu`) is inside class D in both qualities; quality.json's note
# has the figures and the machine.
sonora_native_plugin(finisher FACTORY make_finisher DISPLAY "AS Finisher" UID SNfi MONO_UID SMfi
  LV2_CATEGORY "lv2:DynamicsPlugin" VST3_CATEGORIES "Fx|Dynamics|Mastering" FILES SLOT_ID target SLOT_KIND json
  # Amount 100 % and Target = File, so the driver's state scenario hears the
  # shape it loads into the slot.
  STATE_PARAMS "1=100" "9=1"
  # Tonal Trim's libraries are linked in too, but its directory comes later
  # (alphabetical) and LINK needs existing targets; its own
  # sonora_native_plugin() call makes them position-independent.
  LINK sonora_native_finisher_core sonora_native_finisher_data sonora_native_finisher_paths
       sonora_native_finisher_paths_native sonora_native_finisher_learn sonora_native_finisher_tonal
  TELEMETRY)
