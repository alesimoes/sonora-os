// SPDX-License-Identifier: GPL-3.0-or-later
//
// The parts a rack faceplate table is written with (plugin_face_racks.cpp and
// plugin_face_racks_more.cpp): scales and control constructors.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "plugin_faceplate.h"

namespace sonora::ui::rackparts {

using Marks = std::vector<std::string>;

// Functions, not constants: a scene registers itself during static
// initialisation and asks for the table then, before this file's own
// constants would have been built (the scales came out empty on the panel).

inline const Marks& gain24() {
    static const Marks marks = {"-24", "-12", "0", "+12", "+24"};
    return marks;
}
inline const Marks& slopes() {
    static const Marks marks = {"6", "12", "18", "24", "36", "48"};
    return marks;
}
// The delay's note values, as its choice lists them (T triplet, D dotted).
inline const Marks& note_values() {
    static const Marks marks = {"1/64", "1/32T", "1/32", "1/16T", "1/32D", "1/16", "1/8T", "1/16D", "1/8",
                      "1/4T", "1/8D", "1/4", "1/2T", "1/4D", "1/2", "1/1T", "1/2D", "1/1"};
    return marks;
}

// With no marks of its own a big knob is printed with its parameter's own numbers,
// read from the plug-in (plugin_face_marks.h), whatever its taper.
inline FaceControl big(const char* key, const char* label, Marks marks = {}) {
    return {key, label, FaceControlKind::BigKnob, 0, std::move(marks)};
}
inline FaceControl small(const char* key, const char* label, int row = 1) {
    return {key, label, FaceControlKind::SmallKnob, row, {}};
}
inline FaceControl toggle(const char* key, const char* label, int row = 1) {
    return {key, label, FaceControlKind::Toggle, row, {}};
}
inline FaceControl select(const char* key, const char* label, Marks positions, int row = 1) {
    return {key, label, FaceControlKind::Selector, row, std::move(positions)};
}
// `c`, live only while parameter `key` stands at `step` (FaceControl::enabled_key).
inline FaceControl only_when(FaceControl c, const char* key, int step) {
    c.enabled_key = key;
    c.enabled_step = step;
    return c;
}

// `c`, drawn only while the choice `key` stands at one of `steps` (FaceControl::among_key).
inline FaceControl only_among(FaceControl c, const char* key, std::vector<int> steps) {
    c.among_key = key;
    c.among = std::move(steps);
    return c;
}
// `c`, drawn only while the knob `key` is at or past `position` of its travel (FaceControl::from_key).
inline FaceControl only_from(FaceControl c, const char* key, double position) {
    c.from_key = key;
    c.from_position = position;
    return c;
}

// `c`, a knob printed against its parameter (FaceControl::invert).
inline FaceControl inverted(FaceControl c) {
    c.invert = true;
    return c;
}

// `c`, lettered in band `band`'s colour (FaceControl::band).
inline FaceControl banded(int band, FaceControl c) {
    c.band = band;
    return c;
}
// `c`, standing under the row-0 control of index `column` (FaceControl::column).
inline FaceControl adv(FaceControl c) {
    c.advanced = true;
    return c;
}

inline FaceControl under(int column, FaceControl c) {
    c.column = column;
    return c;
}

// A rotary switch of many positions, its values printed along the radius.
inline FaceControl notes(const char* key, const char* label, int row = 0) {
    return {key, label, FaceControlKind::Dial, row, note_values()};
}

// A rotary switch of many positions with its own names, printed along the radius.
inline FaceControl wheel(const char* key, const char* label, Marks positions, int row = 0) {
    return {key, label, FaceControlKind::Dial, row, std::move(positions)};
}

}  // namespace sonora::ui::rackparts
