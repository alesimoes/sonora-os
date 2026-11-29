    // The capture is part of the bundle, so the hosted render is the
    // network's and is still compared with the reference rendered after the
    // same preroll. The preroll is NOT free at 44.1 kHz: the host's 512
    // samples are not a whole number of the 147-sample period of the 44.1 to
    // 48 kHz conversion, so the signal lands elsewhere on the network's
    // 48 kHz grid, and a network is not linear (0.023 off the golden file
    // there, 0 at 48 and 96 kHz). The golden-file comparison after the
    // preroll is therefore printed, not asserted; native_tubeneural_preroll
    // holds the whole-period case exact. Owner's decision, 2026-11-29.
    {"tubeneural", [] { return native::make_tubeneural(); }, native::suites::tubeneural_golden_config, false,
     {"output", -9.0f}, {}},
