// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/work_pool.h"

#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace sonora::analyze::synctracks {

// The design's min(cores - 1, 8) capped at 6 for memory: each worker holds
// a unit's audio and its pass-2 work, about 115 MB for a five-minute mono
// unit, and 8 workers peaked at 1002 MB on the 40 x 5 min budget session
// (i7-11800H, 2026-12-01) against the 1 GB budget; 3 workers on 4 cores
// took 105 s and 460 MB.
int default_sync_threads() {
    const int cores = int(std::thread::hardware_concurrency());
    return std::clamp(cores - 1, 1, 6);
}

namespace {

struct Shared {
    std::mutex m;
    std::condition_variable cv;
    std::size_t next = 0;
    std::size_t consumed = 0;
    std::vector<char> done;
    bool stop = false;
};

void worker_loop(Shared& s, std::size_t n, std::size_t window, const std::function<bool(std::size_t)>& work) {
    for (;;) {
        std::size_t i = 0;
        {
            std::unique_lock<std::mutex> lk(s.m);
            s.cv.wait(lk, [&] { return s.stop || s.next >= n || s.next < s.consumed + window; });
            if (s.stop || s.next >= n) return;
            i = s.next++;
        }
        const bool ok = work(i);
        {
            std::lock_guard<std::mutex> lk(s.m);
            s.done[i] = 1;
            if (!ok) s.stop = true;
        }
        s.cv.notify_all();
    }
}

}  // namespace

bool run_ordered(std::size_t n, int threads, std::size_t window, const std::function<bool(std::size_t)>& work,
                 const std::function<bool(std::size_t)>& consume) {
    if (n == 0) return true;
    Shared s;
    s.done.assign(n, 0);
    window = std::max<std::size_t>(window, 1);
    const std::size_t count = std::min<std::size_t>(std::size_t(std::max(threads, 1)), n);
    std::vector<std::thread> pool;
    pool.reserve(count);
    for (std::size_t t = 0; t < count; ++t) pool.emplace_back(worker_loop, std::ref(s), n, window, std::cref(work));
    bool ok = true;
    for (std::size_t c = 0; c < n && ok; ++c) {
        {
            std::unique_lock<std::mutex> lk(s.m);
            s.cv.wait(lk, [&] { return s.stop || s.done[c]; });
            if (!s.done[c]) ok = false;
        }
        if (ok && consume && !consume(c)) ok = false;
        {
            std::lock_guard<std::mutex> lk(s.m);
            if (ok) s.consumed = c + 1;
            else s.stop = true;
        }
        s.cv.notify_all();
    }
    for (auto& t : pool) t.join();
    std::lock_guard<std::mutex> lk(s.m);
    return ok && !s.stop;
}

}  // namespace sonora::analyze::synctracks
