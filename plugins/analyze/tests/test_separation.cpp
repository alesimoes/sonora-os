// SPDX-License-Identifier: GPL-3.0-or-later
//
// Source separation (ADR-0328): the manifest extension (non_commercial,
// stems), the model adapter on a fake runner (chunk seams, rate conversion,
// mono, cancel, bad outputs), the HPSS fallback, and the choice between them:
// never a silent substitution, always named in the report.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "hpss_backend.h"
#include "model_backend.h"
#include "model_loader.h"
#include "separation_report.h"
#include "separation_select.h"
#include "sonora/analyze/separation_fakes.h"
#include "sonora/sha256.h"

namespace {

using namespace sonora::analyze;
namespace fs = std::filesystem;

int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}
bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::string entry_text(const std::string& name, const std::string& status, const std::string& sha,
                       const std::string& size, const std::string& extra = "") {
    return "{\"name\":\"" + name + "\",\"version\":\"1\",\"file\":\"" + name + ".onnx\","
           "\"url\":\"https://example.invalid/x\",\"sha256\":\"" + sha + "\",\"size_bytes\":" + size + ","
           "\"licence\":\"CC-BY-NC-4.0\",\"licence_url\":\"https://example.invalid/l\","
           "\"weights_status\":\"" + status + "\",\"training_data_note\":\"note\","
           "\"card\":\"brain/models/" + name + ".md\",\"onnx_opset\":13,"
           "\"input\":{\"sample_rate\":44100,\"channels\":2,\"layout\":\"waveform_stems_v1\"},"
           "\"outputs\":[\"stems\"],\"ort_min_api\":1,\"attribution\":\"a\"" + extra + "}";
}
const std::string kZero(64, '0');

bool parse_one(const std::string& entry, ManifestEntry& e, std::string& error) {
    Manifest m;
    if (!parse_manifest("{\"schema\":1,\"models\":[" + entry + "]}", m, error)) return false;
    e = m.models[0];
    return true;
}

void test_manifest_extension() {
    ManifestEntry e;
    std::string error;
    check(parse_one(entry_text("sep", "non_commercial", kZero, "100", ",\"stems\":[\"vocals\",\"drums\"],\"segment_samples\":4096"), e, error), "nc entry parses");
    check(e.weights_status == WeightsStatus::non_commercial && e.stems.size() == 2 && e.segment_samples == 4096, "fields read");
    check(std::string(weights_status_name(e.weights_status)) == "non_commercial", "status name");

    std::string no_note = entry_text("sep", "non_commercial", kZero, "100");
    no_note.replace(no_note.find("\"note\""), 6, "\"\"");
    check(!parse_one(no_note, e, error) && has(error, "training_data_note"), "nc needs its licence note");
    check(!parse_one(entry_text("sep", "non_commercial", kZero, "100", ",\"stems\":[\"a\",\"a\"]"), e, error) && has(error, "duplicate"), "duplicate stem");
    check(!parse_one(entry_text("sep", "non_commercial", kZero, "100", ",\"stems\":[\"A b\"]"), e, error) && has(error, "stems"), "unsafe stem name");
    check(!parse_one(entry_text("sep", "non_commercial", kZero, "100", ",\"segment_samples\":4096"), e, error) && has(error, "only with stems"), "segment without stems");
    check(!parse_one(entry_text("sep", "maybe", kZero, "100"), e, error) && has(error, "non_commercial"), "unknown status lists the new one");
    check(parse_one(entry_text("sep", "cleared", kZero, "100"), e, error) && e.stems.empty(), "old entries still parse");
}

