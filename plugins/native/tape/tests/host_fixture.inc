    // Quality changes the oversampling factor, and so the latency. Silence
    // leaves the tape's state at zero, so the preroll is free.
    // The plug-in's default voicing is Open (ADR-0369); the goldens and the
    // suite's reference are Classic, so the fixture pins it, as the suite's
    // pinned_tape does, and compares tape-classic-<rate>.wav.
    {"tape", [] { return native::make_tape(); },
     [] {
         auto c = native::suites::tape_golden_config();
         c.push_back({"voicing", 0.0f});
         return c;
     },
     true,
     {"drive", 18.0f}, {{"quality", 2.0f}}, true, "tape-classic"},
