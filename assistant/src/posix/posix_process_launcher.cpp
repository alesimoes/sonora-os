// SPDX-License-Identifier: GPL-3.0-or-later
//
// PosixProcessLauncher (ADR-0332 §2). fork + execve rather than posix_spawn:
// the child must chdir into the fresh directory and lead its own process
// group, and between fork and exec it only makes async-signal-safe calls on
// arrays built beforehand, so a multi-threaded host (the UI) is safe.
#include "sonora/assistant/posix_process_launcher.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace sonora::assistant {

std::uint64_t SteadyClock::now_ms() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

namespace {

constexpr std::size_t kReadChunk = 16 * 1024;

struct Fd {
    int fd = -1;
    Fd() = default;
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { reset(); }
    void reset() {
        if (fd >= 0) ::close(fd);
        fd = -1;
    }
    bool open() const { return fd >= 0; }
};

bool make_pipe(Fd& read_end, Fd& write_end) {
    int p[2];
    if (::pipe2(p, O_CLOEXEC) != 0) return false;
    read_end.fd = p[0];
    write_end.fd = p[1];
    return true;
}

void set_nonblocking(int fd) {
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

bool is_executable_file(const std::string& path) {
    struct stat st {};
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) &&
           ::access(path.c_str(), X_OK) == 0;
}

// argv[0] on the child's own PATH (the spec's environment), else ours. An
// empty PATH component would mean the cwd; it is skipped, never searched.
std::string resolve(const std::string& name, const std::vector<std::string>& env) {
    if (name.empty()) return {};
    if (name.find('/') != std::string::npos) return is_executable_file(name) ? name : std::string{};
    std::string path;
    bool from_spec = false;
    for (const std::string& e : env)
        if (e.compare(0, 5, "PATH=") == 0) {
            path = e.substr(5);
            from_spec = true;
        }
    if (!from_spec) {
        const char* p = std::getenv("PATH");
        path = p ? p : "/usr/bin:/bin";
    }
    std::size_t i = 0;
    while (i <= path.size()) {
        std::size_t end = path.find(':', i);
        if (end == std::string::npos) end = path.size();
        const std::string dir = path.substr(i, end - i);
        i = end + 1;
        if (dir.empty() || dir[0] != '/') continue;
        const std::string candidate = dir + "/" + name;
        if (is_executable_file(candidate)) return candidate;
    }
    return {};
}

std::string make_temp_dir() {
    const char* base = std::getenv("TMPDIR");
    std::string tmpl = std::string(base && base[0] == '/' ? base : "/tmp") + "/sonora-claude-XXXXXX";
    std::vector<char> buf(tmpl.begin(), tmpl.end());
    buf.push_back('\0');
    if (!::mkdtemp(buf.data())) return {};
    return std::string(buf.data());
}

std::vector<char*> c_strings(std::vector<std::string>& v) {
    std::vector<char*> out;
    out.reserve(v.size() + 1);
    for (std::string& s : v) out.push_back(&s[0]);
    out.push_back(nullptr);
    return out;
}

[[noreturn]] void child_fail(int report_fd) {
    const int e = errno;
    ssize_t ignored = ::write(report_fd, &e, sizeof e);
    (void)ignored;
    ::_exit(127);
}

// close_range where the kernel has it, else a loop bounded before fork.
void close_fds_from(int first, int max_fd) {
#ifdef SYS_close_range
    if (::syscall(SYS_close_range, static_cast<unsigned>(first), ~0U, 0U) == 0) return;
#endif
    for (int fd = first; fd < max_fd; ++fd) ::close(fd);
}

// Runs in the forked child: async-signal-safe calls only.
[[noreturn]] void exec_child(const char* path, char* const* argv, char* const* envp,
                             const char* cwd, int in_fd, int out_fd, int err_fd, int report_fd,
                             int max_fd) {
    sigset_t none;
    sigemptyset(&none);
    ::sigprocmask(SIG_SETMASK, &none, nullptr);
    struct sigaction dfl {};
    dfl.sa_handler = SIG_DFL;
    for (int sig : {SIGPIPE, SIGINT, SIGTERM, SIGQUIT, SIGHUP}) ::sigaction(sig, &dfl, nullptr);
    ::setpgid(0, 0);
    if (::dup2(in_fd, STDIN_FILENO) < 0 || ::dup2(out_fd, STDOUT_FILENO) < 0 ||
        ::dup2(err_fd, STDERR_FILENO) < 0)
        child_fail(report_fd);
    // Nothing of the host's (session files, sockets, other children's pipes)
    // may leak into the CLI: keep 0-2 and the exec report, moved to 3.
    if (report_fd != 3) {
        if (::dup2(report_fd, 3) < 0) child_fail(report_fd);
        report_fd = 3;
    }
    ::fcntl(report_fd, F_SETFD, FD_CLOEXEC);
    close_fds_from(4, max_fd);
    if (cwd && ::chdir(cwd) != 0) child_fail(report_fd);
    ::execve(path, argv, envp);
    child_fail(report_fd);
}

// SIGPIPE is blocked on this thread while it writes to the child, and a
// pending one is consumed before the mask is restored: a child that closes
// stdin early must not kill the host.
class SigpipeGuard {
public:
    SigpipeGuard() {
        sigset_t pipe_set;
        sigemptyset(&pipe_set);
        sigaddset(&pipe_set, SIGPIPE);
        ::pthread_sigmask(SIG_BLOCK, &pipe_set, &old_);
    }
    ~SigpipeGuard() {
        sigset_t pending;
        sigemptyset(&pending);
        if (::sigpending(&pending) == 0 && sigismember(&pending, SIGPIPE) &&
            !sigismember(&old_, SIGPIPE)) {
            sigset_t pipe_set;
            sigemptyset(&pipe_set);
            sigaddset(&pipe_set, SIGPIPE);
            const struct timespec zero {};
            ::sigtimedwait(&pipe_set, nullptr, &zero);
        }
        ::pthread_sigmask(SIG_SETMASK, &old_, nullptr);
    }

private:
    sigset_t old_;
};

// Reads what is available; false at end of stream or on error.
bool drain(Fd& fd, std::string& into, std::size_t cap, bool& truncated) {
    char buf[kReadChunk];
    for (;;) {
        const ssize_t n = ::read(fd.fd, buf, sizeof buf);
        if (n > 0) {
            const std::size_t room = into.size() < cap ? cap - into.size() : 0;
            const std::size_t take = static_cast<std::size_t>(n) < room ? static_cast<std::size_t>(n) : room;
            into.append(buf, take);
            if (take < static_cast<std::size_t>(n)) truncated = true;
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return true;
        fd.reset();
        return false;
    }
}

void feed(Fd& fd, const std::string& body, std::size_t& written) {
    while (written < body.size()) {
        const ssize_t n = ::write(fd.fd, body.data() + written, body.size() - written);
        if (n > 0) {
            written += static_cast<std::size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return;
        break;  // EPIPE: the child stopped reading; what it got is its input
    }
    fd.reset();
}

int exit_code_of(int status) {
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
}

struct TempDir {
    std::string path;
    ~TempDir() {
        if (path.empty()) return;
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

}  // namespace

PosixProcessLauncher::PosixProcessLauncher(MonotonicClock& clock, PosixLauncherOptions options)
    : clock_(clock), options_(options) {}

ProcessOutcome PosixProcessLauncher::run(const ProcessSpec& spec, const std::atomic<bool>& cancel) {
    ProcessOutcome outcome;
    if (cancel.load()) {
        outcome.end = ProcessEnd::Cancelled;
        return outcome;
    }
    if (spec.argv.empty()) return outcome;
    const std::string path = resolve(spec.argv[0], spec.env);
    if (path.empty()) {
        outcome.end = ProcessEnd::NotFound;
        return outcome;
    }
    TempDir cwd;
    if (spec.fresh_temp_cwd) {
        cwd.path = make_temp_dir();
        if (cwd.path.empty()) return outcome;
    }

    std::vector<std::string> argv_store = spec.argv;
    std::vector<std::string> env_store = spec.env;
    const std::vector<char*> argv = c_strings(argv_store);
    const std::vector<char*> envp = c_strings(env_store);

    Fd in_r, in_w, out_r, out_w, err_r, err_w, rep_r, rep_w;
    if (!make_pipe(in_r, in_w) || !make_pipe(out_r, out_w) || !make_pipe(err_r, err_w) ||
        !make_pipe(rep_r, rep_w))
        return outcome;

    // Bounded so the fallback loop stays short under a huge RLIMIT_NOFILE.
    const long open_max = ::sysconf(_SC_OPEN_MAX);
    const int max_fd = open_max > 0 && open_max < 65536 ? static_cast<int>(open_max) : 65536;
    SigpipeGuard sigpipe;
    const pid_t pid = ::fork();
    if (pid < 0) return outcome;
    if (pid == 0)
        exec_child(path.c_str(), argv.data(), envp.data(),
                   cwd.path.empty() ? nullptr : cwd.path.c_str(), in_r.fd, out_w.fd, err_w.fd,
                   rep_w.fd, max_fd);
    ::setpgid(pid, pid);  // races the child's own call; either one suffices
    in_r.reset();
    out_w.reset();
    err_w.reset();
    rep_w.reset();

    int child_errno = 0;
    ssize_t got;
    do {
        got = ::read(rep_r.fd, &child_errno, sizeof child_errno);
    } while (got < 0 && errno == EINTR);
    if (got == static_cast<ssize_t>(sizeof child_errno)) {
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        outcome.end = child_errno == ENOENT ? ProcessEnd::NotFound : ProcessEnd::StartFailed;
        return outcome;
    }

    set_nonblocking(in_w.fd);
    set_nonblocking(out_r.fd);
    set_nonblocking(err_r.fd);
    std::size_t written = 0;
    if (spec.stdin_body.empty()) in_w.reset();

    // Zero means no cap: the engine always sets one.
    const std::size_t cap = spec.max_output_bytes ? spec.max_output_bytes : static_cast<std::size_t>(-1);
    const std::uint64_t started = clock_.now_ms();
    int stage = 0;  // 0 running, 1 SIGINT sent, 2 SIGTERM sent, 3 SIGKILL sent
    std::uint64_t stage_at = 0;
    ProcessEnd stopped_for = ProcessEnd::Exited;
    for (;;) {
        const std::uint64_t now = clock_.now_ms();
        if (stage == 0) {
            if (cancel.load()) stopped_for = ProcessEnd::Cancelled;
            else if (spec.time_limit_ms && now - started >= spec.time_limit_ms)
                stopped_for = ProcessEnd::TimedOut;
            if (stopped_for != ProcessEnd::Exited) {
                in_w.reset();
                ::kill(-pid, SIGINT);
                stage = 1;
                stage_at = now;
            }
        } else if (stage < 3 && now - stage_at >= options_.grace_ms) {
            ::kill(-pid, stage == 1 ? SIGTERM : SIGKILL);
            ++stage;
            stage_at = now;
        }

        // WNOWAIT keeps the exited child a zombie, so its pid (the group's
        // id) cannot be reused before the group's leftovers are killed.
        siginfo_t info{};
        if (::waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOHANG | WNOWAIT) == 0 &&
            info.si_pid == pid) {
            if (out_r.open()) drain(out_r, outcome.out, cap, outcome.truncated);
            if (err_r.open()) drain(err_r, outcome.err, cap, outcome.truncated);
            ::kill(-pid, SIGKILL);
            break;
        }

        pollfd fds[3];
        nfds_t n = 0;
        if (in_w.open()) fds[n++] = pollfd{in_w.fd, POLLOUT, 0};
        if (out_r.open()) fds[n++] = pollfd{out_r.fd, POLLIN, 0};
        if (err_r.open()) fds[n++] = pollfd{err_r.fd, POLLIN, 0};
        if (::poll(fds, n, static_cast<int>(options_.poll_slice_ms)) <= 0) continue;
        for (nfds_t i = 0; i < n; ++i) {
            if (!fds[i].revents) continue;
            if (fds[i].fd == in_w.fd) feed(in_w, spec.stdin_body, written);
            else if (fds[i].fd == out_r.fd)
                drain(out_r, outcome.out, cap, outcome.truncated);
            else if (fds[i].fd == err_r.fd)
                drain(err_r, outcome.err, cap, outcome.truncated);
        }
    }

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    outcome.end = stopped_for;
    outcome.exit_code = exit_code_of(status);
    return outcome;
}

}  // namespace sonora::assistant
