    // No kit is loaded (plugin_driver carries no state; the kit's own tests and
    // the bundle driver's --scenario state play one), so the reference is the
    // delayed input and there is no golden file. Listen on the key is what makes
    // the key input heard without a kit.
    {"drumtrigger", [] { return native::make_drumtrigger(); }, [] { return Config{}; }, true,
     {"listen", 1.0f}, {}, false, nullptr, {{"listen", 3.0f}}},
