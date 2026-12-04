// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the New Tracks dialog asks for (ADR-0274): rows of "count, mono or
// stereo, audio track or aux input", an optional name prefix and whether the
// audio tracks take capture inputs. It travels as the text argument of
// `track.new`: `5:mono:audio,2:stereo:audio;Drums;1`. A row may go on with
// `:output:name:input` (`8:mono:audio:b12:Tom:i4`). The input is `auto` (or
// empty: the next free channels) or `i<first>`, the first capture channel from
// 0; a row of N tracks takes N consecutive channels (pairs when stereo). A bare "3" stays valid
// (three mono audio tracks), so the old count box, keymaps and scenes work.
//
// Pure: no Qt, no model, so the parser and the input rule are tested alone.
#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace sonora::ui {

// A Compound holds the new tracks, the new buses and the reorder that
// places them, in at most model::kMaxCompoundMembers: 255 objects.
inline constexpr int kMostNewTracks = 255;

struct NewTracksRow {
    int count = 1;
    bool stereo = false;
    bool aux = false;
    // Where the row's faders feed: "master", "new" (one new aux input for the
    // row, named "Aux N"), "b<id>", an aux input the session has, or
    // "h<first>w<width>", a device output. Aux inputs take it too.
    std::string output = "master";
    // This row's own name, numbered when the count is above 1; empty falls
    // back to the spec's prefix.
    std::string name;
    // The first capture channel the row's tracks take, from 0; -1 is auto.
    // An aux input takes its signal from its own bus and has none.
    int input = -1;
};

struct NewTracksSpec {
    std::vector<NewTracksRow> rows;
    std::string prefix;   // empty: "Audio N" / "Aux N"
    bool assign = true;   // audio tracks take consecutive free inputs

    int total() const;
    static NewTracksSpec mono(int count);
};

// False with `why` (the held refusal, nothing was made) for a row it cannot
// read, a count outside 1..255, a total past 255 or a Master row.
bool parse_new_tracks_spec(const std::string& text, NewTracksSpec& out, std::string& why);

// What the device cannot give a row with a picked input: a range past its
// last input (`capture` > 0 only; 0 is a device that has not said) or an aux
// input given a device input. False with the reason the dialog shows, its
// inputs named as on `device` (input_label).
bool check_new_tracks_inputs(const NewTracksSpec& spec, int capture, std::string& why,
                             const std::string& device = {});

// A track's first input from `first` (from 0) as the device in use labels
// it ("Mic/Line 3", "ADAT 1-2"; io_names.h), else by number: "In 3", "In 3-4".
std::string input_label(int first, int width, const std::string& device = {});

// The capture channels audio tracks take: the lowest free one for a mono
// track, the next free pair for a stereo one (odd-aligned, 1-2, 3-4, when the
// device has room for it, else the first free pair). With `capture` known
// (> 0) a track that no longer fits still gets the next channel number, as
// the model needs one per track channel, and is counted in overflow() so the
// operator is told its input does not exist.
class InputPool {
public:
    InputPool(const std::set<std::uint16_t>& used, int capture) : used_(used), capture_(capture) {}
    std::vector<std::uint16_t> take(int channels);
    // A picked row's channels, kept from the automatic rows.
    void reserve(int first, int channels);
    int overflow() const { return overflow_; }

private:
    bool free(int c) const { return used_.count(static_cast<std::uint16_t>(c)) == 0; }

    std::set<std::uint16_t> used_;
    int capture_;
    int overflow_ = 0;
};

}  // namespace sonora::ui
