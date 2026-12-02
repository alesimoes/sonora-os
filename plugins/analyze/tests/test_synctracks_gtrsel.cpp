// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sync Tracks, guitars, revision 2 (brain/research/sync-tracks-guitar.md
// section 0): G12, the compression selector (0.3) on every synthetic
// material, with every unit it leaves out detected byte for byte as before;
// M-G13, where the clean detector's false onsets on a held high-gain chord
// lie against the level. With SONORA_GTR_REAL naming a directory of rendered
// real tracks (list.tsv: name, group, raw float32 file; never in the tree),
// the same table on real audio, and `consistency` / `tight` (0.6, 0.9) per
// detector variant on its same-source pair.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "sync_gtr.h"
#include "sync_scenes.h"
#include "synctracks/guitar_unit.h"

using namespace sync_test;
using namespace sync_gtr;

namespace {

Notes every(const Notes& n, std::size_t k) {
    Notes o;
    for (std::size_t i = 0; i < n.size(); i += k) o.push_back(n[i]);
    return o;
}

std::vector<float> high(const GtrPart& p, double s, std::uint64_t seed) { return high_gain(p, s, seed); }
std::vector<float> clean(const GtrPart& p, double s, std::uint64_t seed) {
    AmpOptions o;
    o.gain = 2.0;
    return amp(gtr_di(p, s, seed), o);
}

bool same(const std::vector<Onset>& a, const std::vector<Onset>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].peak != b[i].peak || a[i].start != b[i].start || a[i].end != b[i].end || a[i].strength != b[i].strength ||
            a[i].sigma != b[i].sigma || a[i].transient != b[i].transient || a[i].high_band != b[i].high_band ||
            a[i].added != b[i].added || a[i].chord_change != b[i].chord_change || a[i].after_gap != b[i].after_gap)
            return false;
    return true;
}

Compression figures(const std::vector<float>& x) {
    const std::vector<const std::vector<float>*> m{&x};
    return compression(level_curve(m, kRate), m, kRate, true);
}

enum class Want { low, high, any };

void g12() {
    std::printf("G12: the selector s_u = P50(L) - P95(L); non-compressed <= -8 dB, compressed >= -4 dB (00.2: 2 dB each side of -6)\n");
    const Scene sc = make_scene();
    const Notes e = at_fractions(sc.beats, {0.0, 0.5}, 1);
    struct Row {
        const char* name;
        Want want;
        std::vector<float> x;
    };
    std::vector<Row> rows;
    rows.push_back({"click", Want::low, render_notes(Material::click, e, sc.seconds, 3)});
    rows.push_back({"burst", Want::low, render_notes(Material::burst, e, sc.seconds, 3)});
    rows.push_back({"kit", Want::low, sc.ref});
    rows.push_back({"bass pluck", Want::any, render_notes(Material::bass, quarters(sc.beats), sc.seconds, 3, true)});
    rows.push_back({"bass soft", Want::any, render_notes(Material::bass, quarters(sc.beats), sc.seconds, 3, false)});
    rows.push_back({"old guitar pick", Want::any, render_notes(Material::guitar, every(e, 4), sc.seconds, 3, true)});
    {
        auto x = silence(sc.seconds);
        pad(x);
        rows.push_back({"pad", Want::any, x});
    }
    rows.push_back({"gtr DI chugs", Want::low, gtr_di(chugs(e, 4), sc.seconds, 4)});
    rows.push_back({"gtr clean chugs", Want::low, clean(chugs(e, 4), sc.seconds, 4)});
    rows.push_back({"gtr clean strums", Want::low, clean(chords(every(e, 4), false, 20.0, 6), sc.seconds, 6)});
    rows.push_back({"gtr high chugs", Want::high, high(chugs(e, 4), sc.seconds, 4)});
    rows.push_back({"gtr high power riff", Want::high, high(chords(e, true, 0.0, 5, true, 0.0), sc.seconds, 5)});
    rows.push_back({"gtr high riff release", Want::high, high(chords(e, true, 0.0, 5), sc.seconds, 5)});
    rows.push_back({"gtr high strums", Want::high, high(chords(every(e, 4), false, 20.0, 6), sc.seconds, 6)});
    for (const auto& r : rows) {
        const Compression c = figures(r.x);
        std::vector<Onset> a, b;
        detect_onsets({r.x}, kRate, nullptr, a);
        detect_onsets_clean({r.x}, kRate, b);
        const bool ident = same(a, b);
        std::printf("    %-22s s_u %6.2f dB  low_u %.2f  %5.1f s  %-10s onsets %3zu  %s\n", r.name, c.s_db, c.low, c.seconds,
                    c.compressed ? "compressed" : "-", a.size(), ident ? "identical" : "repaired");
        if (r.want == Want::low) CHECK(c.s_db <= -8.0);
        if (r.want == Want::high) CHECK(c.s_db >= -4.0);
        if (!c.compressed) CHECK(ident);
    }
}

