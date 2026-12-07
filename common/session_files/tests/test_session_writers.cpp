// SPDX-License-Identifier: GPL-3.0-or-later
//
// The marks a writer outside the engine holds over a session (ADR-0358,
// update of 2026-12-07): held, the engine's gate is refused; released, or
// left by a writer that was killed, it is not; while the engine holds the
// gate a writer is refused. Ordered by pipes, never by the clock.
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <string>

#include "sonora/session_files/session_writers.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;
namespace sf = sonora::session_files;

namespace {

fs::path fresh(const char* name) {
    const fs::path dir = fs::temp_directory_path() / name;
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "Audio Files");
    return dir;
}

void held_then_released() {
    const fs::path s = fresh("sonora_writers_held");
    sf::SessionWriterMark mark;
    std::string why;
    CHECK(mark.begin(s.string(), why) && mark.held());
    {
        sf::SessionWritersGate gate;
        CHECK(!gate.acquire(s.string()));
    }
    mark.end();
    mark.end();
    sf::SessionWritersGate gate;
    CHECK(gate.acquire(s.string()));
    CHECK(fs::is_empty(s / sf::kSessionWritersDir));
    fs::remove_all(s);
}

void stale_folder_counts_for_nothing() {
    const fs::path s = fresh("sonora_writers_stale");
    fs::create_directories(s / sf::kSessionWritersDir / "left-by-a-crash");
    sf::SessionWritersGate gate;
    CHECK(gate.acquire(s.string()));
    CHECK(!fs::exists(s / sf::kSessionWritersDir / "left-by-a-crash"));
    fs::remove_all(s);
}

void gate_refuses_a_writer() {
    const fs::path s = fresh("sonora_writers_gate");
    std::string why;
    {
        sf::SessionWritersGate gate;
        CHECK(gate.acquire(s.string()));
        sf::SessionWriterMark mark;
        CHECK(!mark.begin(s.string(), why) && !mark.held());
        CHECK(why.find("Remove Unused Audio") != std::string::npos);
    }
    sf::SessionWriterMark mark;
    CHECK(mark.begin(s.string(), why));
    fs::remove_all(s);
}

// A copier killed mid-copy never ran its cleanup; the OS dropped its lock.
void killed_writer_releases() {
    const fs::path s = fresh("sonora_writers_killed");
    int ready[2];
    int hold[2];
    CHECK(::pipe(ready) == 0 && ::pipe(hold) == 0);
    const pid_t child = ::fork();
    if (child == 0) {
        sf::SessionWriterMark mark;
        std::string why;
        const char ok = mark.begin(s.string(), why) ? 'y' : 'n';
        (void)!::write(ready[1], &ok, 1);
        char c;
        (void)!::read(hold[0], &c, 1);  // until killed
        ::_exit(0);
    }
    char ok = 0;
    CHECK(::read(ready[0], &ok, 1) == 1 && ok == 'y');
    {
        sf::SessionWritersGate gate;
        CHECK(!gate.acquire(s.string()));
    }
    ::kill(child, SIGKILL);
    int status = 0;
    ::waitpid(child, &status, 0);
    sf::SessionWritersGate gate;
    CHECK(gate.acquire(s.string()));
    for (int fd : {ready[0], ready[1], hold[0], hold[1]}) ::close(fd);
    fs::remove_all(s);
}

}  // namespace

int main() {
    held_then_released();
    stale_folder_counts_for_nothing();
    gate_refuses_a_writer();
    killed_writer_releases();
    if (failures == 0) std::printf("session_writers: ok\n");
    return failures == 0 ? 0 : 1;
}
