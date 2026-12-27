// SPDX-License-Identifier: GPL-3.0-or-later
#include "bounce_sink.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include "sonora/bounce_lossy.h"

namespace sonora::bounce_detail {

namespace {

constexpr double kPeakCeilingDb = -1.0;    // true peak a normalised file never passes
constexpr std::size_t kCopyFrames = 4096;

std::string file_safe(std::string name) {
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':') c = '_';
    }
    return name;
}

ExportSpec export_spec_of(const api::BounceOptions& o) {
    ExportSpec s;
    switch (o.file) {
        case api::BounceFile::Wav: s.container = ExportContainer::Wav; break;
        case api::BounceFile::Aiff: s.container = ExportContainer::Aiff; break;
        case api::BounceFile::Flac: s.container = ExportContainer::Flac; break;
        default: s.container = ExportContainer::Bwf; break;
    }
    s.bits = o.format == api::BounceFormat::Float32 ? 32
             : o.format == api::BounceFormat::Int16 ? 16 : 24;
    s.sample_rate = o.sample_rate;
    // Auto dithers where the cut is audible: 16-bit.
    switch (o.dither) {
        case api::BounceDither::Tpdf: s.dither = ExportDither::Tpdf; break;
        case api::BounceDither::Shaped: s.dither = ExportDither::Shaped; break;
        case api::BounceDither::None: s.dither = ExportDither::None; break;
        default: s.dither = s.bits == 16 ? ExportDither::Tpdf : ExportDither::None; break;
    }
    return s;
}

}  // namespace

bool Sink::open(const std::string& session_dir, const std::string& stem, uint32_t rate,
          const api::BounceOptions& opts, uint64_t start, const std::string& description,
          std::string& error) {
    spec_ = export_spec_of(opts);
    error = export_spec_problem(spec_);
    if (error.empty()) error = bounce_lossy_problem(opts);
    if (!error.empty()) return false;
    dir_ = session_dir + "/" + kBouncedDir;
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
    if (!std::filesystem::is_directory(dir_, ec)) {
        error = "cannot create " + dir_ + ": " + std::strerror(errno);
        return false;
    }
    start_ = start;
    rate_ = rate;
    description_ = description;
    writer_.set_description(description);
    // The kept name is reserved exclusively, so a bounce never takes
    // another's, whatever its extension.
    for (int n = 1; n <= 9999; ++n) {
        char digits[16];
        std::snprintf(digits, sizeof digits, "%02d", n);
        const std::string name =
            file_safe(stem) + "_" + digits + bounce_file_extension(opts, spec_);
        std::FILE* f = std::fopen((dir_ + "/" + name).c_str(), "wbx");
        if (f == nullptr) {
            if (errno == EEXIST) continue;
            error = "cannot create " + name + ": " + std::strerror(errno);
            return false;
        }
        std::fclose(f);
        file_ = name;
        std::remove(render_path().c_str());   // a stale one of a crashed bounce
        if (!writer_.open(render_path(), rate, 2, WavWriter::Format::Float32, start)) {
            error = "cannot create " + file_ + ".render: " + std::strerror(errno);
            std::remove(path().c_str());
            file_.clear();
            return false;
        }
        meter_.prepare(rate, 2);
        buf_.resize(kCopyFrames * 2);
        return true;
    }
    error = "no free bounce file name for " + stem;
    return false;
}

bool Sink::add(const float* l, const float* r, std::size_t n, std::string& error) {
    for (std::size_t done = 0; done < n;) {
        const std::size_t k = std::min(kCopyFrames, n - done);
        for (std::size_t i = 0; i < k; ++i) {
            buf_[2 * i] = l[done + i];
            buf_[2 * i + 1] = r[done + i];
            // max() would pass over a NaN and keep the old peak.
            if (!std::isfinite(l[done + i]) || !std::isfinite(r[done + i])) {
                nonfinite_ = true;
                continue;
            }
            peak_ = std::max({peak_, std::fabs(l[done + i]), std::fabs(r[done + i])});
        }
        const float* planes[2] = {l + done, r + done};
        meter_.process(planes, static_cast<uint32_t>(k));
        if (!writer_.write(buf_.data(), k)) {
            error = "cannot write " + file_ + ": " + writer_.failure();
            return false;
        }
        done += k;
    }
    frames_ += n;
    return true;
}

