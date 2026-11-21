// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's test networks. None is a capture of real equipment:
// ampcab/tests/data holds our own seeded networks (a feather WaveNet, LSTM
// 1x16) with the NAM reference implementation's output on input.f32
// (ampcab/tests/oracle/generate.sh), and lstm() makes small seeded LSTMs.
#pragma once

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/dsp/neural/lstm.h"

#ifndef SONORA_TONEMATCH_TEST_DATA
#error "SONORA_TONEMATCH_TEST_DATA: the ampcab test data directory"
#endif

namespace sonora::tonematch_test {

inline std::string data(const char* name) { return std::string(SONORA_TONEMATCH_TEST_DATA) + "/" + name; }

// Little-endian float32, as generate.sh writes it.
inline std::vector<float> read_f32(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<float> x;
    unsigned char b[4];
    while (f.read(reinterpret_cast<char*>(b), 4)) {
        const std::uint32_t u = static_cast<std::uint32_t>(b[0]) | (static_cast<std::uint32_t>(b[1]) << 8) |
                                (static_cast<std::uint32_t>(b[2]) << 16) | (static_cast<std::uint32_t>(b[3]) << 24);
        float v;
        std::memcpy(&v, &u, sizeof v);
        x.push_back(v);
    }
    return x;
}

inline std::string read_text(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

inline ampcab::NamModel nam(const char* name) {
    ampcab::NamModel m;
    std::string err;
    ampcab::read_nam_file(data(name), &m, &err);
    return m;
}

// A seeded LSTM in the NAM layout, mildly nonlinear at a DI's level.
inline ampcab::NamModel lstm(int layers, int hidden, std::uint32_t seed = 7u, double rate = 48000.0) {
    ampcab::NamModel m;
    m.version = "0.5.4";
    m.architecture = "LSTM";
    m.lstm.num_layers = layers;
    m.lstm.input_size = 1;
    m.lstm.hidden_size = hidden;
    m.weights.resize(dsp::neural::lstm_weight_count(m.lstm));
    std::uint32_t s = seed;
    for (float& w : m.weights) {
        s = s * 1664525u + 1013904223u;
        w = static_cast<float>((static_cast<double>(s >> 8) / 16777216.0 - 0.5) * 0.8);
    }
    m.sample_rate = rate;
    m.sample_rate_given = true;
    return m;
}

}  // namespace sonora::tonematch_test
