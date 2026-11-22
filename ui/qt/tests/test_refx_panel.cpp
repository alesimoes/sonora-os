// SPDX-License-Identifier: GPL-3.0-or-later
//
// The "From reference..." panel against a scripted source: the report rows
// with their grades, the non-commercial label, progress and Cancel, the
// failures in words, and Apply handing the registered style to the planner.
// No process, no engine, no clock: poll() is called by the test.
#include <QGuiApplication>
#include <QTest>
#include <QVariantMap>
#include <cstdio>
#include <memory>
#include <string>

#include "refx_fakes.h"
#include "refx_panel_model.h"

using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

struct Rig {
    FakeRefxSource* src = nullptr;
    std::string style_tag;
    std::string style_said;
    bool style_ok = true;
    int style_calls = 0;
    std::unique_ptr<RefxPanelModel> panel;

    Rig() {
        auto fake = std::make_unique<FakeRefxSource>();
        src = fake.get();
        src->outcome.kind = RefxOutcome::Kind::Report;
        src->outcome.report_json = sample_refx_report();
        panel = std::make_unique<RefxPanelModel>(
            RefxPanelModel::Hooks{[this](const std::string& tag, std::string& said) {
                ++style_calls;
                style_tag = tag;
                said = style_said;
                return style_ok;
            }},
            std::move(fake));
        panel->setPath(QStringLiteral("/music/ref.wav"));
    }
    void finish() {
        for (int i = 0; i < 20 && panel->running(); ++i) panel->poll();
    }
};

void idle_offers_analyse_for_a_path() {
    Rig r;
    CHECK(r.panel->state() == "idle" && r.panel->canAnalyse() && !r.panel->canApply());
    r.panel->setPath(QString());
    CHECK(!r.panel->canAnalyse());
}

void an_unavailable_source_says_why_and_never_runs() {
    Rig r;
    r.src->unavailable_why = "no separator model is installed";
    CHECK(!r.panel->available() && r.panel->unavailableText() == "no separator model is installed");
    r.panel->analyse();
    CHECK(r.src->starts == 0 && r.panel->noticeKind() == "alarm" && !r.panel->running());
}

void only_wav_or_bwf_is_accepted() {
    Rig r;
    r.panel->setPath(QStringLiteral("/music/ref.mp3"));
    r.panel->analyse();
    CHECK(r.src->starts == 0 && r.panel->notice().contains("WAV or BWF"));
    r.panel->setPath(QStringLiteral("/music/REF.BWF"));
    r.panel->analyse();
    CHECK(r.src->starts == 1 && r.src->last_path == "/music/REF.BWF" && r.panel->running());
}

void progress_shows_the_stage_then_the_report() {
    Rig r;
    RefxProgress sep;
    sep.stage = RefxProgress::Stage::Separating;
    sep.percent = 40;
    RefxProgress mes;
    mes.stage = RefxProgress::Stage::Measuring;
    r.src->steps = {sep, mes};
    r.panel->analyse();
    r.panel->poll();
    CHECK(r.panel->state() == "running" && r.panel->stageText() == "Separating" && r.panel->percent() == 40);
    r.panel->poll();
    CHECK(r.panel->stageText() == "Measuring" && r.panel->percent() == -1);
    r.panel->poll();
    CHECK(r.panel->state() == "report" && r.panel->canApply() && !r.panel->running());
}

void the_report_rows_carry_value_unit_grade_and_reason() {
    Rig r;
    r.panel->analyse();
    r.finish();
    const QVariantList stems = r.panel->stems();
    CHECK(stems.size() == 2);
    const QVariantMap vocal = stems.at(0).toMap();
    CHECK(vocal.value("role") == "Vocal");
    const QVariantList rows = vocal.value("rows").toList();
    CHECK(rows.size() == 2);
    const QVariantMap reverb = rows.at(0).toMap();
    CHECK(reverb.value("kind") == "Reverb" && reverb.value("grade") == "Matched");
    CHECK(reverb.value("value").toString() ==
          "decay 1k: 1.80 s, predelay: 28.00 ms, wet: -16.00 dB");
    CHECK(rows.at(1).toMap().value("grade") == "Approximate");
    const QVariantMap miss = stems.at(1).toMap().value("rows").toList().at(0).toMap();
    CHECK(miss.value("grade") == "Not reached" && miss.value("value").toString().isEmpty());
    CHECK(miss.value("reason").toString().contains("bleed estimated -9 dB"));
    CHECK(r.panel->unreached().size() == 1 && r.panel->unreached().at(0).contains("missing modulation"));
    CHECK(r.panel->referenceLine() == "3:22, 44100 Hz, 96 BPM");
}

void a_non_commercial_separator_is_labelled() {
    Rig r;
    r.panel->analyse();
    r.finish();
    CHECK(r.panel->nonCommercial() && r.panel->separationLine().contains("stem-split-4"));
    Rig c;
    c.src->outcome.report_json = sample_refx_report(false);
    c.panel->analyse();
    c.finish();
    CHECK(!c.panel->nonCommercial());
}

void no_file_name_or_path_is_shown() {
    Rig r;
    r.panel->analyse();
    r.finish();
    const QString all = r.panel->referenceLine() + r.panel->separationLine() + r.panel->notice();
    CHECK(!all.contains("ref.wav") && !all.contains("/music"));
}

