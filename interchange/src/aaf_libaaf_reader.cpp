// SPDX-License-Identifier: GPL-3.0-or-later
// AafReader over libaaf (GPL-2.0-or-later). Compiled only with
// SONORA_WITH_LIBAAF. Each audio track becomes a composition slot; each
// distinct essence file becomes a source mob. Written against libaaf's
// AAF_Iface audio model (aafi_load_file, Audio->tracks, track->timelineItems).
#include <libaaf.h>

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
        convert(aafi, out);
        aafi_release(&aafi);
        return true;
    }

private:
    static double linear_to_db(const aafRational_t& r) {
        if (r.denominator == 0 || r.numerator <= 0) return 0.0;
        return 20.0 * std::log10(static_cast<double>(r.numerator) / r.denominator);
    }

    // Constant clip gain only; an envelope has no home in AafSourceClip.
    static void read_gain(const aafiAudioClip* clip, const std::string& where,
                          AafSourceClip& sc, AafDocument& out) {
        const aafiAudioGain* g = clip->gain;
        if (g && (g->flags & AAFI_AUDIO_GAIN_CONSTANT) && g->pts_cnt >= 1 && g->value) {
            const double db = linear_to_db(g->value[0]);
            if (std::fabs(db) > 1e-9) sc.gain_db = db;
        }
        if (clip->automation) out.unmapped.push_back(where + ": clip gain automation");
        if (clip->mute) out.unmapped.push_back(where + ": clip mute");
    }

    // libaaf lists a fade as a transition item beside its clip and hands it
    // back through aafi_getFadeIn/Out; only cross-fades stay in the sequence.
    static void read_fades(aafiAudioClip* clip, AafSourceClip& sc) {
        if (const aafiTransition* in = aafi_getFadeIn(clip)) sc.fade_in = AafFade{in->len};
        if (const aafiTransition* out = aafi_getFadeOut(clip)) sc.fade_out = AafFade{out->len};
    }

    static void convert(AAF_Iface* aafi, AafDocument& out) {
        AafMob comp;
        comp.mob_id = "composition";
        comp.name = aafi->compositionName ? aafi->compositionName : "composition";
        std::map<std::string, std::size_t> sources;  // essence path -> index in media
        std::vector<AafMob> media;
        for (aafiAudioTrack* t = aafi->Audio->Tracks; t; t = t->next) {
            AafSlot slot;
            slot.name = t->name ? t->name : "";
            if (t->edit_rate) slot.edit_rate = rate_of(*t->edit_rate);
            const std::string where = "track " + slot.name;
            std::int64_t cursor = 0;
            for (aafiTimelineItem* it = t->timelineItems; it; it = it->next) {
                if (it->type == AAFI_TRANS) {
                    const auto* tr = static_cast<aafiTransition*>(it->data);
                    if (tr->flags & AAFI_TRANS_XFADE)
                        slot.clips.push_back(AafTransition{tr->len, tr->cut_pt});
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
                read_gain(clip, where, sc, out);
                const aafiAudioEssenceFile* f =
                    clip->essencePointerList ? clip->essencePointerList->essenceFile : nullptr;
                const std::string file = f && f->original_file_path ? f->original_file_path : "";
                auto found = sources.find(file);
                if (found == sources.end()) {
                    AafMob m;
                    m.is_source = true;
                    m.name = f && f->name ? f->name : "";
                    m.mob_id = file;
                    m.media_path = f && f->usable_file_path ? f->usable_file_path : file;
                    found = sources.emplace(file, media.size()).first;
                    media.push_back(std::move(m));
                }
                sc.mob_id = media[found->second].mob_id;
                slot.clips.push_back(sc);
                cursor = it->pos + it->len;
            }
            if (t->gain && !(t->gain->flags & AAFI_AUDIO_GAIN_CONSTANT))
                out.unmapped.push_back(where + ": fader automation");
            comp.slots.push_back(std::move(slot));
        }
        if (aafi->Timecode)
            out.timecode = AafTimecode{aafi->Timecode->start, aafi->Timecode->fps,
                                       aafi->Timecode->drop != 0};
        if (aafi->Markers) out.unmapped.push_back("markers");
        if (aafi->Video && aafi->Video->Tracks) out.unmapped.push_back("video tracks");
        out.mobs.push_back(std::move(comp));
        for (AafMob& m : media) out.mobs.push_back(std::move(m));
    }
};

}  // namespace

AafReader* make_libaaf_reader() { return new LibAafReader; }

}  // namespace sonora::interchange
