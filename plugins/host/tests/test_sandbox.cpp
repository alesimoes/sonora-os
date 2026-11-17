// SPDX-License-Identifier: GPL-3.0-or-later
//
// The host's confinement (ADR-0237). The filter is irreversible, so it is
// applied in a forked child and the child reports through its exit code.
#include "sandbox.h"

#include <cerrno>
#include <cstdio>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

// 0 = all held; otherwise the number of the check that failed.
int child_checks() {
    if (!sonora::plugin::apply_sandbox().ok) return 1;
    errno = 0;
    if (::ptrace(PTRACE_TRACEME, 0, nullptr, nullptr) != -1 || errno != EPERM) return 2;
    errno = 0;
    if (::socket(AF_INET, SOCK_STREAM, 0) != -1 || errno != EPERM) return 3;
    errno = 0;
    if (::socket(AF_INET6, SOCK_DGRAM, 0) != -1 || errno != EPERM) return 4;
    rlimit core{1, 1};
    if (::getrlimit(RLIMIT_CORE, &core) != 0 || core.rlim_cur != 0 || core.rlim_max != 0) return 5;
    if (::prctl(PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) != 1) return 6;
    // Default allow: the local sockets plug-ins use for X11 and IPC still work.
    const int unix_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (unix_fd < 0) return 7;
    ::close(unix_fd);
    return 0;
}

}  // namespace

int main() {
    const pid_t pid = ::fork();
    if (pid < 0) {
        std::perror("fork");
        return 1;
    }
    if (pid == 0) _exit(child_checks());
    int status = 0;
    if (::waitpid(pid, &status, 0) != pid) return 1;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::fprintf(stderr, "sandbox check failed: status 0x%x (exit code = number of the check)\n", status);
        return 1;
    }
    std::puts("sandbox: ptrace and inet sockets denied, core 0, no_new_privs set");
    return 0;
}
