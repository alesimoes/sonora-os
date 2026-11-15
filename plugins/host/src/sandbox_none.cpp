// Targets without a Linux sandbox: nothing to apply (ADR-0237).
#include "sandbox.h"

namespace sonora::plugin {

SandboxStatus apply_sandbox() noexcept {
    SandboxStatus s;
    s.ok = true;
    return s;
}

}  // namespace sonora::plugin
