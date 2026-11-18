// Model-backed separator (ADR-0284). The adapter does everything the model
// should not know about: resample to the model rate, mono to stereo, chunking
// with a cross-fade, STFT in and out (stft_util.h). The runner only maps
// magnitudes to four magnitude estimates; those become ratio masks on the
// mixture, so the four stems sum to the input (before resampling).
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "resample.h"
#include "sonora/stems/onnx_separator.h"
#include "stft_util.h"

namespace sonora::stems {
namespace {
using namespace detail;

constexpr int kSources = 4;
constexpr StemKind kOrder[kSources] = {StemKind::Vocals, StemKind::Drums, StemKind::Bass,
                                       StemKind::Other};
using Planes = std::vector<std::vector<float>>;  // [channel][frame]

// Runs one chunk of x[0..2)[s, s+len) and cross-fade-adds it into y[src][ch].
class ChunkProcessor {
public:
    explicit ChunkProcessor(ModelRunner& r) : runner_(r) {}

    bool run(const Planes& x, std::int64_t s, std::int64_t len, std::int64_t ramp_in,
             std::int64_t ramp_out, std::int64_t chunk, std::vector<Planes>& y,
             std::string* err) {
        const std::int64_t F = stft_frames(len);
        const std::size_t plane = std::size_t(F) * kBins;
        mix_.resize(2 * plane);
        mag_.resize(2 * plane);
        est_.resize(kSources * 2 * plane);
        std::vector<std::complex<double>> bins(kBins);
        for (int ch = 0; ch < 2; ++ch)
            for (std::int64_t f = 0; f < F; ++f) {
                stft_.analyze(x[ch].data() + s, len, f, bins.data());
                for (int k = 0; k < kBins; ++k) {
                    mix_[ch * plane + f * kBins + k] = bins[k];
                    mag_[ch * plane + f * kBins + k] = float(std::abs(bins[k]));
                }
            }
        if (!runner_.infer(mag_.data(), int(F), est_.data(), err)) return false;
        std::vector<double> acc(static_cast<std::size_t>(len), 0.0);
        for (int src = 0; src < kSources; ++src)
            for (int ch = 0; ch < 2; ++ch) {
                std::fill(acc.begin(), acc.end(), 0.0);
                for (std::int64_t f = 0; f < F; ++f) {
                    for (int k = 0; k < kBins; ++k) {
                        const std::size_t i = ch * plane + f * kBins + k;
                        double sum = 0;
                        for (int q = 0; q < kSources; ++q)
                            sum += est_[(std::size_t(q) * 2 * plane) + i];
                        const double e = est_[(std::size_t(src) * 2 * plane) + i];
                        const double m = sum > 1e-12 ? e / sum : 1.0 / kSources;
                        bins[k] = mix_[i] * m;
                    }
                    stft_.synthesize(bins.data(), len, f, acc.data());
                }
                auto& out = y[src][ch];
                for (std::int64_t i = 0; i < len; ++i)
                    out[std::size_t(s + i)] += float(acc[i] * fade(i, ramp_in, ramp_out, chunk));
            }
        return true;
    }

private:
    // Linear complementary ramps: the out-ramp of chunk k and the in-ramp of
    // chunk k+1 cover the same samples and sum to 1.
    static double fade(std::int64_t i, std::int64_t in, std::int64_t out, std::int64_t chunk) {
        double w = 1.0;
        if (i < in) w *= (i + 0.5) / in;
        if (out > 0 && i >= chunk - out) w *= 1.0 - (i - (chunk - out) + 0.5) / out;
        return w;
    }
    ModelRunner& runner_;
    Stft stft_;
    std::vector<std::complex<double>> mix_;
    std::vector<float> mag_, est_;
};

class OnnxSeparator final : public StemSeparator {
public:
    OnnxSeparator(std::unique_ptr<ModelRunner> r, ModelManifest m, OnnxOptions o)
        : runner_(std::move(r)), man_(std::move(m)), name_("onnx:" + man_.name), opt_(o) {
        opt_.chunk_frames = std::max(opt_.chunk_frames, 4 * kN);
        opt_.overlap_frames = std::clamp(opt_.overlap_frames, 0, opt_.chunk_frames / 4);
    }
    const char* name() const override { return name_.c_str(); }
    bool supports(StemKind k) const override {
        return k == StemKind::Vocals || k == StemKind::Drums || k == StemKind::Bass ||
               k == StemKind::Other;
    }

