// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master button's controller (master_console_controller.h) over a real
// document and insert chain, with a scripted render and analyser:
//   - one press asks for the mix before THIS insert, sends the analyser the
//     destination and the manual stages, and applies the settings;
//   - a manual stage is not written, also one taken over while it ran;
//   - Undo puts every value back;
//   - a refusal, a failure, a cancel and a closed session change nothing, and
//     a failure is held;
//   - the profile goes to the console's file slot, and its reasons are read
//     back when the session is opened again;
//   - A/B, Delta and Check are off after a session opens.
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "master_console_controller.h"
#include "scenes/faceplate_catalog_mastering2.h"
#include "sonora/api/fake_engine.h"
#include "sonora/mastering2/profile.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;
using ui_mix_balance::TrackRenderer;
using Kind = MasterConsoleOutcome::Kind;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

namespace {

struct Script {
    std::vector<std::string> rendered;
    TrackRenderer::Status render = TrackRenderer::Status::Done;
    bool render_cancelled = false, run_cancelled = false;
    std::vector<MasterConsoleRequest> asked;
    bool ready = true;
    MasterConsoleOutcome outcome;
};

class FakeRender final : public TrackRenderer {
public:
    explicit FakeRender(Script& s) : s_(s) {}
    bool start(const std::vector<std::string>& ids, std::string&) override {
        s_.rendered = ids;
        return true;
    }
    Status poll(std::map<std::string, std::string>& files, std::string& error) override {
        if (s_.render_cancelled) return Status::Cancelled;
        if (s_.render == Status::Done) files[s_.rendered.front()] = "/tmp/mix.wav";
        if (s_.render == Status::Failed) error = "a take is recording";
        return s_.render;
    }
    void cancel() override { s_.render_cancelled = true; }

private:
    Script& s_;
};

class FakeRunner final : public MasterConsoleRunner {
public:
    explicit FakeRunner(Script& s) : s_(s) {}
    bool start(const MasterConsoleRequest& r, std::string&) override {
        s_.asked.push_back(r);
        return true;
    }
    bool poll(MasterConsoleOutcome& out) override {
        if (!s_.ready) return false;
        out = s_.outcome;
        if (s_.run_cancelled) out.kind = Kind::Cancelled;
        return true;
    }
    void cancel() override { s_.run_cancelled = true; }

private:
    Script& s_;
};

std::string profile_text() {
    native::mastering2::Profile p;
    p.measured = true;
    p.integrated_lufs = -19.0;
    p.true_peak_dbtp = -3.0;
    p.reasons.push_back({4, "low_end_uneven", {63.0, 3.0, 2.0}});
    return native::mastering2::write_profile(p);
}

// The low end on at 80 %, the glue on, the limiter driven; the rest off.
MasterConsoleOutcome a_report() {
    MasterConsoleOutcome o;
    o.kind = Kind::Report;
    o.report_text = "{\"schema\": 1}\n";
    for (auto& s : o.report.stage) s.reasons = {"Nothing to do"};
    o.report.stage[4].on = true;
    o.report.stage[4].set = {{"s05_level", 80.0}, {"s05_mono_freq", 100.0}};
    o.report.stage[4].reasons = {"Low end: 63 Hz is +3.0 dB off", "mono below 100 Hz"};
    o.report.stage[6].on = true;
    o.report.stage[6].set = {{"s07_threshold", -20.0}};
    o.report.stage[12].on = true;
    o.report.stage[12].set = {{"s13_drive", 5.0}};
    o.report.console = {{"m_loud", 0.0}, {"ab", 0.0}, {"delta", 0.0}, {"check", 0.0}};
    o.report.fix_in_mix = {"63 Hz stands out: level it on the bass"};
    o.report.before_lufs = -19.0;
    o.report.after_lufs = -14.0;
    o.report.target_lufs = -14.0;
    o.report.ceiling_dbtp = -1.0;
    o.report.profile = profile_text();
    return o;
}

struct Rig {
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    Script script;
    QTemporaryDir dir;
    std::vector<std::pair<std::string, std::string>> sent;
    std::vector<std::string> held;
    std::uint64_t seq = 0;
    int strip = 0;
    model::Id insert = 0;
    std::unique_ptr<MasterConsoleController> c;

