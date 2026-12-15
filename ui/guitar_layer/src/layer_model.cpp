// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_guitar_layer/layer_model.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui_guitar_layer {

namespace {

constexpr double kMinNoteS = 0.01;
constexpr const char* kNoNotes = "No notes found: the guitar is silent or too noisy here.";

bool any(const std::vector<bool>& v) { return std::find(v.begin(), v.end(), true) != v.end(); }

}  // namespace

const char* state_name(State s) {
    switch (s) {
    case State::Empty: return "empty";
    case State::Analyzing: return "analyzing";
    case State::Reviewed: return "reviewed";
    case State::NoNotes: return "no_notes";
    case State::Rendering: return "rendering";
    case State::Placing: return "placing";
    case State::Rendered: return "rendered";
    case State::Failed: return "failed";
    }
    return "empty";
}

LayerModel::LayerModel(std::string strip_id, std::string strip_name)
    : strip_id_(std::move(strip_id)), strip_name_(std::move(strip_name)) {
    doc_.source_name = strip_name_.empty() ? std::string("Guitar") : strip_name_;
}

std::string LayerModel::status() const {
    switch (state_) {
    case State::Empty: return "Analyze the guitar to find its notes.";
    case State::Analyzing: return "Finding the notes...";
    case State::NoNotes: return kNoNotes;
    case State::Rendering: return "Rendering the layer...";
    case State::Placing: return "Placing the layer...";
    case State::Rendered: return "Placed on " + doc_.render.track_name + ". Undo removes it.";
    default: break;
    }
    const std::size_t sounding = api::layer_sounding_count(doc_);
    return std::to_string(doc_.notes.size()) + " notes, " + std::to_string(sounding) + " sounding, " +
           std::to_string(doc_.notes.size() - sounding) + " muted";
}

bool LayerModel::busy() const {
    return state_ == State::Analyzing || state_ == State::Rendering || state_ == State::Placing;
}

bool LayerModel::can_analyze() const { return !busy(); }

bool LayerModel::can_render() const { return editable() && api::layer_sounding_count(doc_) > 0; }

bool LayerModel::editable() const { return state_ == State::Reviewed || state_ == State::Rendered; }

AnalyzeRequest LayerModel::analyze_request() const {
    return {strip_id_, strip_name_, doc_.settings.confidence_threshold};
}

void LayerModel::begin_analyze() {
    notice_.clear();
    state_ = State::Analyzing;
}

bool LayerModel::make_render_request(RenderRequest& out) const {
    if (!can_render()) return false;
    api::LayerAnalysis d = doc_;
    d.render = api::LayerRender{};
    out.strip_id = strip_id_;
    out.document_json = api::encode_layer_analysis(d);
    out.reference_path = doc_.settings.reference;
    return true;
}

void LayerModel::begin_render() {
    notice_.clear();
    state_ = State::Rendering;
}

void LayerModel::finish(const LayerOutcome& o) {
    const bool rendering = state_ == State::Rendering;
    const State back = doc_.notes.empty() ? State::Empty : State::Reviewed;
    if (o.kind == LayerOutcome::Kind::Cancelled) {
        state_ = back;
        return;
    }
    if (o.kind != LayerOutcome::Kind::Document) {
        notice_ = o.message.empty() ? std::string("The analyser stopped before it answered.") : o.message;
        state_ = back == State::Empty ? State::Failed : back;
        return;
    }
    api::LayerAnalysis d;
    std::string why;
    if (!api::decode_layer_analysis(o.document_json, d, why) || (rendering && !d.render.rendered())) {
        notice_ = "The analyser's answer was not understood: " + (why.empty() ? std::string("no render") : why);
        state_ = back == State::Empty ? State::Failed : back;
        return;
    }
    if (!rendering) d.settings = doc_.settings;   // the window's shape settings outlive a new analysis
    doc_ = std::move(d);
    selected_.assign(doc_.notes.size(), false);
    if (rendering) {
        state_ = State::Placing;
    } else if (doc_.notes.empty()) {
        state_ = State::NoNotes;
        notice_ = kNoNotes;
    } else {
        state_ = State::Reviewed;
    }
}

bool LayerModel::open_sidecar(const std::string& json, std::string& why) {
    api::LayerAnalysis d;
    if (!api::decode_layer_analysis(json, d, why)) return false;
    doc_ = std::move(d);
    selected_.assign(doc_.notes.size(), false);
    state_ = doc_.notes.empty() ? State::NoNotes : doc_.render.rendered() ? State::Rendered : State::Reviewed;
    return true;
}

void LayerModel::on_placed() {
    if (state_ == State::Placing) state_ = State::Rendered;
}

void LayerModel::on_place_failed(const std::string& why) {
    notice_ = "The layer was rendered but not placed: " + why;
    if (state_ == State::Placing) state_ = State::Reviewed;
}

void LayerModel::on_undone() {
    if (state_ == State::Rendered) state_ = State::Reviewed;
    notice_ = "Undone: the layer's track and bus were removed; the file stays under Audio Files/.";
}

void LayerModel::edited() {
    if (state_ == State::Rendered) state_ = State::Reviewed;
}

void LayerModel::select(std::size_t i, bool extend) {
    if (i >= doc_.notes.size()) return;
    if (!extend) selected_.assign(doc_.notes.size(), false);
    selected_[i] = extend ? !selected_[i] : true;
}

