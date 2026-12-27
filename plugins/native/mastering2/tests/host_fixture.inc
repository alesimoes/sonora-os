    // Silence leaves every stage and both loudness meters at rest, so the
    // preroll is free. The drive move is ahead of the ceiling and audible.
    {"mastering2", [] { return native::make_mastering2(); }, native::suites::mastering2_golden_config, true,
     {"s01_trim", -6.0f}, {{"quality", 1.0f}}},
