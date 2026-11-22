// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_isolate.h"

#include <memory>

#include "sonora/stems/onnx_separator.h"
#include "sonora/stems/separators.h"

namespace sonora::analyze::tonematch {
namespace {

bool run_separator(sonora::stems::StemSeparator& sep, sonora::stems::StemKind kind, const MonoBuffer& region,
                   MonoBuffer& out, std::string& error) {
    if (!sep.supports(kind)) {
        error = std::string("tonematch: separator '") + sep.name() + "' does not give that stem";
        return false;
    }
    const float* ch[1] = {region.samples.data()};
    sonora::stems::StemRequest req;
    req.in = ch;
    req.channels = 1;
    req.frames = static_cast<std::int64_t>(region.samples.size());
    req.sample_rate = static_cast<int>(region.sample_rate);
    sonora::stems::StemResult res;
    std::string err;
    if (!sep.separate(req, res, nullptr, &err)) {
        error = "tonematch: stem separation failed: " + err;
        return false;
    }
    const auto& stem = res.stems[static_cast<std::size_t>(kind)];
    if (stem.size() != region.samples.size()) {
        error = "tonematch: the separator returned an unexpected stem length";
        return false;
    }
    out.sample_rate = region.sample_rate;
    out.samples = stem;
    return true;
}

}  // namespace

bool ml_isolation_available(std::string& reason) {
    if (sonora::stems::onnx_model_path_from_env().empty()) {
        reason = kMlNotInstalled;
        return false;
    }
    if (!sonora::stems::onnx_runtime_built()) {
        reason = std::string(kMlNotInstalled) + ": " + sonora::stems::onnx_unavailable_reason();
        return false;
    }
    return true;
}

bool isolate_stem(const MonoBuffer& region, IsolateMode mode, sonora::stems::StemKind local_kind,
                  sonora::stems::StemKind model_kind, MonoBuffer& out, std::string& error) {
    switch (mode) {
    case IsolateMode::None:
        out = region;
        return true;
    case IsolateMode::Hpss: {
        sonora::stems::HpssSeparator hpss;
        return run_separator(hpss, local_kind, region, out, error);
    }
    case IsolateMode::Ml: {
        std::string reason;
        if (!ml_isolation_available(reason)) {
            error = "tonematch: " + reason;
            return false;
        }
        std::string why;
        auto sep = sonora::stems::make_onnx_separator(sonora::stems::onnx_model_path_from_env(),
                                                     sonora::stems::default_runner_factory(), &why);
        if (!sep) {
            error = std::string("tonematch: ") + kMlNotInstalled + ": " + why;
            return false;
        }
        return run_separator(*sep, model_kind, region, out, error);
    }
    }
    error = "tonematch: unknown isolation mode";
    return false;
}

bool isolate_drums(const MonoBuffer& region, IsolateMode mode, MonoBuffer& out, std::string& error) {
    return isolate_stem(region, mode, sonora::stems::StemKind::Percussive, sonora::stems::StemKind::Drums, out, error);
}

bool isolate_guitar(const MonoBuffer& region, IsolateMode mode, MonoBuffer& out, std::string& error) {
    return isolate_stem(region, mode, sonora::stems::StemKind::Harmonic, sonora::stems::StemKind::Other, out, error);
}

}  // namespace sonora::analyze::tonematch
