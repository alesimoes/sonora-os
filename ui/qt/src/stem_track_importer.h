// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real TrackImporter for "Split into stems" (ADR-0223): the rendered stem
// files, already inside the session's "Audio Files/", become new tracks as
// one Compound (one undo step). Source clip and source track are never
// edited: only AddTrack, AddSource and PlaceRegion members are submitted.
// Interface thread only; the audio thread is not involved.
#pragma once

#include <string>
#include <vector>

#include "edit_controller.h"
#include "sonora/ui_stems/stem_split_model.h"

namespace sonora::ui {

// What the stems line up with: the source region's position and size.
struct StemPlacement {
    model::Frames position = 0;
    model::Frames frames = 0;
    std::uint16_t channels = 1;
};

class StemTrackImporter final : public ui_stems::TrackImporter {
public:
    StemTrackImporter(EditController& ctl, StemPlacement where) : ctl_(ctl), where_(where) {}
    bool import_stems(const std::vector<stems::RenderedStem>& stems, std::string* err) override;

private:
    EditController& ctl_;
    StemPlacement where_;
};

}  // namespace sonora::ui
