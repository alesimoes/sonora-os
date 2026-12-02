// SPDX-License-Identifier: GPL-3.0-or-later
//
// The goniometer's dots (ADR-0354): where a point lands on the plot, that the
// plot is square and centred whatever the item's shape, that intensity is the
// brightness (zero is invisible), that more than kMaxPoints are cut and not an
// error, and that an item that is not live or has no source draws nothing.
#include <QColor>
#include <QGuiApplication>
#include <QSGGeometry>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "goniometer_item.h"

using sonora::ui::GoniometerItem;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }

struct Dots {
    std::vector<QSGGeometry::ColoredPoint2D> v;
    std::vector<quint16> ix;
    int n = 0;
    explicit Dots(const std::vector<float>& xyi, float w = 200, float h = 100, float dot = 4) {
        const int count = static_cast<int>(xyi.size() / 3);
        const int cap = std::max(count, 1);
        v.resize(cap * GoniometerItem::kVerticesPerDot);
        ix.resize(cap * GoniometerItem::kIndicesPerDot);
        n = GoniometerItem::fill_dots(xyi.data(), count, w, h, dot, QColor(255, 255, 255), v.data(), ix.data());
    }
    // The centre of dot i.
    float cx(int i) const { return (v[4 * i].x + v[4 * i + 2].x) / 2; }
    float cy(int i) const { return (v[4 * i].y + v[4 * i + 2].y) / 2; }
};

void a_mono_signal_is_a_vertical_line() {
    // x = 0, y = +-0.5 on a 200 x 100 item: a 100 px square in the middle.
    Dots d({0, 0.5f, 1, 0, -0.5f, 1});
    CHECK(d.n == 2);
    CHECK(near(d.cx(0), 100) && near(d.cx(1), 100));
    // y is up: +0.5 is above the centre (smaller pixel y).
    CHECK(near(d.cy(0), 25) && near(d.cy(1), 75));
}

void the_plot_is_square_whatever_the_item() {
    Dots wide({1, 0, 1}, 400, 100);
    Dots tall({1, 0, 1}, 100, 400);
    CHECK(near(wide.cx(0), 250) && near(wide.cy(0), 50));
    CHECK(near(tall.cx(0), 100) && near(tall.cy(0), 200));
}

void a_dot_has_the_size_asked_and_two_triangles() {
    Dots d({0, 0, 1}, 100, 100, 6);
    CHECK(near(d.v[2].x - d.v[0].x, 6) && near(d.v[2].y - d.v[0].y, 6));
    const quint16 want[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < 6; ++i) CHECK(d.ix[i] == want[i]);
}

void a_second_dot_indexes_its_own_vertices() {
    Dots d({0, 0, 1, 0.5f, 0.5f, 1});
    CHECK(d.ix[6] == 4 && d.ix[7] == 5 && d.ix[8] == 6 && d.ix[11] == 7);
}

void intensity_is_brightness_and_zero_is_invisible() {
    Dots d({0, 0, 1, 0, 0, 0.5f, 0, 0, 0});
    CHECK(d.v[0].a == 255 && d.v[0].r == 255);
    // Premultiplied: half intensity is half of each channel and of alpha.
    CHECK(d.v[4].a >= 126 && d.v[4].a <= 128 && d.v[4].r >= 126 && d.v[4].r <= 128);
    CHECK(d.v[8].a == 0 && d.v[8].r == 0);
}

void points_past_the_plot_are_held_on_its_edge() {
    Dots d({3, -3, 1}, 100, 100);
    CHECK(near(d.cx(0), 100) && near(d.cy(0), 100));
}

void more_than_the_cap_is_cut_not_an_error() {
    std::vector<float> many(3 * (GoniometerItem::kMaxPoints + 500), 0.0f);
    Dots d(many);
    CHECK(d.n == GoniometerItem::kMaxPoints);
}

void a_dead_item_draws_nothing() {
    GoniometerItem item;
    CHECK(item.pointCount() == 0);
    item.setPoints({0, 0.5f, 1});
    CHECK(item.pointCount() == 1);
    // No source: refresh() empties the scope, it does not keep the last frame.
    item.refresh();
    CHECK(item.pointCount() == 0);
    item.setPoints({0, 0.5f, 1});
    item.setLive(false);
    item.refresh();
    CHECK(item.pointCount() == 0);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    a_mono_signal_is_a_vertical_line();
    the_plot_is_square_whatever_the_item();
    a_dot_has_the_size_asked_and_two_triangles();
    a_second_dot_indexes_its_own_vertices();
    intensity_is_brightness_and_zero_is_invisible();
    points_past_the_plot_are_held_on_its_edge();
    more_than_the_cap_is_cut_not_an_error();
    a_dead_item_draws_nothing();
    if (failures == 0) std::printf("test_ui_goniometer_item: all passed\n");
    return failures == 0 ? 0 : 1;
}