void Sink::abandon() {
    if (writer_.is_open()) writer_.close();
    if (!file_.empty()) {
        std::remove(path().c_str());
        std::remove(render_path().c_str());
    }
}

bool Sink::finish(const api::BounceOptions& opts, BounceResult& out, std::string& error) {
    if (!writer_.checkpoint() || !writer_.close()) {
        error = "cannot write " + file_ + ": " +
                (writer_.failure().empty() ? "the disk refused it" : writer_.failure());
        abandon();
        return false;
    }
    if (opts.normalise && nonfinite_) {
        // A gain from a peak of infinity is zero: the file would be
        // silent. Better no file than that one.
        error = "the mix holds a sample that is infinite or not a number, so it cannot be "
                "normalised; nothing was kept";
        abandon();
        return false;
    }
    out.target_short_db = 0.0;
    const double lufs = meter_.integrated_lufs();
    // The interpolator reads a little under a sample it does not land on.
    const double peak_db =
        peak_ > 0.0f ? std::max(meter_.true_peak_dbtp(), 20.0 * std::log10(static_cast<double>(peak_)))
                     : -200.0;
    double gain_db = 0.0;
    if (opts.normalise && lufs > -70.0 && peak_ > 0.0f) {
        gain_db = opts.target_lufs - lufs;
        // One gain for the whole file, never into the ceiling.
        const double room = kPeakCeilingDb - peak_db;
        out.target_short_db = std::max(0.0, gain_db - room);
        gain_db = std::min(gain_db, room);
    }
    // Every file is converted from the float render, so a bounce with no
    // gain, rate or depth change takes the same road as the rest.
    ExportMeta meta;
    meta.description = description_;
    meta.time_reference = start_;
    meta.loudness_lufs = lufs > -70.0 ? lufs + gain_db : lufs;
    if (!bounce_convert(render_path(), path(), opts, spec_, meta, gain_db, error)) {
        abandon();
        return false;
    }
    std::remove(render_path().c_str());
    out.relative_path = std::string(kBouncedDir) + "/" + file_;
    const uint32_t file_rate = bounce_file_rate(opts, spec_, rate_);
    out.frames = file_rate == rate_ ? frames_
                 : static_cast<uint64_t>(std::llround(static_cast<double>(frames_) *
                                                      file_rate / rate_));
    out.integrated_lufs = lufs > -70.0 ? lufs + gain_db : lufs;
    out.peak_dbfs = peak_ > 0.0f ? 20.0 * std::log10(static_cast<double>(peak_)) + gain_db
                                 : -200.0;
    out.true_peak_dbtp = peak_ > 0.0f ? peak_db + gain_db : -200.0;
    out.gain_db = gain_db;
    return true;
}

}  // namespace sonora::bounce_detail

namespace sonora {

api::BounceMeasure bounce_measure(const BounceResult& result) {
    // A mix far out of range (a float one can be) is still one report.
    const auto centibels = [](double db) {
        return static_cast<int32_t>(std::lround(std::clamp(db, -1000.0, 1000.0) * 100.0));
    };
    api::BounceMeasure m;
    m.present = std::isfinite(result.integrated_lufs) && std::isfinite(result.true_peak_dbtp);
    if (!m.present) return m;
    m.lufs = centibels(result.integrated_lufs);
    m.true_peak = centibels(result.true_peak_dbtp);
    m.gain = centibels(result.gain_db);
    m.short_by = centibels(result.target_short_db);
    return m;
}

}  // namespace sonora
