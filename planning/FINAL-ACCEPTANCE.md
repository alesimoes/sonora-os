# Final acceptance (deferred real-hardware and human checks)

Owner rule, 2026-11-18: no task waits blocked for hardware or a human test.
The software side is finished against a simulation and merges; the real
check is listed here and run only at the end of the project. Nothing on this
list blocks a PR, a feature or a pool floor.

The daemon appends one line per deferred check to `final-acceptance.md` in
its runtime directory (`harness/hw_defer.py`); the coordinator copies those
lines here. One line per check:

    - [ ] <task> (feature <id>): <the real check, exact command or steps>; stands in: <simulated test>

## Checks
