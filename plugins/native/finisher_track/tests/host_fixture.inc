    // As the Finisher: the hop grid starts at reset, so the host's silent
    // preroll moves it and the difference to the golden file is only
    // printed. No latency-changing parameter (the variant has no High).
    {"finisher_track", [] { return native::make_finisher_track(); }, native::suites::finisher_track_golden_config,
     false, {"depth", 20.0f}, {}},
