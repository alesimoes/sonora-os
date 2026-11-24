// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real ONNX Runtime path of the predictor (ADR-0310 §4), built only when
// SONORA_WITH_ONNX found the library. The model is a one-layer graph encoded
// by hand in the test (tiny_onnx.h: y = x W + b), with weights the test makes
// up: no trained weight and no dataset anywhere. The expected answer is
// computed here in double, independently of ONNX Runtime, and the predictor's
// seed and step scale must agree with it within 1e-4. The query time is
// printed (one core), not gated: the limit is enforced by the predictor
// itself, with a fake clock in test_predictor_ort.cpp.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "predictor_fixture.h"
#include "tiny_onnx.h"
#include "tonematch_pipeline.h"
#include "warm_start_cli.h"

using namespace sonora::analyze;
using namespace predictor_fixture;
namespace fs = std::filesystem;

int main() {
    const InstrumentProfile profile = guitar_profile();
    const FeatureSet reference = reference_features();
    const std::vector<double> x = feature_vector(reference);
    const std::int64_t n = static_cast<std::int64_t>(x.size());
    const std::int64_t rows = static_cast<std::int64_t>(profile.params.size());
    const std::int64_t m = 2 * rows;

    // Small weights, so the answers sit inside (0, 1) and nothing is clamped:
    // parameters near 0.5, log-sigma near log(0.2).
    std::vector<float> w(static_cast<std::size_t>(n * m)), b(static_cast<std::size_t>(m));
    for (std::int64_t i = 0; i < n; ++i)
        for (std::int64_t j = 0; j < m; ++j)
            w[static_cast<std::size_t>(i * m + j)] = 0.0005f * std::sin(0.37f * float(i * m + j));
    for (std::int64_t j = 0; j < m; ++j) b[static_cast<std::size_t>(j)] = j < rows ? 0.5f : std::log(0.2f);
    std::vector<double> y(static_cast<std::size_t>(m));
    for (std::int64_t j = 0; j < m; ++j) {
        double s = b[static_cast<std::size_t>(j)];
        for (std::int64_t i = 0; i < n; ++i)
            s += double(float(x[static_cast<std::size_t>(i)])) * double(w[static_cast<std::size_t>(i * m + j)]);
        y[static_cast<std::size_t>(j)] = s;
    }

    const std::string model = tiny_onnx::linear_model(w, b, n);
    const fs::path dir = fs::temp_directory_path() / ("sonora_predictor_parity_" + std::to_string(std::rand()));
    ManifestArgs paths;
    paths.manifest = write_model(dir, "param_predictor_guitar", "g.onnx", model);
    paths.models_dir = dir.string();

    check(onnx_runtime_built(), "this test is built only with ONNX Runtime");
    const ChainProposal base = tonematch::guitar_seed_chain(profile);
    const std::unique_ptr<RunnerFactory> factory = make_runner_factory(1);
    auto predictor = make_warm_start_predictor({WarmStartMode::Auto, ""}, profile, base, paths, *factory);
    WarmStartOutcome o;
    const auto warm = resolve_warm_start(WarmStartMode::Auto, predictor.get(), profile, reference, o, &base);
    check(warm.has_value() && o.used, "the ONNX model is used: " + o.reason);
    if (warm) {
        check(warm->step_scale.size() == std::size_t(rows), "a step per parameter");
        for (std::int64_t i = 0; i < rows; ++i)
            check(std::fabs(warm->step_scale[std::size_t(i)] - std::exp(y[std::size_t(rows + i)])) < 1e-4,
                  "step scale agrees with exp(log-sigma)");
        // Every searched parameter of the seed is the denormalised answer.
        int compared = 0;
        for (const auto& step : warm->seed.steps)
            for (const auto& p : step.params)
                for (std::int64_t i = 0; i < rows; ++i) {
                    const SearchParam& row = profile.params[std::size_t(i)];
                    if (row.plugin_id != step.plugin_id || row.param_id != p.id) continue;
                    const double want = denormalise(row, y[std::size_t(i)]);
                    const double tol = 1e-4 * (row.max - row.min) + (row.log ? 1e-4 * want : 0.0);
                    check(std::fabs(p.value - want) <= std::max(tol, 1e-4), "parameter " + p.id + " agrees within 1e-4");
                    ++compared;
                }
        check(compared >= 10, "the seed's searched parameters were all compared");
    }
    const auto* timed = dynamic_cast<const QueryTimed*>(predictor.get());
    check(timed && timed->last_query_ms() >= 0.0, "the query was timed");
    std::printf("ort parity: %d features in, %d values out, one query %.3f ms on one core\n", int(n), int(m),
                timed ? timed->last_query_ms() : -1.0);

    // A graph with the wrong input width is refused at the query, not trusted.
    const std::string narrow = tiny_onnx::linear_model(std::vector<float>(std::size_t(3 * m), 0.0f), b, 3);
    paths.manifest = write_model(dir, "param_predictor_guitar", "narrow.onnx", narrow);
    auto bad = make_warm_start_predictor({WarmStartMode::Auto, ""}, profile, base, paths, *factory);
    check(bad && !resolve_warm_start(WarmStartMode::Auto, bad.get(), profile, reference, o, &base) && !o.reason.empty(),
          "a model whose input is not this schema falls back: " + o.reason);
    fs::remove_all(dir);

    if (failures()) {
        std::fprintf(stderr, "%d failure(s)\n", failures());
        return 1;
    }
    std::puts("analyze_predictor_ort_parity: ok");
    return 0;
}
