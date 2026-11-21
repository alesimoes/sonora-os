    // A 48 kHz model's latency with nothing loaded: the input, delayed at
    // 44.1 and 96 kHz, under the controls. The golden files are rendered
    // with a test network loaded; the bundle here has none, so they are not
    // compared (as the amp's and the guitar Tone Match's entries). Aligned
    // changes the latency.
    {"tonematch_drum", [] { return native::make_tonematch_drum(); }, native::suites::tonematch_drum_golden_config,
     true, {"output_db", -9.0f}, {{"aligned", 1.0f}}, false},
