    // The hop grid is 128 samples from reset: the host's silent preroll moves
    // it unless its length is a multiple of the hop, so the reference after
    // the preroll is a different render from the golden file and the
    // difference is only printed. Quality changes the FIR and its look-ahead,
    // and so the latency.
    {"finisher", [] { return native::make_finisher(); }, native::suites::finisher_golden_config, false,
     {"depth", 20.0f}, {{"quality", 1.0f}}},
