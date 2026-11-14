# SPDX-License-Identifier: GPL-3.0-or-later
# Accept-case tests for the chord track model (ADR-0126). Included from
# ui/qt/CMakeLists.txt next to chords.cmake; the ctest label `ui` comes from
# the directory (sonora_label_module_tests). Replaces the test lines of
# chords.cmake, which the integrator drops when this file is included.
add_executable(test_ui_chord_track tests/test_chord_track.cpp)
target_link_libraries(test_ui_chord_track PRIVATE ui_chord_track)
add_test(NAME ui_chord_track COMMAND test_ui_chord_track)
