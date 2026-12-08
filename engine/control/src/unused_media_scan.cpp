// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/unused_media_scan.h"

#include <algorithm>
#include <map>

namespace sonora {

namespace {

bool ends_with(const std::string& s, const char* tail) {
    const std::string t(tail);
    return s.size() >= t.size() && s.compare(s.size() - t.size(), t.size(), t) == 0;
}

bool under(const std::string& path, const char* dir) {
    const std::string d = std::string(dir) + "/";
    return path.size() > d.size() && path.compare(0, d.size(), d) == 0;
}

bool is_audio_name(const std::string& key) {
    for (const char* ext : {".wav", ".bwf", ".w64", ".rf64", ".aif", ".aiff", ".aifc", ".flac",
                            ".caf", ".mp3", ".ogg", ".opus", ".m4a"}) {
        if (ends_with(key, ext)) return true;
    }
    return false;
}

// A file the engine or a copy is still writing: never a candidate.
bool being_written(const std::string& path) {
    const std::string key = media_key(path);
    return ends_with(key, ".tmp") || ends_with(key, ".part");
}

constexpr const char* kTuneSuffix = ".tune.json";

// Adds the original of every used tuned copy to `refs`, until no copy adds
// one. False, with the refusal in `scan`, when a sidecar cannot be read.
bool keep_tune_originals(const std::vector<MediaFile>& media, ReferenceSet& refs,
                         TuneLinkReader* links, UnusedScan& scan) {
    std::vector<bool> done(media.size(), false);
    for (bool grew = true; grew;) {
        grew = false;
        for (std::size_t i = 0; i < media.size(); ++i) {
            const std::string& path = media[i].path;
            std::string audio;
            if (done[i] || !ends_with(media_key(path), kTuneSuffix) ||
                being_written(path) || !media_sidecar_of(path, audio) || !refs.uses(audio)) {
                continue;
            }
            done[i] = true;
            std::string original, why = "no reader for the tune sidecar";
            if (links == nullptr || !links->original_of(path, original, why)) {
                scan.report.refusal = api::UnusedMediaRefusal::UnparsableSession;
                scan.report.refused_file = path;
                scan.why = why;
                return false;
            }
            grew = refs.keys.insert(media_key(original)).second || grew;
        }
    }
    return true;
}

uint64_t millis(int64_t ns) { return ns <= 0 ? 0 : static_cast<uint64_t>(ns / 1000000); }

}  // namespace

bool media_sidecar_of(const std::string& path, std::string& audio) {
    const std::string tune(kTuneSuffix);
    const std::size_t slash_at = path.rfind('/');
    const std::size_t name_from = slash_at == std::string::npos ? 0 : slash_at + 1;
    if (path.size() > name_from + tune.size() && ends_with(media_key(path), kTuneSuffix)) {
        audio = path.substr(0, path.size() - tune.size()) + ".wav";
        return true;
    }
    const std::size_t slash = path.rfind('/');
    const std::size_t dot = path.rfind('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return false;
    const std::string stem = path.substr(0, dot);
    const std::size_t name_at = slash == std::string::npos ? 0 : slash + 1;
    if (stem.size() <= name_at || !is_audio_name(media_key(stem))) return false;
    audio = stem;
    return true;
}

UnusedScan scan_unused_media(const std::string& folder, const std::vector<std::string>& named,
                             FolderLister& lister, SessionFileParser& parser, TakeProbe& probe) {
    return scan_unused_media(folder, named, lister, parser, probe, nullptr);
}

UnusedScan scan_unused_media(const std::string& folder, const std::vector<std::string>& named,
                             FolderLister& lister, SessionFileParser& parser, TakeProbe& probe,
                             TuneLinkReader* links) {
    UnusedScan scan;
    ReferenceSet refs = build_reference_set(folder, named, lister, parser);
    if (refs.refused) {
        scan.report.refusal = api::UnusedMediaRefusal::UnparsableSession;
        scan.report.refused_file = refs.refused_file;
        scan.why = refs.why;
        return scan;
    }
    std::vector<MediaFile> media;
    ListFailure failed;
    if (!lister.media_files(media, failed)) {
        scan.report.refusal = api::UnusedMediaRefusal::UnparsableSession;
        scan.report.refused_file = failed.path;
        scan.why = failed.why;
        return scan;
    }
    std::sort(media.begin(), media.end(),
              [](const MediaFile& a, const MediaFile& b) { return a.path < b.path; });
    if (!keep_tune_originals(media, refs, links, scan)) return scan;
    for (const MediaFile& f : media) {
        if (!f.plain || being_written(f.path) || refs.uses(f.path)) continue;
        const bool rendered = under(f.path, kMediaRenderedDir);
        if (!rendered && !under(f.path, kMediaAudioDir)) continue;
        std::string audio;
        const bool sidecar = media_sidecar_of(f.path, audio);
        if (sidecar && refs.uses(audio)) continue;
        if (!api::is_session_relative_path(f.path)) {
            ++scan.report.unlisted;
            continue;
        }
        if (scan.report.entries.size() == api::kMaxUnusedEntries) {
            ++scan.report.more;
            continue;
        }
        api::UnusedMediaEntry e;
        if (sidecar) {
            e.kind = api::UnusedMediaKind::Sidecar;
        } else if (rendered) {
            e.kind = api::UnusedMediaKind::Render;
        } else {
            e.kind = probe.is_take(f.path) ? api::UnusedMediaKind::Take : api::UnusedMediaKind::Import;
        }
        e.path = f.path;
        e.bytes = f.bytes;
        e.last_modified_ms = millis(f.modified_ns);
        scan.report.total_bytes += e.bytes;
        scan.report.entries.push_back(std::move(e));
        scan.files.push_back(f);
    }
    return scan;
}

}  // namespace sonora
