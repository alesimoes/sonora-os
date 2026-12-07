// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Finisher tips controller over a real insert chain and fake telemetry:
//   1. a plug-in takes part by what it publishes, never by its id;
//   2. the instance on the Master is the mix's view, the others are tracks
//      under their strip's name; a master problem the bass track explains is
//      pinned on that track, with the strip and slot to show;
//   3. Portuguese and English;
//   4. no fresh telemetry, no advice: a stale frame is not read;
//   5. the list is rebuilt at most twice a second, and a tip that stops
//      firing stays three seconds before it goes;
//   6. Show asks for the right strip, and says whether it is a track.
#include <QCoreApplication>
#include <QSignalSpy>
#include <cmath>
#include <cstdio>

#include "finisher_tips_controller.h"
#include "finisher_tips_rig.h"

using namespace sonora;
using namespace sonora::ui;
using tips_rig::Frame;
using tips_rig::Rig;

namespace {

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

constexpr uint64_t kSecond = 1'000'000'000ull;

Frame low_excess(float db) {
    Frame f;
    for (int b = 1; b <= 2; ++b) f.excess[static_cast<std::size_t>(b)] = db;
    return f;
}

int capability_is_data() {
    CHECK(finisher_tips_capable(tips_rig::finisher_like("urn:anything", "Anything", false)));
    api::PluginInfo no_width = tips_rig::finisher_like("urn:x", "X", true);
    no_width.meters.erase(no_width.meters.begin() + 4);
    CHECK(!finisher_tips_capable(no_width));
    api::PluginInfo short_curve = tips_rig::finisher_like("urn:y", "Y", true);
    short_curve.curves[1].points = 16;
    CHECK(!finisher_tips_capable(short_curve));
    CHECK(!finisher_tips_capable(api::testing::fake_trim_plugin()));  // a trim, but not a Finisher
    return 0;
}

int blame_reaches_the_track() {
    Rig r;
    const model::Id master = r.add(r.master_strip(), r.master_plugin);
    const model::Id bass = r.add(1, r.track_plugin, 2);
    CHECK(master != 0 && bass != 0);
    // The bass track uses the Bass profile (index 3 of the track set).
    std::string why;
    CHECK(r.inserts.param_begin(bass, why) && r.inserts.param_set(bass, "profile", 3.0f, why) &&
          r.inserts.param_end(why));
    const uint64_t now = 10 * kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(master, low_excess(2.7f)), now);
    r.inserts.set_telemetry(tips_rig::telemetry(bass, low_excess(3.0f)), now);

    const auto sources = collect_finisher_sources(r.inserts, now);
    CHECK(sources.size() == 2);
    CHECK(!sources[0].on_master && sources[0].strip == 1 && sources[0].slot == 2 && sources[0].profile_index == 3);
    CHECK(sources[1].on_master && sources[1].master_variant && sources[1].strip == r.master_strip());
    const std::string bass_name = r.inserts.strip_name(1);

    const auto pt = finisher_tip_rows(sources, true);
    CHECK(!pt.empty());
    std::printf("pt: %s\n", qPrintable(pt[0].text));
    CHECK(pt[0].rule == "low_excess" && pt[0].target == QString::fromStdString(bass_name));
    CHECK(pt[0].text.contains(QStringLiteral("domina 60")) && pt[0].text.contains(QStringLiteral("reduza cerca de 2 dB")));
    CHECK(pt[0].strip == 1 && pt[0].slot == 2 && !pt[0].on_master && pt[0].amount_db == 2.0);
    const auto en = finisher_tip_rows(sources, false);
    std::printf("en: %s\n", qPrintable(en[0].text));
    CHECK(en[0].text.contains(QStringLiteral("dominates 60-150 Hz: reduce it about 2 dB")));

    // Without the track's evidence the tip is about the mix, on the Master.
    r.inserts.set_telemetry(tips_rig::telemetry(bass, Frame{}, 2), now);
    const auto mix = finisher_tip_rows(collect_finisher_sources(r.inserts, now), false);
    CHECK(!mix.empty() && mix[0].rule == "low_excess" && mix[0].on_master && mix[0].target == "Master");
    CHECK(mix[0].strip == r.master_strip() && mix[0].slot == 0);
    return 0;
}

// A plug-in without a `sat` meter (the Finisher since ADR-0356): the share
// at Range is counted by the host from `applied` and its `range` parameter,
// a band counting from Range minus 0.05 dB, either sign; a plug-in that
// still publishes `sat` is read as before.
int at_range_is_derived_from_the_applied_curve() {
    Rig r;
    const model::Id ins = r.add(r.master_strip(), r.no_sat_plugin);
    CHECK(ins != 0);  // range is at its default, 4 dB
    Frame f;
    f.applied[3] = 4.0f;    // at Range
    f.applied[4] = -4.0f;   // at Range, the other way
    f.applied[5] = 3.96f;   // inside the 0.05 dB margin
    f.applied[6] = 3.9f;    // just short of it
    f.applied[7] = 2.0f;
    const uint64_t now = 10 * kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(ins, f), now);
    auto sources = collect_finisher_sources(r.inserts, now);
    CHECK(sources.size() == 1);
    std::printf("applied at range: sat_percent %.2f (3 of 24 bands)\n", sources[0].sat_percent);
    CHECK(std::fabs(sources[0].sat_percent - 100.0 * 3.0 / 24.0) < 1e-6);
    // Range moved to 2 dB: the band at 2.0 joins, the others (above it) too.
    std::string why;
    CHECK(r.inserts.param_begin(ins, why) && r.inserts.param_set(ins, "range", 2.0f, why) && r.inserts.param_end(why));
    r.inserts.set_telemetry(tips_rig::telemetry(ins, f, 2), now + 1);
    sources = collect_finisher_sources(r.inserts, now + 1);
    CHECK(sources.size() == 1 && std::fabs(sources[0].sat_percent - 100.0 * 5.0 / 24.0) < 1e-6);
    // The old plug-in's own meter still wins.
    Rig old;
    const model::Id legacy = old.add(old.master_strip(), old.master_plugin);
    Frame g;
    g.sat = 37.5f;
    old.inserts.set_telemetry(tips_rig::telemetry(legacy, g), now);
    const auto from_meter = collect_finisher_sources(old.inserts, now);
    CHECK(from_meter.size() == 1 && from_meter[0].sat_percent == 37.5);
    return 0;
}

