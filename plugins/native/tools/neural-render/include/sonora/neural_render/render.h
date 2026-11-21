// SPDX-License-Identifier: GPL-3.0-or-later
//
// The two offline jobs of neural-render (ADR-0321 §2):
//  - render a job's signal sets through one of OUR processors at fixed
//    settings, latency-compensated, to (input, target) pairs for a trainer;
//  - run a `.nam` file through common/dsp/neural's kernels, so the trainer's
//    export can be compared with what the product will actually compute.
//
// Never reached from a `process`: it allocates and reads files. Neutral
// module (ADR-0008 §1).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sonora/native/processor.h"
#include "sonora/neural_render/signals.h"

namespace sonora::neural_render {

// The job file (training/signals/*.json): which processor, at which
// settings, at which rate, and the named signal sets to render.
struct Job {
    std::string processor;  // a name make_processor knows
    double rate = 48000.0;
    std::uint32_t block = 128;
    double gap_seconds = 0.25;
    // Parameter id -> plain value, applied before prepare() and again after
    // it (the reconfiguring ones, such as a quality, take effect at prepare).
    std::vector<std::pair<std::string, double>> params;
    std::vector<SetSpec> sets;
};

bool parse_job(std::string_view text, Job* out, std::string* error);

// "tube" today; null for an unknown name. One line per processor a trainer
// may capture, so adding one is adding it here.
std::unique_ptr<native::Processor> make_processor(const std::string& name);

struct Rendered {
    std::vector<float> in;
    std::vector<float> out;
    std::uint32_t latency = 0;  // the processor's reported latency, removed
};

// Mono. `out[t]` answers `in[t]`: the processor's reported latency is
// compensated (input padded by it, the first `latency` output samples
// dropped), so a trainer never has to know it. False with *error when the
// processor is unknown, a parameter id is missing or prepare() refuses.
bool render_through(const Job& job, const std::vector<float>& in, Rendered* out, std::string* error);

// Runs the `.nam` at `path` over `in` in blocks of `block`, as the product
// would (prepared at the file's rate, from the prewarmed state). `generic`
// selects the portable arithmetic table instead of the SIMD one; both give
// the same bits. The output is the kernel's raw one: no loudness
// normalisation, which belongs to the processor.
bool run_nam(const std::string& path, const std::vector<float>& in, std::uint32_t block, bool generic,
             std::vector<float>* out, double* rate, std::string* error);

}  // namespace sonora::neural_render