// M-G13: the clean detector's onsets on one held high-gain strum, against
// the 10 ms level over the idle floor, for the generator before (hum -55,
// hiss -75 at the DI) and after (0.7) its correction.
void m_g13() {
    std::printf("M-G13: false onsets on a held high-gain E chord against the level\n");
    GtrPart p;
    Rng r(9);
    strum(p, open_grip(0), std::int64_t(0.5 * kRate), frames(20.0), true, 0.8, false, r);
    for (int corrected = 0; corrected < 2; ++corrected) {
        const auto x = corrected ? high(p, 16.0, 7) : amp(gtr_di(p, 16.0, 7), AmpOptions{});
        const std::vector<const std::vector<float>*> m{&x};
        const LevelCurve lc = level_curve(m, kRate);
        const Activity act = activity_of(lc);
        std::vector<Onset> on, rep;
        detect_onsets_clean({x}, kRate, on);
        GuitarRepairs only_idle;
        only_idle.first_string = only_idle.chroma = only_idle.support = false;
        only_idle.force = 1;
        detect_onsets({x}, kRate, nullptr, rep, only_idle);
        GuitarRepairs with_support = only_idle;
        with_support.support = true;
        std::vector<Onset> sup;
        detect_onsets({x}, kRate, nullptr, sup, with_support);
        // Bands of the level over the floor F at each false onset.
        std::size_t band[5] = {0, 0, 0, 0, 0};
        double first_at = -1.0, first_db = 0.0;
        for (const Onset& o : on) {
            if (std::fabs(o.peak - 0.5 * kRate) <= frames(30.0)) continue;
            const std::size_t k = std::min(lc.db.size() - 1, std::size_t(o.peak / lc.hop));
            const double over = lc.db[k] - act.floor;
            band[over < 6 ? 0 : over < 12 ? 1 : over < 20 ? 2 : over < 30 ? 3 : 4]++;
            if (first_at < 0.0) first_at = o.peak / kRate, first_db = over;
        }
        std::printf("    %s: %zu onsets; floor %.1f dB, P90 %.1f dB (%s); false onsets by level over the floor: <6 %zu, 6-12 %zu, "
                    "12-20 %zu, 20-30 %zu, >=30 %zu; first at %.2f s (%.1f dB over); after repair 1: %zu, with support: %zu\n",
                    corrected ? "corrected generator" : "old generator", on.size(), act.floor, act.p90,
                    act.trusted ? "trusted" : "untrusted", band[0], band[1], band[2], band[3], band[4], first_at, first_db,
                    rep.size(), sup.size());  // 0.8 G1f: at most one head beyond the strum
    }
}

// ---- real tracks (SONORA_GTR_REAL) ----

struct Track {
    std::string name, group;
    std::vector<float> x;
};

std::vector<Track> load_real(const std::string& dir) {
    std::vector<Track> out;
    std::ifstream list(dir + "/list.tsv");
    std::string line;
    while (std::getline(list, line)) {
        std::istringstream ss(line);
        Track t;
        std::string file;
        std::getline(ss, t.name, '\t');
        std::getline(ss, t.group, '\t');
        std::getline(ss, file, '\t');
        std::ifstream f(dir + "/" + file, std::ios::binary | std::ios::ate);
        const std::streamsize bytes = f.tellg();
        f.seekg(0);
        t.x.resize(std::size_t(bytes) / sizeof(float));
        f.read(reinterpret_cast<char*>(t.x.data()), std::streamsize(t.x.size() * sizeof(float)));
        out.push_back(std::move(t));
    }
    return out;
}

std::vector<double> strong_peaks(const std::vector<Onset>& v) {
    std::vector<double> p;
    for (const Onset& o : v)
        if (o.strength >= kStrongOnset) p.push_back(o.peak);
    return p;
}

