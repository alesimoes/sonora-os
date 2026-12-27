    // Quality changes the oversampling factor, and so the latency. The golden
    // resonance is under the oscillation edge: silence leaves every state zero.
    {"filter", [] { return native::make_filter(); }, native::suites::filter_golden_config, true,
     {"cutoff", 200.0f}, {{"quality", 2.0f}}},
