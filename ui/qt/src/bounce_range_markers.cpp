// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_range_markers.h"

#include <cctype>

namespace sonora::ui {

using model::Frames;
using model::Marker;

namespace {

bool is_bounce_name(const std::string& name) {
    static const char kWord[] = "bounce";
    if (name.size() != sizeof kWord - 1) return false;
    for (size_t i = 0; i < name.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(name[i])) != kWord[i]) return false;
    }
    return true;
}

// A point marker's end: the next marker that starts after it. Markers that
// share its position are skipped, else the section would be empty.
Frames point_end(const std::vector<Marker>& markers, const Marker& m, Frames session_end) {
    Frames end = session_end;
    for (const Marker& o : markers) {
        if (o.position > m.position && o.position < end) end = o.position;
    }
    return end;
}

}  // namespace

bool bounce_marker_bounds(const std::vector<Marker>& markers, model::Id id, Frames session_end,
                          Frames& start, Frames& end, std::string& why) {
    if (markers.empty()) {
        why = "No markers: add one in the Edit window to bounce from it.";
        return false;
    }
    const Marker* m = nullptr;
    for (const Marker& o : markers) {
        if (o.id == id) m = &o;
    }
    if (m == nullptr) {
        why = "Choose a marker.";
        return false;
    }
    start = m->position;
    end = m->length > 0 ? m->position + m->length : point_end(markers, *m, session_end);
    if (start >= session_end) {
        why = "Marker \"" + m->name + "\" starts past the end of the session.";
        return false;
    }
    if (end <= start) {
        why = "Marker \"" + m->name + "\" has no length: there is nothing to bounce.";
        return false;
    }
    return true;
}

model::Id default_bounce_marker(const std::vector<Marker>& markers) {
    for (const Marker& m : markers) {
        if (m.length > 0 && is_bounce_name(m.name)) return m.id;
    }
    return 0;
}

}  // namespace sonora::ui
