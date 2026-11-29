    // The capture is part of the bundle, so the hosted render is the
    // network's and is still compared with the reference rendered after the
    // same preroll. The preroll is NOT free at 44.1 kHz: the host's 512
    // samples are not a whole number of the 147-sample period of the 44.1 to
    // 48 kHz conversion, so the signal lands elsewhere on the network's
    // 48 kHz grid, and a network is not linear (0.023 off the golden file
    // there, 0 at 48 and 96 kHz). The golden-file comparison after the
    // preroll is therefore printed, not asserted; native_tubeneural_preroll
    // holds the whole-period case exact. Owner's decision, 2026-11-29.
    //
    // The reference is the network's sound, so it is rendered with the
    // network loaded whatever else the machine is doing: under the micro
    // build this fixture runs beside other fixtures, the class E gate
    // refused the capture there, and the reference came out as the dry
    // input (-0.25 at -3 dB = -0.176986441, measured 2026-11-29) against a
    // hosted plugin that had loaded it. The hosted plugin keeps its gate.
    {"tubeneural",
     [] {
         auto p = native::make_tubeneural();
         p->set_budget(native::tubeneural::Budget{1e12, 1e12});
         return p;
     },
     native::suites::tubeneural_golden_config, false,
     {"output", -9.0f}, {}},
