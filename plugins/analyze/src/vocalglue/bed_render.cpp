// SPDX-License-Identifier: GPL-3.0-or-later
#include "bed_render.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "seat_spectrum.h"
#include "sonora/model/session_file.h"
#include "sonora/wav_reader.h"

namespace sonora::analyze::vocalglue {
namespace {

namespace fs = std::filesystem;
constexpr double kPi = 3.14159265358979323846;
constexpr std::int64_t kBlock = 65536;
constexpr double kQuietEnergy = 1e-12;

double fade_gain(model::FadeShape shape, double x) {
    x = std::min(1.0, std::max(0.0, x));
    switch (shape) {
    case model::FadeShape::EqualPower: return std::sin(0.5 * kPi * x);
    case model::FadeShape::SCurve: return 0.5 - 0.5 * std::cos(kPi * x);
    default: return x;
    }
}

double db_to_gain(double db) { return std::pow(10.0, db / 20.0); }

// The region's clip-gain line at source frame `at`, in dB; flat outside its points.
double line_db(const std::vector<model::GainPoint>& line, std::int64_t at) {
    if (line.empty()) return 0.0;
    if (at <= line.front().at) return line.front().db;
    if (at >= line.back().at) return line.back().db;
    std::size_t i = 1;
    while (line[i].at < at) ++i;
    const double t = double(at - line[i - 1].at) / double(line[i].at - line[i - 1].at);
    return double(line[i - 1].db) + t * double(line[i].db - line[i - 1].db);
}

std::string session_folder(const fs::path& file) {
    fs::path dir = file.parent_path();
    if (dir.filename() == "Session File Backups") dir = dir.parent_path();
    return dir.string();
}

bool is_session_file(const fs::path& p) { return p.extension() == ".sonora"; }

}  // namespace

bool SessionBedRenderer::load(const std::string& session, std::string& error) {
    std::error_code ec;
    fs::path file = session;
    if (fs::is_directory(file, ec)) {
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(file, ec))
            if (e.is_regular_file() && is_session_file(e.path())) found.push_back(e.path());
        if (found.size() != 1) {
            error = session + ": the folder must hold exactly one .sonora session file (found " + std::to_string(found.size()) + ")";
            return false;
        }
        file = found.front();
    }
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        error = file.string() + ": cannot open the session";
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    model::Loaded loaded;
    model::LoadError le;
    if (!model::deserialize(ss.str(), loaded, le, nullptr)) {
        error = file.string() + ": " + le.text();
        return false;
    }
    snapshot_ = std::move(loaded.snapshot);
    folder_ = session_folder(file);
    return true;
}

const model::TrackEdit* SessionBedRenderer::track_of(model::Id id) const {
    if (!snapshot_.edit) return nullptr;
    for (const auto& t : snapshot_.edit->tracks)
        if (t->id == id) return t.get();
    return nullptr;
}

bool SessionBedRenderer::find_track(const std::string& key, model::Id& id, std::string& error) const {
    if (!snapshot_.edit) {
        error = "seat: no session is loaded";
        return false;
    }
    for (const auto& t : snapshot_.edit->tracks) {
        if (t->kind != model::TrackKind::Audio) continue;
        if (std::to_string(t->id) == key || t->name == key) {
            id = t->id;
            return true;
        }
    }
    error = "seat: no audio track '" + key + "' in the session";
    return false;
}

std::string SessionBedRenderer::track_name(model::Id id) const {
    const model::TrackEdit* t = track_of(id);
    return t ? t->name : std::string();
}

bool SessionBedRenderer::find_bus(const std::string& key, model::Id& id) const {
    if (!snapshot_.edit) return false;
    for (const auto& b : snapshot_.edit->buses)
        if (std::to_string(b.id) == key || b.name == key) {
            id = b.id;
            return true;
        }
    return false;
}

bool SessionBedRenderer::read_region(const model::Region& r, const model::TrackEdit& t, std::int64_t from,
                                     std::int64_t to, std::vector<float>& out, std::string& error) const {
    const std::int64_t n = to - from;
    std::vector<float> mono(static_cast<std::size_t>(n), 0.0f);
    std::size_t used = 0;
    for (const model::SourceRef& ref : r.channels) {
        const model::Source* src = snapshot_.sources ? snapshot_.sources->find(ref.source) : nullptr;
        if (!src) {
            error = "seat: region '" + r.name + "' on track '" + t.name + "' names a source the session does not hold";
            return false;
        }
        WavReader rd;
        std::string why;
        const std::string path = (fs::path(folder_) / src->path).string();
        if (!rd.open(path, why)) {
            error = "seat: " + path + ": " + why;
            return false;
        }
        if (rd.sample_rate() != snapshot_.settings.sample_rate) {
            error = "seat: " + path + " is at " + std::to_string(rd.sample_rate()) + " Hz, the session at " +
                    std::to_string(snapshot_.settings.sample_rate) + " Hz; the pass does not resample";
            return false;
        }
        const std::size_t chans = std::max<std::size_t>(rd.channels(), 1);
        const std::size_t pick = ref.channel < chans ? ref.channel : 0;
        std::vector<float> buf(static_cast<std::size_t>(kBlock) * chans);
        for (std::int64_t off = 0; off < n; off += kBlock) {
            const std::int64_t want = std::min(kBlock, n - off);
            const std::int64_t got = rd.read(r.source_offset + (from - r.position) + off, want, buf.data());
            if (got < 0) {
                error = "seat: " + path + ": read error";
                return false;
            }
            for (std::int64_t i = 0; i < got; ++i) mono[std::size_t(off + i)] += buf[std::size_t(i) * chans + pick];
        }
        ++used;
    }
    const float inv = used ? 1.0f / float(used) : 0.0f;
    const double base = db_to_gain(r.gain_db);
    out.assign(mono.size(), 0.0f);
    for (std::int64_t k = 0; k < n; ++k) {
        const std::int64_t rel = from - r.position + k;
        double g = base;
        if (r.fade_in.length > 0 && rel < r.fade_in.length) g *= fade_gain(r.fade_in.shape, double(rel) / double(r.fade_in.length));
        const std::int64_t tail = r.length - rel;
        if (r.fade_out.length > 0 && tail < r.fade_out.length) g *= fade_gain(r.fade_out.shape, double(tail) / double(r.fade_out.length));
        if (!r.gain_line.empty()) g *= db_to_gain(line_db(r.gain_line, r.source_offset + rel));
        out[std::size_t(k)] = static_cast<float>(double(mono[std::size_t(k)] * inv) * g);
    }
    return true;
}