void test_policy_and_bounds() {
    ManifestEntry e;
    std::string error;
    parse_one(entry_text("sep", "non_commercial", kZero, "100"), e, error);
    struct NoDigest : FileDigest {
        bool digest(const std::string&, std::int64_t&, std::string&, std::string& err) override {
            err = "reached";
            return false;
        }
    } nd;
    check(!verify_file(e, "/m", ModelPolicy{}, nd, error) && has(error, "allow_non_commercial_models"), "nc refused by default");
    ModelPolicy cond;
    cond.allow_conditional_models = true;
    check(!verify_file(e, "/m", cond, nd, error) && has(error, "allow_non_commercial_models"), "the conditional switch does not open nc");
    ModelPolicy nc;
    nc.allow_non_commercial_models = true;
    check(!verify_file(e, "/m", nc, nd, error) && has(error, "reached"), "the nc switch lets it reach the file check");

    Manifest big;
    parse_one(entry_text("sep", "non_commercial", kZero, "300000000"), e, error);
    big.models.push_back(e);
    check(check_model_bounds(big, error), "an nc model may be 300 MB (per machine)");
    parse_one(entry_text("keep", "cleared", kZero, "20000000"), e, error);
    big.models.push_back(e);
    check(check_model_bounds(big, error), "nc size does not count in the image total");
    parse_one(entry_text("huge", "non_commercial", kZero, "2000000000"), e, error);
    big.models.push_back(e);
    check(!check_model_bounds(big, error) && has(error, "huge"), "nc has its own per-file bound");

    Manifest a, b, out;
    parse_one(entry_text("one", "cleared", kZero, "10"), e, error);
    a.models.push_back(e);
    b.models.push_back(e);
    check(!merge_manifests(a, b, out, error) && has(error, "both"), "a local entry cannot shadow a repository one");
    b.models.clear();
    parse_one(entry_text("two", "non_commercial", kZero, "10"), e, error);
    b.models.push_back(e);
    check(merge_manifests(a, b, out, error) && out.models.size() == 2, "merge keeps both");
}

// Output k = gain[k] * input, for a fixed chunk length; records what it saw.
class GainRunner final : public ModelRunner {
public:
    std::vector<float> gains;
    std::int64_t seg = 4096;
    int calls = 0;
    bool nan_output = false, wrong_size = false, wrong_input = false, rank4 = false;
    bool run(const std::vector<Tensor>& in, std::vector<Tensor>& out, std::string& error) override {
        ++calls;
        if (in.size() != 1 || in[0].shape != std::vector<std::int64_t>{1, 2, seg}) {
            wrong_input = true;
            error = "bad input shape";
            return false;
        }
        const std::size_t S = gains.size() + (wrong_size ? 1 : 0), L = static_cast<std::size_t>(seg);
        Tensor t;
        t.name = "stems";
        t.shape = rank4 ? std::vector<std::int64_t>{1, std::int64_t(S), 2, seg} : std::vector<std::int64_t>{std::int64_t(S), 2, seg};
        t.data.assign(S * 2 * L, 0.0f);
        for (std::size_t s = 0; s < gains.size(); ++s)
            for (std::size_t i = 0; i < 2 * L; ++i) t.data[s * 2 * L + i] = in[0].data[i] * gains[s];
        if (nan_output) t.data[5] = std::nanf("");
        out = {t};
        return true;
    }
};

ManifestEntry model_entry(double rate, std::int64_t seg, const std::string& status = "cleared") {
    ManifestEntry e;
    std::string error;
    parse_one(entry_text("sep", status, kZero, "100", ",\"stems\":[\"vocals\",\"other\"],\"segment_samples\":" + std::to_string(seg)), e, error);
    e.input.sample_rate = rate;
    return e;
}

std::vector<float> signal(int channels, std::size_t frames, double rate) {
    std::vector<float> x(frames * channels);
    for (std::size_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c)
            x[i * channels + c] = 0.5f * static_cast<float>(std::sin(2.0 * M_PI * (440.0 + 220.0 * c) * i / rate));
    return x;
}

// Largest |stem - gain * input| away from the first and last `skip` frames.
double max_err(const SeparationOutput& o, const std::vector<float>& x, const std::vector<float>& gains, std::size_t skip) {
    double worst = 0;
    const std::size_t ch = static_cast<std::size_t>(o.channels);
    for (std::size_t s = 0; s < gains.size(); ++s)
        for (std::size_t i = skip; i + skip < static_cast<std::size_t>(o.frames); ++i)
            for (std::size_t c = 0; c < ch; ++c)
                worst = std::max(worst, std::fabs(double(o.stems[s].samples[i * ch + c]) - gains[s] * x[i * ch + c]));
    return worst;
}

std::unique_ptr<SeparationBackend> backend_over(GainRunner*& raw, const ManifestEntry& e, const std::vector<float>& g, std::string& error) {
    auto r = std::make_unique<GainRunner>();
    r->gains = g;
    r->seg = e.segment_samples;
    raw = r.get();
    return make_model_backend(std::move(r), e, error);
}

