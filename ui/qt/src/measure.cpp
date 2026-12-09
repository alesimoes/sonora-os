// SPDX-License-Identifier: GPL-3.0-or-later
#include "measure.h"

#include <QFile>
#include <QMap>
#include <QQuickWindow>
#include <QTextStream>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>

#include "sonora/platform/thread_cpu.h"

namespace sonora::ui {

namespace {

int64_t mono_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// std::clock() is process CPU time on glibc (CLOCK_PROCESS_CPUTIME_ID), so the
// column is unchanged on the appliance. MSVC's std::clock() is wall time; a
// Windows build would need process CPU behind common/platform too.
int64_t process_cpu_ns() {
    return int64_t(double(std::clock()) * (1e9 / double(CLOCKS_PER_SEC)));
}

// CPU time per thread name. Threads of the same name (llvmpipe's rasteriser
// pool) are summed, so the report says what kind of work cost what.
struct ThreadsCpu {
    bool available = false;
    QString unavailable_reason;
    int64_t resolution_ns = 0;
    QMap<QString, int64_t> by_name;
};

ThreadsCpu threads_cpu_ns() {
    const platform::ThreadCpuTimes t = platform::thread_cpu_times();
    ThreadsCpu out;
    out.available = t.available;
    out.unavailable_reason = QString::fromStdString(t.unavailable_reason);
    out.resolution_ns = t.resolution_ns;
    for (const platform::ThreadCpu& th : t.threads) {
        QString name = QString::fromStdString(th.name);
        // "llvmpipe-3" and "llvmpipe-11" are one pool.
        while (!name.isEmpty() && (name.back().isDigit() || name.back() == QLatin1Char('-'))) {
            name.chop(1);
        }
        out.by_name[name] += th.cpu_ns;
    }
    return out;
}

ThreadsCpu g_threads_at_begin;

struct Pcts {
    double p50 = 0, p99 = 0, max = 0;
    std::size_t n = 0;
};

Pcts percentiles(std::vector<int64_t> v) {
    Pcts p;
    p.n = v.size();
    if (v.empty()) return p;
    std::sort(v.begin(), v.end());
    const auto at = [&v](double q) {
        const std::size_t i = std::min(v.size() - 1, static_cast<std::size_t>(q * double(v.size())));
        return double(v[i]) / 1e6;
    };
    p.p50 = at(0.50);
    p.p99 = at(0.99);
    p.max = double(v.back()) / 1e6;
    return p;
}

QString line(const char* what, const Pcts& p) {
    return QString::asprintf("  %-34s n=%-6zu p50 %7.3f ms   p99 %7.3f ms   max %7.3f ms\n",
                             what, p.n, p.p50, p.p99, p.max);
}

void csv_row(QTextStream& o, const char* what, const Pcts& p) {
    o << what << ',' << p.n << ',' << QString::number(p.p50, 'f', 3) << ',' << QString::number(p.p99, 'f', 3)
      << ',' << QString::number(p.max, 'f', 3) << '\n';
}

// One file per run: percentile rows in ms, then scalar rows as `name,value`.
// The idle acceptance (frames in the interval) and the CPU figure are the
// scalars; neither is a gate, tools/ui-profile.sh only prints them.
void write_csv(const QString& path, const QString& label, int64_t wall_ns, int64_t cpu_ns, std::size_t frames,
               const Pcts& interval, const Pcts& sync, const Pcts& render, const Pcts& tick, uint64_t polishes,
               uint64_t content, uint64_t overlay, uint64_t paints) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        std::fprintf(stderr, "sonora-ui: --measure-csv: cannot write %s\n", qPrintable(path));
        return;
    }
    QTextStream o(&f);
    o << "metric,n,p50_ms,p99_ms,max_ms\n";
    csv_row(o, "frame_interval", interval);
    csv_row(o, "sync", sync);
    csv_row(o, "render", render);
    csv_row(o, "gui_tick", tick);
    o << "scalar,value\n";
    o << "label," << label << '\n';
    o << "wall_s," << QString::number(double(wall_ns) / 1e9, 'f', 3) << '\n';
    o << "frames," << frames << '\n';
    o << "cpu_pct_one_core," << QString::number(100.0 * double(cpu_ns) / double(wall_ns), 'f', 1) << '\n';
    o << "polishes," << polishes << '\n';
    o << "content_rebuilds," << content << '\n';
    o << "overlay_rebuilds," << overlay << '\n';
    o << "paint_updates," << paints << '\n';
}

}  // namespace

FrameMeter::FrameMeter(std::size_t capacity) { samples_.resize(capacity); }

void FrameMeter::attach(QQuickWindow* window) {
    QObject::connect(
        window, &QQuickWindow::beforeSynchronizing, window,
        [this]() { sync_start_ns_ = mono_ns(); }, Qt::DirectConnection);
    QObject::connect(
        window, &QQuickWindow::afterSynchronizing, window,
        [this]() { sync_ns_ = mono_ns() - sync_start_ns_; }, Qt::DirectConnection);
    QObject::connect(
        window, &QQuickWindow::beforeRendering, window,
        [this]() { render_start_ns_ = mono_ns(); }, Qt::DirectConnection);
    QObject::connect(
        window, &QQuickWindow::afterRendering, window,
        [this]() {
            if (!running_.load(std::memory_order_acquire)) return;
            const std::size_t i = count_.load(std::memory_order_relaxed);
            if (i >= samples_.size()) return;
            samples_[i].render_ns = mono_ns() - render_start_ns_;
            samples_[i].sync_ns = sync_ns_;
            samples_[i].swapped_ns = 0;
        },
        Qt::DirectConnection);
    QObject::connect(
        window, &QQuickWindow::frameSwapped, window,
        [this]() {
            if (!running_.load(std::memory_order_acquire)) return;
            const std::size_t i = count_.load(std::memory_order_relaxed);
            if (i >= samples_.size()) return;
            samples_[i].swapped_ns = mono_ns();
            count_.store(i + 1, std::memory_order_release);
        },
        Qt::DirectConnection);
}

