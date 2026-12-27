// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_pitch/take_source.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include "sonora/pitch/segment.h"
#include "sonora/pitch/tune_sidecar.h"

namespace sonora::ui_pitch {
namespace {

std::filesystem::path beside(const std::string& session_dir, const std::string& relative) {
    return std::filesystem::u8path(session_dir) / std::filesystem::u8path(relative);
}

// The original is named inside the session folder; anything else is not ours
// to open.
bool inside_session(const std::string& relative) {
    const std::filesystem::path p = std::filesystem::u8path(relative);
    if (p.empty() || p.is_absolute()) return false;
    for (const auto& part : p) {
        if (part == "..") return false;
    }
    return true;
}

// A move taken off at a trim can leave a neighbour's in its way. The edit list
// must still be one the editor and the engine accept.
void drop_moves_that_clash(std::vector<api::TuneNote>& notes) {
    std::string ignored;
    if (notes.empty() || api::validate_tune_spec(api::TuneSpec{notes}, ignored)) return;
    for (api::TuneNote& n : notes) n.move_start = n.move_end = 0;
}

// The sidecar's notes count from the copy's first frame; the editor's count
// from the region's. A note the trim cut keeps the part still heard.
std::vector<api::TuneNote> saved_in_region(const std::vector<api::TuneNote>& notes,
                                           uint64_t offset, uint64_t length) {
    std::vector<api::TuneNote> out;
    for (api::TuneNote n : notes) {
        const uint64_t from = std::max(n.start, offset);
        const uint64_t to = std::min(n.end, offset + length);
        if (from >= to) continue;
        // A trimmed edge has no move left: the region now ends there.
        if (from != n.start || from == offset) n.move_start = 0;
        if (to != n.end || to == offset + length) n.move_end = 0;
        n.start = from - offset;
        n.end = to - offset;
        // Moved across the trim: what is left of the note plays unmoved.
        const bool inside = api::tune_heard_start(n) >= 0 && api::tune_heard_end(n) <= int64_t(length);
        std::string ignored;
        if (!inside || !api::validate_tune_spec(api::TuneSpec{{n}}, ignored)) n.move_start = n.move_end = 0;
        out.push_back(n);
    }
    drop_moves_that_clash(out);
    return out;
}

}  // namespace

bool sounds_pitched(const std::vector<float>& mono, uint32_t rate, std::string& why) {
    // Coarse on purpose: for a short region the menu is waiting for it.
    pitch::YinConfig config;
    config.hop_ms = 10.0;
    // A bass sings down to E2 (82 Hz): at 100 Hz his takes were refused.
    config.min_hz = 75.0;
    pitch::YinTracker yin(config);
    pitch::Contour contour;
    std::vector<pitch::Note> notes;
    return yin.track(mono, rate, contour, why) && pitch::segment_notes(contour, notes, why);
}

std::string edit_list_name(const std::string& source_path) {
    return pitch::tune_sidecar_name(source_path);
}

bool is_tuned_source(const std::string& session_dir, const std::string& source_path) {
    std::error_code ec;
    return std::filesystem::exists(beside(session_dir, pitch::tune_sidecar_name(source_path)), ec);
}

bool resolve_take(const std::string& session_dir, const std::string& source_path,
                  uint64_t source_offset, uint64_t length, TakeSource& out, std::string& why) {
    TakeSource got;
    got.path = source_path;
    got.start = source_offset;
    got.length = length;
    if (!is_tuned_source(session_dir, source_path)) {
        out = std::move(got);
        return true;
    }
    const std::string name = pitch::tune_sidecar_name(source_path);
    std::ifstream file(beside(session_dir, name), std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    pitch::TuneSidecar sidecar;
    std::string reason;
    if (!file || !pitch::read_tune_sidecar(text.str(), sidecar, reason)) {
        why = "This region was tuned, but its edit list " + name + " cannot be read" +
              (reason.empty() ? std::string() : " (" + reason + ")") +
              ". It is not edited again over the tuned copy; undo the tune to edit the take.";
        return false;
    }
    std::error_code ec;
    if (!inside_session(sidecar.original_path) ||
        !std::filesystem::exists(beside(session_dir, sidecar.original_path), ec)) {
        why = "This region was tuned from " + sidecar.original_path +
              ", which is not in the session any more. Restore it from the session trash to "
              "edit this vocal again.";
        return false;
    }
    // The region plays copy frames source_offset.., and copy frame f is
    // original frame start + f: the editor analyses what the region plays,
    // whatever it was trimmed or split to after the Apply.
    if (source_offset + length > sidecar.original_length) {
        why = "This region plays past the end of its tuned copy (" + name +
              "). Undo the tune to edit the take.";
        return false;
    }
    got.path = sidecar.original_path;
    got.start = sidecar.original_start + source_offset;
    got.tuned = true;
    got.saved = saved_in_region(sidecar.spec.notes, source_offset, length);
    out = std::move(got);
    return true;
}

}  // namespace sonora::ui_pitch
