// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's `training` block (ADR-0321, extending the ADR-0069 card-json):
// how a model we trained was made, so that the same data, config and seed
// can make it again and anyone can see what it learned from. Optional on a
// card (old cards stay valid); required when the capture's source is
// `trained_by_sonora`.
//
// Build-time and load-time code only: nothing here is reachable from a
// `process`.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sonora::ampcab {

struct CaptureCard;

// Where a training dataset came from. `generated` and `own` are ours (licence
// "own"); `third_party` needs a licence from the allow-list (ADR-0321 §4).
enum class DatasetSource { generated, own, third_party };

struct TrainingDataset {
    std::string id;       // stable name of the dataset, e.g. "tube-drive-signals-v1"
    std::string sha256;   // of the dataset archive or its manifest; 64 lower hex
    std::string licence;  // SPDX-like id, or "own" for generated/own data
    DatasetSource source = DatasetSource::generated;
};

struct TrainingMetric {
    std::string name;  // e.g. "esr"
    bool has_value = false;
    double value = 0.0;
    std::string test_set_sha256;  // the held-out set the value was measured on
};

// Who may use the resulting weights (owner decision 2026-11-20, plan
// ai.neural_models §1.2). `personal_non_commercial` weights are a
// per-machine asset: never committed, never in a distributed image.
enum class WeightsUse { distributable, personal_non_commercial };

struct Training {
    bool present = false;          // false: the card has no `training` block
    std::string pipeline;          // "training/<name>", the code that trained it
    std::string pipeline_commit;   // 40 lower hex: the trainer's version
    std::string config_sha256;     // 64 lower hex of the training config
    std::vector<TrainingDataset> datasets;  // at least one
    bool has_seed = false;
    std::int64_t seed = 0;
    std::string framework;         // pinned trainer stack, e.g. "torch==2.5.1"
    TrainingMetric metric;
    std::string weights_licence;   // licence of the weights themselves
    WeightsUse use = WeightsUse::distributable;
};

// Licences a third-party dataset may carry for distributable weights.
bool is_permissive_data_licence(const std::string& licence);
// Licences allowed only for personal / non-commercial weights (§1.2).
bool is_non_commercial_licence(const std::string& licence);

// The build check of a capture that ships (in the capture manifest, hence in
// git and the image): refuses personal / non-commercial weights. Refusals,
// never throws.
std::vector<std::string> check_shippable(const CaptureCard& card);

}  // namespace sonora::ampcab
