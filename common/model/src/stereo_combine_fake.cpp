// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/stereo_combine.h"

namespace sonora::model {
namespace {

StereoPlan not_implemented(const char* what) {
    StereoPlan p;
    p.refused = true;
    p.refusal.cause = StereoRefusalCause::NotImplemented;
    p.refusal.text = std::string(what) + " is not implemented yet.";
    return p;
}

}  // namespace

StereoPlan FakeStereoPlanner::plan_combine(const Snapshot&, Id, Id) const {
    return not_implemented("Combine to Stereo");
}

StereoPlan FakeStereoPlanner::plan_split(const Snapshot&, Id) const {
    return not_implemented("Split to Mono");
}

}  // namespace sonora::model
