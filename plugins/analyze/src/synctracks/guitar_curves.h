// SPDX-License-Identifier: GPL-3.0-or-later
//
// The curves the guitar detectors read (brain/research/sync-tracks-guitar.md
// 3.1, 3.2, 3.4), on the onset_flux frames: same window, hop and centres.
// Offline; allocates.
#pragma once

#include <atomic>
#include <vector>

namespace sonora::analyze::synctracks {

struct GuitarCurves {
    std::vector<float> xf;       // excess flux XF (3.1), summed over the members
    std::vector<float> band_db;  // 2..8 kHz power of the timing frames, dB, summed over the members (3.2)
    std::vector<float> level_db; // full-band power of the detection frames, dB
    // Chroma change (3.4) on its own frames: `change[i]` at time
    // `change_at[i]` (session frames): 1 - cos of the profiles after and before.
    std::vector<float> change;
    std::vector<double> change_at;
};

// False only when cancelled.
bool guitar_curves(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                   GuitarCurves& out);

// The excess flux of one sequence of log-magnitude frames: each bin against
// the largest value it or a neighbour bin had in the previous `memory`
// frames (3.1). Exposed for its unit test: a periodic input of period at
// most `memory` frames gives zero once the memory is full.
// The chroma change alone (`change`, `change_at`), for repair 2 of revision 2.
bool chroma_curves(const std::vector<const std::vector<float>*>& members, double rate, const std::atomic<bool>* cancel,
                   GuitarCurves& out);

class ExcessFlux {
public:
    void prepare(std::size_t bins, int memory);
    // Returns XF for `frame` (the mean positive excess over the bins), then
    // remembers it.
    double push(const std::vector<double>& frame);

private:
    struct Ring {
        int head = 0, size = 0;
    };
    std::size_t bins_ = 0;
    int memory_ = 1, cap_ = 2;
    long long n_ = 0;
    std::vector<double> value_;    // bins_ x cap_ monotonic deques (values)
    std::vector<long long> index_; // their frame numbers
    std::vector<Ring> ring_;
    std::vector<double> m_;
};

}  // namespace sonora::analyze::synctracks
