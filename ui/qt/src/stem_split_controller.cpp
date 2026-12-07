// SPDX-License-Identifier: GPL-3.0-or-later
#include "stem_split_controller.h"

#include <algorithm>

#include "edit_controller.h"
#include "model_access.h"
#include "sonora/session_files/session_writers.h"
#include "sonora/wav_reader.h"
#include "stem_track_importer.h"

namespace sonora::ui {
using ui_stems::Method;
using ui_stems::Phase;

StemSplitController::StemSplitController(stems::StemFileWriter& writer,
                                         ui_stems::SeparatorFactory factory, Capture capture,
                                         QObject* parent)
    : QObject(parent), model_(writer, std::move(factory)), capture_(std::move(capture)) {
    timer_.setInterval(50);
    connect(&timer_, &QTimer::timeout, this, &StemSplitController::poll);
}

QString StemSplitController::status() const { return QString::fromStdString(model_.status()); }

QString StemSplitController::notice() const {
    return QString::fromStdString(capture_notice_.empty() ? model_.notice() : capture_notice_);
}

QString StemSplitController::caveat() const {
    return ui_stems::method_caveat(model_.method());
}

QStringList StemSplitController::methods() const {
    return {ui_stems::method_label(Method::HarmonicPercussive),
            ui_stems::method_label(Method::VocalCentre)};
}

void StemSplitController::setMethod(int m) {
    if (busy() || m < 0 || m > 1) return;
    model_.set_method(static_cast<Method>(m));
    emit changed();
}

void StemSplitController::open() {
    if (busy()) return;
    model_.reset();
    importer_.reset();
    capture_notice_.clear();
    emit changed();
}

bool StemSplitController::start() {
    if (busy()) return false;
    capture_notice_.clear();
    StemCapture cap;
    std::string why;
    if (!capture_ || !capture_(cap, why)) {
        capture_notice_ = why.empty() ? "Select a region to split" : why;
        emit changed();
        return false;
    }
    importer_ = std::move(cap.importer);
    writing_ = std::move(cap.writing);
    const bool ok = model_.start(std::move(cap.audio), cap.dest_dir, *importer_);
    if (ok) {
        timer_.start();
    } else {
        writing_.reset();
    }
    emit changed();
    return ok;
}

void StemSplitController::dismissNotice() {
    capture_notice_.clear();
    model_.dismiss_notice();
    emit changed();
}

void StemSplitController::poll() {
    if (model_.running()) {
        emit changed();
        return;
    }
    finishNow();
}

Phase StemSplitController::finishNow() {
    timer_.stop();
    const Phase p = model_.finish();
    importer_.reset();
    writing_.reset();
    emit changed();
    if (p == Phase::Done) emit split(model_.tracks_added());
    return p;
}

namespace {

const model::Region* selected_region(const EditController& ctl) {
    const Selection& sel = ctl.selection();
    if (sel.region == kNoId || sel.track < 0) return nullptr;
    const auto& tracks = ctl.snapshot().edit->tracks;
    if (sel.track >= static_cast<int>(tracks.size())) return nullptr;
    const model::Playlist* p = active_playlist(tracks[static_cast<std::size_t>(sel.track)].get());
    if (p == nullptr) return nullptr;
    for (const model::Region& r : p->regions) {
        if (r.id == sel.region) return &r;
    }
    return nullptr;
}

bool read_region(const model::Region& r, const std::string& wav, ui_stems::SourceAudio& out,
                 std::string& why) {
    WavReader reader;
    if (!reader.open(wav, why)) return false;
    const int ch = reader.channels();
    if (ch == 0 || r.length <= 0 || r.source_offset + r.length > reader.frames()) {
        why = "The region's audio file is shorter than the region";
        return false;
    }
    std::vector<float> inter(static_cast<std::size_t>(r.length) * ch);
    if (reader.read(r.source_offset, r.length, inter.data()) < 0) {
        why = "Could not read the region's audio file";
        return false;
    }
    out.sample_rate = static_cast<int>(reader.sample_rate());
    out.channels.assign(static_cast<std::size_t>(ch), std::vector<float>(inter.size() / ch));
    for (std::size_t f = 0; f < out.channels[0].size(); ++f) {
        for (int c = 0; c < ch; ++c) out.channels[c][f] = inter[f * ch + c];
    }
    return true;
}

}  // namespace

bool session_has_region(const EditController& ctl) { return selected_region(ctl) != nullptr; }

StemSplitController::Capture session_stem_capture(EditController& ctl,
                                                  std::function<std::string()> folder) {
    return [&ctl, folder = std::move(folder)](StemCapture& cap, std::string& why) {
        const model::Region* r = selected_region(ctl);
        if (r == nullptr || r->channels.empty()) {
            why = "Select a region to split into stems";
            return false;
        }
        const std::string dir = folder ? folder() : std::string();
        const model::Source* src = ctl.snapshot().sources->find(r->channels[0].source);
        if (dir.empty() || src == nullptr) {
            why = "Open a session with recorded audio to split";
            return false;
        }
        if (!read_region(*r, dir + "/" + src->path, cap.audio, why)) return false;
        auto mark = std::make_shared<session_files::SessionWriterMark>();
        if (!mark->begin(dir, why)) return false;
        cap.writing = std::move(mark);
        cap.audio.name = r->name;
        cap.dest_dir = dir + "/Audio Files";
        cap.importer = std::make_unique<StemTrackImporter>(
            ctl, StemPlacement{r->position, r->length, static_cast<std::uint16_t>(cap.audio.channels.size())});
        return true;
    };
}

}  // namespace sonora::ui
