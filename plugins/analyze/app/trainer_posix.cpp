// SPDX-License-Identifier: GPL-3.0-or-later
#include "trainer_posix.h"

#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace sonora::analyze::app {
namespace {

using neural::ProgressSink;

constexpr int kPollMs = 100;
constexpr int kGraceTicks = 100;  // ten seconds of SIGTERM before SIGKILL

void relay_line(const std::string& line, ProgressSink& sink) {
    if (line.empty()) return;
    TrainerProgress p;
    const std::vector<std::string> refusals = parse_progress_line(line, p);
    if (refusals.empty()) sink.on_progress(p);
    else std::fprintf(stderr, "trainer: %s\n", line.c_str());
}

// Splits what has arrived into whole lines; the rest waits for more.
void feed(std::string& pending, const char* data, std::size_t n, ProgressSink& sink) {
    pending.append(data, n);
    std::size_t nl;
    while ((nl = pending.find('\n')) != std::string::npos) {
        relay_line(pending.substr(0, nl), sink);
        pending.erase(0, nl + 1);
    }
}

// The trainer runs in a process group of its own, led by the child, so a
// cancel reaches what the script started too: tools/train.sh runs python in
// a subshell, and a signal to the script's pid alone left python training
// for its whole budget with our pipe open. Never a group id <= 1 (kill(-1)
// is every process we may signal, kill(0) is our own group).
void signal_group(pid_t leader, int sig) {
    if (leader > 1) kill(-leader, sig);
}

}  // namespace

std::string default_trainer_script() {
    const char* env = std::getenv("SONORA_TRAIN_SH");
    return env && *env ? std::string(env) : std::string("tools/train.sh");
}

bool PosixTrainerRunner::available(std::string& why) const {
    if (access(script_.c_str(), X_OK) != 0) {
        // The trainer is not in the installed package (PyTorch, about 3 GB):
        // say where it comes from, not only that it is missing.
        why = "the trainer '" + script_ +
              "' is not installed here (set SONORA_TRAIN_SH): the neural fit needs Sonora's source tree; run "
              "'tools/train.sh setup' there, then start Sonora with SONORA_TRAIN_SH set to the full path of "
              "tools/train.sh";
        return false;
    }
    return true;
}

bool PosixTrainerRunner::run(const std::string& job_file, const std::atomic<bool>& cancel, ProgressSink& sink,
                             std::string& error) {
    int fds[2];
    if (pipe(fds) != 0) {
        error = "cannot make a pipe for the trainer";
        return false;
    }
    const pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        error = "cannot start the trainer";
        return false;
    }
    if (pid == 0) {
        setpgid(0, 0);
        dup2(fds[1], STDOUT_FILENO);
        close(fds[0]);
        close(fds[1]);
        execl(script_.c_str(), script_.c_str(), "tonematch", "--job", job_file.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    // Also from this side: whichever runs first, the group exists before
    // any signal is sent (EACCES once the child has exec'd is harmless).
    setpgid(pid, pid);
    close(fds[1]);
    std::string pending;
    bool termed = false, killed = false;
    int grace = 0;
    char buf[4096];
    for (;;) {
        if (cancel.load() && !termed) {
            signal_group(pid, SIGTERM);
            termed = true;
        }
        if (termed && !killed && ++grace > kGraceTicks) {
            signal_group(pid, SIGKILL);
            killed = true;
        }
        pollfd pfd{fds[0], POLLIN, 0};
        const int r = poll(&pfd, 1, kPollMs);
        if (r < 0 && errno == EINTR) continue;
        if (r > 0) {
            const ssize_t n = read(fds[0], buf, sizeof buf);
            if (n > 0) feed(pending, buf, static_cast<std::size_t>(n), sink);
            else if (n == 0 || errno != EINTR) break;  // EOF: the child closed its stdout
        }
    }
    relay_line(pending, sink);
    close(fds[0]);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    // After a cancel nothing of the trainer may outlive the run (a straggler
    // that closed its stdout could still write its result).
    if (termed) signal_group(pid, SIGKILL);
    if (WIFEXITED(status)) {
        const int code = WEXITSTATUS(status);
        if (code == 0 || (termed && code == 130)) return true;
        if (code == kTrainerNotSetUp)
            error = "the trainer is not installed here: its environment is not set up; run 'tools/train.sh setup' "
                    "(about 3 GB) and build neural-render in Sonora's source tree";
        else
            error = code == 127 ? "the trainer could not be run" : "the trainer exited with status " + std::to_string(code);
        return false;
    }
    if (termed && WIFSIGNALED(status)) return true;  // it died of the cancel itself
    error = "the trainer was stopped by a signal";
    return false;
}

}  // namespace sonora::analyze::app
