// SPDX-License-Identifier: GPL-3.0-or-later
#include "fit_files.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "sonora/json/json.h"
#include "sonora/sha256.h"
#include "sonora/audio_file_reader.h"
#include "sonora/wav_writer.h"
#include "tone_audio.h"

namespace sonora::analyze::neural {

bool read_mono_region(const std::string& path, double first_s, double last_s, bool strict, MonoBuffer& out,
                      std::string& error) {
    sonora::AudioFileReader r;
    if (!r.open(path, error)) {
        error = path + ": " + error;
        return false;
    }
    const double rate = double(r.sample_rate());
    const std::int64_t first = static_cast<std::int64_t>(first_s * rate);
    std::int64_t last = last_s > 0.0 ? static_cast<std::int64_t>(last_s * rate) : r.frames();
    if (first >= r.frames() || (strict && last_s > 0.0 && last > r.frames())) {
        error = path + ": the file is shorter than the part asked for";
        return false;
    }
    last = std::min(last, r.frames());
    const std::int64_t n = last - first;
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> buf(static_cast<std::size_t>(n) * ch);
    if (r.read(first, n, buf.data()) != n) {
        error = path + ": read error";
        return false;
    }
    out.sample_rate = rate;
    out.samples.assign(static_cast<std::size_t>(n), 0.0f);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        float s = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) s += buf[i * ch + c];
        out.samples[i] = s / float(ch);
    }
    return true;
}

bool write_mono_wav(const std::string& path, const MonoBuffer& audio, std::string& error) {
    sonora::WavWriter w;
    if (!w.open(path, static_cast<std::uint32_t>(audio.sample_rate), 1, sonora::WavWriter::Format::Float32, 0) ||
        !w.write(audio.samples.data(), audio.samples.size()) || !w.close()) {
        error = path + ": cannot write the work file";
        return false;
    }
    return true;
}

bool file_sha256(const std::string& path, std::string& hex) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    sonora::Sha256 h;
    std::vector<char> buf(1 << 16);
    while (f.read(buf.data(), static_cast<std::streamsize>(buf.size())) || f.gcount() > 0)
        h.update(buf.data(), static_cast<std::size_t>(f.gcount()));
    hex = h.hex();
    return true;
}

bool read_file(const std::string& path, std::string& bytes) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    bytes = ss.str();
    return true;
}

std::string job_text(const JobSpec& spec, std::string& error) {
    using json::Value;
    Value o = Value::object();
    o.set("schema", Value::string(kJobSchema));
    o.set("mode", Value::string(sonora::tonematch::mode_name(spec.mode)));
    o.set("budget", Value::string(spec.best_budget ? "best" : "fast"));
    o.set("good_enough", Value::boolean(spec.good_enough));
    o.set("sample_rate", Value::integer(static_cast<std::int64_t>(tonematch::kAnalysisRate)));
    o.set("baseline_score", Value::number_float(static_cast<float>(spec.baseline_score)));
    o.set("reference", Value::string("reference.wav"));
    o.set("di", Value::string("di.wav"));
    o.set("teacher", Value::string("teacher.wav"));
    if (spec.has_pair) {
        o.set("pair_dry", Value::string("pair_dry.wav"));
        o.set("holdout_fraction", Value::number_float(0.2f));
    }
    o.set("out_dir", Value::string(kOutDir));
    o.set("quick", Value::boolean(spec.quick));
    std::string text;
    if (!json::write(o, text, error)) return {};
    return text;
}

}  // namespace sonora::analyze::neural
