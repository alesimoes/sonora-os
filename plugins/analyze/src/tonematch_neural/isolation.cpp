// SPDX-License-Identifier: GPL-3.0-or-later
#include <fstream>
#include <sstream>

#include "reference_prep.h"
#include "sonora/stems/onnx_separator.h"
#include "tone_isolate.h"

namespace sonora::analyze::neural {
namespace {

using tonematch::isolate_guitar;

constexpr const char* kHpssWarning =
    "fallback isolation (HPSS): the guitar stem keeps bass and keys; expect Approximate at best";

class DefaultIsolator final : public GuitarIsolator {
public:
    bool isolate(const MonoBuffer& region, Isolation& out, std::string& error) override {
        std::string reason;
        if (tonematch::ml_isolation_available(reason) && model_identity(out)) {
            if (!isolate_guitar(region, IsolateMode::Ml, out.stem, error)) return false;
            return true;
        }
        out.separator_id = "hpss";
        out.separator_licence = "own";
        out.warning = kHpssWarning;
        return isolate_guitar(region, IsolateMode::Hpss, out.stem, error);
    }

private:
    // Who made the weights, from the sidecar the separator itself verified
    // (ADR-0284): the card records it and an NC licence marks the model NC.
    static bool model_identity(Isolation& out) {
        const std::string path = sonora::stems::onnx_model_path_from_env();
        std::ifstream f(path + ".json", std::ios::binary);
        if (!f) return false;
        std::stringstream ss;
        ss << f.rdbuf();
        sonora::stems::ModelManifest m;
        std::string err;
        if (!sonora::stems::parse_manifest(ss.str(), m, &err) || m.name.empty() || m.licence.empty()) return false;
        out.separator_id = "onnx:" + m.name;
        out.separator_licence = m.licence;
        return true;
    }
};

}  // namespace

std::unique_ptr<GuitarIsolator> make_default_isolator() { return std::make_unique<DefaultIsolator>(); }

}  // namespace sonora::analyze::neural
