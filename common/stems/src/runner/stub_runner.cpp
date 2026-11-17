// Built when SONORA_STEMS_ONNX is off or ONNX Runtime was not found: the
// separator is never registered and the reason says why.
#include "sonora/stems/onnx_separator.h"

namespace sonora::stems {

bool onnx_runtime_built() { return false; }

RunnerFactory default_runner_factory() {
    return [](const std::string&, std::string* err) -> std::unique_ptr<ModelRunner> {
        if (err) *err = "built without ONNX Runtime (SONORA_STEMS_ONNX)";
        return nullptr;
    };
}

}  // namespace sonora::stems
