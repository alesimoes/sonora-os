// SPDX-License-Identifier: GPL-3.0-or-later
//
// Saved sessions on disk for the Open dashboard tests, written the way the
// interface saves them, with no engine behind.
#pragma once

#include <QString>
#include <string>

#include "engine_saver.h"
#include "peak_source.h"
#include "session_model.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "timeline_document.h"

namespace sonora::ui::testing {

// A session saved into `dir` with `tracks` tracks at `rate`, naming one
// audio source `Audio Files/take.wav` (never written) when `with_source`.
// Its session file, or empty on failure.
inline QString save_listed_session(const QString& dir, const std::string& name, uint32_t rate,
                                   uint32_t tracks, bool with_source) {
    model::Snapshot base = make_empty_session(tracks, rate);
    base.settings.name = name;
    model::History h(std::move(base));
    std::string why;
    if (with_source) {
        model::Source src;
        src.id = h.current().next_id;
        src.path = "Audio Files/take.wav";
        src.length = 48000;
        if (!h.apply(model::AddSource{src}, why)) return {};
    }
    ModelDocument doc(h.current());
    doc.set_saver(engine_saver());
    SyntheticPeakSource peaks(rate, 120.0);
    SessionModel s(doc, peaks, true);
    s.setSessionsDir(dir);
    if (!s.saveSession(why)) return {};
    return s.sessionFile();
}

}  // namespace sonora::ui::testing