void LayerModel::select_all() { selected_.assign(doc_.notes.size(), true); }

void LayerModel::clear_selection() { selected_.assign(doc_.notes.size(), false); }

void LayerModel::toggle_mute() {
    if (!editable() || !any(selected_)) return;
    bool mute = false;
    for (std::size_t i = 0; i < doc_.notes.size(); ++i) mute = mute || (selected_[i] && !doc_.notes[i].muted);
    for (std::size_t i = 0; i < doc_.notes.size(); ++i)
        if (selected_[i]) {
            doc_.notes[i].muted = mute;
            doc_.notes[i].user_edited = true;
        }
    edited();
}

void LayerModel::delete_selected() {
    if (!editable() || !any(selected_)) return;
    std::vector<api::LayerNote> keep;
    for (std::size_t i = 0; i < doc_.notes.size(); ++i)
        if (!selected_[i]) keep.push_back(doc_.notes[i]);
    doc_.notes = std::move(keep);
    selected_.assign(doc_.notes.size(), false);
    edited();
}

bool LayerModel::shift_selected(int semitones) {
    if (!editable() || !any(selected_)) return false;
    std::vector<api::LayerNote> moved = doc_.notes;
    for (std::size_t i = 0; i < moved.size(); ++i)
        if (selected_[i] && !api::shift_layer_note(moved[i], semitones)) return false;
    doc_.notes = std::move(moved);
    edited();
    return true;
}

bool LayerModel::set_span(std::size_t i, std::int64_t start, std::int64_t end) {
    if (!editable() || i >= doc_.notes.size()) return false;
    const double rate = doc_.sample_rate;
    const auto snap = [rate](std::int64_t f) {
        const double ms = rate / 1000.0;
        return static_cast<std::int64_t>(std::llround(std::round(double(f) / ms) * ms));
    };
    const std::int64_t shortest = static_cast<std::int64_t>(std::llround(kMinNoteS * rate));
    const std::int64_t lo = i > 0 ? doc_.notes[i - 1].start : 0;
    const std::int64_t hi = i + 1 < doc_.notes.size() ? doc_.notes[i + 1].start : doc_.length;
    std::int64_t s = std::clamp(snap(start), lo, std::max(lo, hi - 1));
    std::int64_t e = std::clamp(snap(end), s + shortest, doc_.length);
    if (e <= s) return false;
    doc_.notes[i].start = s;
    doc_.notes[i].end = e;
    doc_.notes[i].user_edited = true;
    edited();
    return true;
}

void LayerModel::set(Setting s, double v) {
    if (!std::isfinite(v)) return;
    api::LayerSettings& x = doc_.settings;
    switch (s) {
    case Setting::Level: x.level_db = std::clamp(v, api::kMinLayerLevelDb, api::kMaxLayerLevelDb); break;
    case Setting::LowCut: x.low_cut_hz = std::clamp(v, api::kMinLayerLowCutHz, api::kMaxLayerLowCutHz); break;
    case Setting::Presence: x.presence_db = std::clamp(v, -api::kMaxLayerShelfDb, api::kMaxLayerShelfDb); break;
    case Setting::Air: x.air_db = std::clamp(v, -api::kMaxLayerShelfDb, api::kMaxLayerShelfDb); break;
    case Setting::Pluck: x.pluck = std::clamp(v, 0.0, 1.0); break;
    case Setting::Decay: x.decay = std::clamp(v, 0.0, 1.0); break;
    case Setting::FizzTolerance:
        x.fizz_tolerance_db = std::clamp(v, api::kMinLayerFizzToleranceDb, api::kMaxLayerFizzToleranceDb);
        break;
    case Setting::Threshold:
        x.confidence_threshold = std::clamp(v, 0.0, 1.0);
        api::apply_layer_threshold(doc_);
        break;
    }
    edited();
}

double LayerModel::get(Setting s) const {
    const api::LayerSettings& x = doc_.settings;
    switch (s) {
    case Setting::Level: return x.level_db;
    case Setting::LowCut: return x.low_cut_hz;
    case Setting::Presence: return x.presence_db;
    case Setting::Air: return x.air_db;
    case Setting::Pluck: return x.pluck;
    case Setting::Decay: return x.decay;
    case Setting::FizzTolerance: return x.fizz_tolerance_db;
    case Setting::Threshold: return x.confidence_threshold;
    }
    return 0.0;
}

void LayerModel::set_reference(const std::string& path) {
    doc_.settings.reference = path.size() > api::kMaxLayerText ? std::string() : path;
    if (path.size() > api::kMaxLayerText) notice_ = "The reference's path is too long; choose a file nearer the top.";
    edited();
}

bool LayerModel::key(Key k) {
    switch (k) {
    case Key::Mute:
        if (!any(selected_)) return false;
        toggle_mute();
        return true;
    case Key::Delete:
        if (!any(selected_)) return false;
        delete_selected();
        return true;
    case Key::Up: return shift_selected(1);
    case Key::Down: return shift_selected(-1);
    case Key::SelectAll:
        select_all();
        return !doc_.notes.empty();
    case Key::Escape:
        if (!any(selected_)) return false;
        clear_selection();
        return true;
    }
    return false;
}

}  // namespace sonora::ui_guitar_layer
