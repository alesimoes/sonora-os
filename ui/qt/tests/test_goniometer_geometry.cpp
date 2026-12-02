// SPDX-License-Identifier: GPL-3.0-or-later
//
// The goniometer geometry (ADR-0354) on known signals:
//   mono          a vertical line (x = 0)
//   left only     a line at 45 degrees leaning left (x = -y)
//   right only    a line at 45 degrees leaning right (x = y)
//   out of phase  a horizontal line (y = 0)
//   noise         a cloud, as wide as it is high
// and the persistence (decay by time passed, not by frames), the auto scale,
// the ring capacity and the refusal of a non-finite pair.
#include <cmath>
#include <cstdio>

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

[[maybe_unused]] static bool approx(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

#include <algorithm>
#include <cstdint>
#include <vector>

#include "loudness/goniometer_geometry.h"

using namespace sonora::ui;

namespace {

constexpr double kPi = 3.14159265358979323846;

std::vector<ScopePair> sine(int n, float left_gain, float right_gain, float amp = 0.5f) {
    std::vector<ScopePair> v;
    for (int k = 0; k < n; ++k) {
        const float s = amp * static_cast<float>(std::sin(2.0 * kPi * k / 64.0));
        v.push_back({s * left_gain, s * right_gain});
    }
    return v;
}

std::vector<GonioDot> shown(const GoniometerGeometry& g) {
    std::vector<GonioDot> d;
    g.fill(d);
    return d;
}

double spread(const std::vector<GonioDot>& dots, bool x_axis) {
    double sum = 0, sq = 0;
    for (const GonioDot& d : dots) {
        const double v = x_axis ? d.x : d.y;
        sum += v;
        sq += v * v;
    }
    const double n = static_cast<double>(dots.size());
    return std::sqrt(sq / n - (sum / n) * (sum / n));
}

}  // namespace

int main() {
    // The rotation itself.
    const GonioPoint l = GoniometerGeometry::rotate({1.0f, 0.0f});
    CHECK(approx(l.x, -0.70710678, 1e-6) && approx(l.y, 0.70710678, 1e-6));
    const GonioPoint r = GoniometerGeometry::rotate({0.0f, 1.0f});
    CHECK(approx(r.x, 0.70710678, 1e-6) && approx(r.y, 0.70710678, 1e-6));

    // Mono: a vertical line.
    {
        GoniometerGeometry g;
        const auto p = sine(512, 1.0f, 1.0f);
        g.add(p.data(), p.size());
        const auto d = shown(g);
        CHECK(!d.empty());
        double max_x = 0, max_y = 0;
        for (const GonioDot& k : d) {
            max_x = std::max(max_x, std::fabs(static_cast<double>(k.x)));
            max_y = std::max(max_y, std::fabs(static_cast<double>(k.y)));
        }
        CHECK(max_x < 1e-5);
        CHECK(max_y > 0.5);
    }
    // Left only: x = -y. Right only: x = y.
    {
        GoniometerGeometry g;
        const auto p = sine(512, 1.0f, 0.0f);
        g.add(p.data(), p.size());
        for (const GonioDot& k : shown(g)) CHECK(approx(k.x + k.y, 0.0, 1e-5));
        GoniometerGeometry h;
        const auto q = sine(512, 0.0f, 1.0f);
        h.add(q.data(), q.size());
        const auto d = shown(h);
        CHECK(!d.empty());
        double max_y = 0;
        for (const GonioDot& k : d) {
            CHECK(approx(k.x - k.y, 0.0, 1e-5));
            max_y = std::max(max_y, std::fabs(static_cast<double>(k.y)));
        }
        CHECK(max_y > 0.5);
    }
    // Out of phase: a horizontal line.
    {
        GoniometerGeometry g;
        const auto p = sine(512, 1.0f, -1.0f);
        g.add(p.data(), p.size());
        const auto d = shown(g);
        double max_x = 0;
        for (const GonioDot& k : d) {
            CHECK(approx(k.y, 0.0, 1e-5));
            max_x = std::max(max_x, std::fabs(static_cast<double>(k.x)));
        }
        CHECK(max_x > 0.5);
    }
    // Uncorrelated noise: a cloud, both axes' spread within 30% of each other.
    {
        GoniometerGeometry g;
        uint32_t state = 12345u;
        auto next = [&state]() {
            state = state * 1664525u + 1013904223u;
            return static_cast<float>((state >> 8) & 0xFFFF) / 32768.0f - 1.0f;
        };
        std::vector<ScopePair> p;
        for (int i = 0; i < 4096; ++i) {
            const float a = next();
            const float b = next();
            p.push_back({a, b});
        }
        g.add(p.data(), p.size());
        const auto d = shown(g);
        const double sx = spread(d, true), sy = spread(d, false);
        CHECK(sx > 0.1 && sy > 0.1);
        CHECK(std::fabs(sx - sy) / std::max(sx, sy) < 0.3);
    }
    // Auto scale: a quiet source fills the screen, a loud one stays inside it.
    {
        GoniometerGeometry g;
        const auto quiet = sine(512, 1.0f, 1.0f, 0.05f);
        g.add(quiet.data(), quiet.size());
        double top = 0;
        for (const GonioDot& k : shown(g)) top = std::max(top, std::fabs(static_cast<double>(k.y)));
        CHECK(approx(top, GoniometerGeometry::kHeadroom, 0.01));
        CHECK(g.scale() > 5.0f);
        g.setAutoScale(false);
        g.setFixedScale(1.0f);
        CHECK(approx(g.scale(), 1.0, 1e-6));
        top = 0;
        for (const GonioDot& k : shown(g)) top = std::max(top, std::fabs(static_cast<double>(k.y)));
        CHECK(top < 0.1);
    }
    // Persistence: the brightness falls with the time passed, whatever the frame rate.
    {
        GoniometerGeometry a, b;
        const auto p = sine(64, 1.0f, 1.0f);
        a.add(p.data(), p.size());
        b.add(p.data(), p.size());
        a.advance(250);
        for (int i = 0; i < 25; ++i) b.advance(10);
        const auto da = shown(a), db = shown(b);
        CHECK(!da.empty() && da.size() == db.size());
        CHECK(approx(da[0].level, std::exp(-250.0 / GoniometerGeometry::kDefaultPersistenceMs), 1e-3));
        CHECK(approx(da[0].level, db[0].level, 1e-3));
        a.advance(5000);
        CHECK(a.visibleCount() == 0);
        CHECK(shown(a).empty());
    }
    // Clear forgets everything; the ring keeps its newest dots when overfull.
    {
        GoniometerGeometry g;
        const auto p = sine(7000, 1.0f, 0.3f);
        g.add(p.data(), p.size());
        CHECK(g.visibleCount() == GoniometerGeometry::kCapacity);
        CHECK(shown(g).size() == GoniometerGeometry::kCapacity);
        g.clear();
        CHECK(g.visibleCount() == 0);
        CHECK(shown(g).empty());
    }
    // A non-finite pair leaves no mark and does not poison the scale.
    {
        GoniometerGeometry g;
        const ScopePair bad[2] = {{NAN, 0.0f}, {0.0f, INFINITY}};
        g.add(bad, 2);
        CHECK(g.visibleCount() == 0);
        CHECK(std::isfinite(g.scale()));
    }
    return 0;
}