bool SessionBedRenderer::render_track(model::Id id, double from_s, double to_s, std::vector<float>& out,
                                      std::string& error, bool pre_fader) const {
    const model::TrackEdit* t = track_of(id);
    if (!t) {
        error = "seat: no such track";
        return false;
    }
    const double rate = sample_rate();
    const model::Playlist* pl = nullptr;
    for (const auto& p : t->playlists)
        if (p->id == t->active_playlist) pl = p.get();
    std::int64_t a = static_cast<std::int64_t>(from_s * rate), b = static_cast<std::int64_t>(to_s * rate);
    if (to_s <= 0.0) {
        b = 0;
        if (pl)
            for (const auto& r : pl->regions) b = std::max<std::int64_t>(b, r.end());
    }
    if (b <= a) {
        error = "seat: the region is empty";
        return false;
    }
    out.assign(static_cast<std::size_t>(b - a), 0.0f);
    const model::TrackMix* mix = snapshot_.mix.find(id);
    if (!pl || (mix && mix->mute)) return true;
    const float fader = pre_fader ? 1.0f : static_cast<float>(db_to_gain(mix ? double(mix->gain_db) : 0.0));
    std::vector<float> piece;
    for (const model::Region& r : pl->regions) {
        const std::int64_t lo = std::max(a, r.position), hi = std::min(b, r.end());
        if (r.mute || hi <= lo) continue;
        if (!read_region(r, *t, lo, hi, piece, error)) return false;
        for (std::int64_t i = 0; i < hi - lo; ++i) out[std::size_t(lo - a + i)] += fader * piece[std::size_t(i)];
    }
    return true;
}

namespace {

struct Stem {
    model::Id id = 0;
    double energy = 0.0;
    std::vector<float> samples;
};

// Energy of a track across the vocal's presence band (1-5 kHz), the one the cuts are for.
double presence_energy(const std::vector<float>& x, BandAnalyzer& an, BandFrames& bf) {
    an.analyze(x, bf);
    double e = 0.0;
    for (float v : bf.erb) e += v;
    return e;
}

}  // namespace

bool SessionBedRenderer::render_split(const BedRenderRequest& request, MonoBuffer& vocal, BedSet& bed,
                                      std::string& error) const {
    model::Id vid = 0;
    if (!find_track(request.track_id, vid, error)) return false;
    if (!(request.region.end_s > request.region.start_s)) {
        error = "seat: the region ends before it starts";
        return false;
    }
    const double rate = sample_rate();
    vocal.sample_rate = rate;
    if (!render_track(vid, request.region.start_s, request.region.end_s, vocal.samples, error)) return false;
    const std::size_t n = vocal.samples.size();

    BandAnalyzer an;
    BandFrames bf;
    if (!an.prepare(rate)) {
        error = "seat: unsupported session rate";
        return false;
    }
    std::vector<float> all(n, 0.0f), one;
    std::vector<Stem> top;
    for (const auto& t : snapshot_.edit->tracks) {
        if (t->kind != model::TrackKind::Audio || t->id == vid) continue;
        if (!render_track(t->id, request.region.start_s, request.region.end_s, one, error)) return false;
        double e = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            all[i] += one[i];
            e += double(one[i]) * double(one[i]);
        }
        if (e < kQuietEnergy) continue;
        Stem s;
        s.id = t->id;
        s.energy = presence_energy(one, an, bf);
        s.samples = one;
        top.push_back(std::move(s));
        std::stable_sort(top.begin(), top.end(), [](const Stem& x, const Stem& y) { return x.energy > y.energy; });
        if (top.size() > kMaxBedCuts) top.pop_back();
    }
    bed = BedSet{};
    for (auto& s : top) {
        for (std::size_t i = 0; i < n; ++i) all[i] -= s.samples[i];
        bed.track_ids.push_back(std::to_string(s.id));
        bed.tracks.push_back(std::move(s.samples));
    }
    bed.rest = std::move(all);
    return true;
}

bool SessionBedRenderer::render(const BedRenderRequest& request, MonoBuffer& vocal, MonoBuffer& bed,
                                std::string& error) {
    if (!snapshot_.edit && !load(request.session_path, error)) return false;
    BedSet split;
    if (!render_split(request, vocal, split, error)) return false;
    bed.sample_rate = vocal.sample_rate;
    bed.samples = split.sum();
    return true;
}

std::vector<std::string> SessionBedRenderer::left_out() const {
    std::vector<std::string> notes = {"pans, VCAs, automation and crossfades are not rendered (faders, mutes and clip gain are)"};
    std::size_t inserted = 0;
    if (snapshot_.edit)
        for (const auto& t : snapshot_.edit->tracks) inserted += t->inserts.empty() ? 0 : 1;
    if (inserted > 0)
        notes.push_back(std::to_string(inserted) + " track(s) already hold inserts: the pass hears them dry");
    return notes;
}

}  // namespace sonora::analyze::vocalglue
