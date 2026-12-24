    // The hop grid is 128 samples from reset: the host's silent preroll moves
    // it unless its length is a multiple of the hop, so the reference after
    // the preroll is a different render from the golden file and the
    // difference is only printed. The only latency-changing parameter is `mode`
    // (Match, read at prepare); the golden config is Adaptive, so no
    // reconfigure case is listed here (test_match_wire covers Match).
    {"tonaltrim", [] { return native::make_tonaltrim(); }, native::suites::tonaltrim_golden_config, false,
     {"depth", 20.0f}, {}},
