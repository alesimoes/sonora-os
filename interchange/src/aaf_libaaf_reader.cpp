// SPDX-License-Identifier: GPL-3.0-or-later
// AafReader over libaaf (GPL-2.0-or-later). Compiled only with
// SONORA_WITH_LIBAAF. Each audio track becomes a composition slot; each
// distinct essence file becomes a source mob. Written against libaaf's
// AAF_Iface audio model (aafi_load_file, Audio->tracks, track->timelineItems).
#include <libaaf.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <variant>
#include <vector>

#include "sonora/interchange/aaf_import.h"

namespace sonora::interchange {

namespace {

AafRational rate_of(const aafRational_t& r) {
    return {r.numerator, r.denominator > 0 ? r.denominator : 1};
}

double ratio(const aafRational_t& r) {
    return r.denominator == 0 ? 0.0 : static_cast<double>(r.numerator) / r.denominator;
}

AafCurve curve_of(std::uint32_t flags) {
    if (flags & AAFI_INTERPOL_LINEAR) return AafCurve::Linear;
    if (flags & AAFI_INTERPOL_POWER) return AafCurve::Power;
    if (flags & AAFI_INTERPOL_BSPLINE) return AafCurve::BSpline;
    if (flags & AAFI_INTERPOL_LOG) return AafCurve::Log;
    if (flags & (AAFI_INTERPOL_CONSTANT | AAFI_INTERPOL_NONE)) return AafCurve::Constant;
    return AafCurve::Unspecified;
}

// A gain of zero is silence, which a dB figure cannot say; the mapper clamps
// this to the model's floor.
double linear_to_db(double v) { return v > 0.0 ? 20.0 * std::log10(v) : -200.0; }

bool is_constant(const aafiAudioGain* g) {
    return g && (g->flags & AAFI_AUDIO_GAIN_CONSTANT) && g->pts_cnt >= 1 && g->value;
}

std::optional<AafEnvelope> envelope_of(const aafiAudioGain* g) {
    if (!g || (g->flags & AAFI_AUDIO_GAIN_CONSTANT) || g->pts_cnt < 2 || !g->time || !g->value)
        return std::nullopt;
    AafEnvelope e;
    e.curve = curve_of(g->flags);
    for (unsigned i = 0; i < g->pts_cnt; ++i)
        e.points.push_back({ratio(g->time[i]), ratio(g->value[i])});
    return e;
}

// Marker positions come in the marker's own edit rate; the mapper reads them
// in the slot's, so convert here with integers.
std::int64_t rescale(std::int64_t v, const aafRational_t* from, const AafRational& to) {
    if (!from || from->numerator <= 0 || from->denominator <= 0) return v;
    const __int128 n = static_cast<__int128>(v) * to.num * from->denominator;
    const __int128 d = static_cast<__int128>(from->numerator) * to.den;
    return static_cast<std::int64_t>((n + d / 2) / d);
}

class LibAafReader : public AafReader {
public:
    bool read(const std::string& path, AafDocument& out, std::string& error) override {
        AAF_Iface* aafi = aafi_alloc(nullptr);
        if (!aafi) {
            error = "libaaf: out of memory";
            return false;
        }
        if (aafi_load_file(aafi, path.c_str()) != 0) {
            error = path + ": libaaf could not open the file as AAF";
            aafi_release(&aafi);
            return false;
        }
        if (!aafi->Audio) {
            error = path + ": the AAF holds no audio";
            aafi_release(&aafi);
            return false;
        }
        sources_.clear();
        media_.clear();
        convert(aafi, out);
        aafi_release(&aafi);
        return true;
    }

private:
    std::map<std::string, std::size_t> sources_;  // essence path -> index in media_
    std::vector<AafMob> media_;

    // One source mob per distinct essence file.
    const std::string& mob_for(const aafiAudioEssenceFile* f) {
        const std::string file = f && f->original_file_path ? f->original_file_path : "";
        auto found = sources_.find(file);
        if (found == sources_.end()) {
            AafMob m;
            m.is_source = true;
            m.name = f && f->name ? f->name : "";
            m.mob_id = file;
            m.media_path = f && f->usable_file_path ? f->usable_file_path : file;
            m.channels = f ? f->channels : 0;
            found = sources_.emplace(file, media_.size()).first;
            media_.push_back(std::move(m));
        }
        return media_[found->second].mob_id;
    }

    // The clip's constant gain and its gain automation are separate in libaaf
    // and add in the model.
    static void read_gain(const aafiAudioClip* clip, AafSourceClip& sc) {
        if (is_constant(clip->gain)) {
            const double db = linear_to_db(ratio(clip->gain->value[0]));
            if (std::fabs(db) > 1e-9) sc.gain_db = db;
        }
        sc.gain_envelope = envelope_of(clip->automation);
        if (!sc.gain_envelope) sc.gain_envelope = envelope_of(clip->gain);
        sc.mute = clip->mute != 0;
    }

    // libaaf lists a fade as a transition item beside its clip and hands it
    // back through aafi_getFadeIn/Out; only cross-fades stay in the sequence.
    static void read_fades(aafiAudioClip* clip, AafSourceClip& sc) {
        if (const aafiTransition* in = aafi_getFadeIn(clip))
            sc.fade_in = AafFade{in->len, curve_of(in->flags)};
        if (const aafiTransition* out = aafi_getFadeOut(clip))
            sc.fade_out = AafFade{out->len, curve_of(out->flags)};
    }

