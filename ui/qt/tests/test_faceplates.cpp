// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hardware-style faceplates of the insert panel (plugin_faceplate.h,
// FaceplateView.qml):
//   - which catalog entry gets which faceplate, and that an entry missing a
//     parameter the panel carries, or any other plug-in, gets none;
//   - the panel leads with the faceplate, widens for it, and lists under it
//     only the parameters it does not carry; "Controls" brings the generic
//     sections back, and a plug-in with no faceplate never sees the switch;
//   - each kind of control moves its parameter through the model: a knob by
//     a drag (and one printed against its parameter the other way), a bat
//     toggle, the ratio buttons with Shift for "all buttons", a selector by
//     its printed position and by its handle, the POWER switch as bypass;
//   - the meter says NO DATA until a frame arrives, then reads it;
//   - each classic head's panel has the controls its circuit reads, no more.
#include <QGuiApplication>

#include "faceplates_common.h"

using namespace faceplates;

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (choosing() || racks() || bands_named() || head_keys()) return 1;
    std::printf("  choosing: ok\n");
    if (panel() || band_strip() || band_dynamics() || words_clear() || echo_panel() || tape_panel() || dehum_panel() || bass_mono_panel() || meter_windows() || finisher_track_panel() ||
        finisher_master_panel() || finisher_track_roles() || limiter_true_peak() || tube_sag() || retired_not_listed() || trim_modes_panel())
        return 1;
    std::printf("faceplates: ok\n");
    return 0;
}
