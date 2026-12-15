// SPDX-License-Identifier: GPL-3.0-or-later
#include "gr_render_files.h"

#include <cctype>
#include <filesystem>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

#include "sonora/spectral_match/sidecar.h"
#include "sonora/wav_writer.h"

namespace sonora::analyze::guitar_rebuild {
namespace {

namespace fs = std::filesystem;
constexpr const char* kDir = "Audio Files";
constexpr const char* kTrackName = "Gtr Match";

std::string clean_stem(const std::string& name) {
    std::string s = fs::path(name).stem().string();
    for (char& c : s)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '_' || c == '-' || c == '(' || c == ')')) c = '_';
    if (s.size() > 80) s.resize(80);
    return s.empty() ? "guitar" : s;
}

bool write_text(const fs::path& p, const std::string& bytes, std::string& error) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << bytes;
    if (!f.good()) {
        error = p.string() + ": cannot write";
        return false;
    }
    return true;
}

bool write_wav(const fs::path& p, const StereoBuffer& b, std::string& error) {
    WavWriter w;
    if (!w.open(p.string(), static_cast<std::uint32_t>(b.rate), 2, WavWriter::Format::Float32, 0)) {
        error = p.string() + ": cannot create the WAV";
        return false;
    }
    std::vector<float> block(2 * 4096);
    for (std::size_t pos = 0; pos < b.frames(); pos += 4096) {
        const std::size_t n = std::min<std::size_t>(4096, b.frames() - pos);
        for (std::size_t i = 0; i < n; ++i) {
            block[2 * i] = b.l[pos + i];
            block[2 * i + 1] = b.r[pos + i];
        }
        if (!w.write(block.data(), n)) {
            error = p.string() + ": write failed";
            return false;
        }
    }
    return w.close();
}

}  // namespace

bool write_render(const std::string& session_dir, const std::string& bus_name, const std::string& reference_name,
                  PipelineResult& r, std::string& error) {
    const fs::path dir = fs::path(session_dir) / kDir;
    std::error_code ec;
    fs::create_directories(dir, ec);
    if (ec) {
        error = dir.string() + ": " + ec.message();
        return false;
    }
    const std::string base = clean_stem(bus_name) + " match";
    // The WAV name is claimed with "wbx" (create, fail if it exists), so two runs cannot
    // pick the same stem between a check and a write; the writer then fills the file.
    std::string stem = base;
    for (int n = 2;; ++n) {
        const bool others = fs::exists(dir / (stem + ".spectral.f32")) || fs::exists(dir / (stem + ".spectral.json"));
        if (!others) {
            std::FILE* claim = std::fopen((dir / (stem + ".wav")).string().c_str(), "wbx");
            if (claim) {
                std::fclose(claim);
                break;
            }
        }
        if (n > 9999) {
            error = dir.string() + ": no free name for the matched file";
            return false;
        }
        stem = base + " " + std::to_string(n);
    }

    api::RebuildRender& rr = r.proposal.render;
    rr.track_name = kTrackName;
    rr.audio_file = std::string(kDir) + "/" + stem + ".wav";
    rr.gains_file = std::string(kDir) + "/" + stem + ".spectral.f32";
    rr.sidecar = std::string(kDir) + "/" + stem + ".spectral.json";
    rr.fft_size = spectral_match::kFftSize;
    rr.phase = r.phase == spectral_match::Phase::Linear ? api::SpectralPhase::Linear : api::SpectralPhase::Minimum;
    if (!api::validate_rebuild_render(rr, error)) return false;

    spectral_match::Sidecar sc;
    sc.source_wav = bus_name;
    sc.matched_wav = stem + ".wav";
    sc.gain_file = stem + ".spectral.f32";
    sc.reference_name = reference_name;
    sc.phase = r.phase;
    sc.tolerance_db = r.proposal.tolerance_db;
    sc.passes = static_cast<int>(r.proposal.predicted.iterations);
    sc.within_tolerance = r.proposal.predicted.stop == api::RebuildStop::WithinTolerance;
    sc.clamped_bins = r.clamped_bins;
    sc.sample_rate = r.matched.rate;
    double worst = 0.0;
    for (std::size_t i = 0; i < r.proposal.target.curve.db.size(); ++i)
        worst = std::max(worst, std::fabs(r.proposal.target.curve.db[i] - r.proposal.predicted.measure.curve.db[i]));
    sc.residual_db = worst;
    if (!write_wav(dir / (stem + ".wav"), r.matched, error)) return false;
    if (!write_text(dir / (stem + ".spectral.f32"), spectral_match::encode_gain_file(r.gain), error)) return false;
    return write_text(dir / (stem + ".spectral.json"), spectral_match::encode_sidecar(sc), error);
}

}  // namespace sonora::analyze::guitar_rebuild