void test_chunk_seams() {
    const std::vector<float> gains{0.75f, 0.25f};
    const ManifestEntry e = model_entry(44100, 4096);
    GainRunner* r = nullptr;
    std::string error;
    auto b = backend_over(r, e, gains, error);
    check(b && b->path_id() == "model" && b->model_name() == "sep" && !b->non_commercial(), "backend identity");
    const std::vector<float> x = signal(2, 20000, 44100.0);
    SeparationInput in{x.data(), 2, 20000, 44100.0};
    SeparationOutput out;
    check(b->separate(in, RunOptions{}, out, error), "separate ok");
    check(out.stems.size() == 2 && out.stems[0].name == "vocals" && out.frames == 20000, "stems named by the manifest");
    check(r->calls > 4, "several overlapped chunks");
    check(max_err(out, x, gains, 0) < 1e-5, "cross-faded chunks reproduce gain * input exactly");
    float sum_err = 0;
    for (std::size_t i = 0; i < x.size(); ++i) sum_err = std::max(sum_err, std::fabs(out.stems[0].samples[i] + out.stems[1].samples[i] - x[i]));
    check(sum_err < 1e-5, "stems sum to the input (gains sum to 1)");

    r->rank4 = true;  // [1, S, 2, N] is the same data as [S, 2, N]
    check(b->separate(in, RunOptions{}, out, error) && max_err(out, x, gains, 0) < 1e-5, "a rank-4 output is accepted");
}

void test_short_mono_and_rates() {
    const std::vector<float> gains{0.6f, 0.4f};
    std::string error;
    GainRunner* r = nullptr;
    {  // shorter than one chunk, mono
        auto b = backend_over(r, model_entry(44100, 4096), gains, error);
        const std::vector<float> x = signal(1, 1000, 44100.0);
        SeparationOutput out;
        check(b->separate({x.data(), 1, 1000, 44100.0}, RunOptions{}, out, error), "short mono ok");
        check(out.channels == 1 && out.stems[0].samples.size() == 1000 && r->calls == 1, "one chunk, mono out");
        check(max_err(out, x, gains, 0) < 1e-6, "mono round trip");
    }
    for (const double rate : {48000.0, 96000.0, 22050.0}) {  // a file rate other than the model's
        auto b = backend_over(r, model_entry(44100, 8192), gains, error);
        const std::size_t n = static_cast<std::size_t>(rate * 2);
        const std::vector<float> x = signal(2, n, rate);
        SeparationOutput out;
        check(b->separate({x.data(), 2, static_cast<std::int64_t>(n), rate}, RunOptions{}, out, error), "resampled ok");
        check(out.frames == static_cast<std::int64_t>(n) && out.sample_rate == rate, "output at the file's rate and length");
        const double err = max_err(out, x, gains, static_cast<std::size_t>(rate * 0.1));
        std::fprintf(stderr, "  rate %.0f: max error vs gain*input %.2e\n", rate, err);
        check(err < 5e-3, "latency-compensated rate round trip within 5e-3 (-46 dB)");
    }
}

void test_refusals() {
    const std::vector<float> gains{0.5f, 0.5f};
    std::string error;
    GainRunner* r = nullptr;
    const std::vector<float> x = signal(2, 9000, 44100.0);
    const SeparationInput in{x.data(), 2, 9000, 44100.0};
    SeparationOutput out;

    auto b = backend_over(r, model_entry(44100, 4096), gains, error);
    r->nan_output = true;
    check(!b->separate(in, RunOptions{}, out, error) && has(error, "non-finite"), "non-finite model output refused");
    r->nan_output = false;
    r->wrong_size = true;
    check(!b->separate(in, RunOptions{}, out, error) && has(error, "output is not"), "wrong stem count refused");
    r->wrong_size = false;

    std::atomic<bool> cancel{true};
    RunOptions run;
    run.cancel = &cancel;
    check(!b->separate(in, run, out, error) && error == "cancelled", "cancel before the first chunk");
    check(!b->separate({x.data(), 3, 3000, 44100.0}, RunOptions{}, out, error), "three channels refused");

    ManifestEntry bad = model_entry(44100, 4096);
    bad.input.layout = "something_else";
    check(!make_model_backend(std::make_unique<GainRunner>(), bad, error) && has(error, "layout"), "unknown layout refused");
    bad = model_entry(44100, 4096);
    bad.stems.clear();
    check(!make_model_backend(std::make_unique<GainRunner>(), bad, error) && has(error, "stems"), "not a separator refused");
    bad = model_entry(44100, 4096);
    bad.input.channels = 1;
    check(!make_model_backend(std::make_unique<GainRunner>(), bad, error) && has(error, "stereo"), "mono model refused");
}

