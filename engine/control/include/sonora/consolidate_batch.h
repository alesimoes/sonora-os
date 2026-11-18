// SPDX-License-Identifier: GPL-3.0-or-later
//
// Consolidate on several tracks (ADR-0288): one range over 2 to N tracks,
// rendered one track after another by ConsolidateJob and committed as ONE
// flat Compound, so one revision and one undo step. All or nothing: a
// refusal up front, a cancel, a track that fails to render or a commit the
// model refuses leaves the document as it was and no file of the batch on
// disk. Every refusal names the track it is about.
//
// The control thread's and the job's worker; never the audio thread.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/consolidate.h"
#include "sonora/model/model.h"
#include "sonora/model/replication.h"

namespace sonora {

// Said to a Record (or a record-ready Play) while a consolidate job runs:
// the render's writes would compete with the take's, and a lost take is the
// worst outcome there is.
inline constexpr const char* kConsolidateRecordRefusal =
    "a consolidate is running; cancel it or wait for it to finish before recording";

// One track of a batch once rendered.
struct ConsolidateBatchItem {
    ConsolidateRequest request;   // resolved: playlist set, name final
    RenderedRange rendered;
};

// Free bytes on the file system holding `path`; false when unknown.
using ConsolidateFreeBytes = std::function<bool(const std::string& path, uint64_t& out)>;

// What the batch's files take on disk: frames x channels x bytes per sample
// of the session's format, summed. Pure.
uint64_t consolidate_batch_bytes(const model::Snapshot& now,
                                 const std::vector<ConsolidateRequest>& requests);

// True when `needed` x 1.1 still leaves 64 MB of `free_bytes`; otherwise
// `error` names both figures.
bool consolidate_space_ok(uint64_t needed, uint64_t free_bytes, std::string& error);

// The up-front check of a batch, before anything is rendered: every track
// exists and is audio, the model accepts each range, the one Compound stays
// within kMaxCompoundMembers and the disk holds the files. `resolved` gets
// each request with its playlist and final name (empty: "<track>
// Consolidated"; given: "<name> <track>"). On refusal `error` is
// "<track>: <reason>. Nothing was consolidated."
bool consolidate_check_batch(const model::Snapshot& now,
                             const std::vector<ConsolidateRequest>& requests,
                             const std::string& session_dir, const ConsolidateFreeBytes& free_bytes,
                             std::vector<ConsolidateRequest>& resolved, std::string& error);

// Commits every rendered file at once, against the document as it is now:
// one Compound labelled "Consolidate", one update in `updates`. On any
// refusal every file of the batch is removed and the document is unchanged.
bool consolidate_commit_batch(model::Document& document, const std::string& session_dir,
                              const std::vector<ConsolidateBatchItem>& items,
                              std::vector<model::ReplicationUpdate>& updates, std::string& error);

// Removes every file `items` rendered (a cancel, a failure, a moved session).
void consolidate_remove_files(const std::string& session_dir,
                              const std::vector<ConsolidateBatchItem>& items);

// "<track name>: <error>", or `error` alone when the track is gone.
std::string consolidate_name_track(const model::Snapshot& now, model::Id track,
                                   const std::string& error);

}  // namespace sonora
