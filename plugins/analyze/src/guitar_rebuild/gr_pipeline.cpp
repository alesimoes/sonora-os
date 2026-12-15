// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_pipeline.h"

#include "gr_reference.h"

namespace sonora::analyze::guitar_rebuild {

bool run_guitar_rebuild(const StereoBuffer& reference_region, const StereoBuffer& guitar_bus,
                        const PipelineOptions& opt, PipelineResult& out, bool& cancelled, std::string& error) {
    cancelled = false;
    StereoBuffer isolated;
    if (!isolate_reference(reference_region, opt.isolate, isolated, error)) return false;
    SignalMeasure ref, cur;
    FineCurve ref_fine, cur_fine;
    if (!measure_reference(isolated, ref, error) || !measure_signal(guitar_bus, cur, error) ||
        !measure_fine(isolated, true, ref_fine, error) || !measure_fine(guitar_bus, false, cur_fine, error))
        return false;

    SolveResult res;
    if (opt.isolate == IsolateMode::Hpss)
        res.proposal.notes.push_back("the reference guitars were isolated with a harmonic/percussive split: an approximation in a dense mix");
    else if (opt.isolate == IsolateMode::None)
        res.proposal.notes.push_back("the reference was measured as it is, without isolating the guitars");
    const api::RebuildMeasure target = target_from_reference(ref, cur, res.proposal.notes);
    const FineCurve target_fine = fine_target(ref_fine, cur_fine);
    if (!solve_rebuild(guitar_bus, cur, cur_fine, target, target_fine, ref_fine, opt.solve, res, cancelled, error)) return false;
    out.proposal = res.proposal;
    out.criteria = res.criteria;
    out.fine = res.fine;
    return true;
}

}  // namespace sonora::analyze::guitar_rebuild
