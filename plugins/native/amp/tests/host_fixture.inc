    // The bundle is make_amp_plugin(): with nothing in its slot (plugin_driver
    // carries no state; the slot is exercised by the bundle driver's
    // --scenario state) the built-in capture plays, so the hosted render is
    // that network's and is compared with a reference rendered after the
    // same preroll. As AS Neural Tube's entry, and for its reasons: the
    // reference loads the capture whatever else the machine is doing (the
    // hosted plugin keeps its class E gate), and the preroll is not free at
    // 44.1 kHz (the host's 512 samples are not a whole number of the
    // conversion's 147-sample period, and a network is not linear). The
    // golden files are rendered with a test capture loaded, so they are not
    // compared.
    {"amp",
     [] {
         auto p = native::make_amp_plugin();
         p->set_budget(native::amp::Budget{1e12, 1e12});
         return p;
     },
     native::suites::amp_golden_config, false,
     {"output", -9.0f}, {}, false},