    explicit Rig(bool on_track = false) {
        api::PluginCatalog cat;
        api::PluginInfo p = facecat::mastering2();
        if (on_track) p.inputs = p.outputs = 1;  // the empty session's tracks are mono
        cat.plugins = {p};
        inserts.set_catalog(cat);
        strip = on_track ? 0 : inserts.strip_count() - 1;
        std::string why;
        CHECK(inserts.add(strip, 0, 0, why));
        insert = inserts.slot(strip, 0).insert;
        script.outcome = a_report();
        MasterConsoleController::Hooks h;
        h.timer = false;
        h.make_render = [this](std::string&) { return std::make_unique<FakeRender>(script); };
        h.make_runner = [this](std::string&) { return std::make_unique<FakeRunner>(script); };
        h.session_folder = [this] { return dir.path().toStdString(); };
        h.files.available = [] { return true; };
        h.files.send = [this](const std::string& cmd, const std::string& arg) {
            sent.push_back({cmd, arg});
            return ++seq;
        };
        h.files.hold = [this](const std::string& t) { held.push_back(t); };
        c = std::make_unique<MasterConsoleController>(inserts, std::move(h));
    }
    double value(const std::string& key) const {
        for (const api::PluginParam& p : inserts.plugin_of(insert)->params)
            if (p.key == key) return inserts.value(insert, p);
        CHECK(!"no such parameter");
        return 0.0;
    }
    void set(const std::string& key, float v) {
        std::string why;
        CHECK(inserts.param_begin(insert, why) && inserts.param_set(insert, key, v, why) && inserts.param_end(why));
    }
    // The engine's answer to the last file command: the slot holds `path`.
    void answer(const std::string& path) {
        api::InsertInfo info;
        info.insert = insert;
        info.files = {{"profile", "Mastering profile", {"json"}, path}};
        CHECK(c->onFileReply(seq, true, api::encode_insert_info(info)));
    }
    void show() {
        c->show(strip, 0);
        answer("");
    }
    void press() {
        c->master();
        for (int i = 0; i < 4 && c->busy(); ++i) c->pollNow();
    }
};

void a_press_sets_the_stages() {
    Rig r;
    r.show();
    r.set("destination", 1.0f);
    r.set("m_loud", 30.0f);
    r.set("s07_manual", 1.0f);
    r.set("s07_threshold", -8.0f);
    CHECK(r.c->unavailable().isEmpty());
    r.press();
    CHECK(!r.c->busy() && !r.c->failed());
    CHECK(r.script.rendered == std::vector<std::string>{std::to_string(r.insert)});
    CHECK(r.script.asked.size() == 1);
    const analyze::master2::Request& q = r.script.asked[0].settings;
    CHECK(r.script.asked[0].mix_path == "/tmp/mix.wav" && q.destination == native::mastering2::kDestLoud);
    CHECK(q.manual[6] && !q.manual[4]);
    // Only the manual stage's own values, and the quality, go with it.
    bool threshold = false;
    for (const auto& s : q.present) {
        CHECK(s.id == "quality" || s.id.rfind("s07_", 0) == 0);
        threshold = threshold || (s.id == "s07_threshold" && s.value == -8.0);
    }
    CHECK(threshold);

    CHECK(r.value("s05_on") == 1.0 && r.value("s05_level") == 80.0 && r.value("s13_drive") == 5.0);
    CHECK(r.value("m_loud") == 0.0);
    CHECK(r.value("s07_on") == 0.0 && r.value("s07_threshold") == -8.0);  // by hand: untouched
    CHECK(r.value("s01_on") == 0.0);                                      // the plan says off
    CHECK(r.c->reasons().size() == 14 && r.c->reasons()[4].contains("63 Hz") && r.c->reasons()[4].contains("mono below"));
    CHECK(r.c->reasons()[6].contains("hand"));
    CHECK(r.c->fixInMix().size() == 1 && r.c->summary().contains("-14.0 LUFS"));
    // One gesture: the document's values moved once, in one list.
    CHECK(!r.inserts.gesture_running());

    CHECK(r.c->canUndo());
    r.c->undo();
    CHECK(r.value("s05_on") == 0.0 && r.value("s05_level") == 60.0 && r.value("s13_drive") == 0.0);
    CHECK(r.value("m_loud") == 30.0 && r.value("s01_on") == 1.0 && !r.c->canUndo());
}

void a_stage_taken_over_while_it_runs_is_left() {
    Rig r;
    r.show();
    r.script.ready = false;
    r.c->master();
    r.c->pollNow();
    r.c->pollNow();
    CHECK(r.c->busy());
    r.set("s05_manual", 1.0f);
    r.set("s05_level", 20.0f);
    // Not while a knob is held, either.
    std::string why;
    CHECK(r.inserts.param_begin(r.insert, why));
    r.script.ready = true;
    r.c->pollNow();
    CHECK(r.c->busy());
    CHECK(r.inserts.param_end(why));
    r.c->pollNow();
    CHECK(!r.c->busy() && !r.c->failed());
    CHECK(r.value("s05_on") == 0.0 && r.value("s05_level") == 20.0 && r.value("s13_drive") == 5.0);
}

void what_goes_wrong_changes_nothing() {
    {
        Rig r;
        r.show();
        r.script.render = TrackRenderer::Status::Failed;
        r.press();
        CHECK(r.c->failed() && r.c->status().contains("recording") && r.held.size() == 1);
        CHECK(r.value("s05_on") == 0.0 && !r.c->canUndo());
    }
    {
        Rig r;
        r.show();
        r.script.outcome = {};
        r.script.outcome.message = "the file is empty";
        r.press();
        CHECK(r.c->failed() && r.held.size() == 1 && r.value("s13_drive") == 0.0);
    }
    {
        Rig r;
        r.show();
        r.script.ready = false;
        r.c->master();
        r.c->pollNow();
        r.c->cancel();
        r.script.ready = true;
        r.c->pollNow();
        CHECK(!r.c->busy() && !r.c->failed() && r.held.empty() && r.value("s13_drive") == 0.0);
    }
    {
        // A setting the console does not have: all or nothing.
        Rig r;
        r.show();
        r.script.outcome.report.stage[12].set.push_back({"s13_unknown", 1.0});
        r.press();
        CHECK(r.c->failed() && r.value("s13_drive") == 0.0 && r.value("s05_on") == 0.0);
    }
    {
        Rig r;
        r.show();
        r.script.ready = false;
        r.c->master();
        r.c->pollNow();
        r.c->sessionOpened();
        CHECK(!r.c->busy() && r.value("s13_drive") == 0.0 && r.c->fixInMix().isEmpty());
    }
    {
        Rig r(true);
        r.show();
        CHECK(!r.c->unavailable().isEmpty());
        r.press();
        CHECK(r.c->failed() && r.script.rendered.empty());
    }
}

void the_reasons_survive_the_session() {
    Rig r;
    r.show();
    r.press();
    CHECK(!r.sent.empty() && r.sent.back().first == api::kCommandPluginFileSet);
    api::PluginFileSet m;
    std::string why;
    CHECK(api::decode_plugin_file_set(r.sent.back().second, m, why));
    CHECK(m.insert == r.insert && m.slot == "profile");
    std::ifstream in(m.path, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(text == profile_text());
    int reports = 0;
    for (const auto& e : std::filesystem::directory_iterator(std::filesystem::path(m.path).parent_path()))
        reports += e.path().filename().string().find("report") != std::string::npos ? 1 : 0;
    CHECK(reports == 1);
    r.answer(m.path);

    // As after a restart: another controller, the slot read from the engine.
    r.c->sessionOpened();
    CHECK(r.c->reasons()[4].isEmpty());
    r.c->show(r.strip, 0);
    CHECK(r.sent.back().first == api::kCommandPluginFileGet);
    r.answer(m.path);
    CHECK(r.c->reasons()[4].contains("63 Hz"));
}

void listening_aids_go_off_with_a_session() {
    Rig r;
    r.set("ab", 1.0f);
    r.set("check", 2.0f);
    r.c->documentChanged();
    CHECK(r.value("ab") == 0.0 && r.value("check") == 0.0);
    // Only then: the operator's own press stays.
    r.set("ab", 1.0f);
    r.c->documentChanged();
    CHECK(r.value("ab") == 1.0);
}

void the_command_line() {
    MasterConsoleRequest q;
    q.mix_path = "mix.wav";
    q.settings.destination = native::mastering2::kDestStreaming;
    q.settings.manual[2] = q.settings.manual[4] = true;
    q.settings.present = {{"s03_low_gain", 1.5}};
    CHECK((master_console_args(q, "r.json") ==
           std::vector<std::string>{"master2", "mix.wav", "--destination", "streaming", "--manual", "3,5", "--set",
                                    "s03_low_gain=1.5", "--out", "r.json"}));
    q.settings = {};
    q.settings.destination = native::mastering2::kDestCustom;
    q.settings.target_lufs = -11.5;
    q.settings.ceiling_dbtp = -0.5;
    CHECK((master_console_args(q, "r.json") ==
           std::vector<std::string>{"master2", "mix.wav", "--destination", "custom", "--target-lufs", "-11.5",
                                    "--ceiling", "-0.5", "--out", "r.json"}));
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    a_press_sets_the_stages();
    a_stage_taken_over_while_it_runs_is_left();
    what_goes_wrong_changes_nothing();
    the_reasons_survive_the_session();
    listening_aids_go_off_with_a_session();
    the_command_line();
    std::printf("master_console: ok\n");
    return 0;
}
