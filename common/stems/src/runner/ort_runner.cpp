// ONNX Runtime runner (ADR-0284), compiled only with SONORA_STEMS_ONNX and the
// library found. CPU provider, one session, first input / first output. The
// graph takes magnitudes [1,2,frames,1025] and returns [4,2,frames,1025].
#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>

#include "sonora/stems/onnx_separator.h"

namespace sonora::stems {
namespace {

constexpr int kBinsModel = 1025;

class OrtRunner final : public ModelRunner {
public:
    explicit OrtRunner(const std::string& path)
        : env_(ORT_LOGGING_LEVEL_WARNING, "sonora-stems"), session_(env_, path.c_str(), opts()) {
        Ort::AllocatorWithDefaultOptions a;
        in_name_ = session_.GetInputNameAllocated(0, a).get();
        out_name_ = session_.GetOutputNameAllocated(0, a).get();
    }

    bool infer(const float* mag, int frames, float* est, std::string* err) override {
        try {
            const std::array<std::int64_t, 4> shape{1, 2, frames, kBinsModel};
            const std::size_t n = std::size_t(2) * frames * kBinsModel;
            auto mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            Ort::Value in = Ort::Value::CreateTensor<float>(mem, const_cast<float*>(mag), n,
                                                            shape.data(), shape.size());
            const char* in_n[] = {in_name_.c_str()};
            const char* out_n[] = {out_name_.c_str()};
            auto out = session_.Run(Ort::RunOptions{nullptr}, in_n, &in, 1, out_n, 1);
            const std::size_t got = out[0].GetTensorTypeAndShapeInfo().GetElementCount();
            if (got != 4 * n) {
                if (err) *err = "model output is not 4 x 2 x frames x 1025";
                return false;
            }
            const float* p = out[0].GetTensorData<float>();
            std::copy(p, p + got, est);
            return true;
        } catch (const std::exception& e) {
            if (err) *err = e.what();
            return false;
        }
    }

private:
    static Ort::SessionOptions opts() {
        Ort::SessionOptions o;
        o.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
        return o;
    }
    Ort::Env env_;
    Ort::Session session_;
    std::string in_name_, out_name_;
};

}  // namespace

bool onnx_runtime_built() { return true; }

RunnerFactory default_runner_factory() {
    return [](const std::string& path, std::string* err) -> std::unique_ptr<ModelRunner> {
        try {
            return std::make_unique<OrtRunner>(path);
        } catch (const std::exception& e) {
            if (err) *err = std::string("cannot load model: ") + e.what();
            return nullptr;
        }
    };
}

}  // namespace sonora::stems
