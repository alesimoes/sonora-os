    // Zero latency. The bundle is make_cab_plugin(): with nothing in its
    // slot (plugin_driver carries no state; the slot is exercised by the
    // bundle driver's --scenario state) it plays the built-in response, so
    // the reference is make_cab_builtin() under the output and mix controls.
    // The golden files are rendered with a test response loaded, so they are
    // not compared (see golden_file).
    {"cab", [] { return native::make_cab_builtin(); }, native::suites::cab_golden_config, true,
     {"output", -9.0f}, {}, false},