    bool separate(const StemRequest& r, StemResult& out, ProgressSink* p,
                  std::string* err) override {
        auto fail = [&](const std::string& m) {
            if (err) *err = m;
            out.stems.clear();
            return false;
        };
        if (!valid_request(r)) return fail("bad request");
        if (r.channels > 2) return fail("model separation needs mono or stereo input");
        Planes x(2);
        for (int ch = 0; ch < 2; ++ch)
            x[ch] = resample(r.in[std::min(ch, r.channels - 1)], r.frames, r.sample_rate,
                             man_.sample_rate);
        const std::int64_t N = std::int64_t(x[0].size());
        std::vector<Planes> y(kSources, Planes(2, std::vector<float>(std::size_t(N), 0.f)));
        if (!run_chunks(x, N, y, p, err)) {
            out.stems.clear();
            return false;
        }
        out.stems.assign(kStemKindCount, {});
        out.channels = r.channels;
        out.frames = r.frames;
        for (int src = 0; src < kSources; ++src) emit(y[src], r, out.stems[int(kOrder[src])]);
        return true;
    }

private:
    bool run_chunks(const Planes& x, std::int64_t N, std::vector<Planes>& y, ProgressSink* p,
                    std::string* err) {
        const std::int64_t C = opt_.chunk_frames, ov = opt_.overlap_frames, H = C - ov;
        ChunkProcessor proc(*runner_);
        for (std::int64_t s = 0;; s += H) {
            const bool last = s + C >= N;
            const std::int64_t len = std::min(C, N - s);
            if (len > 0 && !proc.run(x, s, len, s > 0 ? ov : 0, last ? 0 : ov, C, y, err))
                return false;
            if (p && !p->report(last ? 1.0 : double(s + C) / N)) {
                if (err) *err = "cancelled";
                return false;
            }
            if (last) return true;
        }
    }

    // Back to the request's rate and channel count, exactly r.frames long.
    void emit(const Planes& s, const StemRequest& r, std::vector<float>& dst) const {
        std::vector<float> l = resample(s[0].data(), std::int64_t(s[0].size()), man_.sample_rate,
                                        r.sample_rate);
        std::vector<float> rt = resample(s[1].data(), std::int64_t(s[1].size()), man_.sample_rate,
                                         r.sample_rate);
        l.resize(std::size_t(r.frames), 0.f);
        rt.resize(std::size_t(r.frames), 0.f);
        dst.assign(std::size_t(r.channels) * r.frames, 0.f);
        for (std::int64_t i = 0; i < r.frames; ++i) {
            if (r.channels == 1) {
                dst[i] = 0.5f * (l[i] + rt[i]);
            } else {
                dst[i] = l[i];
                dst[r.frames + i] = rt[i];
            }
        }
    }

    std::unique_ptr<ModelRunner> runner_;
    ModelManifest man_;
    std::string name_;
    OnnxOptions opt_;
};

bool read_file(const std::string& path, std::string& s) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream o;
    o << f.rdbuf();
    s = o.str();
    return true;
}

}  // namespace

std::unique_ptr<StemSeparator> make_onnx_separator(const std::string& path,
                                                   const RunnerFactory& factory,
                                                   std::string* reason, OnnxOptions opt) {
    auto no = [&](const std::string& m) -> std::unique_ptr<StemSeparator> {
        if (reason) *reason = m;
        return nullptr;
    };
    if (path.empty()) return no("stem model not installed");
    std::string text, e;
    if (!read_file(path, text)) return no("stem model not installed: " + path);
    if (!read_file(path + ".json", text)) return no("stem model manifest missing: " + path + ".json");
    ModelManifest man;
    if (!parse_manifest(text, man, &e)) return no(e);
    if (!licence_allowed(man.licence)) return no("stem model licence not allowed: " + man.licence);
    if (sha256_file(path) != man.sha256) return no("stem model digest mismatch");
    if (!factory) return no("built without ONNX Runtime (SONORA_STEMS_ONNX)");
    auto runner = factory(path, &e);
    if (!runner) return no(e.empty() ? "stem model runner failed" : e);
    return std::make_unique<OnnxSeparator>(std::move(runner), std::move(man), opt);
}

std::string onnx_model_path_from_env() {
    const char* p = std::getenv("SONORA_STEMS_MODEL");
    return p ? p : "";
}

std::string onnx_unavailable_reason() {
    if (!onnx_runtime_built()) return "built without ONNX Runtime (SONORA_STEMS_ONNX)";
    std::string why;
    return make_onnx_separator(onnx_model_path_from_env(), default_runner_factory(), &why)
               ? std::string()
               : why;
}

}  // namespace sonora::stems
