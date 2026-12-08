// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_pitch/take_source.h"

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

}  // namespace

bool sounds_pitched(const std::vector<float>& mono, uint32_t rate, std::string& why) {
    // Coarse on purpose: the interface's thread is waiting for the menu.
    pitch::YinConfig config;
    config.hop_ms = 10.0;
    config.min_hz = 100.0;
    pitch::YinTracker yin(config);
    pitch::Contour contour;
    std::vector<pitch::Note> notes;
    return yin.track(mono, rate, contour, why) && pitch::segment_notes(contour, notes, why);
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
    got.path = sidecar.original_path;
    got.start = sidecar.original_start;
    got.length = sidecar.original_length;
    got.tuned = true;
    got.saved = std::move(sidecar.spec.notes);
    out = std::move(got);
    return true;
}

}  // namespace sonora::ui_pitch
