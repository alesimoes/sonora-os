// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Harmony tab's state machine (docs/design/vocal-glue-window.md 4.2,
// ADR-0313): the key with its confidence, up to four voices in scale
// degrees, the render and what it produced. It decides every status line,
// every enabled flag and when Render is refused; the window only draws it.
//
// Rules the model keeps, each with a test:
//   - a key below 0.5 confidence is not rendered until the operator
//     confirms or chooses one (the analyzer refuses it too);
//   - no pitch shifter: Render is off and says so, never unshifted copies;
//   - an edit after a render drops the rendered files from view, so Preview
//     and Add as tracks never act on voices that no longer match the spec;
//   - the lead's file is never an output: the model only ever names the
//     voice files the analyzer wrote in its own folder.
#pragma once

#include <string>
#include <vector>

#include "sonora/analyze/harmony_spec.h"
#include "sonora/ui_vocal_glue/vocal_glue_job.h"
#include "sonora/ui_vocal_glue/vocal_glue_view.h"

namespace sonora::ui_vocal_glue {

struct HarmonyConfig {
    std::string lead_name;  // empty: no vocal selected
    // False when the build is known to have no pitch shifter. It is also
    // learned from a failed render (see on_render_failed text).
    bool shifter_available = true;
    // Whether the window can play the preview file; off says so in a note.
    bool preview_available = false;
    int track_room = 100;  // new tracks that fit in the session
    // Why the lead cannot be read as one audio file (empty: it can). Nothing
    // that reads it starts, and the window says why instead of looking live.
    std::string lead_problem;
};

struct RenderedVoice {
    std::string path;  // the voice's file, in the job folder
    std::string name;  // the new track's name, "<lead> Harmony 1"
    double pan = 0.0;
    int degree_offset = 0;
};

const char* key_name(int tonic) noexcept;
std::string interval_text(int degree_offset);
std::string pan_text(double pan);

class HarmonyModel {
public:
    explicit HarmonyModel(HarmonyConfig config);

    // ---- key ----
    void begin_detect();
    void on_key(const KeyDetection& k);
    void on_key_failed(const std::string& message);
    void confirm_key();
    void use_detected();
    // The operator's own key; it counts as confirmed.
    void set_key(int tonic, bool minor);

    // ---- voices ----
    void apply_preset(int preset);  // analyze::HarmonyPreset as an index
    bool set_voice_use(std::size_t i, bool use);
    bool set_degree(std::size_t i, int degree);
    bool set_level(std::size_t i, double db);
    bool set_pan(std::size_t i, double pan);
    bool set_timing(std::size_t i, double ms);
    bool set_cents(std::size_t i, double cents);
    // The vibrato scale is stored and reported but not applied by the
    // renderer: the control is off, and this refuses.
    bool set_vibrato(std::size_t i, double scale);
    bool add_voice();
    void set_low_cut(double hz);
    void set_formant(double st);

    // ---- render ----
    // The spec the render would run with: the voices in use, the key as
    // chosen, `key_confirmed` as the operator's.
    bool make_spec(analyze::HarmonySpec& out) const;
    // True when Render may run; else `why` says what is missing.
    bool render_allowed(std::string& why) const;
    void begin_render(const std::string& out_dir, const std::string& vocal_path);
    void on_progress(const JobProgress& p);
    void finish(const JobOutcome& o);
    void set_track_room(int n) { config_.track_room = n; }
    void mark_added(int tracks);

    bool running() const { return job_ != Job::None; }
    bool rendered() const { return !rendered_.empty(); }
    const std::vector<RenderedVoice>& rendered_voices() const { return rendered_; }
    std::string preview_path() const { return preview_; }
    std::string folder_name() const;
    bool key_known() const { return key_known_; }
    const analyze::KeyEstimate& key() const { return key_; }

    HarmonyView view() const;

private:
    enum class Job { None, Detect, Render };

    HarmonyState state() const;
    std::string status(HarmonyState s) const;
    void edited();
    bool voice_ok(std::size_t i) const { return i < voices_.size(); }
    std::size_t used_voices() const;

    HarmonyConfig config_;
    analyze::KeyEstimate key_;
    analyze::KeyEstimate detected_;
    bool key_known_ = false;
    bool detected_known_ = false;
    bool detect_failed_ = false;
    std::string detect_message_;
    bool confirmed_ = false;
    bool touched_ = false;

    struct Voice {
        bool use = true;
        analyze::HarmonyVoice v;
    };
    std::vector<Voice> voices_;
    int preset_ = 0;
    double low_cut_ = 200.0;
    double formant_ = 0.0;

    Job job_ = Job::None;
    double progress_ = 0.0;
    std::string out_dir_, vocal_path_;
    enum class Last { None, Rendered, Interrupted, Failed, Added } last_ = Last::None;
    std::string failure_;
    int added_ = 0;
    int out_of_scale_ = 0;
    std::vector<RenderedVoice> rendered_;
    std::string preview_;
};

}  // namespace sonora::ui_vocal_glue