// Mutually nearest heads within 30 ms; pairs within 1 ms of their median.
struct PairFigures {
    std::size_t na = 0, nb = 0, paired = 0, core = 0;
    double median_ms = 0.0;
};
PairFigures pair_figures(const std::vector<double>& a, const std::vector<double>& b) {
    PairFigures f;
    f.na = a.size(), f.nb = b.size();
    const auto nearest = [](const std::vector<double>& v, double t) {
        std::size_t best = v.size();
        for (std::size_t i = 0; i < v.size(); ++i)
            if (best == v.size() || std::fabs(v[i] - t) < std::fabs(v[best] - t)) best = i;
        return best;
    };
    std::vector<double> d;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const std::size_t j = nearest(b, a[i]);
        if (j == b.size() || std::fabs(b[j] - a[i]) > frames(30.0) || nearest(a, b[j]) != i) continue;
        d.push_back(b[j] - a[i]);
    }
    f.paired = d.size();
    if (d.empty()) return f;
    std::vector<double> s(d);
    std::nth_element(s.begin(), s.begin() + std::ptrdiff_t(s.size() / 2), s.end());
    const double m = s[s.size() / 2];
    f.median_ms = ms(m);
    for (double v : d) f.core += std::fabs(v - m) <= frames(1.0);
    return f;
}

std::vector<float> slice(const std::vector<float>& x, double from_s, double to_s) {
    const std::size_t a = std::min(x.size(), std::size_t(from_s * kRate)), b = std::min(x.size(), std::size_t(to_s * kRate));
    return std::vector<float>(x.begin() + std::ptrdiff_t(a), x.begin() + std::ptrdiff_t(b));
}

void real(const std::string& dir) {
    const std::vector<Track> tracks = load_real(dir);
    std::printf("Real tracks (%zu): s_u and low_u over the whole timeline\n", tracks.size());
    for (const Track& t : tracks) {
        const Compression c = figures(t.x);
        std::printf("    %-18s %-15s s_u %6.2f dB  low_u %.2f  %6.1f s  %s\n", t.name.c_str(), t.group.c_str(), c.s_db, c.low,
                    c.seconds, c.compressed ? "compressed" : "-");
    }
    struct Variant {
        const char* name;
        bool clean, idle, support, first, chroma;
    };
    const Variant vars[] = {{"existing detector", true, false, false, false, false},
                            {"repair 1 (idle)", false, true, false, false, false},
                            {"repair 1 + support", false, true, true, false, false},
                            {"repair 1 + support + 3 (first string)", false, true, true, true, false},
                            {"repair 1 + support + 2 (chroma)", false, true, true, false, true},
                            {"all", false, true, true, true, true}};
    const double from = 30.0, to = 90.0;
    std::vector<const Track*> gtr;
    for (const Track& t : tracks)
        if (t.group == "guitar") gtr.push_back(&t);
    std::printf("Real guitars, %.0f to %.0f s: consistency (same-source pair) and tight per detector variant\n", from, to);
    for (const Variant& v : vars) {
        std::vector<std::vector<double>> heads;
        for (const Track* t : gtr) {
            const auto x = slice(t->x, from, to);
            std::vector<Onset> on;
            if (v.clean) {
                detect_onsets_clean({x}, kRate, on);
            } else {
                GuitarRepairs w;
                w.idle = v.idle, w.support = v.support, w.first_string = v.first, w.chroma = v.chroma, w.force = 1;
                detect_onsets({x}, kRate, nullptr, on, w);
            }
            heads.push_back(strong_peaks(on));
        }
        std::printf("  %s\n", v.name);
        for (std::size_t i = 0; i < gtr.size(); ++i)
            for (std::size_t j = i + 1; j < gtr.size(); ++j) {
                const PairFigures f = pair_figures(heads[i], heads[j]);
                if (f.na == 0 || f.nb == 0) continue;
                // 00.6: consistency split by kind. Repair 2 is off, so every
                // head is a detector onset: consistency_attack is the 1 ms
                // core, consistency_added has no heads, existence pairs at 30 ms.
                const double cons = double(f.core) / double(std::max(f.na, f.nb));
                const double exist = double(f.paired) / double(std::max(f.na, f.nb));
                const double tight = double(f.core) / double(std::min(f.na, f.nb));
                const bool key = gtr[i]->name == "Guit L" && (gtr[j]->name == "Guit L 2" || gtr[j]->name == "Guit R 2");
                const bool rpair = gtr[i]->name == "Guit R" && gtr[j]->name == "Guit R 2";
                if (!key && !rpair && tight < 0.25) continue;  // the pairs under test, and any other candidate
                if (!key && !rpair && tight >= 0.99) continue; // copies (a .dup of a track) say nothing
                std::printf("    %-14s / %-14s n %3zu / %3zu  paired %3zu  median %+6.2f ms  core %3zu  consistency_attack %.2f  "
                            "existence %.2f  tight %.2f\n",
                            gtr[i]->name.c_str(), gtr[j]->name.c_str(), f.na, f.nb, f.paired, f.median_ms, f.core, cons, exist, tight);
            }
    }
}

}  // namespace

int main() {
    g12();
    m_g13();
    if (const char* dir = std::getenv("SONORA_GTR_REAL")) real(dir);
    return finish("analyze_synctracks_gtrsel");
}
