// SPDX-License-Identifier: GPL-3.0-or-later
//
// A known interface's channels by the labels on its panel (owner bug: a
// UMC1820 with an ADAT expansion listed "In 11".."In 18", not "ADAT 1".."ADAT
// 8"). The default name of an input or output follows the device the engine
// reports in use (common/base sonora/device_channels.h); an operator's rename
// wins; an unknown device, or a channel past the table, keeps "In N" /
// "Out N". Pairs read as one range within a group, joined across groups.
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QVariantMap>
#include <cstdio>
#include <string>

#include "channel_names.h"
#include "io_names.h"
#include "io_setup_model.h"
#include "new_tracks_spec.h"
#include "peak_source.h"
#include "session_model.h"
#include "timeline_document.h"

using namespace sonora;
using namespace sonora::ui;

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

const std::string kUmc = "UMC1820 Multichannel";

int umc1820_capture_has_eighteen_labels() {
    const char* want[] = {"Mic/Line 1", "Mic/Line 2", "Mic/Line 3", "Mic/Line 4", "Mic/Line 5",
                          "Mic/Line 6", "Mic/Line 7", "Mic/Line 8", "S/PDIF L",   "S/PDIF R",
                          "ADAT 1",     "ADAT 2",     "ADAT 3",     "ADAT 4",     "ADAT 5",
                          "ADAT 6",     "ADAT 7",     "ADAT 8"};
    for (std::size_t i = 0; i < 18; ++i) CHECK(default_io_name(IoSide::Input, i, kUmc) == want[i]);
    // Past the table: the number.
    CHECK(default_io_name(IoSide::Input, 18, kUmc) == "In 19");
    return 0;
}

int umc1820_playback_has_twenty_labels() {
    for (std::size_t i = 0; i < 10; ++i) {
        CHECK(default_io_name(IoSide::Output, i, kUmc) == "Out " + std::to_string(i + 1));
    }
    CHECK(default_io_name(IoSide::Output, 10, kUmc) == "S/PDIF L");
    CHECK(default_io_name(IoSide::Output, 11, kUmc) == "S/PDIF R");
    for (std::size_t i = 12; i < 20; ++i) {
        CHECK(default_io_name(IoSide::Output, i, kUmc) == "ADAT " + std::to_string(i - 11));
    }
    CHECK(default_io_name(IoSide::Output, 20, kUmc) == "Out 21");
    return 0;
}

int an_unknown_device_keeps_the_numbers() {
    CHECK(default_io_name(IoSide::Input, 10, "Built-in Audio") == "In 11");
    CHECK(default_io_name(IoSide::Input, 10) == "In 11");
    CHECK(default_io_name(IoSide::Output, 12, "") == "Out 13");
    CHECK(default_pair_name(IoSide::Input, 2, "Built-in Audio") == "In 3-4");
    CHECK(input_label(2, 2) == "In 3-4");
    CHECK(input_label(4, 1, "Built-in Audio") == "In 5");
    return 0;
}

int pairs_read_as_a_range_within_a_group() {
    CHECK(default_pair_name(IoSide::Input, 0, kUmc) == "Mic/Line 1-2");
    CHECK(default_pair_name(IoSide::Input, 8, kUmc) == "S/PDIF L-R");
    CHECK(default_pair_name(IoSide::Input, 10, kUmc) == "ADAT 1-2");
    CHECK(default_pair_name(IoSide::Input, 16, kUmc) == "ADAT 7-8");
    // Across groups, both labels.
    CHECK(default_pair_name(IoSide::Input, 7, kUmc) == "Mic/Line 8 + S/PDIF L");
    CHECK(default_pair_name(IoSide::Input, 9, kUmc) == "S/PDIF R + ADAT 1");
    CHECK(default_pair_name(IoSide::Output, 10, kUmc) == "S/PDIF L-R");
    CHECK(default_pair_name(IoSide::Output, 12, kUmc) == "ADAT 1-2");
    CHECK(default_pair_name(IoSide::Output, 9, kUmc) == "Out 10 + S/PDIF L");
    // New Tracks names the input its rows take the same way.
    CHECK(input_label(10, 2, kUmc) == "ADAT 1-2");
    CHECK(input_label(8, 1, kUmc) == "S/PDIF L");
    NewTracksSpec spec;
    std::string why;
    CHECK(parse_new_tracks_spec("1:stereo:aux:master::i10", spec, why));
    CHECK(!check_new_tracks_inputs(spec, 18, why, kUmc));
    CHECK(why.find("not from ADAT 1-2") != std::string::npos);
    return 0;
}

