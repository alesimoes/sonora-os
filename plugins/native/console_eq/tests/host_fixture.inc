    // The core is demagnetised by silence, so the preroll is free.
    {"console_eq", [] { return native::make_console_eq(); }, native::suites::console_eq_golden_config, true,
     {"low_gain", 9.0f}},
