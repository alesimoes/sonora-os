    // A 48 kHz model's latency with nothing loaded: the input, delayed at
    // 44.1 and 96 kHz, under the controls. The golden files are rendered
    // with the feather test network loaded; the bundle here has none, so
    // they are not compared (as the amp's entry).
    {"tonematch", [] { return native::make_tonematch(); }, native::suites::tonematch_golden_config, true,
     {"output_db", -9.0f}, {}, false},
