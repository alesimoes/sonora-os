// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Fades dialog (Ctrl+F) opened over the snare's crossfade: the selection
// is the crossfade itself, so the dialog offers Change and Remove, with the
// two curves and the cut drawn in its preview, and the Edit window zoomed in
// behind it.
#include "screenshot_scene.h"

namespace sonora::ui {
namespace {

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("edit-fades-dialog");
    s.take = false;
    s.apply = [](ShotContext& c) {
        when_open(c, [](ShotContext& c) {
            const auto* p = c.playlist;
            if (p == nullptr || p->crossfades.size() != 1) return;
            const auto& x = p->crossfades[0];
            const model::Region* right = nullptr;
            for (const auto& r : p->regions) {
                if (r.id == x.right) right = &r;
            }
            if (right == nullptr) return;
            auto& ctl = c.session.controller();
            ctl.set_insertion(right->position);
            for (int i = 0; i < 2; ++i) c.model.invoke(QStringLiteral("zoom.in"), -1);
            model::Frames before = 0, after = 0;
            model::crossfade_extent(x, before, after);
            ctl.select_range(c.track, right->position - before, right->position + after);
            c.model.invoke(QStringLiteral("edit.fades"), -1);
        });
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
