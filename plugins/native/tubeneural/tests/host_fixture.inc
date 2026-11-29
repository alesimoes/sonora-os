    // The capture is part of the bundle, so the hosted render is the
    // network's, and the golden files are compared. Silence leaves the
    // network at the state it starts from, so the preroll is free.
    {"tubeneural", [] { return native::make_tubeneural(); }, native::suites::tubeneural_golden_config, true,
     {"output", -9.0f}, {}},