int a_rename_wins_over_the_label() {
    IoNames n;
    CHECK(n.name(IoSide::Input, 10, kUmc) == "ADAT 1");
    CHECK(n.problem(IoSide::Input, 10, 18, "Snare", kUmc).empty());
    n.set(IoSide::Input, 10, "Snare", kUmc);
    CHECK(n.renamed(IoSide::Input, 10));
    CHECK(n.name(IoSide::Input, 10, kUmc) == "Snare");
    // The device's label is that channel's default: setting it back forgets the rename.
    n.set(IoSide::Input, 10, "ADAT 1", kUmc);
    CHECK(!n.renamed(IoSide::Input, 10));
    // Another input may not take a label one already shows; the refusal names it by number.
    const std::string why = n.problem(IoSide::Input, 0, 18, "ADAT 2", kUmc);
    CHECK(why.find("In 12 is already called \"ADAT 2\"") != std::string::npos);
    return 0;
}

// --- the I/O Setup window, on a document of its own -----------------------------

struct Local {
    ModelDocument doc{make_empty_session(2, 48000)};
    SyntheticPeakSource peaks{48000, 120.0};
    SessionModel session{doc, peaks, true};
    IoSetupModel io{doc, session};
    int inputs = 18;
    int outputs = 20;
    std::string device = kUmc;
    QTemporaryDir dir;

    Local() {
        io.setEngine([this]() { return inputs; }, [this]() { return outputs; }, []() { return false; },
                     [](int) { return false; });
        io.setDevice([this]() { return device; });
        io.setNamesFile(io_names_path(dir.path().toStdString()));
    }
    QString input(int i) const { return io.inputs()[i].toMap()[QStringLiteral("name")].toString(); }
    QString output(int i) const { return io.outputs()[i].toMap()[QStringLiteral("name")].toString(); }
};

int io_setup_lists_the_device_labels() {
    Local l;
    CHECK(l.io.inputs().size() == 18);
    CHECK(l.input(0) == QStringLiteral("Mic/Line 1"));
    CHECK(l.input(9) == QStringLiteral("S/PDIF R"));
    CHECK(l.input(10) == QStringLiteral("ADAT 1"));
    CHECK(l.input(17) == QStringLiteral("ADAT 8"));
    CHECK(l.io.outputs().size() == 20);
    CHECK(l.output(11) == QStringLiteral("S/PDIF R"));
    CHECK(l.output(19) == QStringLiteral("ADAT 8"));
    // The picker's stereo entries and a track's input button.
    CHECK(l.io.inputLabel(10, 2) == QStringLiteral("ADAT 1-2"));
    CHECK(l.io.inputLabel(7, 2) == QStringLiteral("Mic/Line 8 + S/PDIF L"));
    CHECK(l.io.inputLabel(12, 1) == QStringLiteral("ADAT 3"));
    // A rename wins, in the list and in a pair.
    CHECK(l.io.renameInput(10, QStringLiteral("Kick")));
    CHECK(l.input(10) == QStringLiteral("Kick"));
    CHECK(l.io.inputLabel(10, 2) == QStringLiteral("Kick + ADAT 2"));
    // An empty name gives the device's label back.
    CHECK(l.io.renameInput(10, QString()));
    CHECK(l.input(10) == QStringLiteral("ADAT 1"));
    return 0;
}

int the_labels_follow_the_device() {
    Local l;
    // Without the ADAT expansion the UMC1820 has 10 in / 12 out; the first labels hold.
    l.inputs = 10;
    l.outputs = 12;
    l.io.refresh();
    CHECK(l.io.inputs().size() == 10);
    CHECK(l.input(7) == QStringLiteral("Mic/Line 8"));
    CHECK(l.input(9) == QStringLiteral("S/PDIF R"));
    CHECK(l.output(11) == QStringLiteral("S/PDIF R"));
    // Another device, or none running: the numbers.
    l.device = "Built-in Audio Analog Stereo";
    l.io.refresh();
    CHECK(l.input(9) == QStringLiteral("In 10"));
    CHECK(l.io.inputLabel(8, 2) == QStringLiteral("In 9-10"));
    l.device.clear();
    l.io.refresh();
    CHECK(l.output(11) == QStringLiteral("Out 12"));
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    if (umc1820_capture_has_eighteen_labels() != 0) return 1;
    if (umc1820_playback_has_twenty_labels() != 0) return 1;
    if (an_unknown_device_keeps_the_numbers() != 0) return 1;
    if (pairs_read_as_a_range_within_a_group() != 0) return 1;
    if (a_rename_wins_over_the_label() != 0) return 1;
    if (io_setup_lists_the_device_labels() != 0) return 1;
    if (the_labels_follow_the_device() != 0) return 1;
    std::printf("device channel names: ok\n");
    return 0;
}
