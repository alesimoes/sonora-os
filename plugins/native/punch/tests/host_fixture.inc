    // Eco by default; quality changes the factor and so the latency.
    {"punch", [] { return native::make_punch(); }, native::suites::punch_golden_config, true,
     {"input", 18.0f}, {}},
