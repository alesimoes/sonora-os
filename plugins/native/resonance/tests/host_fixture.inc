    // Frames are counted from reset, so the host's silent preroll moves them
    // and the reference after it is a different render from the golden file.
    {"resonance", [] { return native::make_resonance(); }, native::suites::resonance_golden_config, false,
     {"depth", 20.0f}, {}},
