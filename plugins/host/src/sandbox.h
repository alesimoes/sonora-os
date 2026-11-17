#pragma once
// The host's own confinement (ADR-0237, sandbox section): applied first in
// main(), before any plug-in code loads, because a plug-in is third-party code
// and what it may do from its process is decided before it runs.

#include <string>

namespace sonora::plugin {

struct SandboxStatus {
    bool ok = false;
    // Empty when ok; otherwise which step failed and the OS reason.
    std::string error;
};

// Linux: PR_SET_NO_NEW_PRIVS, RLIMIT_CORE=0, then a seccomp-bpf deny-list
// (default allow; ptrace, mount, umount2 and socket(AF_INET/AF_INET6) fail
// with EPERM). Elsewhere: a no-op that reports ok. The caller aborts on !ok.
SandboxStatus apply_sandbox() noexcept;

}  // namespace sonora::plugin
