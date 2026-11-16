# What the native editors need of the processors (ADR-0057, native.editors):
# the hints each declares are coherent with its parameter table, and each
# publishes the meters and the curve it declares, from process(), without
# allocating. Not a processor: plugins/native/CMakeLists.txt skips this
# directory when it collects them.
add_executable(test_native_editors tests/test_editors.cpp)
target_link_libraries(test_native_editors PRIVATE
  sonora_native_compressor sonora_native_fet sonora_native_opto sonora_native_limiter sonora_native_eq
  sonora_native_passiveeq sonora_native_gate sonora_native_deesser sonora_native_mixbus sonora_native_varimu)
add_test(NAME native_editors COMMAND test_native_editors)

# ADR-0272: each processor's analytic response against what the harness
# measures (frequency within 0.5 dB, transfer within 0.5 dB). The FET and
# opto cases settle for seconds of audio; the whole run is well under a
# minute in Release.
add_executable(native_response_match tests/test_response_match.cpp)
target_link_libraries(native_response_match PRIVATE sonora_dsp_measure
  sonora_native_compressor sonora_native_fet sonora_native_opto sonora_native_limiter sonora_native_eq
  sonora_native_passiveeq sonora_native_gate sonora_native_deesser sonora_native_mixbus sonora_native_varimu)
add_test(NAME native_response_match COMMAND native_response_match)
