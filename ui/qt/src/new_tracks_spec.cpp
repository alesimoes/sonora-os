// SPDX-License-Identifier: GPL-3.0-or-later
#include "new_tracks_spec.h"

#include <algorithm>
#include <cctype>

#include "channel_names.h"

namespace sonora::ui {

namespace {

std::string trim(const std::string& s) {
    std::size_t a = 0;
    std::size_t b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::size_t from = 0;
    for (;;) {
        const std::size_t at = s.find(sep, from);
        if (at == std::string::npos) break;
        out.push_back(s.substr(from, at - from));
        from = at + 1;
    }
    out.push_back(s.substr(from));
    return out;
}

bool parse_count(const std::string& text, int& out) {
    if (text.empty() || text.size() > 4) return false;
    int n = 0;
    for (const char c : text) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        n = n * 10 + (c - '0');
    }
    out = n;
    return true;
}

bool parse_row(const std::string& text, NewTracksRow& row, std::string& why) {
    const std::vector<std::string> f = split(trim(text), ':');
    if (f.size() <= 6 && !parse_count(trim(f[0]), row.count)) {
        why = "\"" + trim(f[0]) +
              "\" is not a number of tracks; type a whole number, 1 or more. No track was made.";
        return false;
    }
    if (f.size() > 6 || !parse_count(trim(f[0]), row.count)) {
        why = "\"" + trim(text) +
              "\" is not a row; write count:mono|stereo:audio|aux, e.g. 5:mono:audio";
        return false;
    }
    if (row.count < 1 || row.count > kMostNewTracks) {
        why = "make 1 to " + std::to_string(kMostNewTracks) + " tracks at a time";
        return false;
    }
    if (f.size() > 1) {
        const std::string w = trim(f[1]);
        if (w != "mono" && w != "stereo") {
            why = "\"" + w + "\" is not a width; use mono or stereo";
            return false;
        }
        row.stereo = w == "stereo";
    }
    if (f.size() > 2) {
        const std::string t = trim(f[2]);
        if (t == "master") {
            why = "The session has one Master; it cannot be added again";
            return false;
        }
        if (t != "audio" && t != "aux") {
            why = "\"" + t + "\" is not a track type; use audio or aux";
            return false;
        }
        row.aux = t == "aux";
    }
    if (f.size() > 3) {
        const std::string o = trim(f[3]);
        const bool bus = o.size() > 1 && o[0] == 'b' &&
                         std::all_of(o.begin() + 1, o.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); });
        const std::size_t w = o.find('w');
        const bool hw = o.size() >= 4 && o[0] == 'h' && w != std::string::npos && w > 1 &&
                        w + 1 < o.size() && w == o.rfind('w') &&
                        std::all_of(o.begin() + 1, o.end(), [](char c) {
                            return std::isdigit(static_cast<unsigned char>(c)) || c == 'w';
                        });
        if (!o.empty() && o != "master" && o != "new" && !bus && !hw) {
            why = "\"" + o + "\" is not an output; use master, new, b<number> or h<first>w<width>";
            return false;
        }
        if (!o.empty()) row.output = o;
    }
    if (f.size() > 4) row.name = trim(f[4]);
    if (f.size() > 5) {
        const std::string in = trim(f[5]);
        int first = 0;
        if (in.size() > 1 && in[0] == 'i' && parse_count(in.substr(1), first)) {
            row.input = first;
        } else if (!in.empty() && in != "auto") {
            why = "\"" + in + "\" is not an input; use auto or i<first channel>";
            return false;
        }
    }
    return true;
}

}  // namespace

int NewTracksSpec::total() const {
    int n = 0;
    for (const NewTracksRow& r : rows) n += r.count;
    return n;
}

NewTracksSpec NewTracksSpec::mono(int count) {
    NewTracksSpec s;
    s.rows.push_back(NewTracksRow{count, false, false});
    return s;
}

bool parse_new_tracks_spec(const std::string& text, NewTracksSpec& out, std::string& why) {
    const std::vector<std::string> parts = split(text, ';');
    if (parts.size() > 3) {
        why = "a New Tracks request is rows;prefix;assign; the name may not hold a semicolon";
        return false;
    }
    NewTracksSpec spec;
    for (const std::string& r : split(parts[0], ',')) {
        NewTracksRow row;
        if (!parse_row(r, row, why)) return false;
        spec.rows.push_back(row);
    }
    if (spec.total() > kMostNewTracks) {
        why = "make 1 to " + std::to_string(kMostNewTracks) + " tracks at a time";
        return false;
    }
    if (parts.size() > 1) spec.prefix = trim(parts[1]);
    if (parts.size() > 2) {
        const std::string a = trim(parts[2]);
        if (a != "0" && a != "1") {
            why = "assign inputs must be 0 or 1";
            return false;
        }
        spec.assign = a == "1";
    }
    out = std::move(spec);
    return true;
}

bool check_new_tracks_inputs(const NewTracksSpec& spec, int capture, std::string& why,
                             const std::string& device) {
    for (const NewTracksRow& r : spec.rows) {
        if (r.input < 0) continue;
        const int width = r.stereo ? 2 : 1;
        if (r.aux) {
            why = "An Aux Input takes its signal from its own bus, not from " +
                  input_label(r.input, width, device) + "; set the input to auto";
            return false;
        }
        const int last = r.input + r.count * width;
        if (capture > 0 && last > capture) {
            why = std::to_string(r.count) + (r.stereo ? " stereo" : " mono") + (r.count == 1 ? " track" : " tracks") +
                  " from " + input_label(r.input, width, device) + " need inputs up to In " +
                  std::to_string(last) + "; the device has " + std::to_string(capture) +
                  ". Pick a lower input or fewer tracks.";
            return false;
        }
    }
    return true;
}

std::string input_label(int first, int width, const std::string& device) {
    const auto f = static_cast<std::size_t>(std::max(first, 0));
    return width == 2 ? default_pair_name(IoSide::Input, f, device) : default_io_name(IoSide::Input, f, device);
}

void InputPool::reserve(int first, int channels) {
    for (int c = 0; c < channels; ++c) used_.insert(static_cast<std::uint16_t>(first + c));
}

std::vector<std::uint16_t> InputPool::take(int channels) {
    std::vector<std::uint16_t> got;
    int first = 0;
    if (channels < 2) {
        while (!free(first)) ++first;
    } else {
        int aligned = 0;
        while (!free(aligned) || !free(aligned + 1)) aligned += 2;
        int any = 0;
        while (!free(any) || !free(any + 1)) ++any;
        first = capture_ <= 0 || aligned + 2 <= capture_ ? aligned : any;
    }
    if (capture_ > 0 && first + channels > capture_) ++overflow_;
    for (int c = 0; c < channels; ++c) {
        used_.insert(static_cast<std::uint16_t>(first + c));
        got.push_back(static_cast<std::uint16_t>(first + c));
    }
    return got;
}

}  // namespace sonora::ui