void test_hpss() {
    auto b = make_hpss_backend();
    check(b->path_id() == "hpss" && b->model_name().empty() && !b->non_commercial(), "hpss identity");
    const std::size_t n = 44100;
    std::vector<float> x = signal(2, n, 44100.0);
    for (std::size_t i = 4000; i < n; i += 11025) x[i * 2] += 0.8f, x[i * 2 + 1] += 0.8f;  // clicks
    SeparationOutput out;
    std::string error;
    check(b->separate({x.data(), 2, static_cast<std::int64_t>(n), 44100.0}, RunOptions{}, out, error), "hpss ok");
    check(out.stems.size() == 2 && out.stems[0].name == "harmonic" && out.stems[1].name == "percussive", "hpss stems");
    double worst = 0;
    for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, double(std::fabs(out.stems[0].samples[i] + out.stems[1].samples[i] - x[i])));
    check(worst < 1e-3, "harmonic + percussive reconstructs the input");
    std::atomic<bool> cancel{true};
    RunOptions run;
    run.cancel = &cancel;
    check(!b->separate({x.data(), 2, static_cast<std::int64_t>(n), 44100.0}, run, out, error) && error == "cancelled", "hpss cancel");
}

struct Dir {
    fs::path path = fs::temp_directory_path() / ("sonora_separation_" + std::to_string(std::rand()));
    Dir() { fs::create_directories(path); }
    ~Dir() { std::error_code ec; fs::remove_all(path, ec); }
    void write(const std::string& name, const std::string& text) const {
        fs::create_directories((path / name).parent_path());
        std::ofstream(path / name, std::ios::binary) << text;
    }
};

class GainFactory final : public RunnerFactory {
public:
    int opened = 0;
    std::unique_ptr<ModelRunner> open(const ManifestEntry& e, const std::string&, std::string&) override {
        ++opened;
        auto r = std::make_unique<GainRunner>();
        r->gains = {0.5f, 0.5f};
        r->seg = e.segment_samples;
        return r;
    }
};

Manifest manifest_of(const std::string& status, const std::string& bytes) {
    Manifest m;
    ManifestEntry e;
    std::string error;
    parse_one(entry_text("sep", status, sonora::sha256_hex(bytes), std::to_string(bytes.size()), ",\"stems\":[\"vocals\",\"other\"],\"segment_samples\":4096"), e, error);
    m.models.push_back(e);
    return m;
}

