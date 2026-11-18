#pragma once
// ONNX model backend for stem separation (ADR-0284). Worker thread only: it
// allocates and runs for seconds, like every StemSeparator (ADR-0165).
#include <functional>
#include <memory>
#include <string>

#include "sonora/stems/stem_separator.h"

namespace sonora::stems {

// Spectral model seam. The graph sees magnitudes only; our C++ does the STFT
// (ADR-0284 §3), so a fake runner tests everything but inference itself.
// Layouts are planar: mag[(ch * frames + frame) * bins + bin], and
// est[((src * 2 + ch) * frames + frame) * bins + bin] for the four sources in
// the order Vocals, Drums, Bass, Other. Always 2 channels, 1025 bins.
class ModelRunner {
public:
    virtual ~ModelRunner() = default;
    virtual bool infer(const float* mag, int frames, float* est, std::string* err) = 0;
};

// Sidecar `<model>.json` next to the weights (ADR-0284 §2).
struct ModelManifest {
    std::string name;
    std::string licence;  // SPDX id
    std::string sha256;   // of the model file, 64 lower-case hex digits
    int sample_rate = 44100;
};

// Flat JSON object of string and integer fields; false with err on bad input.
bool parse_manifest(const std::string& json, ModelManifest& out, std::string* err);
// MIT, Apache-2.0, BSD-2-Clause, BSD-3-Clause, CC0-1.0, CC-BY-4.0.
bool licence_allowed(const std::string& spdx);
// SHA-256 of a file; empty string if it cannot be read.
std::string sha256_file(const std::string& path);

using RunnerFactory = std::function<std::unique_ptr<ModelRunner>(
    const std::string& model_path, std::string* err)>;

// The runner this build can make: ONNX Runtime when built with
// SONORA_STEMS_ONNX and the library was found, else a stub whose factory
// reports "built without ONNX Runtime".
RunnerFactory default_runner_factory();
// True only when default_runner_factory() can load a model.
bool onnx_runtime_built();

struct OnnxOptions {
    int chunk_frames = 44100 * 10;  // per inference call: bounds memory
    int overlap_frames = 44100;     // cross-faded between chunks
};

// Verifies manifest (licence allow-list, digest) and file, builds the runner,
// and returns the separator named `onnx:<model name>`. On any failure returns
// null and sets *reason (a held notice, never a silent fallback).
std::unique_ptr<StemSeparator> make_onnx_separator(const std::string& model_path,
                                                   const RunnerFactory& factory,
                                                   std::string* reason,
                                                   OnnxOptions opt = {});

// Path from env SONORA_STEMS_MODEL; empty if unset.
std::string onnx_model_path_from_env();

// Why the model separator is not in default_separators(); empty if it is.
std::string onnx_unavailable_reason();

}  // namespace sonora::stems
