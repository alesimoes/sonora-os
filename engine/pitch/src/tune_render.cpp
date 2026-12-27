// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/tune_render.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <utility>

#include "pitch_copy.h"
#include "sonora/model/operations.h"
#include "sonora/pitch/time_map.h"
#include "sonora/pitch/time_warp.h"
#include "sonora/pitch/tune_sidecar.h"
#include "sonora/session.h"
#include "sonora/session_files/session_folder.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"
#include "tune_files.h"

namespace sonora {

namespace {

using pitch_copy::kBlock;
using pitch_copy::kFileSlackBytes;
using pitch_copy::kNothing;

// Where the region's audio really comes from: the take, or the take a tuned
// copy names. Original frame = base + the region's own source frame.
struct Original {
    std::string path;  // as the session names it
    model::Frames base = 0;
};

bool check_tune_notes(const TuneRenderRequest& rq, const model::Region& region, std::string& why) {
    if (rq.from < region.position || rq.to > region.end() || rq.to <= rq.from) {
        why = "select a stretch inside the region first";
        return false;
    }
    if (!api::validate_tune_spec(rq.spec, why) ||
        !api::tune_notes_fit(rq.spec, static_cast<std::uint64_t>(region.length), why)) {
        return false;
    }
    const auto lo = static_cast<std::uint64_t>(rq.from - region.position);
    const auto hi = static_cast<std::uint64_t>(rq.to - region.position);
    for (std::size_t i = 0; i < rq.spec.notes.size(); ++i) {
        if (rq.spec.notes[i].start < lo || rq.spec.notes[i].end > hi) {
            why = "tune: note " + std::to_string(i + 1) + " lies outside the selection";
            return false;
        }
    }
    return true;
}

// One file, its channels in order: the copy's channel c is then the
// original's channel c on every later edit, without a map in the sidecar.
bool one_file_in_order(const model::Region& region, std::string& why) {
    for (std::size_t c = 0; c < region.channels.size(); ++c) {
        if (region.channels[c].source != region.channels[0].source ||
            region.channels[c].channel != c) {
            why = "region \"" + region.name +
                  "\" plays more than one file or not its file's channels in order; "
                  "consolidate it before tuning";
            return false;
        }
    }
    return !region.channels.empty();
}

bool find_original(const std::string& session_dir, const model::Source& src, Original& out,
                   std::string& why) {
    const std::string name = pitch::tune_sidecar_name(src.path);
    std::string text;
    bool exists = false;
    if (!read_text_file(session_dir + "/" + name, text, exists, why)) return false;
    if (!exists) {
        out = Original{src.path, 0};
        return true;
    }
    pitch::TuneSidecar sc;
    if (!pitch::read_tune_sidecar(text, sc, why)) {
        why = name + " does not parse, so the take it was tuned from is unknown: " + why;
        return false;
    }
    out = Original{sc.original_path, static_cast<model::Frames>(sc.original_start)};
    return true;
}

bool open_original(const std::string& session_dir, const Original& o, const model::Snapshot& now,
                   std::size_t nch, WavReader& rd, std::string& why) {
    if (!rd.open(session_dir + "/" + o.path, why)) {
        why = "the original take " + o.path + " cannot be opened: " + why;
        return false;
    }
    if (rd.sample_rate() != now.settings.sample_rate) {
        why = o.path + " is at " + std::to_string(rd.sample_rate()) +
              " Hz, and the session runs at " + std::to_string(now.settings.sample_rate) + " Hz";
        return false;
    }
    if (rd.channels() < nch) {
        why = o.path + " has fewer channels than the region";
        return false;
    }
    return true;
}

bool read_original(WavReader& rd, std::size_t nch, model::Frames s0, model::Frames total,
                   pitch::Planar& out) {
    out.assign(nch, std::vector<float>(static_cast<std::size_t>(total)));
    std::vector<float> raw;
    for (model::Frames b0 = 0; b0 < total; b0 += kBlock) {
        const model::Frames n = std::min(kBlock, total - b0);
        raw.resize(static_cast<std::size_t>(n) * rd.channels());
        if (rd.read(s0 + b0, n, raw.data()) != n) return false;
        for (std::size_t c = 0; c < nch; ++c) {
            for (model::Frames i = 0; i < n; ++i) {
                out[c][static_cast<std::size_t>(b0 + i)] =
                    raw[static_cast<std::size_t>(i) * rd.channels() + c];
            }
        }
    }
    return true;
}

std::vector<float> mono_of(const pitch::Planar& in) {
    std::vector<float> mono(in[0].size(), 0.0f);
    const float k = 1.0f / static_cast<float>(in.size());
    for (const std::vector<float>& ch : in) {
        for (std::size_t i = 0; i < mono.size(); ++i) mono[i] += ch[i] * k;
    }
    return mono;
}

// The region inside the copy's window: its handles never move in time.
struct Held {
    std::uint64_t from = 0;
    std::uint64_t to = 0;
};

// Analyses the mono mix and renders every channel, in pitch and then in time;
// false with `why`.
bool render_window(const pitch::Planar& input, uint32_t rate, const api::TuneSpec& spec,
                   const Held& held, TuneServices& sv, pitch::Planar& output, std::string& why) {
    pitch::TimeMap times;
    if (!pitch::time_map(spec, rate, input[0].size(), held.from, held.to, times, why)) return false;
    pitch::VoiceAnalysis analysis;
    if (!sv.planner.analyse(mono_of(input), rate, analysis, why)) return false;
    pitch::RenderCurves curves;
    if (!sv.planner.curves(analysis, spec, input[0].size(), curves, why)) return false;
    if (!sv.shifter.render(input, rate, analysis.marks, curves, output, why)) return false;
    if (!times.identity()) {
        pitch::Planar timed;
        if (!pitch::warp_time(output, rate, times, timed, why)) return false;
        output = std::move(timed);
    }
    bool same = output.size() == input.size();
    for (std::size_t c = 0; same && c < output.size(); ++c) same = output[c].size() == input[0].size();
    if (!same) {
        why = "the tuned audio is not the region's length; a pitch edit never moves what follows";
        return false;
    }
    return true;
}

// The gain line, in the region's source frames, moved into the copy's.
std::vector<model::GainPoint> copy_line(const model::Region& region, model::Frames base,
                                        model::Frames s0) {
    std::vector<model::GainPoint> line = region.gain_line;
    for (model::GainPoint& p : line) p.at += base;
    return pitch_copy::shifted_line(line, s0);
}

}  // namespace

bool render_tune(model::Document& document, const Session& session, const std::string& session_dir,
                 const TuneRenderRequest& rq, TuneServices& sv,
                 std::vector<model::ReplicationUpdate>& updates, std::string& error) {
    if (session.recording_take() != 0 || session.takes_closing()) {
        error = std::string("stop recording before editing pitch") + kNothing;
        return false;
    }
    const model::Snapshot now = document.current();
    const pitch_copy::Found found = pitch_copy::find_region(now, rq.region);
    if (found.region == nullptr) {
        error = std::string("no such region") + kNothing;
        return false;
    }
    const model::Region& region = *found.region;
    if (found.track->kind != model::TrackKind::Audio) {
        error = found.track->name + " is not an audio track" + kNothing;
        return false;
    }
    std::string why;
    if (!check_tune_notes(rq, region, why) || !one_file_in_order(region, why)) {
        error = why + kNothing;
        return false;
    }
    const model::Source* src = now.sources->find(region.channels[0].source);
    if (src == nullptr) {
        error = "region \"" + region.name + "\": its source is not in the pool" + kNothing;
        return false;
    }
    Original original;
    if (!find_original(session_dir, *src, original, why)) {
        error = why + kNothing;
        return false;
    }
    const std::size_t nch = region.channels.size();
    WavReader rd;
    if (!open_original(session_dir, original, now, nch, rd, why)) {
        error = why + kNothing;
        return false;
    }
    // The region in the original's frames, and the copy's window with handles.
    const model::Frames at = original.base + region.source_offset;
    if (at + region.length > rd.frames()) {
        error = "the original take " + original.path + " is shorter than the region" + kNothing;
        return false;
    }
    const model::Frames handle =
        static_cast<model::Frames>(kPitchHandleSeconds * now.settings.sample_rate);
    const model::Frames s0 = std::max<model::Frames>(0, at - handle);
    const model::Frames total = std::min(at + region.length + handle, rd.frames()) - s0;
    if (total > kMaxPitchRenderFrames) {
        error = "the region and its handles are " + std::to_string(total) +
                " frames; a pitch edit renders at most " + std::to_string(kMaxPitchRenderFrames) +
                kNothing;
        return false;
    }

    // Asked of the model first, with the copy's size, so a refusal costs no write.
    model::AddSource add;
    add.source.id = now.next_id;
    add.source.path = std::string(session_files::kAudioDir) + "/pending.wav";
    add.source.channels = static_cast<std::uint16_t>(nch);
    add.source.length = total;
    model::SetRegionSources sources;
    sources.playlist = found.playlist->id;
    sources.region = region.id;
    for (std::size_t c = 0; c < nch; ++c) {
        sources.channels.push_back({add.source.id, static_cast<std::uint16_t>(c)});
    }
    sources.source_offset = at - s0;
    sources.gain_line = copy_line(region, original.base, s0);
    {
        model::Snapshot with, after;
        if (!model::apply(now, add, with, why) || !model::apply(with, sources, after, why)) {
            error = "the session would refuse the edit: " + why + kNothing;
            return false;
        }
    }

    const std::string dir = session_dir + "/" + session_files::kAudioDir;
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (!std::filesystem::is_directory(dir, ec)) {
        error = "cannot create " + dir + kNothing;
        return false;
    }
    const WavWriter::Format format = now.settings.audio_format == model::AudioFormat::Float32
                                         ? WavWriter::Format::Float32
                                         : WavWriter::Format::Int24;
    const std::uint64_t sample_bytes = format == WavWriter::Format::Float32 ? 4 : 3;
    const std::uint64_t need = static_cast<std::uint64_t>(total) * nch * sample_bytes +
                               rq.param.size() + 2 * kFileSlackBytes;
    const std::uint64_t available = sv.free_bytes(dir);
    if (available < need) {
        error = "not enough free space for the pitch copy: " + std::to_string(need >> 20) +
                " MB needed, " + std::to_string(available >> 20) + " MB free" + kNothing;
        return false;
    }

    const std::int64_t origin = static_cast<std::int64_t>(rd.time_reference()) + s0;
    WavWriter writer;
    writer.set_description("Pitch edit");
    std::string file;
    if (!pitch_copy::open_copy(writer, dir, found.track->name, now,
                               static_cast<std::uint16_t>(nch), format,
                               static_cast<std::uint64_t>(origin), file, why)) {
        error = why + kNothing;
        return false;
    }
    const std::string full = dir + "/" + file;
    const std::string sidecar_full = dir + "/" + pitch::tune_sidecar_name(file);
    const auto abandon = [&](const std::string& reason) {
        writer.close();
        std::remove(full.c_str());
        std::remove(sidecar_full.c_str());
        error = reason + kNothing;
        return false;
    };

    pitch::Planar input, output;
    if (!read_original(rd, nch, s0, total, input)) {
        return abandon(original.path + " cannot be read");
    }
    rd.close();
    // The planner sees the copy's frames: the notes move by the lead handle.
    api::TuneSpec spec = rq.spec;
    const auto lead = static_cast<std::uint64_t>(at - s0);
    for (api::TuneNote& n : spec.notes) {
        n.start += lead;
        n.end += lead;
    }
    const Held held{lead, lead + static_cast<std::uint64_t>(region.length)};
    if (!render_window(input, now.settings.sample_rate, spec, held, sv, output, why)) {
        return abandon(why);
    }
    input.clear();
    if (!pitch_copy::write_window(writer, output, format == WavWriter::Format::Int24)) {
        return abandon("cannot write " + file + ": " + writer.failure());
    }
    // Synced, with its folder, before the document may name it.
    if (!writer.checkpoint() || !writer.close()) {
        return abandon("cannot write " + file + ": " +
                       (writer.failure().empty() ? "the disk refused it" : writer.failure()));
    }

    // Before the Compound: once the region names the copy, the take must
    // already be findable from it.
    pitch::TuneSidecar sc;
    sc.original_path = original.path;
    sc.original_start = static_cast<std::uint64_t>(s0);
    sc.original_length = static_cast<std::uint64_t>(total);
    // In the copy's frames, not the region's: a later trim or split moves the
    // region's start, never the copy's.
    sc.notes = api::format_tune_param(spec);
    std::string text;
    if (!pitch::write_tune_sidecar(sc, text, why) || !sv.write_sidecar(sidecar_full, text, why)) {
        return abandon("cannot write the edit list beside " + file + ": " + why);
    }

    // The numbers come from the file, as for every source.
    WavReader written;
    if (!written.open(full, why)) {
        std::remove(full.c_str());
        std::remove(sidecar_full.c_str());
        error = file + ": " + why + kNothing;
        return false;
    }
    add.source.path = std::string(session_files::kAudioDir) + "/" + file;
    add.source.channels = written.channels();
    add.source.length = written.frames();
    add.source.format = written.encoding() == WavReader::Encoding::Float32
                            ? model::AudioFormat::Float32
                            : model::AudioFormat::Int24;
    add.source.time_reference = static_cast<std::int64_t>(written.time_reference());
    add.source.kind = model::SourceKind::Imported;
    written.close();

    model::Compound c;
    c.label = "Sample Edit: Tune";
    c.ops.push_back(add);
    c.ops.push_back(sources);
    model::ReplicationUpdate u;
    if (!document.apply(c, u, why)) {
        error = "the session refused the tuned copy, which stays in " +
                std::string(session_files::kAudioDir) + " but not in the session: " + why;
        return false;
    }
    updates.push_back(std::move(u));
    return true;
}

}  // namespace sonora
