// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/consolidate_batch.h"

#include <cstdio>
#include <utility>

#include "sonora/model/comping.h"
#include "sonora/model/operations.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/wav_reader.h"

namespace sonora {

namespace {

constexpr uint64_t kSpareBytes = uint64_t{64} << 20;
constexpr const char* kNothing = ". Nothing was consolidated.";

const model::TrackEdit* track_of(const model::Snapshot& s, model::Id id) {
    for (const auto& t : s.edit->tracks) {
        if (t->id == id) return t.get();
    }
    return nullptr;
}

std::string label_of(const model::Snapshot& s, model::Id id) {
    const model::TrackEdit* t = track_of(s, id);
    return t != nullptr ? t->name : "track " + std::to_string(id);
}

std::string megabytes(uint64_t bytes) { return std::to_string((bytes + (1u << 20) - 1) >> 20) + " MB"; }

// One track's AddSource and placement, built on `work` and folded into it,
// so the next track's ids start above this one's. Several AddSource in one
// Compound get no id from the applier: each must be fresh (at or above the
// state's next_id) when its turn in the fold comes.
bool fold_track(model::Snapshot& work, const ConsolidateRequest& rq, const model::TrackEdit& track,
                model::AddSource add, std::vector<model::Member>& ops, std::string& why) {
    add.source.id = work.next_id;
    model::Snapshot with;
    if (!model::apply(work, add, with, why)) return false;
    model::Id id = with.next_id;
    const model::ConsolidateRange cr{
        rq.track, rq.playlist, rq.start, rq.end, add.source.id,
        rq.name.empty() ? track.name + " Consolidated" : rq.name};
    model::Comp comp;
    if (!model::consolidate_range(with, cr, [&id] { return id++; }, comp, why)) return false;
    model::Compound c;
    c.label = "Consolidate";
    c.ops.push_back(add);
    for (const model::Member& m : comp.members) c.ops.push_back(m);
    model::Snapshot after;
    if (!model::apply(work, c, after, why)) return false;
    for (model::Member& m : c.ops) ops.push_back(std::move(m));
    work = std::move(after);
    return true;
}

}  // namespace

uint64_t consolidate_batch_bytes(const model::Snapshot& now,
                                 const std::vector<ConsolidateRequest>& requests) {
    const uint64_t sample = now.settings.audio_format == model::AudioFormat::Float32 ? 4 : 3;
    uint64_t total = 0;
    for (const ConsolidateRequest& rq : requests) {
        const model::TrackEdit* t = track_of(now, rq.track);
        if (t == nullptr || rq.end <= rq.start) continue;
        total += static_cast<uint64_t>(rq.end - rq.start) * t->channels * sample;
    }
    return total;
}

bool consolidate_space_ok(uint64_t needed, uint64_t free_bytes, std::string& error) {
    const uint64_t want = needed + needed / 10 + kSpareBytes;
    if (want <= free_bytes) return true;
    error = "Consolidate needs " + megabytes(want) + " on the session's disk and " +
            megabytes(free_bytes) + " are free" + kNothing;
    return false;
}

bool consolidate_check_batch(const model::Snapshot& now,
                             const std::vector<ConsolidateRequest>& requests,
                             const std::string& session_dir, const ConsolidateFreeBytes& free_bytes,
                             std::vector<ConsolidateRequest>& resolved, std::string& error) {
    resolved.clear();
    model::Snapshot work = now;
    std::vector<model::Member> ops;
    for (const ConsolidateRequest& rq : requests) {
        const model::TrackEdit* t = track_of(now, rq.track);
        if (t == nullptr) {
            error = "track " + std::to_string(rq.track) + ": no such track" + kNothing;
            return false;
        }
        if (t->kind != model::TrackKind::Audio) {
            error = t->name + ": not an audio track; there is no audio to consolidate" + kNothing;
            return false;
        }
        ConsolidateRequest r = rq;
        if (r.playlist == 0) r.playlist = t->active_playlist;
        if (!rq.name.empty()) r.name = rq.name + " " + t->name;
        // Asked of the model with the file's size, so a refusal costs no render.
        model::AddSource add;
        add.source.path = std::string(session_files::kAudioDir) + "/pending" +
                          std::to_string(resolved.size()) + ".wav";
        add.source.channels = t->channels;
        add.source.length = r.end - r.start;
        std::string why;
        if (!fold_track(work, r, *t, add, ops, why)) {
            error = t->name + ": " + why + kNothing;
            return false;
        }
        resolved.push_back(std::move(r));
    }
    if (ops.size() > model::kMaxCompoundMembers) {
        error = "Consolidate on " + std::to_string(requests.size()) + " tracks needs " +
                std::to_string(ops.size()) + " edit operations; one undo step holds at most " +
                std::to_string(model::kMaxCompoundMembers) + kNothing;
        return false;
    }
    uint64_t free = 0;
    if (!free_bytes || !free_bytes(session_dir, free)) {
        error = "Consolidate cannot tell how much space is free on the session's disk" +
                std::string(kNothing);
        return false;
    }
    return consolidate_space_ok(consolidate_batch_bytes(now, resolved), free, error);
}

bool consolidate_commit_batch(model::Document& document, const std::string& session_dir,
                              const std::vector<ConsolidateBatchItem>& items,
                              std::vector<model::ReplicationUpdate>& updates, std::string& error) {
    // The document may have moved on while the worker rendered.
    const model::Snapshot now = document.current();
    const auto refuse = [&](const std::string& because) {
        consolidate_remove_files(session_dir, items);
        error = because + kNothing;
        return false;
    };
    model::Snapshot work = now;
    std::vector<model::Member> ops;
    for (const ConsolidateBatchItem& item : items) {
        const model::TrackEdit* t = track_of(now, item.request.track);
        if (t == nullptr) {
            return refuse("track " + std::to_string(item.request.track) +
                          ": the track was removed while rendering");
        }
        // The numbers come from the file, as for every source.
        WavReader file;
        std::string why;
        if (!file.open(session_dir + "/" + item.rendered.relative_path, why)) {
            return refuse(t->name + ": " + item.rendered.relative_path + ": " + why);
        }
        model::AddSource add;
        add.source.path = item.rendered.relative_path;
        add.source.channels = file.channels();
        add.source.length = file.frames();
        add.source.format = file.encoding() == WavReader::Encoding::Float32
                                ? model::AudioFormat::Float32
                                : model::AudioFormat::Int24;
        add.source.time_reference = static_cast<int64_t>(file.time_reference());
        add.source.kind = model::SourceKind::Imported;
        file.close();
        if (!fold_track(work, item.request, *t, add, ops, why)) return refuse(t->name + ": " + why);
    }
    model::Compound c;
    c.label = "Consolidate";
    c.ops = std::move(ops);
    model::ReplicationUpdate u;
    std::string why;
    if (!document.apply(c, u, why)) return refuse("the session refused the consolidated files: " + why);
    updates.push_back(std::move(u));
    return true;
}

void consolidate_remove_files(const std::string& session_dir,
                              const std::vector<ConsolidateBatchItem>& items) {
    for (const ConsolidateBatchItem& item : items) {
        if (item.rendered.relative_path.empty()) continue;
        std::remove((session_dir + "/" + item.rendered.relative_path).c_str());
    }
}

std::string consolidate_name_track(const model::Snapshot& now, model::Id track,
                                   const std::string& error) {
    if (track_of(now, track) == nullptr) return error;
    return label_of(now, track) + ": " + error;
}

}  // namespace sonora
