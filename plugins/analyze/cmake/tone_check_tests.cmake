# Tests of --check (ADR-0072 §3), included from tone_tests.cmake. The check
# is compiled into the test directly from tools/, so the cases run the
# library function on fixture cards without a subprocess.
add_executable(test_analyze_tone_check tests/test_tone_check.cpp tools/tone_check.cpp)
target_include_directories(test_analyze_tone_check PRIVATE tools)
target_link_libraries(test_analyze_tone_check PRIVATE sonora_analyze sonora_native_ampcab_cards sonora_sha256 sonora_json)
add_test(NAME analyze_tone_check COMMAND test_analyze_tone_check)
set_tests_properties(analyze_tone_check PROPERTIES LABELS analyze)
