// SPDX-License-Identifier: GPL-3.0-or-later
//
// The card's training block (ADR-0321): a trained card survives format_card
// and parse_card unchanged and validates; each required field, when missing,
// is refused by name; an unlicensed third-party dataset is refused; a
// non-commercial licence needs the personal label and never ships.
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

#include "sonora/ampcab/capture_card.h"
#include "sonora/ampcab/capture_card_fake.h"

namespace {

using namespace sonora::ampcab;

int failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, \
                         #cond);                                          \
            ++failures;                                                   \
        }                                                                 \
    } while (0)

const std::string kHex64(64, 'a');

// A network trained on renders of our own tube stage (plan G1 shape).
CaptureCard trained_card() {
    CaptureCard c = valid_capture_card();
    c.id = "sonora-tube-drive";
    c.name = "Sonora Tube Drive (neural)";
    c.source = CaptureSource::trained_by_sonora;
    c.unit.type = "sonora tube processor, drive preset";
    c.unit.serial = "tube 1.0";
    c.file.name = "sonora-tube-drive.nam";
    Training& t = c.training;
    t.present = true;
    t.pipeline = "training/nam";
    t.pipeline_commit = std::string(40, 'b');
    t.config_sha256 = std::string(64, 'c');
    t.datasets = {{"tube-drive-signals-v1", kHex64, "own", DatasetSource::generated},
                  {"impulse-pack", std::string(64, 'd'), "CC-BY-4.0",
                   DatasetSource::third_party}};
    t.has_seed = true;
    t.seed = 20261120;
    t.framework = "torch==2.5.1";
    t.metric = {"esr", true, 0.0081, std::string(64, 'e')};
    t.weights_licence = "GPL-3.0-or-later";
    t.use = WeightsUse::distributable;
    return c;
}

bool mentions(const std::vector<std::string>& r, const std::string& word) {
    for (const auto& s : r)
        if (s.find(word) != std::string::npos) return true;
    return false;
}

void dump(const char* what, const std::vector<std::string>& r) {
    for (const auto& s : r) std::fprintf(stderr, "  %s: %s\n", what, s.c_str());
}

void round_trip(const CaptureCard& card) {
    CaptureCard back;
    const auto shape = parse_card(format_card(card), back);
    dump("parse", shape);
    CHECK(shape.empty());
    CHECK(back == card);
    const auto policy = validate_card(back, {});
    dump("validate", policy);
    CHECK(policy.empty());
}

void refuses(const char* label, const std::function<void(CaptureCard&)>& breaker,
             const std::string& word) {
    CaptureCard c = trained_card();
    breaker(c);
    const auto r = validate_card(c, {});
    if (r.size() != 1 || !mentions(r, word)) {
        std::fprintf(stderr, "case \"%s\" (want one refusal naming %s):\n", label,
                     word.c_str());
        dump("got", r);
        ++failures;
    }
}

// The formatted trained card with one substring replaced, then parsed.
std::vector<std::string> parse_edited(const std::string& from, const std::string& to) {
    std::string md = format_card(trained_card());
    const auto at = md.find(from);
    CHECK(at != std::string::npos);
    if (at != std::string::npos) md.replace(at, from.size(), to);
    CaptureCard c;
    return parse_card(md, c);
}

void test_round_trips() {
    round_trip(trained_card());
    // Old cards carry no block and stay valid (backward compatible).
    round_trip(valid_capture_card());
    CHECK(format_card(valid_capture_card()).find("training") == std::string::npos);
    // A hardware capture may record its training too.
    CaptureCard hw = trained_card();
    hw.source = CaptureSource::hardware;
    round_trip(hw);
}

