// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/sync_pipeline.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>

#include "synctracks/foreign.h"
#include "synctracks/kit_view.h"
#include "synctracks/live_kit.h"
#include "synctracks/live_level2.h"
#include "synctracks/live_tempo.h"
#include "synctracks/matching.h"
#include "synctracks/phase2/kit_pieces.h"
#include "synctracks/song.h"
#include "synctracks/sync_math.h"
#include "synctracks/work_pool.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kPi = 3.14159265358979323846;

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

bool render_failed(std::string& e) {
    if (e.empty()) e = "sync-tracks: a unit could not be rendered";
    return false;
}

// The members summed in order from zero, exactly as the mix accumulator
// sums them, so handing it this one buffer adds the same floats. A lone
// member is moved, not copied.
std::vector<float> mono_sum(std::vector<std::vector<float>>& members) {
    if (members.size() == 1) return std::move(members.front());
    std::vector<float> acc;
    for (const auto& m : members) {
        if (acc.size() < m.size()) acc.resize(m.size(), 0.0f);
        for (std::size_t i = 0; i < m.size(); ++i) acc[i] += m[i];
    }
    return acc;
}

double transient_share(const std::vector<Onset>& on) {
    std::size_t strong = 0, sharp = 0;
    for (const Onset& o : on)
        if (o.strength >= kStrongOnset) ++strong, sharp += o.transient;
    return strong ? double(sharp) / double(strong) : 0.0;
}

std::size_t named_unit(const std::vector<UnitSpec>& units, const std::string& want) {
    for (std::size_t i = 0; i < units.size(); ++i)
        for (auto id : units[i].track_ids)
            if (std::to_string(id) == want) return i;
    return units.size();
}

std::vector<Target> onset_targets(const std::vector<Onset>& on) {
    std::vector<Target> t;
    for (const Onset& o : on)
        if (!o.foreign && !o.beating) t.push_back({o.peak, o.strength});  // bleed is no target (4.2c)
    return t;
}

// The fitted grid (5.4), click class only: t0 + P * (n + q/4), fitted to
// the reference's strong onsets by a trimmed least-squares line through
// (sixteenth index, onset). A phase taken as the median distance to the
// tempo pass's t0 left a 6.6 ms phase error and, with the period's own
// error, a ramp over the song (S26, measured 2026-12-01). The session's own
// beats are kept as given and moved onto the detector's time base by the
// median distance from the beats to the reference's nearest onsets.
bool fit_grid_line(const TempoEstimate& t, const std::vector<Onset>& ref, double rate, double& a, double& b) {
    const double six = t.period / 4.0;
    const double first = t.t0 - std::floor(t.t0 / six) * six;
    std::vector<double> xs, ys;
    for (const Onset& o : ref) {
        if (o.strength < kStrongOnset) continue;
        const double s = std::round((o.peak - first) / six);
        if (std::fabs(o.peak - (first + s * six)) < ms_to_frames(rate, 30.0)) xs.push_back(s), ys.push_back(o.peak);
    }
    a = first, b = six;
    std::vector<bool> use(xs.size(), true);
    for (int pass = 0; pass < 3; ++pass) {
        double n = 0.0, sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
        for (std::size_t i = 0; i < xs.size(); ++i)
            if (use[i]) n += 1.0, sx += xs[i], sy += ys[i], sxx += xs[i] * xs[i], sxy += xs[i] * ys[i];
        const double den = n * sxx - sx * sx;
        if (n < 8.0 || !(std::fabs(den) > 0.0)) return pass > 0;
        b = (n * sxy - sx * sy) / den;
        a = (sy - b * sx) / n;
        std::vector<double> r;
        for (std::size_t i = 0; i < xs.size(); ++i) r.push_back(std::fabs(ys[i] - a - b * xs[i]));
        std::vector<double> sorted(r);
        const double mad = median_of(sorted);
        const double cut = std::max(ms_to_frames(rate, 2.0), 3.0 * 1.4826 * mad);
        for (std::size_t i = 0; i < xs.size(); ++i) use[i] = r[i] <= cut;
    }
    return true;
}

