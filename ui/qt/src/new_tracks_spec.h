// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the New Tracks dialog asks for (ADR-0272): rows of "count, mono or
// stereo, audio track or aux input", an optional name prefix and whether the
// audio tracks take capture inputs. It travels as the text argument of
// `track.new`: `5:mono:audio,2:stereo:audio;Drums;1`. A row may go on with
// `:output:name` (`8:mono:audio:b12:Tom`). A bare "3" stays valid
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
    // Where an audio track's fader feeds: "master", "new" (one new aux input
    // for the row, named "Aux N") or "b<id>", an aux input the session has.
    std::string output = "master";
    // This row's own name, numbered when the count is above 1; empty falls
    // back to the spec's prefix.
    std::string name;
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
    int overflow() const { return overflow_; }

private:
    bool free(int c) const { return used_.count(static_cast<std::uint16_t>(c)) == 0; }

    std::set<std::uint16_t> used_;
    int capture_;
    int overflow_ = 0;
};

}  // namespace sonora::ui
