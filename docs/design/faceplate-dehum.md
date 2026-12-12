# Faceplate: AS De-Hum

Hardware reference: a restoration bench unit, grey-green painted 2U panel, our own lettering. QML: `ui/qt/qml/FaceplateDehum.qml`, kind `dehum` (`plugin_faceplate.cpp`).

Layout (design width 900, height 166):
- Left: name and `HUM REMOVER`; the lock lamp (red Searching, amber Locking, green Locked, from the `status` meter) with its word; the readout (segment-style, `f0` meter, three decimals, `--.---` without a lock).
- Middle: the comb window, 0 to 8 kHz, one bar per bin of the 128-point `removed` curve (-100 to 0 dB), a tick at every n x f0 from the f0 meter, the TOP marker (white; amber and clamped to 32 x f0 in Notch, the engine's reach). Dragging anywhere in the window sets Top (log, 1 to 8 kHz).
- Right: knobs Depth, Width, Adapt, Taper; the MAINS switch (Auto, 50, 60); toggles Mode (Track/Notch), Hold, Listen; LEARN, momentary, held while pressed and not kept in the session; BYPASS lever.

Colours: panel #4a564f to #3a4540, ink #e6ece8, lamp #5be37a / #f0c24a / #5a2220. No brand, logo or artwork.
