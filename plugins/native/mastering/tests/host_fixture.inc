    // The stages run in the console, and silence leaves every one of them
    // (and the loudness meter) at rest, so the preroll is free. The
    // Latency choice moves the stages' look-ahead and oversampling.
    {"mastering", [] { return native::make_mastering(); }, native::suites::mastering_golden_config, true,
     {"gain", -6.0f}, {{"latency", 0.0f}}},
