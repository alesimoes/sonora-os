    // The hop grid is 128 samples from reset: the host's silent preroll moves
    // it unless its length is a multiple of the hop, so the reference after
    // the preroll is a different render from the golden file and the
    // difference is only printed. No latency-changing parameter exists (only
    // Live is offered), so no reconfigure case.
    {"tonaltrim", [] { return native::make_tonaltrim(); }, native::suites::tonaltrim_golden_config, false,
     {"depth", 20.0f}, {}},