std::vector<Target> grid_targets(const TempoEstimate& t, const BeatGrid& g, const std::vector<Onset>& ref, double rate,
                                 double frames) {
    std::vector<Target> out;
    double a = 0.0, b = 0.0;
    // The line's slope must agree with the Theil-Sen period within 3 sigma_P
    // (validated deviation c, 54fa0e7e2), else the tempo pass's grid stands.
    const double sigma_p = t.bpm > 0.0 ? t.sigma_bpm * t.period / t.bpm : 0.0;
    if (!t.session_grid && t.period > 0.0 && fit_grid_line(t, ref, rate, a, b) && b > 0.0 &&
        std::fabs(4.0 * b - t.period) <= 3.0 * sigma_p) {
        for (double s = std::ceil(-a / b); a + s * b < frames; s += 1.0) out.push_back({a + s * b, 1.0f});
        return out;
    }
    std::vector<double> beats = g.beats;
    if (!t.session_grid) {
        beats.clear();
        const double first = t.t0 - std::floor(t.t0 / t.period) * t.period;
        for (double x = first; x < frames; x += t.period) beats.push_back(x);
    }
    std::vector<double> d;
    for (double x : beats) {
        double best = 1e18;
        for (const Onset& o : ref)
            if (std::fabs(o.peak - x) < std::fabs(best)) best = o.peak - x;
        if (std::fabs(best) < ms_to_frames(rate, 30.0)) d.push_back(best);
    }
    const double bias = median_of(d);
    for (double x : beats)
        for (int q = 0; q < 4; ++q) {
            const double at = x + bias + q * t.period / 4.0;
            if (at >= 0.0 && at < frames) out.push_back({at, 1.0f});
        }
    return out;
}

// 5.4: tightness is measured against the fitted constant grid in the click
// class, else against the tracked beats (smoothed inside `tightness`).
std::vector<double> tight_beats(const TempoEstimate& t, const BeatGrid& g, double frames) {
    if (t.klass != TempoClass::click || !(t.period > 0.0)) return g.beats;
    std::vector<double> out;
    const double first = t.t0 - std::floor(t.t0 / t.period) * t.period;
    for (double x = first; x < frames; x += t.period) out.push_back(x);
    return out;
}

// Grid mode under swing (5.4, 54fa0e7e2): only the on-beat positions are
// targets, so the off-beats keep their swing and ride with their pieces.
std::vector<Target> on_beat(const std::vector<Target>& t, const BeatGrid& g, double rate) {
    std::vector<Target> out;
    const double tol = ms_to_frames(rate, 20.0);
    for (const Target& x : t)
        if (near_beat(g.beats, x.at, tol) < g.beats.size()) out.push_back(x);
    return out;
}

// Grid mode is straight in v1: a swung part would be straightened (6.5).
bool swung(const std::vector<Onset>& on, const std::vector<double>& beats) {
    std::vector<double> pos, w;
    std::complex<double> acc(0.0, 0.0);
    double sum = 0.0;
    for (const Onset& o : on) {
        if (o.strength < kStrongOnset) continue;
        auto it = std::upper_bound(beats.begin(), beats.end(), o.peak);
        if (it == beats.begin() || it == beats.end()) continue;
        const double f = (o.peak - *(it - 1)) / (*it - *(it - 1));
        if (f < 0.4 || f > 0.72) continue;  // the off-beat eighth, not a sixteenth
        pos.push_back(f), w.push_back(o.strength);
        acc += double(o.strength) * std::polar(1.0, 2.0 * kPi * f);
        sum += o.strength;
    }
    if (pos.size() < 8 || !(sum > 0.0)) return false;
    return weighted_median(pos, w) > 0.54 && std::abs(acc) / sum > 0.6;
}

void append_reason(SyncUnit& u, const std::string& s) { u.reason += (u.reason.empty() ? "" : "; ") + s; }

UnitSettings unit_settings(const SyncSettings& set, double rate, const TempoEstimate& t, bool keep) {
    UnitSettings s;
    s.rate = rate;
    s.max_lag = ms_to_frames(rate, set.max_lag_ms);
    s.scan = ms_to_frames(rate, set.scan_ms);
    // A_top over +-2 bars (+-4 s with no tempo), as marked in the pipeline.
    s.foreign_window = t.found && t.period > 0.0 ? 2.0 * double(std::max(1, set.beats_per_bar)) * t.period : 4.0 * rate;
    s.fit.rate = rate;
    s.fit.tolerance = ms_to_frames(rate, set.tolerance_ms);
    s.fit.max_lag = s.max_lag;
    s.fit.min_piece = t.found ? set.min_piece_beats * t.period : 0.5 * rate;
    s.shift.strength = set.strength;
    s.fit.strength = set.strength;
    s.shift.tolerance = s.fit.tolerance;
    s.shift.keep_feel = keep;
    s.beats_per_bar = std::max(1, set.beats_per_bar);
    return s;
}

