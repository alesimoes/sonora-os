// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/missing_source.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>

#include "sonora/platform/file.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/wav_reader.h"

namespace sonora::missing_source {
namespace fs = std::filesystem;

namespace {

const model::Playlist* active_playlist(const model::TrackEdit& t) {
    for (const auto& p : t.playlists) {
        if (p->id == t.active_playlist) return p.get();
    }
    return nullptr;
}

bool audible(const model::Snapshot& snapshot, const model::TrackEdit& t, bool any_solo) {
    const model::TrackMix* m = snapshot.mix.find(t.id);
    if (m == nullptr) return !any_solo;
    return !m->mute && (!any_solo || m->solo);
}

bool any_soloed(const model::Snapshot& snapshot) {
    for (const auto& t : snapshot.edit->tracks) {
        const model::TrackMix* m = snapshot.mix.find(t->id);
        if (m != nullptr && m->solo) return true;
    }
    return false;
}

// The copy's name in `dir`: the file's own, or "<stem> 2<ext>", "<stem> 3<ext>"
// ... when that is taken.
fs::path free_name(const fs::path& dir, const fs::path& name) {
    std::error_code ec;
    fs::path at = dir / name;
    for (int n = 2; fs::exists(at, ec); ++n) {
        at = dir / (name.stem().string() + " " + std::to_string(n) + name.extension().string());
    }
    return at;
}

bool copy_durably(const fs::path& from, const fs::path& to, std::string& why) {
    const std::string part = to.string() + ".part";
    std::FILE* in = std::fopen(from.string().c_str(), "rb");
    if (in == nullptr) {
        why = "cannot read " + from.string() + " to copy it into the session folder";
        return false;
    }
    std::FILE* out = platform::create_exclusive(part);
    if (out == nullptr) {
        std::fclose(in);
        why = "cannot write " + part;
        return false;
    }
    std::vector<char> buffer(std::size_t{1} << 20);
    bool ok = true;
    for (;;) {
        const std::size_t got = std::fread(buffer.data(), 1, buffer.size(), in);
        if (got > 0 && std::fwrite(buffer.data(), 1, got, out) != got) ok = false;
        if (got < buffer.size() || !ok) break;
    }
    ok = ok && !std::ferror(in) && platform::sync_data(out);
    std::fclose(in);
    ok = std::fclose(out) == 0 && ok;
    std::error_code ec;
    if (ok) fs::rename(part, to, ec);
    // The name is durable only once its folder's entry is.
    if (ok && !ec) ok = platform::sync_directory(to.parent_path().string());
    if (!ok || ec) {
        std::error_code rm;
        fs::remove(part, rm);
        why = "copying " + from.string() + " into the session folder failed";
        return false;
    }
    return true;
}

}  // namespace

bool present(const std::string& path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

std::string reason(const std::string& path, const std::string& reader_error) {
    if (!present(path)) return kNotFound;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return "not readable";
    std::fclose(f);
    std::string why = reader_error;
    const std::string prefix = path + ": ";
    if (why.compare(0, prefix.size(), prefix) == 0) why.erase(0, prefix.size());
    // The wire refuses a control byte in a reason.
    std::replace_if(why.begin(), why.end(),
                    [](char c) { return static_cast<unsigned char>(c) < 0x20; }, ' ');
    if (why.empty()) why = "not a WAV file";
    if (why.size() > api::kMissingMediaMaxReason) why.resize(api::kMissingMediaMaxReason);
    return why;
}

api::MissingMedia standing_set(const std::vector<MissingRef>& missing) {
    api::MissingMedia m;
    for (const MissingRef& r : missing) {
        api::MissingSource s;
        s.source_id = r.source;
        s.path = r.path;
        s.reason = r.reason;
        s.clips = r.clips;
        m.sources.push_back(std::move(s));
    }
    m.total = m.sources.size();
    return m;
}

std::vector<MissingRef> unreadable_in_range(const model::Snapshot& snapshot,
                                            const std::string& folder, uint64_t start,
                                            uint64_t end) {
    const int64_t from = static_cast<int64_t>(std::min<uint64_t>(
        start, static_cast<uint64_t>(std::numeric_limits<int64_t>::max())));
    const int64_t to = end == 0 ? std::numeric_limits<int64_t>::max()
                                : static_cast<int64_t>(std::min<uint64_t>(
                                      end, static_cast<uint64_t>(std::numeric_limits<int64_t>::max())));
    const bool any_solo = any_soloed(snapshot);
    std::map<model::Id, bool> opens;   // asked once per source
    std::map<model::Id, MissingRef> found;
    for (const auto& tp : snapshot.edit->tracks) {
        const model::TrackEdit& t = *tp;
        if (t.kind != model::TrackKind::Audio || !audible(snapshot, t, any_solo)) continue;
        const model::Playlist* pl = active_playlist(t);
        if (pl == nullptr) continue;
        for (const model::Region& r : pl->regions) {
            if (r.mute || r.end() <= from || r.position >= to) continue;
            model::Id counted = 0;
            for (const model::SourceRef& c : r.channels) {
                const model::Source* src = snapshot.sources->find(c.source);
                if (src == nullptr || src->id == counted) continue;
                auto known = opens.find(src->id);
                std::string why;
                if (known == opens.end()) {
                    WavReader header;
                    const std::string path = folder + "/" + src->path;
                    const bool ok = header.open(path, why);
                    known = opens.emplace(src->id, ok).first;
                    if (!ok) {
                        MissingRef& m = found[src->id];
                        m.source = src->id;
                        m.path = src->path;
                        m.reason = reason(path, why);
                    }
                }
                if (known->second) continue;
                MissingRef& m = found[src->id];
                ++m.clips;
                if (m.tracks.empty() || m.tracks.back() != t.id) m.tracks.push_back(t.id);
                counted = src->id;
            }
        }
    }
    std::vector<MissingRef> out;
    for (auto& [id, m] : found) out.push_back(std::move(m));
    return out;
}

std::string render_refusal(const model::Snapshot& snapshot, const std::string& folder,
                           uint64_t start, uint64_t end, const std::string& what) {
    const std::vector<MissingRef> missing = unreadable_in_range(snapshot, folder, start, end);
    if (missing.empty()) return {};
    std::string text = "the " + what + " would have silent holes: " +
                       std::to_string(missing.size()) +
                       (missing.size() == 1 ? " audio file it reads is missing (" :
                                              " audio files it reads are missing (");
    for (std::size_t i = 0; i < missing.size(); ++i) {
        if (i > 0) text += ", ";
        text += missing[i].path + ": " + missing[i].reason;
    }
    return text + "); locate them or remove their clips first";
}

bool into_folder(const std::string& folder, std::string& path, std::string& why) {
    const fs::path chosen(path);
    if (!chosen.is_absolute()) return true;
    const fs::path base = fs::path(folder).lexically_normal();
    const fs::path normal = chosen.lexically_normal();
    const fs::path inside = normal.lexically_relative(base);
    if (!inside.empty() && *inside.begin() != ".." && inside != ".") {
        path = inside.generic_string();
        return true;
    }
    const fs::path dir = base / session_files::kAudioDir;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        why = "cannot create " + dir.string() + ": " + ec.message();
        return false;
    }
    const fs::path to = free_name(dir, normal.filename());
    if (!copy_durably(normal, to, why)) return false;
    path = to.lexically_relative(base).generic_string();
    return true;
}

}  // namespace sonora::missing_source
