// SPDX-License-Identifier: GPL-3.0-or-later
// The tune verb's real services: common/pitch's analysis, target contour and
// LP-PSOLA, the disk.
#include "sonora/pitch/target_contour.h"
#include "sonora/tune_render.h"

namespace sonora {

bool VoiceTunePlanner::analyse(const std::vector<float>& mono, uint32_t rate,
                               pitch::VoiceAnalysis& out, std::string& why) {
    return pitch::analyse_voice(mono, rate, pitch::AnalysisConfig{}, out, why);
}

bool VoiceTunePlanner::curves(const pitch::VoiceAnalysis& analysis, const api::TuneSpec& edits,
                              std::size_t, pitch::RenderCurves& out, std::string& why) {
    pitch::TargetContour target;
    if (!pitch::target_contour(analysis, edits, target, why)) return false;
    out = pitch::curves_from_target(target);
    return true;
}

bool tune_sample_edit(model::Document& document, const Session& session,
                      const std::string& session_dir, const TuneRenderRequest& request,
                      std::vector<model::ReplicationUpdate>& updates, std::string& error) {
    VoiceTunePlanner planner;
    pitch::PsolaContourShifter shifter;
    TuneServices services{planner, shifter, free_bytes_on_disk, write_text_durably};
    return render_tune(document, session, session_dir, request, services, updates, error);
}

}  // namespace sonora