bool keeps_feel(const SyncSettings& set, const UnitSpec& u) {
    if (set.keep_feel_all) return true;
    for (auto id : u.track_ids)
        if (std::find(set.keep_feel.begin(), set.keep_feel.end(), id) != set.keep_feel.end()) return true;
    return false;
}

// Phase 2's kit stage (18.7 steps 1 and 2), off the v1 path. The kit unit
// is rendered once more here, serially, because every other unit's targets
// wait on its plan. A refusal leaves the kit alone and v1 runs as before.
bool kit_stage(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const SyncSettings& set, double rate,
               const std::vector<UnitFeatures>& f, std::size_t ref, std::vector<Target>& targets,
               std::vector<std::string>& errors, SyncDiagnostics& dg) {
    const std::size_t kit = kit_unit_of(units, set.kit.kit_ids);
    if (kit == units.size()) {
        dg.kit.refusal = "drums not aligned: the kit's tracks must be one group";
        dg.warnings.push_back(dg.kit.refusal);
        return true;
    }
    dg.kit.unit = kit;
    if (set.reference == "grid" || (ref != kit && set.reference != "auto")) {
        dg.kit.refusal = "drums not aligned: with Align drums the kit is the reference";
        dg.warnings.push_back(dg.kit.refusal);
        return true;
    }
    Members mics;
    if (!renderer.render(units[kit], mics, errors[kit])) return render_failed(errors[kit]);
    run_kit_stage(set.kit, rate, units[kit], kit, mics, f[kit].onsets, targets, dg.kit);
    if (!dg.kit.ran) dg.warnings.push_back(dg.kit.refusal);
    return true;
}

}  // namespace

