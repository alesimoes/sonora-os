    // preroll_free false: the loop's 16-sample grid (as2a.h) restarts at the
    // host's preroll, so the reference differs from the golden file by the
    // loop's one-sub-block hold in phase; the difference is printed.
    {"as2a", [] { return native::make_as2a(); }, native::suites::as2a_golden_config, false,
     {"peak_reduction", 95.0f}, {{"quality", 0.0f}}},
