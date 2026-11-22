// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_vocal_glue/harmony_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace sonora::ui_vocal_glue {

namespace {

using analyze::HarmonyPreset;
using analyze::kKeyConfirmBelow;
using analyze::kMaxHarmonyVoices;

std::string fmt(const char* f, double v) {
    char b[64];
    std::snprintf(b, sizeof b, f, v);
    return b;
}

double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }

constexpr const char* kNoShifterText =
    "No pitch shifter installed: harmony refuses instead of writing unshifted copies.";
constexpr const char* kNoShifterMarker = "no pitch shifter";

}  // namespace

const char* key_name(int tonic) noexcept {
    static const char* n[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return n[((tonic % 12) + 12) % 12];
}

std::string interval_text(int d) {
    if (d == 0) return "0 unison";
    static const char* name[] = {"", "second", "third", "fourth", "fifth", "sixth", "seventh", "octave"};
    const int k = std::abs(d);
    return (d > 0 ? "+" : "-") + std::to_string(k) + " " + name[std::min(k, 7)] + (d > 0 ? " above" : " below");
}

std::string pan_text(double pan) {
    const int pct = static_cast<int>(std::lround(std::fabs(pan) * 100.0));
    if (pct == 0) return "C";
    return std::string(pan < 0 ? "L " : "R ") + std::to_string(pct) + " %";
}

const char* harmony_state_name(HarmonyState s) noexcept {
    switch (s) {
    case HarmonyState::NoVocal: return "no_vocal";
    case HarmonyState::LeadUnusable: return "lead_unusable";
    case HarmonyState::KeyUnknown: return "key_unknown";
    case HarmonyState::KeyDetecting: return "key_detecting";
    case HarmonyState::KeyFailed: return "key_failed";
    case HarmonyState::KeyCertain: return "key_certain";
    case HarmonyState::KeyUncertain: return "key_uncertain";
    case HarmonyState::KeyConfirmed: return "key_confirmed";
    case HarmonyState::NoShifter: return "no_shifter";
    case HarmonyState::NoVoice: return "no_voice";
    case HarmonyState::Ready: return "ready";
    case HarmonyState::Rendering: return "rendering";
    case HarmonyState::Rendered: return "rendered";
    case HarmonyState::RenderInterrupted: return "render_interrupted";
    case HarmonyState::RenderFailed: return "render_failed";
    case HarmonyState::Added: return "added";
    }
    return "no_vocal";
}

HarmonyModel::HarmonyModel(HarmonyConfig config) : config_(std::move(config)) {
    for (const auto& v : analyze::harmony_preset(HarmonyPreset::ThirdAboveSixthBelow)) voices_.push_back({true, v});
}

// ---- key ------------------------------------------------------------------

void HarmonyModel::begin_detect() {
    if (running() || config_.lead_name.empty()) return;
    job_ = Job::Detect;
    detect_failed_ = false;
    last_ = Last::None;
}

void HarmonyModel::on_key(const KeyDetection& k) {
    job_ = Job::None;
    detected_ = k.key;
    detected_known_ = true;
    detect_failed_ = false;
    key_ = k.key;
    key_known_ = true;
    confirmed_ = false;
}

void HarmonyModel::on_key_failed(const std::string& message) {
    job_ = Job::None;
    detect_failed_ = true;
    detect_message_ = message;
}

void HarmonyModel::confirm_key() {
    if (running() || !key_known_) return;
    confirmed_ = true;
    edited();
}

void HarmonyModel::use_detected() {
    if (running() || !detected_known_) return;
    key_ = detected_;
    key_known_ = true;
    confirmed_ = false;
    edited();
}

void HarmonyModel::set_key(int tonic, bool minor) {
    if (running() || config_.lead_name.empty()) return;
    key_.tonic = ((tonic % 12) + 12) % 12;
    key_.mode = minor ? analyze::ScaleMode::Minor : analyze::ScaleMode::Major;
    // A key the operator chose is theirs: certain by definition. Kept apart
    // from the detector's own estimate, which "Use detected" restores.
    key_.confidence = 1.0;
    key_known_ = true;
    confirmed_ = true;
    edited();
}

// ---- voices ---------------------------------------------------------------

void HarmonyModel::edited() {
    touched_ = true;
    // The files on disk no longer match what the window says.
    rendered_.clear();
    preview_.clear();
    last_ = Last::None;
}

void HarmonyModel::apply_preset(int preset) {
    if (running() || preset < 0 || preset > static_cast<int>(HarmonyPreset::UnisonDouble)) return;
    voices_.clear();
    for (const auto& v : analyze::harmony_preset(static_cast<HarmonyPreset>(preset))) voices_.push_back({true, v});
    preset_ = preset;
    edited();
}

bool HarmonyModel::set_voice_use(std::size_t i, bool use) {
    if (running() || !voice_ok(i)) return false;
    voices_[i].use = use;
    edited();
    return true;
}

bool HarmonyModel::set_degree(std::size_t i, int degree) {
    if (running() || !voice_ok(i)) return false;
    voices_[i].v.degree_offset = std::max(-analyze::kMaxDegreeOffset, std::min(analyze::kMaxDegreeOffset, degree));
    preset_ = -1;
    edited();
    return true;
}

bool HarmonyModel::set_level(std::size_t i, double db) {
    if (running() || !voice_ok(i)) return false;
    voices_[i].v.level_db = clamp(db, -40.0, 0.0);
    edited();
    return true;
}

bool HarmonyModel::set_pan(std::size_t i, double pan) {
    if (running() || !voice_ok(i)) return false;
    voices_[i].v.pan = clamp(pan, -1.0, 1.0);
    edited();
    return true;
}

bool HarmonyModel::set_timing(std::size_t i, double ms) {
    if (running() || !voice_ok(i)) return false;
    voices_[i].v.humanise.timing_ms = clamp(ms, 0.0, 30.0);
    edited();
    return true;
}

bool HarmonyModel::set_cents(std::size_t i, double cents) {
    if (running() || !voice_ok(i)) return false;
    voices_[i].v.humanise.cents = clamp(cents, 0.0, 25.0);
    edited();
    return true;
}

bool HarmonyModel::set_vibrato(std::size_t, double) { return false; }

bool HarmonyModel::add_voice() {
    if (running() || voices_.size() >= kMaxHarmonyVoices) return false;
    Voice v;
    // The next free interval of the default pair: a fifth above, then the
    // octave below; the operator edits the rest.
    static const int pick[] = {2, -5, 4, -7};
    v.v.degree_offset = pick[voices_.size() % 4];
    v.v.pan = v.v.degree_offset < 0 ? -0.4 : 0.4;
    voices_.push_back(v);
    preset_ = -1;
    edited();
    return true;
}

void HarmonyModel::set_low_cut(double hz) {
    if (running()) return;
    low_cut_ = clamp(hz, 20.0, 1000.0);
    edited();
}

void HarmonyModel::set_formant(double st) {
    if (running()) return;
    formant_ = clamp(st, -2.0, 2.0);
    edited();
}

std::size_t HarmonyModel::used_voices() const {
    return static_cast<std::size_t>(std::count_if(voices_.begin(), voices_.end(), [](const Voice& v) { return v.use; }));
}

// ---- render ---------------------------------------------------------------

bool HarmonyModel::make_spec(analyze::HarmonySpec& out) const {
    if (!key_known_) return false;
    analyze::HarmonySpec s;
    s.key = key_;
    s.key_confirmed = confirmed_;
    for (const auto& v : voices_) {
        if (!v.use) continue;
        analyze::HarmonyVoice h = v.v;
        h.low_cut_hz = low_cut_;
        h.formant_st = formant_;
        s.voices.push_back(h);
    }
    std::string why;
    if (!analyze::harmony_spec_valid(s, why)) return false;
    out = std::move(s);
    return true;
}

bool HarmonyModel::render_allowed(std::string& why) const {
    if (config_.lead_name.empty()) return why = "Select a vocal track to start.", false;
    if (!config_.lead_problem.empty()) return why = config_.lead_problem, false;
    if (running()) return why = "A job is running.", false;
    if (!config_.shifter_available) return why = kNoShifterText, false;
    if (!key_known_) return why = "The key is not known yet. Detect it or choose the key.", false;
    if (used_voices() == 0) return why = "Turn on at least one voice.", false;
    analyze::HarmonySpec spec;
    if (!make_spec(spec)) return why = "A voice has a value out of range.", false;
    return analyze::harmony_render_allowed(spec, why);
}

void HarmonyModel::begin_render(const std::string& out_dir, const std::string& vocal_path) {
    out_dir_ = out_dir;
    vocal_path_ = vocal_path;
    job_ = Job::Render;
    progress_ = 0.0;
    last_ = Last::None;
    rendered_.clear();
    preview_.clear();
}

void HarmonyModel::on_progress(const JobProgress& p) {
    if (job_ == Job::Render && p.known) progress_ = std::min(1.0, std::max(0.0, p.fraction));
}

std::string HarmonyModel::folder_name() const { return config_.lead_name + " Harmony"; }

void HarmonyModel::finish(const JobOutcome& o) {
    const Job was = job_;
    job_ = Job::None;
    if (was != Job::Render) return;
    using K = JobOutcome::Kind;
    if (o.kind == K::Cancelled || o.kind == K::Interrupted) {
        last_ = Last::Interrupted;
        return;
    }
    if (o.kind == K::Failed) {
        if (o.message.find(kNoShifterMarker) != std::string::npos) {
            config_.shifter_available = false;
            last_ = Last::None;
            return;
        }
        last_ = Last::Failed;
        failure_ = o.message;
        return;
    }
    rendered_.clear();
    int n = 0;
    for (const auto& f : o.harmony.files) {
        ++n;
        RenderedVoice r;
        r.path = (std::filesystem::path(out_dir_) / f.file).string();
        r.name = folder_name() + " " + std::to_string(n);
        r.pan = o.harmony.spec.voices[static_cast<std::size_t>(n - 1)].pan;
        r.degree_offset = f.degree_offset;
        rendered_.push_back(std::move(r));
    }
    preview_ = (std::filesystem::path(out_dir_) / harmony_preview_name(vocal_path_)).string();
    out_of_scale_ = o.harmony.out_of_scale_notes;
    last_ = Last::Rendered;
}

void HarmonyModel::mark_added(int tracks) {
    if (!rendered()) return;
    added_ = tracks;
    last_ = Last::Added;
}

// ---- state and view -------------------------------------------------------

HarmonyState HarmonyModel::state() const {
    if (job_ == Job::Render) return HarmonyState::Rendering;
    if (job_ == Job::Detect) return HarmonyState::KeyDetecting;
    if (config_.lead_name.empty()) return HarmonyState::NoVocal;
    if (!config_.lead_problem.empty()) return HarmonyState::LeadUnusable;
    switch (last_) {
    case Last::Added: return HarmonyState::Added;
    case Last::Rendered: return HarmonyState::Rendered;
    case Last::Interrupted: return HarmonyState::RenderInterrupted;
    case Last::Failed: return HarmonyState::RenderFailed;
    case Last::None: break;
    }
    if (!config_.shifter_available) return HarmonyState::NoShifter;
    if (!key_known_) return detect_failed_ ? HarmonyState::KeyFailed : HarmonyState::KeyUnknown;
    if (key_.confidence < kKeyConfirmBelow && !confirmed_) return HarmonyState::KeyUncertain;
    if (used_voices() == 0) return HarmonyState::NoVoice;
    if (confirmed_) return HarmonyState::KeyConfirmed;
    return touched_ ? HarmonyState::Ready : HarmonyState::KeyCertain;
}

std::string HarmonyModel::status(HarmonyState s) const {
    const std::string key = std::string(key_name(key_.tonic)) + " " + analyze::scale_mode_name(key_.mode);
    switch (s) {
    case HarmonyState::NoVocal: return "Select a vocal track to start.";
    case HarmonyState::LeadUnusable: return config_.lead_problem;
    case HarmonyState::KeyUnknown: return "The key has not been detected. Detect it or choose the key.";
    case HarmonyState::KeyDetecting: return "Detecting the key from the mix and the vocal.";
    case HarmonyState::KeyFailed: return "Key detection failed: " + detect_message_ + ". Choose the key to render.";
    case HarmonyState::KeyCertain:
        return key + ", confidence " + fmt("%.2f", key_.confidence) + ". Confirm it or choose another key.";
    case HarmonyState::KeyUncertain:
        return "Key is uncertain (" + fmt("%.2f", key_.confidence) + "). Confirm or choose the key to render.";
    case HarmonyState::KeyConfirmed: return "Key confirmed: " + key + ".";
    case HarmonyState::NoShifter: return kNoShifterText;
    case HarmonyState::NoVoice: return "Turn on at least one voice.";
    case HarmonyState::Ready: return "Ready. The lead's file is never written; voices are new files.";
    case HarmonyState::Rendering:
        return "Rendering " + std::to_string(used_voices()) + (used_voices() == 1 ? " voice" : " voices") +
               ". The lead is not changed.";
    case HarmonyState::Rendered: {
        const std::string n = std::to_string(rendered_.size()) + (rendered_.size() == 1 ? " voice" : " voices");
        return config_.preview_available ? "Rendered " + n + ". Preview them, then add them as tracks."
                                         : "Rendered " + n + ". Add them as tracks to hear them.";
    }
    case HarmonyState::RenderInterrupted: return "Render stopped. No voice was added; the lead is unchanged.";
    case HarmonyState::RenderFailed: return "Render failed: " + failure_;
    case HarmonyState::Added:
        return "Added as one folder of " + std::to_string(added_) + (added_ == 1 ? " track" : " tracks") +
               ". Undo removes them.";
    }
    return {};
}

namespace {

VoiceRowView voice_row(std::size_t i, bool use, const analyze::HarmonyVoice& v) {
    VoiceRowView r;
    r.index = static_cast<int>(i);
    r.use = use;
    r.degree = v.degree_offset;
    r.interval_text = interval_text(v.degree_offset);
    r.level_db = v.level_db;
    r.level_text = fmt("%.1f dB", v.level_db);
    r.pan = v.pan;
    r.pan_text = pan_text(v.pan);
    r.timing_ms = v.humanise.timing_ms;
    r.cents = v.humanise.cents;
    r.vibrato = v.humanise.vibrato_scale;
    r.humanise_text = "timing " + fmt("%.0f", v.humanise.timing_ms) + " ms   pitch " + fmt("%.0f", v.humanise.cents) +
                      " ct   vibrato " + fmt("%.1f", v.humanise.vibrato_scale) + " (not applied)";
    return r;
}

}  // namespace

HarmonyView HarmonyModel::view() const {
    HarmonyView v;
    const HarmonyState s = state();
    const bool lead = !config_.lead_name.empty();
    const bool idle = !running();
    v.state = s;
    v.status = status(s);
    v.lead_name = config_.lead_name;
    v.alarm = s == HarmonyState::LeadUnusable || s == HarmonyState::NoShifter || s == HarmonyState::RenderFailed || s == HarmonyState::KeyFailed;
    v.caution = s == HarmonyState::KeyUncertain;
    // A refusal or a failure stays until the state changes.
    v.held = v.alarm || s == HarmonyState::KeyUncertain || s == HarmonyState::RenderInterrupted;

    v.key_known = key_known_;
    v.tonic = key_.tonic;
    v.minor = key_.mode == analyze::ScaleMode::Minor;
    v.confidence = key_.confidence;
    v.confirmed = confirmed_;
    v.uncertain = key_known_ && key_.confidence < kKeyConfirmBelow && !confirmed_;
    const bool own_key = key_known_ && detected_known_ &&
                         (key_.tonic != detected_.tonic || key_.mode != detected_.mode);
    if (job_ == Job::Detect) v.key_text = "detecting";
    else if (!key_known_) v.key_text = "not detected";
    else if (v.uncertain) v.key_text = "Key uncertain";
    else v.key_text = std::string(key_name(key_.tonic)) + " " + analyze::scale_mode_name(key_.mode);
    v.confidence_text = !key_known_ ? "" : (own_key || !detected_known_) ? "chosen by you" : "confidence " + fmt("%.2f", key_.confidence);
    v.key_label = confirmed_ ? "confirmed" : "";
    v.key_source = "Detected from the mix and the lead's own pitches";

    v.preset = preset_;
    for (std::size_t i = 0; i < voices_.size(); ++i) v.voices.push_back(voice_row(i, voices_[i].use, voices_[i].v));
    v.voice_count_text = std::to_string(voices_.size()) + " of " + std::to_string(kMaxHarmonyVoices);
    v.low_cut_hz = low_cut_;
    v.low_cut_text = fmt("%.0f Hz", low_cut_);
    v.formant_st = formant_;
    v.formant_text = fmt("%+.1f st", formant_);
    v.formants_label = "Formants: preserved";
    v.vibrato_disabled = true;
    v.notes_text = s == HarmonyState::Rendered || s == HarmonyState::Added
                       ? "Notes: " + std::to_string(out_of_scale_) + " out-of-scale notes follow the lead at -6 dB."
                       : "Notes outside the key and unvoiced segments follow the lead at -6 dB.";
    v.warnings.push_back("Formants are approximate. Vibrato is not applied in this version.");

    v.show_progress = job_ == Job::Render;
    v.progress = progress_;
    v.progress_text = "Shifting the voices: " + std::to_string(static_cast<int>(progress_ * 100.0)) + " %";
    const std::size_t used = used_voices();
    v.render_label = used > 0 ? "Render " + std::to_string(used) + (used == 1 ? " voice" : " voices") : "Render";
    v.rendered_voices = static_cast<int>(rendered_.size());
    v.folder_name = folder_name();
    if (!config_.preview_available) v.preview_note = "This build has no preview player: add the voices as tracks to hear them.";

    std::string why;
    HarmonyEnabled& e = v.enabled;
    e.choose_track = idle;
    e.detect_key = lead && idle && config_.lead_problem.empty();
    e.key_controls = lead && idle;
    e.confirm = lead && idle && key_known_ && !confirmed_;
    e.use_detected = lead && idle && detected_known_;
    e.presets = e.voices = lead && idle;
    e.add_voice = lead && idle && voices_.size() < kMaxHarmonyVoices;
    e.render = render_allowed(why);
    e.cancel = !idle;
    e.preview = idle && rendered() && config_.preview_available;
    e.add_tracks = idle && rendered() && static_cast<int>(rendered_.size()) <= config_.track_room;
    e.open_folder = s == HarmonyState::Added;
    e.close = idle;
    return v;
}

}  // namespace sonora::ui_vocal_glue
