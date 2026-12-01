// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sync Tracks worker threads (design sync-tracks-algorithm.md section
// 12). Work items are units; each writes only its own slot, and whatever
// must be summed across units is summed by the caller in index order, so
// the report does not depend on how many threads ran (invariant I9).
#pragma once

#include <cstddef>
#include <functional>

namespace sonora::analyze::synctracks {

// min(cores - 1, 6), at least 1: the calling thread stays free for the
// in-order consumer (the mix accumulator, progress); 6, not the design's 8,
// keeps the peak under 1 GB (work_pool.cpp).
int default_sync_threads();

// Runs work(i) for every i in [0, n) on `threads` threads, and consume(i)
// on the calling thread in index order as soon as item i is done. A worker
// does not start item i until item i - window has been consumed, which
// bounds what finished-but-unconsumed items hold (a decimated unit, say).
// work or consume returning false stops the run: no new item starts, the
// running ones finish, and the call returns false. Threads are joined
// before it returns.
bool run_ordered(std::size_t n, int threads, std::size_t window, const std::function<bool(std::size_t)>& work,
                 const std::function<bool(std::size_t)>& consume);

}  // namespace sonora::analyze::synctracks
