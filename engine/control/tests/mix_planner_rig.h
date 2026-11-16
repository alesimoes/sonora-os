// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared by the mix planner tests: a session of synthetic mono tracks written
// to a temp directory, and the apply-then-undo check.
#pragma once

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/mix_planner.h"
#include "sonora/model/plan.h"
#include "sonora/wav_writer.h"

namespace mix_rig {

using namespace model_test;
using namespace sonora;
namespace fs = std::filesystem;

constexpr std::uint32_t kRate = 48000;
constexpr std::size_t kLen = kRate * 3;
const double kPi = 3.14159265358979323846;

using Signal = std::function<float(std::size_t)>;

// A sine of `amp` that sounds for `on` frames at the start of every `period`.
Signal bursts(double hz, double amp, std::size_t on, std::size_t period) {
    return [=](std::size_t i) {
        return i % period < on ? static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / kRate))
                               : 0.0f;
    };
}
Signal tone(double hz, double amp) { return bursts(hz, amp, 1, 1); }

struct Rig {
    fs::path dir;
    History h{new_session(settings())};
    Ids ids{h.current()};

    // `tag` keeps two test executables running in parallel out of one directory.
    explicit Rig(const std::string& tag = "")
        : dir(fs::temp_directory_path() / ("sonora_mix_planner_test" + tag)) {
        fs::remove_all(dir);
        fs::create_directories(dir / "Audio Files");
    }
    ~Rig() { fs::remove_all(dir); }

    // Mono track with one region of the signal. Returns its id.
    Id add(const std::string& name, const Signal& s) {
        if (ids.next < h.current().next_id) ids.next = h.current().next_id;   // after a plan
        const AddTrack t = add_track(ids, name);
        if (!h.apply(t, err_)) return fail(err_);
        const AddSource src = add_source(ids, static_cast<Frames>(kLen), 1, t.track);
        if (!h.apply(src, err_)) return fail(err_);
        std::vector<float> data(kLen);
        for (std::size_t i = 0; i < kLen; ++i) data[i] = s(i);
        WavWriter w;
        if (!w.open((dir / src.source.path).string(), kRate, 1, WavWriter::Format::Float32, 0) ||
            !w.write(data.data(), kLen) || !w.close())
            return fail("cannot write the test file");
        PlaceRegion pr;
        pr.playlist = t.playlist;
        pr.region = region(ids(), src.source.id, 0, static_cast<Frames>(kLen));
        if (!h.apply(pr, err_)) return fail(err_);
        return t.track;
    }
    Id fail(const std::string& why) {
        std::fprintf(stderr, "rig: %s\n", why.c_str());
        return 0;
    }
    std::string err_;
};

double gain_of(const Snapshot& s, Id t) { return s.mix.find(t)->gain_db; }

const PlanStep* step_titled(const Plan& p, const char* prefix) {
    for (const PlanStep& s : p.steps)
        if (s.title.rfind(prefix, 0) == 0) return &s;
    return nullptr;
}

// preview == applied, and one undo takes the whole plan back.
int check_apply_and_undo(Rig& r, const Plan& plan, bool expect_step) {
    std::string error;
    CHECK(plan_problem(plan).empty());
    PlanPreview pv;
    CHECK(preview(r.h.current(), plan, Selection::all(plan), pv, error));
    const Snapshot before = r.h.current();
    const std::size_t depth = r.h.undo_depth();
    PlanReceipt rc;
    CHECK(accept_plan(r.h, plan, Selection::all(plan), rc, error));
    CHECK(pv.result == r.h.current());
    if (expect_step) CHECK(r.h.current().revision == before.revision + 1);
    CHECK(r.h.undo_depth() == depth + (expect_step ? 1 : 0));
    CHECK(undo_plan(r.h, rc, error));
    CHECK(*r.h.current().edit == *before.edit);
    CHECK(r.h.current().mix.tracks == before.mix.tracks);
    CHECK(r.h.undo_depth() == depth);
    return 0;
}

}  // namespace mix_rig
