// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_root_notes/root_take.h"

#include <algorithm>
#include <cctype>

#include "sonora/audio_file_reader.h"

namespace sonora::ui_root_notes {

namespace {

// 650 MB of samples at 48 kHz: past it the machine pages.
constexpr std::int64_t kLongestSeconds = 3600;
constexpr std::int64_t kChunk = 1 << 16;

const model::Playlist* playing(const model::TrackEdit& t) {
    for (const auto& p : t.playlists)
        if (p->id == t.active_playlist) return p.get();
    return nullptr;
}

bool heard(const model::Region& r) { return !r.mute && !r.channels.empty() && r.length > 0; }

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

// "di" as a word: "Gtr L DI", "di_gtr", not "Dirty" nor "Audio 1".
bool says_di(const std::string& name) {
    const std::string s = lower(name);
    const auto letter = [&s](std::size_t i) { return i < s.size() && std::isalnum(static_cast<unsigned char>(s[i])) != 0; };
    for (std::size_t at = s.find("di"); at != std::string::npos; at = s.find("di", at + 1))
        if ((at == 0 || !letter(at - 1)) && !letter(at + 2)) return true;
    return false;
}

}  // namespace

std::vector<TakeTrack> take_tracks(const model::Snapshot& session) {
    std::vector<TakeTrack> out;
    for (const auto& t : session.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        const model::Playlist* p = playing(*t);
        if (p != nullptr && std::any_of(p->regions.begin(), p->regions.end(), heard)) out.push_back({t->id, t->name});
    }
    return out;
}

int suggested_track(const std::vector<TakeTrack>& tracks, model::Id track, const std::string& track_name) {
    int own = -1, any_di = -1;
    const std::string guitar = lower(track_name);
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == track) own = int(i);
        if (!says_di(tracks[i].name)) continue;
        if (!guitar.empty() && lower(tracks[i].name).find(guitar) != std::string::npos) return int(i);
        if (any_di < 0) any_di = int(i);
    }
    return any_di >= 0 ? any_di : own >= 0 ? own : tracks.empty() ? -1 : 0;
}

bool plan_take(const model::Snapshot& session, const std::string& folder, model::Id track, Take& out, std::string& why) {
    out = Take{};
    out.rate = std::uint32_t(session.settings.sample_rate);
    const auto t = std::find_if(session.edit->tracks.begin(), session.edit->tracks.end(),
                                [track](const auto& e) { return e->id == track; });
    const model::Playlist* p = t == session.edit->tracks.end() ? nullptr : playing(**t);
    if (p == nullptr) {
        why = "The track to listen to is no longer in this session.";
        return false;
    }
    for (const model::Region& r : p->regions) {
        if (!heard(r)) continue;
        const std::size_t before = out.clips.size();
        for (const model::SourceRef& ref : r.channels) {
            const auto same = std::find_if(out.clips.begin() + std::ptrdiff_t(before), out.clips.end(), [&](const TakeClip& c) {
                const model::Source* s = session.sources->find(ref.source);
                return s != nullptr && c.wav == folder + "/" + s->path;
            });
            if (same != out.clips.end()) {
                same->channels.push_back(ref.channel);
                continue;
            }
            const model::Source* s = session.sources->find(ref.source);
            if (s == nullptr) continue;
            TakeClip c;
            c.wav = folder + "/" + s->path;
            c.from = r.source_offset;
            c.length = r.length;
            c.at = r.position;
            c.channels = {ref.channel};
            out.clips.push_back(std::move(c));
        }
        for (std::size_t i = before; i < out.clips.size(); ++i)
            out.clips[i].share = double(out.clips[i].channels.size()) / double(r.channels.size());
        out.length = std::max(out.length, r.end());
    }
    if (out.clips.empty()) {
        why = "That track has no audio to listen to.";
        return false;
    }
    if (out.length > kLongestSeconds * std::int64_t(out.rate)) {
        why = "That track reaches past one hour, which is more than the note map reads.";
        return false;
    }
    return true;
}

bool read_take(const Take& take, std::vector<float>& mono, std::string& why, const std::atomic<bool>* cancel) {
    why.clear();
    mono.assign(std::size_t(take.length), 0.0f);
    std::vector<float> block;
    for (const TakeClip& c : take.clips) {
        AudioFileReader file;
        std::string error;
        if (!file.open(c.wav, error)) {
            why = "Could not open " + c.wav + (error.empty() ? "." : ": " + error);
            return false;
        }
        if (file.sample_rate() != take.rate) {
            why = c.wav + " is not at the session's sample rate.";
            return false;
        }
        const std::size_t wide = file.channels();
        if (std::any_of(c.channels.begin(), c.channels.end(), [wide](std::uint16_t ch) { return ch >= wide; })) {
            why = c.wav + " has fewer channels than the region that plays it.";
            return false;
        }
        const float share = float(c.share / double(c.channels.size()));
        block.resize(std::size_t(kChunk) * wide);
        // A file shorter than its region is heard as far as it goes.
        for (std::int64_t done = 0; done < c.length;) {
            if (cancel && cancel->load()) return false;
            const std::int64_t got = file.read(c.from + done, std::min(kChunk, c.length - done), block.data());
            if (got <= 0) break;
            for (std::int64_t f = 0; f < got; ++f) {
                float sum = 0.0f;
                for (const std::uint16_t ch : c.channels) sum += block[std::size_t(f) * wide + ch];
                mono[std::size_t(c.at + done + f)] += share * sum;
            }
            done += got;
        }
    }
    return true;
}

}  // namespace sonora::ui_root_notes
