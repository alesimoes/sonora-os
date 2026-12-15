# Faceplate: AS Clip

Hardware reference: a 2U mastering peak clipper of the digital-era racks, black anodised, redrawn from scratch with our own lettering; no maker name, logo or artwork. Rack faceplate (`FaceplateRack.qml`), table entry `clip` in `ui/qt/src/plugin_face_racks_rest.cpp`.

Panel (2 units): black `#141414` to `#0d0d0d`, brushed finish, white legends `#f2f2f2`. Name plate top left, "AS Clip", subtitle `PEAK CLIPPER`, then the IN switch and pilot lamp shared by every rack faceplate.

Controls:
- Row 0, big knurled knobs: INPUT (0 to +18 dB), CEILING (-12 to 0 dBFS), SOFTNESS (0 to 100 %); every scale linear and true at each mark.
- Row 1: OUTPUT, a small knob (-12 to +6 dB); QUALITY, a four-position rotary selector (ECO 2X, STD 4X, HIGH 8X, OFF, in the order of the choice); LINK, a bat toggle.
- Right: the shared moving-coil meter, caption `GAIN REDUCTION`, reading the `gr` meter (deepest reduction per block, measured at the clipped samples). The needle rests at 0 and falls as the clipper works; with no frame it lies against the left stop and the dial says so (no data is not "no reduction").

Deviations from the plan sketch, for the owner to confirm: the meter is the project's moving-coil dial, not a 12-segment orange bar with a peak-hold number, and the output-peak readout is left to the generic meters of the insert panel. Both would be a new part (`FaceReadout.qml` already exists for the Sub and could take the peak number); the safety-orange accent is not used on the panel.

No brand, logo or traced asset; the drawing is original (licence: the project's).
