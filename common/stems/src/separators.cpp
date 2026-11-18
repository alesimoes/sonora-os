#include "sonora/stems/onnx_separator.h"
#include "sonora/stems/separators.h"

namespace sonora::stems {

std::vector<std::unique_ptr<StemSeparator>> default_separators() {
    std::vector<std::unique_ptr<StemSeparator>> v;
    v.push_back(std::make_unique<HpssSeparator>());
    v.push_back(std::make_unique<CentreSeparator>());
    // Only when a verified model is installed and the build has a runtime; the
    // stub factory never yields one, so an option-off build is unchanged.
    if (onnx_runtime_built())
        if (auto m = make_onnx_separator(onnx_model_path_from_env(), default_runner_factory(), nullptr))
            v.push_back(std::move(m));
    return v;
}

}  // namespace sonora::stems