void test_required_fields() {
    refuses("no block", [](CaptureCard& c) { c.training = Training{}; }, "training is missing");
    refuses("pipeline", [](CaptureCard& c) { c.training.pipeline = "nam"; }, "pipeline");
    refuses("commit", [](CaptureCard& c) { c.training.pipeline_commit = "abc"; },
            "pipeline_commit");
    refuses("config", [](CaptureCard& c) { c.training.config_sha256.clear(); },
            "config_sha256");
    refuses("datasets", [](CaptureCard& c) { c.training.datasets.clear(); }, "datasets");
    refuses("dataset id", [](CaptureCard& c) { c.training.datasets[0].id = " "; },
            "datasets[0].id");
    refuses("dataset hash", [](CaptureCard& c) { c.training.datasets[1].sha256 = "x"; },
            "datasets[1].sha256");
    refuses("own data licence",
            [](CaptureCard& c) { c.training.datasets[0].licence = "MIT"; },
            "datasets[0].licence");
    refuses("seed", [](CaptureCard& c) { c.training.has_seed = false; }, "seed");
    refuses("framework", [](CaptureCard& c) { c.training.framework.clear(); }, "framework");
    refuses("metric name", [](CaptureCard& c) { c.training.metric.name.clear(); },
            "metric.name");
    refuses("metric value", [](CaptureCard& c) { c.training.metric.has_value = false; },
            "metric.value");
    refuses("metric negative", [](CaptureCard& c) { c.training.metric.value = -1; },
            "metric.value");
    refuses("test set", [](CaptureCard& c) { c.training.metric.test_set_sha256 = "E"; },
            "test_set_sha256");
    refuses("weights licence", [](CaptureCard& c) { c.training.weights_licence.clear(); },
            "weights_licence");
    refuses("ir with training", [](CaptureCard& c) { c.kind = CardKind::ir;
        c.source = CaptureSource::hardware; c.ir = valid_ir_card().ir; },
            "training is not a field");
}

void test_licences() {
    refuses("unlicensed third party",
            [](CaptureCard& c) { c.training.datasets[1].licence = "unknown"; },
            "allow-list");
    refuses("third party claiming own",
            [](CaptureCard& c) { c.training.datasets[1].licence = "own"; }, "allow-list");
    refuses("NC data without the label",
            [](CaptureCard& c) { c.training.datasets[1].licence = "CC-BY-NC-4.0"; },
            "personal_non_commercial");
    refuses("NC weights without the label",
            [](CaptureCard& c) { c.training.weights_licence = "CC-BY-NC-SA-4.0"; },
            "personal_non_commercial");

    CaptureCard nc = trained_card();
    nc.training.datasets[1].licence = "CC-BY-NC-4.0";
    nc.training.weights_licence = "CC-BY-NC-4.0";
    nc.training.use = WeightsUse::personal_non_commercial;
    round_trip(nc);  // a personal card is a valid card...
    const auto ship = check_shippable(nc);
    CHECK(ship.size() == 1 && mentions(ship, "never committed"));  // ...that never ships
    CHECK(check_shippable(trained_card()).empty());
    CHECK(check_shippable(valid_capture_card()).empty());
}

void test_shape() {
    CHECK(mentions(parse_edited("\"seed\"", "\"seeed\""), "training.seed is missing"));
    CHECK(mentions(parse_edited("\"seed\"", "\"seeed\""), "seeed is not a card field"));
    CHECK(mentions(parse_edited("\"source\": \"third_party\"",
                                "\"source\": \"borrowed\""),
                   "generated|own|third_party"));
    CHECK(mentions(parse_edited("\"distributable\"", "\"public\""),
                   "distributable|personal_non_commercial"));
    CHECK(mentions(parse_edited("\"seed\": 20261120", "\"seed\": 1.5"), "integer"));
    CHECK(mentions(parse_edited("\"datasets\": [", "\"datasets\": 1, \"x\": ["),
                   "datasets must be an array"));
    CHECK(mentions(parse_edited("\"trained_by_sonora\"", "\"trained\""),
                   "trained_by_sonora"));
}

}  // namespace

int main() {
    test_round_trips();
    test_required_fields();
    test_licences();
    test_shape();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return EXIT_FAILURE;
    }
    std::puts("card training contract: ok");
    return EXIT_SUCCESS;
}
