// SPDX-License-Identifier: GPL-3.0-or-later
// Slice T3f: the agent's import converts the file into "Audio Files/" under a
// free name (an existing source is never written over), leaves the original
// as it was, builds AddSource + AddTrack + PlaceRegion with fresh ids, and
// refuses while a take is in flight, before writing anything.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "sonora/agent_import.h"
#include "sonora/api/agent_control.h"
#include "sonora/model/model.h"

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

void put32(std::ofstream& o, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) o.put(static_cast<char>((v >> (8 * i)) & 0xff));
}
void put16(std::ofstream& o, std::uint16_t v) {
    o.put(static_cast<char>(v & 0xff));
    o.put(static_cast<char>(v >> 8));
}

// A 16-bit PCM WAV of `frames` frames of a ramp.
void write_wav(const fs::path& p, std::uint16_t channels, std::uint32_t rate, std::uint32_t frames) {
    fs::create_directories(p.parent_path());
    std::ofstream o(p, std::ios::binary);
    const std::uint32_t data = frames * channels * 2u;
    o.write("RIFF", 4);
    put32(o, 36 + data);
    o.write("WAVEfmt ", 8);
    put32(o, 16);
    put16(o, 1);
    put16(o, channels);
    put32(o, rate);
    put32(o, rate * channels * 2u);
    put16(o, static_cast<std::uint16_t>(channels * 2));
    put16(o, 16);
    o.write("data", 4);
    put32(o, data);
    for (std::uint32_t i = 0; i < frames * channels; ++i) put16(o, static_cast<std::uint16_t>(i * 7));
}

std::uintmax_t size_of(const fs::path& p) { return fs::file_size(p); }

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / "sonora_agent_import_test";
    fs::remove_all(root);
    const fs::path session = root / "Song";
    const fs::path src = root / "elsewhere" / "Loop.wav";
    write_wav(src, 2, 48000, 4800);
    const std::uintmax_t src_size = size_of(src);
    // A source of the same name already in the pool must survive.
    const fs::path existing = session / "Audio Files" / "Loop.wav";
    write_wav(existing, 1, 48000, 10);
    const std::uintmax_t existing_size = size_of(existing);

    sonora::model::Snapshot doc;
    doc.settings.sample_rate = 48000;
    doc.next_id = 40;

    sonora::AgentImport got;
    std::string why;

    // Recording: refused before any file is written.
    CHECK(!sonora::agent_import_audio(session.string(), src.string(), doc, true, got, why));
    CHECK(why.rfind(sonora::api::kAgentRecording, 0) == 0);
    CHECK(!fs::exists(session / "Audio Files" / "Loop (2).wav"));

    // No session folder, a relative path, a file that is not audio.
    CHECK(!sonora::agent_import_audio("", src.string(), doc, false, got, why));
    CHECK(!sonora::agent_import_audio(session.string(), "Loop.wav", doc, false, got, why));
    const fs::path text = root / "notes.wav";
    std::ofstream(text) << "not audio";
    CHECK(!sonora::agent_import_audio(session.string(), text.string(), doc, false, got, why));
    CHECK(why.rfind(sonora::api::kAgentPolicy, 0) == 0);

    CHECK(sonora::agent_import_audio(session.string(), src.string(), doc, false, got, why));
    if (failures != 0) std::fprintf(stderr, "why: %s\n", why.c_str());
    CHECK(fs::path(got.written) == session / "Audio Files" / "Loop (2).wav");
    CHECK(fs::exists(got.written));
    CHECK(size_of(existing) == existing_size);   // never written over
    CHECK(size_of(src) == src_size);              // the original is untouched
    CHECK(got.edit.ops.size() == 3);
    if (got.edit.ops.size() == 3) {
        const auto* s = sonora::model::get_if<sonora::model::AddSource>(&got.edit.ops[0]);
        const auto* t = sonora::model::get_if<sonora::model::AddTrack>(&got.edit.ops[1]);
        const auto* r = sonora::model::get_if<sonora::model::PlaceRegion>(&got.edit.ops[2]);
        CHECK(s && s->source.id == 40 && s->source.path == "Audio Files/Loop (2).wav" &&
              s->source.channels == 2 && s->source.length == 4800 &&
              s->source.kind == sonora::model::SourceKind::Imported);
        CHECK(t && t->track == 41 && t->playlist == 42 && t->channels == 2 && t->name == "Loop");
        CHECK(r && r->playlist == 42 && r->region.id == 43 && r->region.length == 4800 &&
              r->region.channels.size() == 2 && r->region.channels[1].source == 40 &&
              r->region.channels[1].channel == 1);
    }

    fs::remove_all(root);
    if (failures != 0) return 1;
    std::puts("agent_import: ok");
    return 0;
}