void test_selection() {
    Dir dir;
    const std::string bytes = "pretend weights";
    dir.write("sep.onnx", bytes);
    dir.write("cards/brain/models/sep.md", std::string("# card\nLabel: ") + kNcCardLabel + "\n");
    FsFileDigest digest;
    GainFactory factory;
    SeparationChoice c;
    std::string error;
    SeparationSelect sel;
    sel.models_dir = dir.path.string();
    sel.cards_root = (dir.path / "cards").string();
    sel.onnx_built = true;
    sel.policy.allow_non_commercial_models = true;

    // The model path: named, labelled, the factory asked once.
    Manifest nc = manifest_of("non_commercial", bytes);
    check(choose_separation(nc, sel, digest, factory, c, error), "nc model chosen");
    check(c.backend->path_id() == "model" && c.backend->non_commercial() && c.fallback_reason.empty() && factory.opened == 1, "model path, no fallback");
    const SeparationOutput blank;
    sonora::json::Value rep = make_separation_report(c, blank, {});
    check(rep.find("label")->text() == kNcModelLabel && rep.find("non_commercial_models_used")->items().size() == 1, "report carries the NC label");
    check(rep.find("path")->text() == "model" && rep.find("model")->find("sha256")->text() == nc.models[0].sha256, "report names the model and its digest");

    // auto + policy off: the classical path, said out loud.
    factory.opened = 0;
    SeparationSelect off = sel;
    off.policy.allow_non_commercial_models = false;
    check(choose_separation(nc, off, digest, factory, c, error), "auto falls back when the switch is off");
    check(c.backend->path_id() == "hpss" && has(c.fallback_reason, "allow_non_commercial_models") && factory.opened == 0, "reason names the switch, model never opened");
    rep = make_separation_report(c, blank, {});
    check(rep.find("label")->type() == sonora::json::Value::Type::Null && has(rep.find("fallback_reason")->text(), "refused"), "hpss report: no label, a reason");
    // method=model never falls back.
    off.method = SeparationMethod::model;
    check(!choose_separation(nc, off, digest, factory, c, error) && has(error, "allow_non_commercial_models"), "method=model with the switch off is an error");
    // naming the model is asking for it: no fallback either.
    off.method = SeparationMethod::automatic;
    off.model_name = "sep";
    check(!choose_separation(nc, off, digest, factory, c, error), "a named model is never replaced");

    // no model in the manifest / not installed / no ORT in the build.
    SeparationSelect s2 = sel;
    check(choose_separation(Manifest{}, s2, digest, factory, c, error) && has(c.fallback_reason, "no separation model"), "empty manifest: fallback with reason");
    s2.models_dir = (dir.path / "elsewhere").string();
    check(choose_separation(nc, s2, digest, factory, c, error) && has(c.fallback_reason, "not installed"), "not installed here: fallback with reason");
    s2 = sel;
    s2.onnx_built = false;
    check(choose_separation(nc, s2, digest, factory, c, error) && has(c.fallback_reason, "ONNX Runtime"), "built without ORT: fallback with reason");
    s2.method = SeparationMethod::model;
    check(!choose_separation(nc, s2, digest, factory, c, error) && has(error, "ONNX Runtime"), "method=model without ORT: error");
    s2 = sel;
    s2.method = SeparationMethod::hpss;
    check(choose_separation(nc, s2, digest, factory, c, error) && c.backend->path_id() == "hpss" && c.fallback_reason.empty(), "method=hpss: no reason needed, asked for");

    // Installed but wrong: an error, never a quiet hpss.
    factory.opened = 0;
    Manifest tampered = nc;
    tampered.models[0].sha256 = kZero;
    check(!choose_separation(tampered, sel, digest, factory, c, error) && has(error, "sha256 mismatch"), "bad digest is an error in auto mode");
    check(factory.opened == 0, "...and the runner was not opened");
    SeparationSelect nocard = sel;
    nocard.cards_root = (dir.path / "nowhere").string();
    check(!choose_separation(nc, nocard, digest, factory, c, error) && has(error, "without its card"), "nc without a card refused");
    dir.write("cards2/brain/models/sep.md", "# card without the label\n");
    nocard.cards_root = (dir.path / "cards2").string();
    check(!choose_separation(nc, nocard, digest, factory, c, error) && has(error, "label"), "nc card without the label refused");

    // A cleared model needs no card and carries no label.
    Manifest cleared = manifest_of("cleared", bytes);
    SeparationSelect cl = sel;
    cl.policy = ModelPolicy{};
    cl.cards_root = (dir.path / "nowhere").string();
    check(choose_separation(cleared, cl, digest, factory, c, error) && !c.backend->non_commercial(), "cleared model runs without nc switch or card");
    check(make_separation_report(c, blank, {}).find("label")->type() == sonora::json::Value::Type::Null, "no NC label for a cleared model");
}

void test_repo_manifest_has_no_nc() {
    Manifest m;
    std::string error;
    check(load_manifest_file(SONORA_MANIFEST_PATH, m, error), "repository manifest loads");
    for (const ManifestEntry& e : m.models)
        check(e.weights_status != WeightsStatus::non_commercial, "no non_commercial entry in git (per-machine only)");
}

}  // namespace

int main() {
    test_manifest_extension();
    test_policy_and_bounds();
    test_chunk_seams();
    test_short_mono_and_rates();
    test_refusals();
    test_hpss();
    test_selection();
    test_repo_manifest_has_no_nc();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("separation: ok");
    return 0;
}