void FrameMeter::begin() {
    g_threads_at_begin = threads_cpu_ns();
    const RenderCounters& rc = render_counters();
    polishes_0_ = rc.polishes.load();
    content_0_ = rc.content_rebuilds.load();
    overlay_0_ = rc.overlay_rebuilds.load();
    paints_0_ = rc.paint_updates.load();
    by_class_0_ = rc.by_class;
    begin_wall_ns_ = mono_ns();
    begin_cpu_ns_ = process_cpu_ns();
    count_.store(0, std::memory_order_relaxed);
    running_.store(true, std::memory_order_release);
}

QString FrameMeter::report(const TickStats& ticks, const QString& label, int meters,
                           int meter_hz, const QString& render_path) {
    running_.store(false, std::memory_order_release);
    const int64_t wall = mono_ns() - begin_wall_ns_;
    const int64_t cpu = process_cpu_ns() - begin_cpu_ns_;
    const ThreadsCpu threads_end = threads_cpu_ns();
    const std::size_t n = count_.load(std::memory_order_acquire);

    std::vector<int64_t> render, sync, interval;
    for (std::size_t i = 0; i < n; ++i) {
        render.push_back(samples_[i].render_ns);
        sync.push_back(samples_[i].sync_ns);
        if (i > 0) interval.push_back(samples_[i].swapped_ns - samples_[i - 1].swapped_ns);
    }

    QString out;
    QTextStream s(&out);
    s << "sonora-ui --measure: " << label << "\n";
    s << "  rendering path: " << render_path << "\n";
    s << "  meters attached: " << meters << ", meter tick " << meter_hz << " Hz\n";
    s << QString::asprintf("  interval: %.2f s, %zu frames swapped = %.1f fps\n",
                           double(wall) / 1e9, n, double(n) / (double(wall) / 1e9));
    s << line("frame-to-frame (frameSwapped)", percentiles(interval));
    s << line("sync (before->afterSynchronizing)", percentiles(sync));
    s << line("render (before->afterRendering)", percentiles(render));
    s << line("GUI tick (pull + feed 18 meters)", percentiles(ticks.tick_ns));
    s << line("GUI tick interval", percentiles(ticks.interval_ns));
    s << QString::asprintf("  process CPU: %.1f %% of one core (%.3f s CPU over %.3f s)\n",
                           100.0 * double(cpu) / double(wall), double(cpu) / 1e9,
                           double(wall) / 1e9);
    const RenderCounters& rc = render_counters();
    const uint64_t polishes = rc.polishes.load() - polishes_0_;
    const uint64_t content = rc.content_rebuilds.load() - content_0_;
    const uint64_t overlay = rc.overlay_rebuilds.load() - overlay_0_;
    const uint64_t paints = rc.paint_updates.load() - paints_0_;
    s << QString::asprintf("  scene items: %llu polishes, %llu content rebuilds, %llu overlay rebuilds, "
                           "%llu paint-node updates\n",
                           static_cast<unsigned long long>(polishes), static_cast<unsigned long long>(content),
                           static_cast<unsigned long long>(overlay), static_cast<unsigned long long>(paints));
    for (const auto& [cls, now] : rc.by_class) {
        const auto was = by_class_0_.find(cls);
        const uint64_t c = now.content - (was == by_class_0_.end() ? 0 : was->second.content);
        const uint64_t o = now.overlay - (was == by_class_0_.end() ? 0 : was->second.overlay);
        if (c == 0 && o == 0) continue;
        s << QString::asprintf("    %-24s content %llu, overlay %llu\n", cls,
                               static_cast<unsigned long long>(c), static_cast<unsigned long long>(o));
    }
    if (!csv_path_.isEmpty()) {
        write_csv(csv_path_, label, wall, cpu, n, percentiles(interval), percentiles(sync), percentiles(render),
                  percentiles(ticks.tick_ns), polishes, content, overlay, paints);
    }
    if (!threads_end.available || !g_threads_at_begin.available) {
        s << "  per thread: unavailable (" << threads_end.unavailable_reason << ")\n";
        return out;
    }
    s << QString::asprintf("  per thread (CPU %% of one core, %g ms resolution):\n",
                           double(threads_end.resolution_ns) / 1e6);
    const QMap<QString, int64_t>& end_by_name = threads_end.by_name;
    for (auto it = end_by_name.begin(); it != end_by_name.end(); ++it) {
        const int64_t d = it.value() - g_threads_at_begin.by_name.value(it.key(), 0);
        if (d <= 0) continue;
        s << QString::asprintf("    %-20s %6.1f %%\n", qPrintable(it.key()),
                               100.0 * double(d) / double(wall));
    }
    return out;
}

}  // namespace sonora::ui
