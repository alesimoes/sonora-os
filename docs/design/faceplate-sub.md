# Faceplate: AS Sub

Hardware reference: a 1U/2U sub-harmonic synthesiser rack unit of the kind found beside a bass preamp, redrawn from scratch with our own lettering; no maker name, logo or artwork. Rack faceplate (`FaceplateRack.qml`), table entry `sub` in `ui/qt/src/plugin_face_racks_rest.cpp`; the readout window is `ui/qt/qml/FaceReadout.qml`.

Panel (2 units): matte charcoal `#23232a` to `#191920`, painted finish, cream legends `#e9e2cf`. Name plate top left, "AS Sub", subtitle `SUB HARMONIC SYNTH`, then the IN switch and pilot lamp shared by every rack faceplate.

Controls, left to right:
- Row 0, big knurled knobs: AMOUNT (-24 to +6 dB, six printed marks, true at every mark) and LOW-PASS (30 to 120 Hz, logarithmic, so the plain 0 to 10 scale; the exact value is in the tooltip).
- Row 1: RANGE, a three-position rotary selector (TIGHT, NORMAL, WIDE, as the choice lists them); MIX, a small knob; LISTEN, a bat toggle (solo of the generated sub).
- Right: the readout window, 170 x 95. A dark window with a three-digit segment-style number in violet `#b79bff`: the frequency of the note being followed, from the `track_hz` meter, in Hz. With no lock, or no frame yet, it reads `---` in dim violet: a number resting at the last value would read as a signal that is no longer there. Beside it a ten-lamp vertical bar (violet, the top two lamps red) for the `sub_db` meter, -60 to +6 dB, lowest lamp at the bottom; dark when the meter is not valid. Caption `FOLLOWING / SUB LEVEL`.

The window is drawn only when the plug-in declares both meters (`face.hasMeter`), like the gain-reduction meter of a dynamics unit.

Deviation from the plan sketch: the Listen lamp is the shared bat toggle, not a separate button with an amber lamp, so the control looks and behaves like the Listen of the gate and de-esser.

No brand, logo or traced asset; the drawing is original (licence: the project's).
