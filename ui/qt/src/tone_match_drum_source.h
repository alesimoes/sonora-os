// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the Tone Match Drum window finds the owner's audio: a span of the
// source file under the track's region at the edit cursor, or the selected
// region when it is on this track (spec 7.3). The window reads it as a file
// and a span; it never records, never renders and never copies the audio.
#pragma once

#include <functional>
#include <string>

class QObject;

namespace sonora::ui {

class EditController;

struct DrumSource {
    std::string path;     // the source file, absolute
    double start_s = 0.0; // in the file
    double length_s = 0.0;
};

// False with `why` when the track has no audio there (the window says so).
using DrumSourceProvider = std::function<bool(int track, DrumSource& out, std::string& why)>;

// The span is `seconds` long at most (the window's default is 20 s) and at
// least the analyzer's 5 s minimum.
DrumSourceProvider make_session_source(EditController& ctl, std::function<std::string()> folder,
                                       double seconds = 20.0);

// The provider over the application's SessionModel (the root's `session`
// property), or empty when `root` carries none (tests, a bare window).
DrumSourceProvider session_source_of(QObject* root);

}  // namespace sonora::ui
