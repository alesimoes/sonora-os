// Linux confinement of the plug-in host (ADR-0237). A deny-list, not an
// allow-list: real VST3/LV2 plug-ins need an unpredictable set of syscalls,
// and an allow-list nobody has run against them would kill paid sessions.
#include "sandbox.h"

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace sonora::plugin {

namespace {

#if defined(__x86_64__)
constexpr unsigned kArch = AUDIT_ARCH_X86_64;
#elif defined(__aarch64__)
constexpr unsigned kArch = AUDIT_ARCH_AARCH64;
#else
constexpr unsigned kArch = 0;
#endif

SandboxStatus fail(const char* step) noexcept {
    SandboxStatus s;
    s.error = std::string(step) + ": " + std::strerror(errno);
    return s;
}

}  // namespace

SandboxStatus apply_sandbox() noexcept {
    if (kArch == 0) {
        SandboxStatus s;
        s.error = "seccomp: no filter for this architecture";
        return s;
    }
    const rlimit no_core{0, 0};
    if (::setrlimit(RLIMIT_CORE, &no_core) != 0) return fail("setrlimit(RLIMIT_CORE)");
    if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return fail("prctl(PR_SET_NO_NEW_PRIVS)");

    const unsigned deny = SECCOMP_RET_ERRNO | EPERM;
    const unsigned nr_off = offsetof(seccomp_data, nr);
    const unsigned arch_off = offsetof(seccomp_data, arch);
    const unsigned arg0_off = offsetof(seccomp_data, args);
    // Indices matter: the jump offsets below count to the two returns at 11, 12.
    sock_filter prog[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, arch_off),                    // 0
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kArch, 1, 0),                // 1
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL),                     // 2 foreign ABI
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, nr_off),                      // 3
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_ptrace, 7, 0),          // 4
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mount, 6, 0),           // 5
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_umount2, 5, 0),         // 6
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_socket, 0, 3),          // 7
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, arg0_off),                    // 8
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 2, 0),              // 9
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 1, 0),             // 10
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),                    // 11
        BPF_STMT(BPF_RET | BPF_K, deny),                                 // 12
    };
    sock_fprog fprog{static_cast<unsigned short>(sizeof(prog) / sizeof(prog[0])), prog};
    if (::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &fprog) != 0) return fail("seccomp filter");
    SandboxStatus ok;
    ok.ok = true;
    return ok;
}

}  // namespace sonora::plugin