    // A stereo clip is one two-channel file or two mono files; either way the
    // clip lists each channel it plays.
    void read_channels(const aafiAudioClip* clip, AafSourceClip& sc) {
        for (const aafiAudioEssencePointer* p = clip->essencePointerList; p; p = p->next) {
            if (!p->essenceFile) continue;
            const std::string id = mob_for(p->essenceFile);
            const unsigned n = p->essenceFile->channels;
            if (p->essenceChannel == 0) {
                for (unsigned c = 0; c < std::max(1u, n); ++c)
                    sc.channel_sources.push_back({id, static_cast<std::uint16_t>(c)});
            } else {
                const unsigned c = p->essenceChannel - 1;
                sc.channel_sources.push_back({id, static_cast<std::uint16_t>(n && c >= n ? 0 : c)});
            }
        }
        if (!sc.channel_sources.empty()) sc.mob_id = sc.channel_sources.front().mob_id;
    }

    static void read_strip(const aafiAudioTrack* t, AafSlot& slot) {
        slot.channels = t->format == AAFI_TRACK_FORMAT_MONO     ? 1
                        : t->format == AAFI_TRACK_FORMAT_STEREO ? 2
                                                                : 0;
        if (is_constant(t->gain)) slot.gain_db = linear_to_db(ratio(t->gain->value[0]));
        slot.gain_envelope = envelope_of(t->gain);
        if (is_constant(t->pan)) slot.pan = ratio(t->pan->value[0]);
        slot.pan_envelope = envelope_of(t->pan);
        slot.mute = t->mute != 0;
        slot.solo = t->solo != 0;
    }

    void read_track(aafiAudioTrack* t, AafSlot& slot, AafDocument& out) {
        slot.name = t->name ? t->name : "";
        if (t->edit_rate) slot.edit_rate = rate_of(*t->edit_rate);
        read_strip(t, slot);
        const std::string where = "track " + slot.name;
        std::int64_t cursor = 0;
        for (aafiTimelineItem* it = t->timelineItems; it; it = it->next) {
            if (it->type == AAFI_TRANS) {
                const auto* tr = static_cast<aafiTransition*>(it->data);
                if (!(tr->flags & AAFI_TRANS_XFADE)) continue;
                slot.clips.push_back(AafTransition{tr->len, tr->cut_pt, curve_of(tr->flags)});
                if (tr->flags & AAFI_TRANS_TWO_CURVE)
                    out.unmapped.push_back(where + ": crossfade with a curve per side");
                continue;
            }
            if (it->type != AAFI_AUDIO_CLIP) {
                out.unmapped.push_back(where + ": item other than a clip");
                continue;
            }
            auto* clip = static_cast<aafiAudioClip*>(it->data);
            if (it->pos > cursor) slot.clips.push_back(AafFiller{it->pos - cursor});
            AafSourceClip sc;
            sc.start = clip->essence_offset;
            sc.length = it->len;
            read_fades(clip, sc);
            read_gain(clip, sc);
            read_channels(clip, sc);
            if (sc.channel_sources.empty()) sc.mob_id = mob_for(nullptr);
            slot.clips.push_back(std::move(sc));
            cursor = it->pos + it->len;
        }
    }

    // Session markers belong to no track; they ride on the first slot.
    static void read_markers(AAF_Iface* aafi, AafMob& comp, AafDocument& out) {
        if (!aafi->Markers) return;
        if (comp.slots.empty()) {
            out.unmapped.push_back("markers (the file has no track to carry them)");
            return;
        }
        AafSlot& slot = comp.slots.front();
        for (const aafiMarker* m = aafi->Markers; m; m = m->next) {
            slot.markers.push_back(
                {rescale(m->start, m->edit_rate, slot.edit_rate), m->name ? m->name : ""});
            if (m->length > 0) out.unmapped.push_back("marker range length (kept as a point)");
        }
    }

    void convert(AAF_Iface* aafi, AafDocument& out) {
        AafMob comp;
        comp.mob_id = "composition";
        comp.name = aafi->compositionName ? aafi->compositionName : "composition";
        std::vector<aafiAudioTrack*> tracks;
        for (aafiAudioTrack* t = aafi->Audio->Tracks; t; t = t->next) tracks.push_back(t);
        std::stable_sort(tracks.begin(), tracks.end(),
                         [](const aafiAudioTrack* a, const aafiAudioTrack* b) {
                             return a->number < b->number;
                         });
        for (aafiAudioTrack* t : tracks) {
            AafSlot slot;
            read_track(t, slot, out);
            comp.slots.push_back(std::move(slot));
        }
        read_markers(aafi, comp, out);
        if (aafi->Timecode)
            out.timecode = AafTimecode{aafi->Timecode->start, aafi->Timecode->fps,
                                       aafi->Timecode->drop != 0};
        if (aafi->Video && aafi->Video->Tracks) out.unmapped.push_back("video tracks");
        out.mobs.push_back(std::move(comp));
        for (AafMob& m : media_) out.mobs.push_back(std::move(m));
    }
};

}  // namespace

AafReader* make_libaaf_reader() { return new LibAafReader; }

}  // namespace sonora::interchange
