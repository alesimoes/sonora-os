// SPDX-License-Identifier: GPL-3.0-or-later
#include "render_batch.h"

#include <algorithm>
#include <cmath>

#include "sonora/analyze/param_predictor.h"
#include "sonora/json/json.h"
#include "sonora/wav_reader.h"
#include "tone_audio.h"
#include "tone_extractor.h"
#include "tone_isolate.h"
#include "tone_searcher.h"
#include "tonematch_pipeline.h"

namespace sonora::analyze::render_batch {
namespace {

using json::Value;
namespace tm = sonora::analyze::tonematch;

// SplitMix64: a fixed, documented generator, so no standard library's
// distribution can change the bytes.
class SplitMix {
public:
    explicit SplitMix(std::uint64_t s) : s_(s) {}
    std::uint64_t next() {
        std::uint64_t z = (s_ += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double uniform() { return double(next() >> 11) * (1.0 / 9007199254740992.0); }

private:
    std::uint64_t s_;
};

bool get_number(const Value& v, double& out) { return v.is_number() && v.to_double(out) && std::isfinite(out); }

bool get_u64(const Value& v, std::uint64_t& out) {
    std::int64_t n = 0;
    if (!v.is_number() || !v.to_int64(n) || n < 0) return false;
    out = static_cast<std::uint64_t>(n);
    return true;
}

bool parse_synthetic_key(const std::string& k, const Value& v, Job& job, std::string& error) {
    if (k == "seconds") {
        if (!get_number(v, job.synthetic_source.seconds) || !(job.synthetic_source.seconds >= 0.5) ||
            job.synthetic_source.seconds > kMaxClipSeconds)
            return error = "job: source.seconds must be 0.5 to 12", false;
    } else if (k == "seed") {
        if (!get_u64(v, job.synthetic_source.seed)) return error = "job: source.seed must be a whole number", false;
    } else {
        return error = "job: unknown source key '" + k + "'", false;
    }
    return true;
}

bool parse_wav_key(const std::string& k, const Value& v, Job& job, std::string& error) {
    if (k == "path") {
        if (!v.is_string() || v.text().empty()) return error = "job: source.path must be a string", false;
        job.wav.path = v.text();
    } else if (k == "start_s" || k == "end_s") {
        double& d = k == "start_s" ? job.wav.start_s : job.wav.end_s;
        if (!get_number(v, d) || d < 0.0) return error = "job: source." + k + " must be a non-negative number", false;
    } else {
        return error = "job: unknown source key '" + k + "'", false;
    }
    return true;
}

bool parse_source(const Value& s, Job& job, std::string& error) {
    if (!s.is_object()) return error = "job: source must be an object", false;
    const Value* kind = s.find("kind");
    if (!kind || !kind->is_string()) return error = "job: source.kind is required", false;
    const bool wav = kind->text() == "wav";
    if (!wav && kind->text() != "synthetic") return error = "job: unknown source kind '" + kind->text() + "'", false;
    job.synthetic = !wav;
    for (const auto& [k, v] : s.members()) {
        if (k == "kind") continue;
        if (!(wav ? parse_wav_key(k, v, job, error) : parse_synthetic_key(k, v, job, error))) return false;
    }
    if (wav && job.wav.path.empty()) return error = "job: a wav source needs a path", false;
    return true;
}

std::string feature_label(const FeatureFamilyResult& f, const FeatureValue& v) {
    return f.family + "." + v.id + "[" + std::to_string(v.values.size()) + "]";
}

bool read_wav_clip(const WavClip& w, MonoBuffer& out, std::string& error) {
    WavReader r;
    if (!r.open(w.path, error)) return error = w.path + ": " + error, false;
    const double rate = double(r.sample_rate());
    const std::int64_t first = static_cast<std::int64_t>(w.start_s * rate);
    std::int64_t last = w.end_s > 0.0 ? static_cast<std::int64_t>(w.end_s * rate) : r.frames();
    last = std::min({last, r.frames(), first + static_cast<std::int64_t>(kMaxClipSeconds * rate)});
    if (first >= last) return error = w.path + ": the part asked for is empty", false;
    const std::size_t ch = std::max<std::size_t>(r.channels(), 1);
    std::vector<float> buf(static_cast<std::size_t>(last - first) * ch);
    if (r.read(first, last - first, buf.data()) != last - first) return error = w.path + ": read error", false;
    out.sample_rate = rate;
    out.samples.assign(static_cast<std::size_t>(last - first), 0.0f);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
        float s = 0.0f;
        for (std::size_t c = 0; c < ch; ++c) s += buf[i * ch + c];
        out.samples[i] = s / float(ch);
    }
    return true;
}

// Decaying harmonic plucks, one every 0.6 s on a seeded pentatonic: free of
// any recording, and steady enough for the pitch tracker to find notes.
void synth_clip(const SyntheticSource& s, MonoBuffer& out) {
    constexpr double kRate = 48000.0;
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kSemis[] = {0, 3, 5, 7, 10, 12};
    out.sample_rate = kRate;
    out.samples.assign(static_cast<std::size_t>(s.seconds * kRate), 0.0f);
    SplitMix rng(s.seed);
    const std::size_t note_len = static_cast<std::size_t>(0.6 * kRate);
    for (std::size_t at = 0; at + note_len / 2 < out.samples.size(); at += note_len) {
        const double f0 = 82.41 * std::pow(2.0, kSemis[rng.next() % 6] / 12.0);
        const std::size_t n = std::min(note_len * 2, out.samples.size() - at);
        for (std::size_t i = 0; i < n; ++i) {
            const double t = double(i) / kRate;
            double v = 0.0;
            for (int h = 1; h <= 8; ++h) v += std::sin(2.0 * kPi * f0 * h * t) / h * std::exp(-t * (3.0 + h));
            out.samples[at + i] += static_cast<float>(0.4 * v);
        }
    }
}

Value header_json(const Job& job, const std::vector<tm::SearchDim>& dims, const FeatureSet& fs) {
    Value h = Value::object();
    h.set("schema", Value::integer(kRowsSchema));
    h.set("class", Value::string(instrument_class_name(job.cls)));
    h.set("seed", Value::integer(static_cast<std::int64_t>(job.seed)));
    h.set("first", Value::integer(job.first));
    h.set("count", Value::integer(job.count));
    if (job.as_reference) h.set("measure", Value::string("reference"));
    Value du = Value::array();
    for (const auto& d : dims)
        du.push(Value::string(std::to_string(d.step) + ":" + d.range.plugin_id + "." + d.range.param_id));
    h.set("dims", std::move(du));
    Value df = Value::array();
    for (const auto& f : fs.families)
        for (const auto& v : f.values) df.push(Value::string(feature_label(f, v)));
    h.set("features", std::move(df));
    return h;
}

Value row_json(std::int64_t index, const std::vector<double>& u, const FeatureSet& fs) {
    Value row = Value::object();
    row.set("i", Value::integer(index));
    Value ju = Value::array();
    for (double x : u) ju.push(Value::number_float(static_cast<float>(x)));
    row.set("u", std::move(ju));
    Value jf = Value::array();
    for (double x : feature_vector(fs)) jf.push(Value::number_float(static_cast<float>(x)));
    row.set("f", std::move(jf));
    return row;
}

// One JSON line. json::write is pretty-printed (several lines), and a rows
// file is read line by line; the values here are ASCII ids, ints and floats.
bool compact(const Value& v, std::string& out, std::string& error) {
    switch (v.type()) {
    case Value::Type::Number: out += v.text(); return true;
    case Value::Type::String:
        out += '"';
        for (char c : v.text()) {
            if (c == '"' || c == '\\') out += '\\';
            if (static_cast<unsigned char>(c) < 0x20) return error = "render-batch: control character in a name", false;
            out += c;
        }
        out += '"';
        return true;
    case Value::Type::Array:
        out += '[';
        for (std::size_t i = 0; i < v.items().size(); ++i) {
            if (i) out += ',';
            if (!compact(v.items()[i], out, error)) return false;
        }
        out += ']';
        return true;
    case Value::Type::Object: {
        out += '{';
        bool first = true;
        for (const auto& [k, m] : v.members()) {
            if (!first) out += ',';
            first = false;
            if (!compact(Value::string(k), out, error)) return false;
            out += ':';
            if (!compact(m, out, error)) return false;
        }
        out += '}';
        return true;
    }
    default: return error = "render-batch: unexpected value in a row", false;
    }
}

bool emit(const Sink& sink, const Value& v, std::string& error) {
    std::string line;
    if (!compact(v, line, error)) return false;
    if (!sink.write_line(line)) return error = "render-batch: cannot write the output", false;
    return true;
}

}  // namespace

bool parse_job(const std::string& text, Job& out, std::string& error) {
    Value root;
    json::Error je;
    if (!json::parse(text, root, je)) {
        error = "job: " + je.message + " (line " + std::to_string(je.line) + ")";
        return false;
    }
    if (!root.is_object()) return error = "job: must be a JSON object", false;
    Job job;
    for (const auto& [k, v] : root.members()) {
        std::int64_t n = 0;
        if (k == "schema") {
            if (!v.to_int64(n) || n != kJobSchema) return error = "job: schema must be 1", false;
        } else if (k == "class") {
            if (!v.is_string() || !parse_instrument_class(v.text(), job.cls)) return error = "job: unknown class", false;
        } else if (k == "seed") {
            if (!get_u64(v, job.seed)) return error = "job: seed must be a whole number", false;
        } else if (k == "first") {
            if (!v.to_int64(job.first) || job.first < 0) return error = "job: first must be >= 0", false;
        } else if (k == "count") {
            if (!v.to_int64(job.count) || job.count < 1 || job.count > kMaxPairs)
                return error = "job: count must be 1 to 10000000", false;
        } else if (k == "measure") {
            if (!v.is_string() || (v.text() != "candidate" && v.text() != "reference"))
                return error = "job: measure must be candidate or reference", false;
            job.as_reference = v.text() == "reference";
        } else if (k == "source") {
            if (!parse_source(v, job, error)) return false;
        } else {
            return error = "job: unknown key '" + k + "'", false;
        }
    }
    if (job.count < 1) return error = "job: count is required", false;
    InstrumentProfile profile;
    if (!instrument_profile(job.cls, profile, error)) return false;
    out = std::move(job);
    return true;
}

bool make_clip(const Job& job, MonoBuffer& out, std::string& error) {
    if (!job.synthetic) return read_wav_clip(job.wav, out, error);
    synth_clip(job.synthetic_source, out);
    return true;
}

ChainProposal sample_chain(std::uint64_t seed, std::int64_t index, const std::vector<tm::SearchDim>& dims,
                           const ChainProposal& base, std::vector<double>& u) {
    SplitMix rng(seed ^ (0xa24baed4963ee407ull * (std::uint64_t(index) + 1)));
    u.assign(dims.size(), 0.0);
    for (double& x : u) x = rng.uniform();
    const ChainProposal chain = tm::decode_point(dims, base, u);
    // Stepped choices are rounded by denormalise: record the value that ran.
    for (std::size_t j = 0; j < dims.size(); ++j)
        u[j] = normalise_param(dims[j].range, chain.steps[dims[j].step].params[dims[j].param].value);
    return chain;
}

bool run_batch(const Job& job, const MonoBuffer& clip, ChainRenderer& renderer, FeatureExtractor& extractor,
               const Sink& sink, Stats& stats, bool& cancelled, std::string& error) {
    cancelled = false;
    InstrumentProfile profile;
    if (!instrument_profile(job.cls, profile, error)) return false;
    const ChainProposal seed = tm::guitar_seed_chain(profile);
    const auto dims = tm::search_dims(profile, seed);
    if (dims.empty()) return error = "render-batch: the chain has no searchable parameter", false;

    // Measured as the search measures its candidates: the notes come from the
    // clip, not from the rendered audio.
    if (auto* te = dynamic_cast<tm::ToneFeatureExtractor*>(&extractor); te != nullptr && !job.as_reference) {
        MonoBuffer c48;
        if (!tm::resample_mono(clip, tm::kAnalysisRate, c48, error)) return false;
        te->set_note_hint(tm::di_note_hint(c48));
    }

    for (std::int64_t k = 0; k < job.count; ++k) {
        if (sink.cancelled && sink.cancelled()) {
            cancelled = true;
            return true;
        }
        const std::int64_t index = job.first + k;
        std::vector<double> u;
        const ChainProposal chain = sample_chain(job.seed, index, dims, seed, u);

        MonoBuffer rendered;
        FeatureSet fs;
        if (!renderer.render(chain, clip, rendered, error)) return false;
        if (job.as_reference) {
            MonoBuffer r48, isolated;
            if (!tm::resample_mono(rendered, tm::kAnalysisRate, r48, error) ||
                !tm::isolate_guitar(r48, IsolateMode::Hpss, isolated, error))
                return false;
            rendered = std::move(isolated);
        }
        if (!extractor.extract(rendered, profile, fs, error)) return false;
        if (k == 0 && !emit(sink, header_json(job, dims, fs), error)) return false;
        if (!emit(sink, row_json(index, u, fs), error)) return false;
        ++stats.pairs;
        if (sink.progress) sink.progress(k + 1, job.count);
    }
    return true;
}

}  // namespace sonora::analyze::render_batch
