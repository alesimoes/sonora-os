// SPDX-License-Identifier: GPL-3.0-or-later
//
// The `tune` verb of sample.edit (ADR-0360 sections 5 and 6): the vocal pitch
// editor's note list rendered into "Audio Files/<track>_pitch_NN.wav", always
// from the ORIGINAL take, with "<track>_pitch_NN.tune.json" beside it, then
// ONE Compound (AddSource, SetRegionSources), so one undo puts the region
// back. The take is only ever read.
//
// The original: a region whose source has a sidecar is a tuned copy, and the
// sidecar names the take it came from; the next edit reads that take, never
// the copy, so artefacts never compound. The sidecar's `start` and `length`
// are the original's frames the copy holds: copy frame f is original frame
// start + f, whatever the region was trimmed to since. Its notes are in copy
// frames for the same reason; the editor subtracts the region's
// source_offset to place them.
//
// Control thread only: whole files are read and written, memory allocated.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/api/pitch_tune.h"
#include "sonora/model/model.h"
#include "sonora/model/replication.h"
#include "sonora/pitch/analysis.h"
#include "sonora/pitch/contour_shifter.h"
#include "sonora/pitch/tune_sidecar.h"
#include "sonora/pitch_render.h"

namespace sonora {

class Session;

struct TuneRenderRequest {
    model::Id region = 0;
    // The selection, in timeline frames, inside the region; every note lies
    // within it. Note frames are relative to the region's start.
    model::Frames from = 0;
    model::Frames to = 0;
    // The PARAM as received; only its size is used (the disk-room check).
    // The sidecar keeps the spec printed in the copy's frames.
    std::string param;
    api::TuneSpec spec;
};

// Analysis and the edit's curves (common/pitch's analyse_voice and
// target_contour); a seam so a test drives the verb with a fake.
class TunePlanner {
public:
    virtual ~TunePlanner() = default;
    virtual bool analyse(const std::vector<float>& mono, uint32_t rate,
                         pitch::VoiceAnalysis& out, std::string& why) = 0;
    // `edits` in samples of the analysed input; the curves cover `length`.
    virtual bool curves(const pitch::VoiceAnalysis& analysis, const api::TuneSpec& edits,
                        std::size_t length, pitch::RenderCurves& out, std::string& why) = 0;
};

// common/pitch's analysis and target contour.
class VoiceTunePlanner final : public TunePlanner {
public:
    bool analyse(const std::vector<float>& mono, uint32_t rate, pitch::VoiceAnalysis& out,
                 std::string& why) override;
    bool curves(const pitch::VoiceAnalysis& analysis, const api::TuneSpec& edits,
                std::size_t length, pitch::RenderCurves& out, std::string& why) override;
};

// Writes `text` to `path` so it is whole after a power cut, or not there.
using DurableWriter =
    std::function<bool(const std::string& path, const std::string& text, std::string& why)>;

// Temporary name in the same folder, fsync, rename, folder sync.
bool write_text_durably(const std::string& path, const std::string& text, std::string& why);

struct TuneServices {
    TunePlanner& planner;
    pitch::ContourShifter& shifter;
    FreeBytes free_bytes;
    DurableWriter write_sidecar;
};

// Refused, saying why, while a take is recording or closing; for a region
// that is not on an audio track, plays more than one file or not its file's
// channels in order; for notes outside the region or the selection; when a
// source's sidecar does not parse (the take it names is then unknown); when
// the original is missing or shorter than the region; for a copy longer
// than kMaxPitchRenderFrames; without disk room; and when the planner or
// the shifter refuses or returns another length. On any refusal the
// document is unchanged and neither the copy nor its sidecar is left.
bool render_tune(model::Document& document, const Session& session,
                 const std::string& session_dir, const TuneRenderRequest& request,
                 TuneServices& services, std::vector<model::ReplicationUpdate>& updates,
                 std::string& error);

// sample.edit's entry: common/pitch's analysis and LP-PSOLA, the disk.
bool tune_sample_edit(model::Document& document, const Session& session,
                      const std::string& session_dir, const TuneRenderRequest& request,
                      std::vector<model::ReplicationUpdate>& updates, std::string& error);

// The original a sidecar's text names, as the session names it, for Remove
// Unused Audio (ADR-0358 section 2 as amended by ADR-0360 section 6). False
// with `why` when the text is not a sidecar this engine can read.
bool tune_sidecar_original(const std::string& text, std::string& original, std::string& why);

}  // namespace sonora
