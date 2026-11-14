# SPDX-License-Identifier: GPL-3.0-or-later
# Chord track model (ADR-0126). Included once from CMakeLists.txt.
add_library(ui_chord_track STATIC
    src/chord_track_model.cpp
    src/chord_track_actions.cpp)
target_include_directories(ui_chord_track PUBLIC src)
target_link_libraries(ui_chord_track PUBLIC sonora_midi)

add_executable(test_ui_chord_track tests/test_chord_track_model.cpp)
target_link_libraries(test_ui_chord_track PRIVATE ui_chord_track)
add_test(NAME ui_chord_track COMMAND test_ui_chord_track)
