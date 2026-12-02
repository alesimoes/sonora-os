    // preroll_free: the loop's 16-sample grid restarts at reset(), the host's
    // preroll is whole blocks of silence (a multiple of 16), and the circuit
    // rests at its operating point under silence, so the reference after the
    // preroll is the golden render.
    {"as2a", [] { return native::make_as2a(); }, native::suites::as2a_golden_config, true,
     {"peak_reduction", 95.0f}, {{"quality", 0.0f}}},
