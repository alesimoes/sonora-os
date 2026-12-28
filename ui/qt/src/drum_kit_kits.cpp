// SPDX-License-Identifier: GPL-3.0-or-later
// Saving, listing and loading kits (drum_kit_controller.h).
#include "drum_kit_controller.h"

#include <utility>

#include "sonora/api/plugin_files.h"
#include "sonora/drumkit/kit_file.h"
#include "sonora/ui_drum_kit/clips.h"

namespace sonora::ui {

void DrumKitController::save(bool replace) { begin_save(replace, false); }

void DrumKitController::saveAndLoad() {
    if (target_.insert == 0) return say(w().no_target);
    begin_save(!taken_name_.empty() && taken_name_ == name_, true);
}

void DrumKitController::begin_save(bool replace, bool then_load) {
    if (name_.empty()) return say(w().no_name);
    if (review_->busy()) return say(w().busy);
    save_replace_ = replace;
    save_then_load_ = then_load;
    notice_.clear();
    if (tab_ == QLatin1String("song")) {
        if (!review_->has_choice()) return say(w().no_hits);
        ui_drum_kit::KitRunner* r = runner(runner_);
        std::string why;
        if (!r) return;
        if (!review_->build(*r, hooks_.work_dir, name_, why)) return say(why);
        timer_.start();
        return refresh();  // stored when the build ends
    }
    if (set_.empty()) return say(w().no_hits);
    drumkit::DrumKit kit;
    std::string changes, why;
    if (!set_.build(name_, kit, changes, why)) return say(why);
    store(kit, changes);
}

void DrumKitController::store(const drumkit::DrumKit& kit, const std::string& changes) {
    std::string path, why;
    bool taken = false;
    if (!drumkit::save_kit(hooks_.folders, kit, save_replace_, path, taken, why)) {
        if (taken) taken_name_ = name_;
        return say(why);
    }
    taken_name_.clear();
    set_dirty_ = false;
    review_->mark_saved();
    refreshKits();
    say(changes.empty() ? std::string(w().saved) : std::string(w().saved) + " " + changes);
    if (save_then_load_) load_into(target_, path);
}

void DrumKitController::refreshKits() {
    kits_.clear();
    for (const drumkit::KitEntry& e : drumkit::list_kits(hooks_.folders)) {
        const auto piece = [](const char* name, const drumkit::PieceInfo& p) {
            return p.layers == 0 ? std::string() : std::string(name) + " " + std::to_string(p.samples);
        };
        const std::string k = piece(w().kick, e.info.kick), s = piece(w().snare, e.info.snare);
        const std::string detail = k + (k.empty() || s.empty() ? "" : ", ") + s + ", " +
                                   std::to_string((e.bytes + 1023) / 1024) + " KB";
        QVariantMap m;
        m.insert(QStringLiteral("path"), QString::fromStdString(e.path));
        m.insert(QStringLiteral("name"), QString::fromStdString(e.info.name));
        m.insert(QStringLiteral("note"), QString::fromStdString(e.info.source_note));
        m.insert(QStringLiteral("detail"), QString::fromStdString(detail));
        m.insert(QStringLiteral("problem"), QString::fromStdString(e.problem));
        m.insert(QStringLiteral("userKit"), e.origin == drumkit::KitOrigin::User);
        m.insert(QStringLiteral("kick"), e.info.kick.layers > 0);
        m.insert(QStringLiteral("snare"), e.info.snare.layers > 0);
        kits_.push_back(m);
    }
    emit kitsChanged();
}

void DrumKitController::playKit(const QString& path, const QString& drum) {
    drumkit::DrumKit kit;
    std::string why;
    if (!drumkit::read_kit(path.toStdString(), kit, why)) return say(why);
    const std::string out = ui_drum_kit::new_clip_path(hooks_.work_dir);
    const auto d = drum == QLatin1String("snare") ? drumkit::Drum::Snare : drumkit::Drum::Kick;
    if (!ui_drum_kit::write_sample_clip(kit, d, out, why)) return say(why);
    preview(out);
}

void DrumKitController::deleteKit(const QString& path) {
    std::string why;
    const bool ok = drumkit::remove_kit(hooks_.folders, path.toStdString(), why);
    refreshKits();
    say(ok ? std::string(w().deleted) : why);
}

void DrumKitController::loadKit(const QString& path) {
    if (target_.insert == 0) return say(w().no_target);
    load_into(target_, path.toStdString());
}

void DrumKitController::loadKitInto(int track, int slot, const QString& path) {
    Target t;
    if (!isTrigger(track, slot) || !hooks_.target(track, slot, t)) return say(w().no_target);
    load_into(t, path.toStdString());
}

// The engine checks the file and copies it into the session; nothing is shown
// as loaded before it answers.
void DrumKitController::load_into(const Target& target, const std::string& path) {
    if (!hooks_.send || !hooks_.files_available || !hooks_.files_available()) return say(w().no_files_engine);
    api::PluginFileSet m;
    m.insert = target.insert;
    m.slot = "kit";
    m.path = path;
    if (const std::string why = api::validate_plugin_file_set(m); !why.empty()) return say(why);
    load_insert_ = target.insert;
    load_seq_ = hooks_.send(api::kCommandPluginFileSet, api::encode_plugin_file_set(m));
}

bool DrumKitController::onFileReply(std::uint64_t seq, bool ok, const std::string& message) {
    if (seq == 0 || seq != load_seq_) return false;
    load_seq_ = 0;
    std::string why;
    if (!ok) say(message);
    else if (hooks_.set_aligned && !hooks_.set_aligned(load_insert_, why)) say(std::string(w().timing_left));
    else say(w().loaded);
    return true;
}

}  // namespace sonora::ui
