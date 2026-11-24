// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0341 §6: a file the agent deletes moves to the session's Trash and
// stays on disk, under a free name; a path outside the session is refused;
// while a take is in flight nothing under "Audio Files/" is touched.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "sonora/agent_files.h"
#include "sonora/api/agent_control.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

namespace fs = std::filesystem;

namespace {

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
}

std::string read(const fs::path& p) {
    std::ifstream in(p);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

bool starts(const std::string& s, const char* head) { return s.rfind(head, 0) == 0; }

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora_agent_files_test";
    fs::remove_all(root);
    const fs::path session = root / "Song";
    const fs::path bounce = session / "Bounced Files" / "mix.wav";
    const fs::path take = session / "Audio Files" / "Kick_01.wav";
    write(bounce, "first");
    write(take, "take");
    std::string moved, why;

    // Trashed, never unlinked: the bytes are in Trash/.
    CHECK(sonora::agent_trash(session.string(), session.string(), bounce.string(), false, moved, why));
    CHECK(!fs::exists(bounce));
    CHECK(fs::path(moved).parent_path() == session / sonora::kAgentTrashDir);
    CHECK(read(moved) == "first");

    // A second file of the same name keeps the first.
    write(bounce, "second");
    std::string moved2;
    CHECK(sonora::agent_trash(session.string(), session.string(), bounce.string(), false, moved2, why));
    CHECK(moved2 != moved && read(moved) == "first" && read(moved2) == "second");

    // Nothing there: nothing to do.
    CHECK(sonora::agent_trash(session.string(), session.string(), bounce.string(), false, moved, why));
    CHECK(moved.empty());

    // Outside the session, or the trash itself: refused.
    const fs::path elsewhere = root / "other.wav";
    write(elsewhere, "x");
    CHECK(!sonora::agent_trash(session.string(), session.string(), elsewhere.string(), false, moved, why));
    CHECK(starts(why, sonora::api::kAgentPolicy) && fs::exists(elsewhere));
    CHECK(!sonora::agent_trash(session.string(), session.string(),
                               (session / sonora::kAgentTrashDir).string(), false, moved, why));

    // A take in flight: its folder is untouchable, the file stays.
    CHECK(!sonora::agent_trash(session.string(), session.string(), take.string(), true, moved, why));
    CHECK(starts(why, sonora::api::kAgentRecording) && read(take) == "take");
    CHECK(!sonora::agent_take_source_refusal(session.string(), take.string(), true).empty());
    CHECK(sonora::agent_take_source_refusal(session.string(), bounce.string(), true).empty());
    CHECK(sonora::agent_take_source_refusal(session.string(), take.string(), false).empty());
    // Once no take is in flight it moves like any other.
    CHECK(sonora::agent_trash(session.string(), session.string(), take.string(), false, moved, why));
    CHECK(read(moved) == "take");

    fs::remove_all(root);
    if (failures == 0) std::printf("agent_files: ok\n");
    return failures == 0 ? 0 : 1;
}
