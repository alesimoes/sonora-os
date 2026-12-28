# What the native editors need of the processors (ADR-0057, native.editors):
# the hints each declares are coherent with its parameter table, and each
# publishes the meters and the curve it declares, from process(), without
# allocating. Not a processor: plugins/native/CMakeLists.txt skips this
# directory when it collects them.
add_executable(test_native_editors tests/test_editors.cpp)
target_link_libraries(test_native_editors PRIVATE
  sonora_native_compressor sonora_native_fet sonora_native_opto sonora_native_limiter sonora_native_eq
  sonora_native_passiveeq sonora_native_gate sonora_native_deesser sonora_native_dehum sonora_native_mixbus sonora_native_varimu
  sonora_native_clip sonora_native_sub)
add_test(NAME native_editors COMMAND test_native_editors)

# AS Stereo Lock's editor against the real descriptor and its telemetry
# (keys, four curves of six points, the no-reading sentinel; ADR-0383).
add_executable(test_native_editors_stereo_lock tests/test_editors_stereo_lock.cpp)
target_link_libraries(test_native_editors_stereo_lock PRIVATE sonora_native_stereo_lock)
add_test(NAME native_editors_stereo_lock COMMAND test_native_editors_stereo_lock)

# ADR-0272: each processor's analytic response against what the harness
# measures (frequency within 0.5 dB, transfer within 0.5 dB). The FET and
# opto cases settle for seconds of audio; the whole run is well under a
# minute in Release.
add_executable(native_response_match tests/test_response_match.cpp)
target_link_libraries(native_response_match PRIVATE sonora_dsp_measure
  sonora_native_stepped_eq sonora_native_compressor sonora_native_fet sonora_native_opto sonora_native_limiter sonora_native_eq
  sonora_native_passiveeq sonora_native_gate sonora_native_deesser sonora_native_mixbus sonora_native_varimu sonora_native_punch sonora_native_air
  sonora_native_console_eq sonora_native_channel)
add_test(NAME native_response_match COMMAND native_response_match)

# ADR-0272, slice D: the multiband's frequency response, the saturator's
# transfer curve and harmonics, the modulation shapes and the delay's echoes,
# each against what the processor measures (0.5 dB; shapes 0.02 of full scale).
add_executable(native_response_shapes tests/test_response_shapes.cpp)
target_link_libraries(native_response_shapes PRIVATE sonora_dsp_measure
  sonora_native_multiband sonora_native_saturator sonora_native_chorus sonora_native_phaser
  sonora_native_tremolo sonora_native_delay)
add_test(NAME native_response_shapes COMMAND native_response_shapes)

# ADR-0272, slice D2: the transfer curve and harmonics of the tape, the tube
# and the transformer, and the reverb's decay, each against what the processor
# measures. Under SONORA_DSP_QUICK=1 the run is a few seconds in Release.
add_executable(native_response_nonlinear tests/test_response_nonlinear.cpp)
target_link_libraries(native_response_nonlinear PRIVATE sonora_dsp_measure
  sonora_native_tape sonora_native_tube sonora_native_transformer sonora_native_reverb)
add_test(NAME native_response_nonlinear COMMAND native_response_nonlinear)

# The defaults of AS Echo and AS Tape are audible (owner report, mixing):
# tape drive and echo repeats, measured on a sine and an impulse.
add_executable(native_audible_defaults tests/test_audible_defaults.cpp)
target_link_libraries(native_audible_defaults PRIVATE sonora_native_tape sonora_native_delay)
add_test(NAME native_audible_defaults COMMAND native_audible_defaults)

# Every factory preset (plugins/native/*/presets.json, ADR-0393) loads, and
# names parameters its processor has, in range. The files are found by name:
# a processor that gains presets needs its factory in the test's table only.
add_executable(test_native_factory_presets tests/test_factory_presets.cpp)
target_link_libraries(test_native_factory_presets PRIVATE sonora_presets
  sonora_native_air sonora_native_amp sonora_native_bass_mono sonora_native_cab sonora_native_channel sonora_native_chorus sonora_native_clip sonora_native_compressor sonora_native_console_eq
  sonora_native_deesser sonora_native_dehum sonora_native_delay sonora_native_eq sonora_native_exciter sonora_native_fet sonora_native_filter
  sonora_native_gate sonora_native_imager sonora_native_limiter sonora_native_mastering
  sonora_native_micro_pitch sonora_native_mixbus sonora_native_multiband sonora_native_opto sonora_native_passiveeq
  sonora_native_phaser sonora_native_punch sonora_native_reverb sonora_native_root sonora_native_rotary sonora_native_saturator sonora_native_spring sonora_native_stereo_lock sonora_native_stepped_eq sonora_native_sub sonora_native_tape
  sonora_native_transformer sonora_native_transient sonora_native_tremolo sonora_native_tube
  sonora_native_tonaltrim sonora_native_tuner sonora_native_utility sonora_native_varimu sonora_native_vocal_balance
  sonora_native_vocal_rider)
target_compile_definitions(test_native_factory_presets PRIVATE SONORA_NATIVE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")
add_test(NAME native_factory_presets COMMAND test_native_factory_presets)

# Every processor's default reports 0 samples of latency, its higher-quality
# modes report theirs, and a saved session keeps its settings (owner,
# 2026-11-16). Links every processor, so it lives here with the other tests
# that span them.
add_executable(test_native_default_latency tests/test_default_latency.cpp)
target_link_libraries(test_native_default_latency PRIVATE
  sonora_dsp_measure
  sonora_native_air sonora_native_amp sonora_native_bass_mono sonora_native_cab sonora_native_channel sonora_native_chorus sonora_native_clip sonora_native_compressor sonora_native_console_eq
  sonora_native_deesser sonora_native_dehum sonora_native_delay sonora_native_eq sonora_native_exciter sonora_native_fet sonora_native_filter
  sonora_native_gate sonora_native_imager sonora_native_limiter sonora_native_mastering
  sonora_native_micro_pitch sonora_native_mixbus sonora_native_multiband sonora_native_opto sonora_native_passiveeq
  sonora_native_phaser sonora_native_punch sonora_native_resonance sonora_native_reverb sonora_native_root sonora_native_rotary sonora_native_saturator sonora_native_spring sonora_native_stereo_lock sonora_native_stepped_eq sonora_native_sub sonora_native_tape
  sonora_native_transformer sonora_native_transient sonora_native_tremolo sonora_native_tube
  sonora_native_tonaltrim sonora_native_tuner sonora_native_utility sonora_native_varimu sonora_native_vocal_balance
  sonora_native_vocal_rider)
target_compile_definitions(test_native_default_latency PRIVATE
  SONORA_ANY_QUALITY_JSON="${CMAKE_CURRENT_SOURCE_DIR}/../measure/tests/time_bars_quality.json")
add_test(NAME native_default_latency COMMAND test_native_default_latency)
