"""Fixture tests ctest adds on its own to a micro build's test selection.

`ctest -R` runs, besides the matched tests, the FIXTURES_SETUP and
FIXTURES_CLEANUP tests of every fixture they require. The plan only built
the executables of the matched tests, so those added tests ran against a
missing file (RTSan micro build on PR #939: native_lv2_* require
native_fixture_*, whose setup runs sonora-dsp-measure, never built:
"Could not find executable", ***Not Run). Adding them to the plan's tests
lets needed_targets build what they run.
"""
import os
import re

PROPS = re.compile(r"set_tests_properties\(\s*(\[=\[.*?\]=\]|[^\s()]+)\s+PROPERTIES"
                   r"(.*?)\)[ \t]*\n", re.S)
KINDS = ("FIXTURES_SETUP", "FIXTURES_CLEANUP", "FIXTURES_REQUIRED")


def _name(raw):
    return raw[3:-3] if raw.startswith("[=[") else raw


def _prop(body, kind):
    m = re.search(r'\b%s\s+"([^"]*)"' % kind, body)
    return set(x for x in m.group(1).split(";") if x) if m else set()


def parse_fixtures(text):
    """{test name: {kind: set(fixture names)}} from one CTestTestfile.cmake."""
    out = {}
    for m in PROPS.finditer(text):
        props = {k: _prop(m.group(2), k) for k in KINDS}
        if any(props.values()):
            entry = out.setdefault(_name(m.group(1)), {k: set() for k in KINDS})
            for k in KINDS:
                entry[k] |= props[k]
    return out


def read_fixtures(build):
    out = {}
    for dirpath, _, files in os.walk(build):
        if "CTestTestfile.cmake" in files:
            with open(os.path.join(dirpath, "CTestTestfile.cmake"),
                      encoding="utf-8", errors="replace") as f:
                out.update(parse_fixtures(f.read()))
    return out


def with_fixture_tests(tests, fixtures):
    """`tests` plus the setup and cleanup tests of the fixtures they require,
    transitively (a setup test can itself require another fixture)."""
    chosen, frontier = set(tests), set(tests)
    while frontier:
        need = set()
        for t in frontier:
            need |= fixtures.get(t, {}).get("FIXTURES_REQUIRED", set())
        add = {name for name, p in fixtures.items()
               if (p["FIXTURES_SETUP"] | p["FIXTURES_CLEANUP"]) & need} - chosen
        chosen |= add
        frontier = add
    return sorted(chosen)
