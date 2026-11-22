// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/update/policy.h"

#include "sonora/update/manifest_parse.h"
#include "sonora/update/semver.h"

namespace sonora::update {

Evaluation evaluate(const Manifest& m, const std::string& running_version, int64_t today_days,
                    const std::string& kind, const std::string& arch) {
    Evaluation e;
    Version running;
    if (!parse_version(running_version, running)) running = Version{};
    Version latest;
    e.newer = parse_version(m.latest.version, latest) && compare_versions(latest, running) > 0;
    for (const std::string& r : m.revoked) {
        Version v;
        if (parse_version(r, v) && compare_versions(v, running) == 0) e.revoked = true;
    }
    int64_t expires = 0;
    // A date that does not read never passed parse_manifest; fail closed anyway.
    e.expired = !parse_date(m.expires, expires) || today_days > expires;
    Version minimum;
    e.below_minimum = !m.latest.min_supported.empty() && parse_version(m.latest.min_supported, minimum) &&
                      compare_versions(running, minimum) < 0;
    if (!kind.empty()) {
        for (const Artifact& a : m.artifacts) {
            if (a.kind == kind && (a.arch.empty() || a.arch == arch)) {
                e.artifact = a;
                break;
            }
        }
    }
    return e;
}

}  // namespace sonora::update