bool run_sync(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const SyncSettings& set,
              const std::atomic<bool>* cancel, const std::function<void(int, int)>& progress, SyncReport& out,
              std::string& error, SyncDiagnostics* diag) {
    if (units.empty()) return error = "sync-tracks: no audio track to analyse", false;
    const double rate = renderer.rate();
    const int total = int(units.size()) * 2;
    auto cancelled = [&] { return cancel && cancel->load(); };
    SyncDiagnostics local;
    SyncDiagnostics& dg = diag ? *diag : local;
    dg = SyncDiagnostics{};

    const int threads = set.threads > 0 ? std::min(set.threads, 64) : default_sync_threads();
    dg.threads = threads;
    const std::size_t n = units.size();
    std::vector<std::string> errors(n);
    auto first_error = [&] {
        for (const auto& e : errors)
            if (!e.empty()) return e;
        return std::string("cancelled");
    };
    const auto t_start = Clock::now();

    // Pass 1, parallel over units. A worker keeps only the unit's mono sum
    // for the consumer; the members go when it finishes.
    std::vector<UnitFeatures> f(n);
    std::vector<std::vector<float>> mono(n);
    SongAccumulator song(rate);
    // A confirmed kit is searched by its mics (kit_view.h); the song
    // accumulator's indices are the view's entries.
    const KitView view =
        make_kit_view(units, set.kit.align ? kit_unit_of(units, set.kit.kit_ids) : n, set.kit.track_names);
    std::vector<UnitFeatures> mic_f;
    Members mic_audio;
    const UnitFeaturesOf features = [&](const Members& members, UnitFeatures& x) {
        for (const auto& m : members) x.frames = std::max(x.frames, std::int64_t(m.size()));
        if (!detect_onsets(members, rate, cancel, x.onsets) || cancelled()) return false;
        x.strong = strong_count(x.onsets);
        x.perc = transient_share(x.onsets);
        return true;
    };
    auto pass1 = [&](std::size_t i) {
        std::vector<std::vector<float>> members;
        if (!renderer.render(units[i], members, errors[i])) return render_failed(errors[i]);
        if (!features(members, f[i])) return errors[i] = "cancelled", false;
        if (i != view.kit) {
            mono[i] = mono_sum(members);
            return true;
        }
        if (!mic_features(members, features, mic_f)) return errors[i] = "cancelled", false;
        mic_audio = std::move(members);
        return true;
    };
    // The mix is the one cross-unit sum: added here, in unit order, so the
    // floating-point result is the same for any thread count (I9).
    auto add_to_song = [&](std::size_t i) {
        if (i == view.kit) {
            // Mic by mic, as the unconfirmed run adds them: the same mix.
            for (std::size_t k = 0; k < mic_audio.size(); ++k)
                song.add(view.first[i] + k, Members{std::move(mic_audio[k])}, mic_f[k]);
            mic_audio = Members();
        } else {
            song.add(view.first[i], std::vector<std::vector<float>>{std::move(mono[i])}, f[i]);
        }
        mono[i] = std::vector<float>();
        if (progress) progress(int(i) + 1, total);
        return !cancelled();
    };
    if (!run_ordered(n, threads, std::size_t(threads), pass1, add_to_song)) return error = first_error(), false;
    dg.timing.pass1_s = seconds_since(t_start);
    const auto t_song = Clock::now();
    std::vector<TempoSource> sources;
    // `fs`, the search's units: `f` itself unless a kit is split.
    std::vector<UnitFeatures> split_f;
    if (view.split()) split_f = view_features(view, f, std::move(mic_f));
    std::vector<UnitFeatures>& fs = view.split() ? split_f : f;
    if (!song.tempo_sources(fs, cancel, sources)) return error = "cancelled", false;
    SessionTempo session{set.session_bpm, set.session_bpm_set, std::max(1, set.beats_per_bar)};
    if (set.reference != "auto" && set.reference != "grid") {
        const std::size_t named_ref = view_entry(view, units, named_unit(units, set.reference), set.reference);
        if (named_ref < fs.size() && fs[named_ref].has_beat) session.reference_bpm = fs[named_ref].beat.bpm;
    }
    dg.tempo = fuse_tempo(sources, rate, session);
    std::int64_t all_frames = 0;
    for (const auto& x : f) all_frames = std::max(all_frames, x.frames);
    // A live band with no click (live_tempo.h): only where the beat pass
    // kept a beat in no unit, so every run it serves is unchanged. On the
    // owner's session the mix alone kept one, at 160.4 bpm, the triplet
    // feel's 3:2 relative of the drummer's 107 (measured 2026-12-02).
    const bool unit_beat = std::any_of(fs.begin(), fs.end(), [](const UnitFeatures& x) { return x.has_beat; });
    bool live = false;
    if ((!dg.tempo.found || !unit_beat) && set.reference != "grid") {
        TempoSource ls;
        if (live_tempo_source(fs, rate, all_frames, ls)) {
            dg.tempo = fuse_tempo({ls}, rate, session);
            live = dg.tempo.found;
        }
    }
    dg.live = live;
    const TempoEstimate& tempo = dg.tempo;

    SyncReport r;
    r.sample_rate = std::uint32_t(std::llround(rate));
    for (const auto& x : f) r.frames = std::max(r.frames, x.frames);
    const bool grid = set.reference == "grid";
    const bool named = set.reference != "auto" && !grid;
    r.reference_mode = grid ? "grid" : named ? "track" : "auto";
    r.session_bpm = set.session_bpm;
    const BeatGrid beats = beat_grid(tempo, session, rate, double(r.frames));
    // 4.2c: A_top over +-2 bars now that the tempo is known (+-4 s before).
    if (tempo.found && tempo.bpm > 0.0) {
        const double window = 2.0 * double(session.beats_per_bar) * 60.0 / tempo.bpm * rate;
        for (UnitFeatures& x : f) mark_foreign(x.onsets, window);
        if (view.split())
            for (UnitFeatures& x : split_f) mark_foreign(x.onsets, window);
    }

    std::size_t ref = units.size();
    std::vector<std::size_t> backbone;  // units
    std::vector<std::size_t> entries;   // live: the backbone as the search's entries (`fs`)
    double backbone_cover = 0.0;  // live: the kit rows' confidence, the beats it covers
    if (named) {
        ref = named_unit(units, set.reference);
        if (ref == units.size())
            return error = "sync-tracks: the reference track " + set.reference + " is not among the analysed tracks", false;
        dg.reference_tightness = tightness(f[ref].onsets, tight_beats(tempo, beats, double(r.frames)));
    } else {
        if (!tempo.found) return error = "sync-tracks: no track has a beat to follow", false;
        std::size_t entry = fs.size();
        if (live) {
            LiveReference lr;
            if (live_reference(fs, beats.beats, rate, lr, error)) {
                entry = lr.reference;
                entries = lr.backbone;
                backbone_cover = lr.cover;
                dg.reference_tightness = tightness(fs[entry].onsets, tight_beats(tempo, beats, double(r.frames)));
            }
        } else {
            entry = auto_reference(fs, tight_beats(tempo, beats, double(r.frames)), rate, tempo.klass == TempoClass::click,
                                   dg.reference_tightness, error);
        }
        if (entry >= fs.size()) return error += view.split() ? kit_search_hint() : std::string(), false;
        ref = view.unit_of[entry];
        backbone = view_units(view, entries);
    }
    dg.backbone = backbone;
    // The live drum scan runs first (live_kit.h): the kit list, every member
    // left as played with the backbone (T2 and T3 are never moved alone),
    // the windowed tempo and each piece against the fitted line. It reads
    // the search's entries, so a confirmed kit is scanned mic by mic.
    std::vector<Target> live_targets;
    if (!entries.empty()) {
        const std::vector<Target> bb_hits = backbone_targets(fs, entries, rate);
        const std::vector<std::size_t> members = live_kit_members(fs, view.names, entries, bb_hits, rate);
        dg.kit_members = view_units(view, members);
        const std::vector<Target> heads = beat_heads(bb_hits, beats.beats, rate);
        dg.drum_scan = drum_scan(fs, view.names, members, heads, beats.beats, tempo.bpm, session.beats_per_bar, rate);
        // Level 2 (live_level2.h): the kit's real hits at the subdivisions.
        const std::vector<Target> subs = subdivision_targets(backbone_targets(fs, members, rate), heads, beats.beats,
                                                             ms_to_frames(rate, set.scan_ms), rate);
        dg.sub_targets = subs.size();
        live_targets = merge_targets(heads, subs);
    }
    const std::vector<std::size_t>& kit_members = dg.kit_members;
    const auto in_backbone = [&](std::size_t i) {
        return std::find(kit_members.begin(), kit_members.end(), i) != kit_members.end();
    };
    if (grid && tempo.klass != TempoClass::click)
        return error = "sync-tracks: the song was not played to a click; use a reference track", false;
    dg.reference = ref;
    if (tempo.found) {
        r.tempo_found = true;
        r.bpm = tempo.bpm;
        r.bpm_confidence = std::clamp(tempo.strength * tempo.agree * dg.reference_tightness, 0.0, 1.0);
        for (double b : beats.beats)
            if (b >= 0.0 && (r.beats.empty() || std::llround(b) > r.beats.back())) r.beats.push_back(std::llround(b));
    }
    song.key(r);

    std::vector<Target> targets = grid ? grid_targets(tempo, beats, f[ref].onsets, rate, double(r.frames))
                                  : !backbone.empty() ? live_targets
                                                      : onset_targets(f[ref].onsets);
    if (grid)
        for (const Target& t : targets) dg.targets.push_back(t.at);

    // Guitar revision 3 (00.5): same-source compressed units are one unit.
    // The anchor's onsets need a partner to start a piece (00.4 rule 3);
    // the follower takes the anchor's edits after pass 2.
    {
        std::vector<const std::vector<Onset>*> on;
        for (const UnitFeatures& x : f) on.push_back(&x.onsets);
        dg.links = source_links(on, rate, ms_to_frames(rate, set.max_lag_ms));
        for (const SourceLink& l : dg.links)
            if (l.linked && l.follower != ref && l.anchor != ref) confirm_heads(f[l.anchor].onsets, f[l.follower].onsets, l.lag, rate);
    }
    // Phase 2 (18.7): the kit first, then its heads at their new positions
    // are every other unit's targets. Guarded: off, nothing here runs.
    if (set.kit.align) {
        if (!kit_stage(renderer, units, set, rate, f, ref, targets, errors, dg)) return error = first_error(), false;
        if (dg.kit.ran) ref = dg.reference = dg.kit.unit;
    }
    dg.timing.song_s = seconds_since(t_song);
    const auto t_pass2 = Clock::now();

    // Pass 2, parallel over units, each rendered again (holding forty
    // tracks at once would cost gigabytes) into its own result slot.
    dg.units.resize(n);
    r.units.resize(n);
    auto pass2 = [&](std::size_t i) {
        SyncUnit& u = r.units[i];
        u.name = units[i].name;
        u.track_ids = units[i].track_ids;
        u.onsets = int(f[i].onsets.size());
        u.reference = i == ref || in_backbone(i);
        if (dg.kit.ran && i == dg.kit.unit) {
            kit_to_unit(dg.kit.plan, u);
            u.confidence = r.bpm_confidence;
            return true;
        }
        if (set.kit.align && !dg.kit.ran && i == dg.kit.unit) {
            u.applied = false;
            u.reason = dg.kit.refusal;  // 18.1: nothing applied to the kit before it is confirmed
            return true;
        }
        if (i == ref && !grid) {
            u.confidence = backbone.empty() ? r.bpm_confidence : backbone_cover;
            u.reason = "reference";
            if (dg.drum_scan.ran) u.reason += "; " + drum_scan_brief(dg.drum_scan);
            return true;
        }
        if (in_backbone(i)) {
            u.confidence = backbone_cover;
            const bool steady = std::find(backbone.begin(), backbone.end(), i) != backbone.end();
            u.reason = "reference (with " + units[ref].name + (steady ? ", the kit's backbone)" : ", a kit member left as played)");
            return true;
        }
        std::vector<std::vector<float>> members;
        if (!renderer.render(units[i], members, errors[i])) return render_failed(errors[i]);
        UnitSettings us = unit_settings(set, rate, tempo, keeps_feel(set, units[i]));
        us.simple = !backbone.empty();
        const bool swing = grid && swung(f[i].onsets, beats.beats);
        sync_unit(members, f[i].onsets, swing ? on_beat(targets, beats, rate) : targets, beats, us, u, dg.units[i]);
        if (swing) append_reason(u, "swing detected: the grid is straight, use a reference track");
        if (cancelled()) return errors[i] = "cancelled", false;
        return true;
    };
    auto pass2_done = [&](std::size_t i) {
        if (progress) progress(int(n + i) + 1, total);
        return !cancelled();
    };
    if (!run_ordered(n, threads, n, pass2, pass2_done)) return error = first_error(), false;
    dg.timing.pass2_s = seconds_since(t_pass2);
    for (const SourceLink& l : dg.links) {
        char b[160];
        std::snprintf(b, sizeof b, "same source as %s (tight %.2f, lag %+.2f ms)%s", units[l.anchor].name.c_str(), l.tight,
                      1000.0 * l.lag / rate, l.linked ? ": edited with it" : ", unsure: check by ear");
        if (!l.linked || l.follower == ref || l.anchor == ref || in_backbone(l.follower)) {
            append_reason(r.units[l.follower], b);
            continue;
        }
        // I2: identical edits on both; the follower's own lag is kept.
        SyncUnit& fu = r.units[l.follower];
        const SyncUnit& au = r.units[l.anchor];
        fu.applied = au.applied;
        fu.segments = au.segments;
        fu.joins = au.joins;
        fu.confidence = au.confidence;
        fu.reason = au.reason;
        append_reason(fu, b);
    }
    const auto t_same = Clock::now();
    // v1's half of same-source linking (8.6): a warning naming both.
    for (std::size_t a = 0; a < units.size(); ++a)
        for (std::size_t b = a + 1; b < units.size(); ++b)
            if (onset_similarity(f[a].onsets, f[b].onsets, rate, ms_to_frames(rate, 20.0)) > 0.9) {
                dg.same_source.push_back({a, b});
                append_reason(r.units[a], units[a].name + " and " + units[b].name + " look like the same source: group them before applying");
                append_reason(r.units[b], units[a].name + " and " + units[b].name + " look like the same source: group them before applying");
            }
    dg.timing.same_source_s = seconds_since(t_same);
    dg.timing.total_s = seconds_since(t_start);
    if (!sync_report_valid(r, error)) return false;
    out = std::move(r);
    return true;
}

}  // namespace sonora::analyze::synctracks