void cancel_ends_the_run_and_changes_nothing() {
    Rig r;
    r.src->steps = {RefxProgress{}};
    r.panel->analyse();
    r.panel->cancel();
    CHECK(r.panel->state() == "cancelled" && !r.panel->canApply());
    CHECK(r.panel->notice().contains("cancelled") && r.style_calls == 0);
    r.panel->cancel();  // nothing in flight: no effect
    CHECK(r.panel->state() == "cancelled");
}

void a_failure_is_held_in_words() {
    Rig r;
    r.src->outcome.kind = RefxOutcome::Kind::Failed;
    r.src->outcome.message = "the file has 5.1 channels; the analyzer reads mono or stereo";
    r.panel->analyse();
    r.finish();
    CHECK(r.panel->state() == "failed" && r.panel->noticeKind() == "alarm");
    CHECK(r.panel->notice().contains("5.1 channels") && !r.panel->canApply());
    r.panel->dismissNotice();
    CHECK(r.panel->notice().isEmpty());
}

void a_start_error_is_a_notice_not_a_run() {
    Rig r;
    r.src->start_error = "the file cannot be read";
    r.panel->analyse();
    CHECK(!r.panel->running() && r.panel->state() == "failed" && r.panel->notice() == "the file cannot be read");
}

void a_report_that_claims_exact_or_is_malformed_is_refused() {
    Rig r;
    QByteArray exact = QByteArray::fromStdString(sample_refx_report());
    exact.replace("\"matched\"", "\"exact\"");
    r.src->outcome.report_json = exact.toStdString();
    r.panel->analyse();
    r.finish();
    CHECK(r.panel->state() == "failed" && r.panel->notice().contains("Exact") && !r.panel->canApply());
    Rig m;
    m.src->outcome.report_json = "{\"format\":\"other/2\"}";
    m.panel->analyse();
    m.finish();
    CHECK(m.panel->state() == "failed" && m.panel->notice().contains("sonora.refx/1"));
}

void apply_registers_then_asks_for_the_plan() {
    Rig r;
    r.panel->analyse();
    r.finish();
    r.panel->apply();
    CHECK(r.src->registered.size() == 1 && r.src->registered[0] == sample_refx_report());
    CHECK(r.style_calls == 1 && r.style_tag == "ref1");
    CHECK(r.panel->notice().contains("refx:ref1") && r.panel->noticeKind() == "secondary");
}

void a_refused_registration_is_held_and_asks_for_no_plan() {
    Rig r;
    r.panel->analyse();
    r.finish();
    r.src->register_error = "decay 9 s is outside Sonora Reverb";
    r.panel->apply();
    CHECK(r.style_calls == 0 && r.panel->noticeKind() == "alarm");
    CHECK(r.panel->notice().contains("decay 9 s"));
}

void a_plan_that_could_not_be_asked_for_is_said() {
    Rig r;
    r.panel->analyse();
    r.finish();
    r.style_ok = false;
    r.style_said = "the assistant is busy";
    r.panel->apply();
    CHECK(r.panel->noticeKind() == "alarm" && r.panel->notice().contains("the assistant is busy"));
}

void a_new_session_forgets_the_report_and_the_notice() {
    Rig r;
    r.panel->analyse();
    r.finish();
    r.panel->apply();
    r.panel->reset();
    CHECK(r.panel->state() == "idle" && !r.panel->canApply() && r.panel->stems().isEmpty());
    CHECK(r.panel->notice().isEmpty());
}

void a_second_analysis_replaces_the_first_report() {
    Rig r;
    r.panel->analyse();
    r.finish();
    r.src->outcome.kind = RefxOutcome::Kind::Failed;
    r.src->outcome.message = "failed";
    r.panel->analyse();
    CHECK(r.panel->stems().isEmpty() && !r.panel->canApply());
}

void a_param_id_gets_its_unit() {
    CHECK(refx_param_text("wet_db", -16) == "wet: -16.00 dB");
    CHECK(refx_param_text("time_ms", 312.5) == "time: 312.50 ms");
    CHECK(refx_param_text("correlation", 0.5) == "correlation: 0.50");
    CHECK(refx_param_text("saturation_class", 1) == "saturation class: 1.00");
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    idle_offers_analyse_for_a_path();
    an_unavailable_source_says_why_and_never_runs();
    only_wav_or_bwf_is_accepted();
    progress_shows_the_stage_then_the_report();
    the_report_rows_carry_value_unit_grade_and_reason();
    a_non_commercial_separator_is_labelled();
    no_file_name_or_path_is_shown();
    cancel_ends_the_run_and_changes_nothing();
    a_failure_is_held_in_words();
    a_start_error_is_a_notice_not_a_run();
    a_report_that_claims_exact_or_is_malformed_is_refused();
    apply_registers_then_asks_for_the_plan();
    a_refused_registration_is_held_and_asks_for_no_plan();
    a_plan_that_could_not_be_asked_for_is_said();
    a_new_session_forgets_the_report_and_the_notice();
    a_second_analysis_replaces_the_first_report();
    a_param_id_gets_its_unit();
    if (failures == 0) std::printf("test_ui_refx_panel: all passed\n");
    return failures == 0 ? 0 : 1;
}