int tracks_alone_and_stale_frames() {
    Rig r;
    const model::Id guitar = r.add(0, r.track_plugin);
    CHECK(guitar != 0);
    std::string why;
    CHECK(r.inserts.param_begin(guitar, why) && r.inserts.param_set(guitar, "profile", 1.0f, why) &&
          r.inserts.param_end(why));  // Electric guitar
    Frame muffled;
    for (int b = 16; b <= 21; ++b) muffled.excess[static_cast<std::size_t>(b)] = -2.7f;
    const uint64_t now = 5 * kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(guitar, muffled), now);
    const auto rows = finisher_tip_rows(collect_finisher_sources(r.inserts, now), true);
    CHECK(!rows.empty());
    std::printf("pt: %s\n", qPrintable(rows[0].text));
    CHECK(rows[0].rule == "track_muffled" && rows[0].text.contains(QStringLiteral("abafado acima de 4 kHz")));
    CHECK(rows[0].strip == 0);
    // Two seconds later nothing new came: the frame is stale and not read.
    CHECK(collect_finisher_sources(r.inserts, now + 2 * kSecond).empty());
    // An insert whose plug-in does not publish what the tips read is never a
    // source, whatever telemetry it sends.
    Rig other;
    const model::Id plain = other.add(0, other.plain_plugin);
    CHECK(plain != 0);
    other.inserts.set_telemetry(tips_rig::telemetry(plain, Frame{}), now);
    CHECK(collect_finisher_sources(other.inserts, now).empty());
    return 0;
}

int throttle_hold_language_and_show() {
    Rig r;
    const model::Id master = r.add(r.master_strip(), r.master_plugin);
    CHECK(master != 0);
    FinisherTipsController c(r.inserts);
    c.setLanguage(QStringLiteral("en"));
    QSignalSpy changed(&c, &FinisherTipsController::changed);
    QSignalSpy show(&c, &FinisherTipsController::showRequested);
    uint64_t now = 20 * kSecond;
    CHECK(c.refresh(now) && !c.available() && c.count() == 0);  // no telemetry yet

    Frame narrow;
    narrow.width = -22.0f;
    r.inserts.set_telemetry(tips_rig::telemetry(master, narrow, 1), now);
    CHECK(!c.refresh(now + 100'000'000ull));  // too soon: nothing recomputed
    CHECK(c.count() == 0);
    now += FinisherTipsController::kMinIntervalNs;
    CHECK(c.refresh(now) && c.available() && c.count() == 1);
    QVariantMap tip = c.tips().at(0).toMap();
    CHECK(tip.value("rule").toString() == "narrow" && tip.value("target").toString() == "Master");
    CHECK(tip.value("text").toString().startsWith("The mix is narrow"));
    CHECK(!tip.value("hasAmount").toBool());  // a width tip proposes no dB figure
    CHECK(c.title() == "Finisher tips" && c.showLabel() == "Show");

    c.setLanguage(QStringLiteral("pt-BR"));
    now += FinisherTipsController::kMinIntervalNs;
    r.inserts.set_telemetry(tips_rig::telemetry(master, narrow, 2), now);
    CHECK(c.refresh(now) && c.count() == 1);
    CHECK(c.tips().at(0).toMap().value("text").toString().contains(QStringLiteral("estreita")));
    CHECK(c.title() == "Dicas do Finisher" && c.showLabel() == "Mostrar" && c.language() == "pt");

    // Show: the Master is not a track.
    c.show(0);
    CHECK(show.count() == 1);
    CHECK(show.at(0).at(0).toInt() == r.master_strip() && show.at(0).at(1).toInt() == 0 && !show.at(0).at(2).toBool());
    c.show(7);  // no such row
    CHECK(show.count() == 1);

    // The problem goes away: the row is held, then dropped.
    now += kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(master, Frame{}, 3), now);
    CHECK(c.refresh(now) && c.count() == 1);  // held
    now += FinisherTipsController::kHoldNs;
    r.inserts.set_telemetry(tips_rig::telemetry(master, Frame{}, 4), now);
    CHECK(c.refresh(now) && c.count() == 0 && c.available());
    // An unchanged list does not signal.
    const int before = changed.count();
    now += kSecond;
    r.inserts.set_telemetry(tips_rig::telemetry(master, Frame{}, 5), now);
    CHECK(c.refresh(now) && changed.count() == before);
    // Expanded is the operator's, kept across refreshes.
    c.setExpanded(true);
    CHECK(c.expanded());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    int r = 0;
    r = r != 0 ? r : capability_is_data();
    r = r != 0 ? r : blame_reaches_the_track();
    r = r != 0 ? r : at_range_is_derived_from_the_applied_curve();
    r = r != 0 ? r : tracks_alone_and_stale_frames();
    r = r != 0 ? r : throttle_hold_language_and_show();
    if (r == 0) std::printf("test_ui_finisher_tips: pass\n");
    return r;
}
