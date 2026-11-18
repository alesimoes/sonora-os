// OnnxSeparator with an injected fake ModelRunner (ADR-0284): chunk seams,
// resampling, mono, cancel, and the refusals (digest, licence, missing file).
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "sonora/stems/onnx_separator.h"
#include "sonora/stems/separators.h"

using namespace sonora::stems;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); return 1; } } while (0)

// Source `src` gets all the magnitude, the others none: the mask is 1 for it.
struct FakeRunner : ModelRunner {
    int calls = 0, src;
    explicit FakeRunner(int s = 0) : src(s) {}
    bool infer(const float* mag, int frames, float* est, std::string*) override {
        ++calls;
        const std::size_t plane = std::size_t(2) * frames * 1025;
        std::fill(est, est + 4 * plane, 0.f);
        std::copy(mag, mag + plane, est + std::size_t(src) * plane);
        return true;
    }
};

struct CancelAt : ProgressSink {
    int n = 0, at;
    explicit CancelAt(int a) : at(a) {}
    bool report(double) override { return ++n < at; }
};

static void write(const std::string& p, const std::string& s) {
    std::ofstream(p, std::ios::binary) << s;
}

static RunnerFactory fake(int src = 0) {
    return [src](const std::string&, std::string*) { return std::make_unique<FakeRunner>(src); };
}

static std::string manifest(const std::string& lic, const std::string& sha, int rate = 44100) {
    return "{\"name\": \"fake\", \"licence\": \"" + lic + "\", \"sha256\": \"" + sha +
           "\", \"sample_rate\": " + std::to_string(rate) + "}";
}

int main() {
    // SHA-256 known answer ("abc"), so the digest check is itself checked.
    const std::string dir = "stems_onnx_test_";
    write(dir + "abc", "abc");
    CHECK(sha256_file(dir + "abc") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256_file(dir + "nope").empty());

    const std::string model = dir + "model.onnx";
    write(model, "not really weights");
    const std::string sha = sha256_file(model);
    std::string why;

    // Missing file, missing manifest, bad digest, disallowed licence, bad json.
    CHECK(!make_onnx_separator(dir + "absent.onnx", fake(), &why) && !why.empty());
    CHECK(!make_onnx_separator("", fake(), &why) && !why.empty());
    CHECK(!make_onnx_separator(model, fake(), &why) && why.find("manifest") != std::string::npos);
    write(model + ".json", manifest("MIT", std::string(64, '0')));
    CHECK(!make_onnx_separator(model, fake(), &why) && why.find("digest") != std::string::npos);
    write(model + ".json", manifest("CC-BY-NC-4.0", sha));
    CHECK(!make_onnx_separator(model, fake(), &why) && why.find("licence") != std::string::npos);
    write(model + ".json", "{\"name\": \"x\"}");
    CHECK(!make_onnx_separator(model, fake(), &why));
    write(model + ".json", manifest("MIT", sha));
    CHECK(!make_onnx_separator(model, nullptr, &why) && !why.empty());
    CHECK(!make_onnx_separator(model, [](const std::string&, std::string* e) {
        *e = "boom";
        return std::unique_ptr<ModelRunner>();
    }, &why) && why == "boom");

    // Option-off builds register exactly the two spectral separators.
    if (!onnx_runtime_built()) CHECK(default_separators().size() == 2);

    OnnxOptions small;
    small.chunk_frames = 12000;
    small.overlap_frames = 2000;
    auto sep = make_onnx_separator(model, fake(0), &why, small);
    CHECK(sep && std::string(sep->name()) == "onnx:fake");
    CHECK(sep->supports(StemKind::Vocals) && !sep->supports(StemKind::Harmonic));

    const int sr = 44100, N = 40000;
    std::vector<float> l(N), r(N);
    for (int i = 0; i < N; ++i) {
        l[i] = 0.4f * std::sin(0.05 * i) + 0.1f * std::sin(0.9 * i);
        r[i] = 0.3f * std::sin(0.07 * i);
    }
    const float* ch[2] = {l.data(), r.data()};
    StemResult out;
    std::string err;
    CHECK(sep->separate(StemRequest{ch, 2, N, sr}, out, nullptr, &err));
    const auto& V = out.stems[int(StemKind::Vocals)];
    const auto& D = out.stems[int(StemKind::Drums)];
    CHECK(int(V.size()) == 2 * N && out.frames == N && out.channels == 2);
    double e = 0, ed = 0;
    for (int i = 0; i < N; ++i) {
        e = std::fmax(e, std::fabs(V[i] - l[i]));
        e = std::fmax(e, std::fabs(V[N + i] - r[i]));
        ed = std::fmax(ed, std::fabs(D[i]));
    }
    std::printf("seam error %g\n", e);
    CHECK(e < 2e-3);  // cross-faded chunks reproduce the input, seams included
    CHECK(ed < 1e-6);

    // 48 kHz request, mono: length preserved, content roughly preserved.
    const int sr2 = 48000;
    const float* m1[1] = {l.data()};
    CHECK(sep->separate(StemRequest{m1, 1, N, sr2}, out, nullptr, &err));
    const auto& Vm = out.stems[int(StemKind::Vocals)];
    CHECK(int(Vm.size()) == N && out.channels == 1);
    double em = 0;
    for (int i = 4000; i < N - 4000; ++i) em = std::fmax(em, std::fabs(Vm[i] - l[i]));
    std::printf("resample error %g\n", em);
    CHECK(em < 2e-2);

    // More than two channels is refused, cancel stops and says so.
    const float* c3[3] = {l.data(), l.data(), l.data()};
    CHECK(!sep->separate(StemRequest{c3, 3, N, sr}, out, nullptr, &err) && out.stems.empty());
    CancelAt c(2);
    CHECK(!sep->separate(StemRequest{ch, 2, N, sr}, out, &c, &err) && err == "cancelled");
    CHECK(out.stems.empty());

    for (const char* f : {"abc", "model.onnx", "model.onnx.json"})
        std::remove((dir + f).c_str());
    std::puts("ok");
    return 0;
}
