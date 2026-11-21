// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/neural_render/render.h"

#include <cmath>
#include <cstring>

#include "sonora/json/json.h"
#include "sonora/measure/measure.h"
#include "sonora/native/tube.h"

namespace sonora::neural_render {

namespace {

bool read_double(const json::Value& v, const char* key, double* out, std::string* error) {
    const json::Value* f = v.find(key);
    if (f == nullptr) return true;
    if (!f->is_number() || !f->to_double(*out) || !std::isfinite(*out)) {
        *error = std::string("job field \"") + key + "\" is not a finite number";
        return false;
    }
    return true;
}

bool parse_params(const json::Value& v, Job* job, std::string* error) {
    const json::Value* p = v.find("params");
    if (p == nullptr) return true;
    if (!p->is_object()) {
        *error = "job \"params\" is not an object";
        return false;
    }
    for (const auto& kv : p->members()) {
        double x = 0.0;
        if (!kv.second.is_number() || !kv.second.to_double(x) || !std::isfinite(x)) {
            *error = "job param \"" + kv.first + "\" is not a finite number";
            return false;
        }
        job->params.emplace_back(kv.first, x);
    }
    return true;
}

bool parse_sets(const json::Value& v, Job* job, std::string* error) {
    const json::Value* sets = v.find("sets");
    if (sets == nullptr || !sets->is_object() || sets->members().empty()) {
        *error = "job has no \"sets\" object";
        return false;
    }
    for (const auto& kv : sets->members()) {
        if (!kv.second.is_array()) {
            *error = "set \"" + kv.first + "\" is not an array";
            return false;
        }
        SetSpec set;
        set.name = kv.first;
        for (const json::Value& s : kv.second.items()) {
            SignalSpec spec;
            if (!parse_signal(s, &spec, error)) {
                *error = "set \"" + kv.first + "\": " + *error;
                return false;
            }
            set.signals.push_back(spec);
        }
        job->sets.push_back(std::move(set));
    }
    return true;
}

}  // namespace

bool parse_job(std::string_view text, Job* out, std::string* error) {
    json::Value v;
    json::Error e;
    if (!json::parse(text, v, e)) {
        *error = "job is not JSON: " + e.message + " (line " + std::to_string(e.line) + ")";
        return false;
    }
    if (!v.is_object()) {
        *error = "job is not an object";
        return false;
    }
    Job job;
    const json::Value* proc = v.find("processor");
    if (proc == nullptr || !proc->is_string()) {
        *error = "job has no \"processor\"";
        return false;
    }
    job.processor = proc->text();
    double block = job.block;
    if (!read_double(v, "rate", &job.rate, error) || !read_double(v, "gap_seconds", &job.gap_seconds, error) ||
        !read_double(v, "block", &block, error))
        return false;
    if (job.rate < 8000.0 || job.rate > 192000.0 || job.gap_seconds < 0.0 || block < 1.0 || block > 4096.0) {
        *error = "job rate, gap or block out of range";
        return false;
    }
    job.block = static_cast<std::uint32_t>(block);
    if (!parse_params(v, &job, error) || !parse_sets(v, &job, error)) return false;
    *out = std::move(job);
    return true;
}

std::unique_ptr<native::Processor> make_processor(const std::string& name) {
    if (name == "tube") return native::make_tube();
    return nullptr;
}

namespace {

bool apply_params(native::Processor& p, const Job& job, std::string* error) {
    const native::Descriptor& d = p.descriptor();
    for (const auto& kv : job.params) {
        bool found = false;
        for (std::uint32_t i = 0; i < d.param_count && !found; ++i) {
            if (kv.first != d.params[i].id) continue;
            found = true;
            p.set_param(i, static_cast<float>(kv.second));
        }
        if (!found) {
            *error = job.processor + " has no parameter \"" + kv.first + "\"";
            return false;
        }
    }
    return true;
}

}  // namespace

bool render_through(const Job& job, const std::vector<float>& in, Rendered* out, std::string* error) {
    std::unique_ptr<native::Processor> p = make_processor(job.processor);
    if (p == nullptr) {
        *error = "unknown processor \"" + job.processor + "\"";
        return false;
    }
    if (!apply_params(*p, job, error)) return false;
    if (!p->prepare(job.rate, job.block, 1)) {
        *error = job.processor + " refused prepare() at this rate";
        return false;
    }
    if (!apply_params(*p, job, error)) return false;
    p->reset();
    const std::uint32_t latency = p->latency();
    measure::Chans x(1, in);
    x[0].resize(in.size() + latency, 0.0f);  // flushes the latency's tail
    measure::RenderOptions opt;
    opt.block = job.block;
    const measure::Chans y = measure::render(*p, x, {}, opt);
    out->in = in;
    out->out.assign(y[0].begin() + latency, y[0].end());
    out->latency = latency;
    return true;
}

}  // namespace sonora::neural_render
