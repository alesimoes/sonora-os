# Listen on the phone (ADR-0361): sonora-phone, a helper process beside the
# engine. phone/core is neutral (routes, policy, fan-out); phone/app is the
# POSIX and JACK edge. The engine and the interface never link either.
add_subdirectory(core)
add_subdirectory(app)
