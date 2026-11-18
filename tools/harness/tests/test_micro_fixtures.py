"""tools/micro_fixtures.py: ctest's fixture setup/cleanup tests join the
micro build's plan, so their executables get built (PR #939 RTSan:
native_host_fixture_* ***Not Run, sonora-dsp-measure never built)."""
import os
import tempfile
import unittest

import support  # noqa: F401  (sets sys.path)
import micro_fixtures as mf
import micro_targets as mt

# The shape cmake writes into CTestTestfile.cmake (both name spellings).
CTEST = '''add_test([=[native_host_fixture_cab]=] "/b/sonora-dsp-measure" "--processor" "cab")
set_tests_properties([=[native_host_fixture_cab]=] PROPERTIES  FIXTURES_SETUP "native_fixture_cab" LABELS "plugins" _BACKTRACE_TRIPLES "x;1;add_test")
add_test(native_lv2_cab_golden "/b/plugin_driver" "--scenario" "render")
set_tests_properties(native_lv2_cab_golden PROPERTIES  FIXTURES_REQUIRED "native_fixture_cab" LABELS "plugins")
add_test(clean_cab "/b/cleaner")
set_tests_properties(clean_cab PROPERTIES  FIXTURES_CLEANUP "native_fixture_cab;other")
add_test(unrelated "/b/other_tool")
set_tests_properties(unrelated PROPERTIES  FIXTURES_SETUP "elsewhere")
'''


def T(name, art):
    return {"name": name, "id": name + "::@1", "type": "EXECUTABLE",
            "dir": "x", "sources": [], "deps": [], "artifacts": [art]}


class FixtureTests(unittest.TestCase):
    def test_parse(self):
        fx = mf.parse_fixtures(CTEST)
        self.assertEqual(fx["native_host_fixture_cab"]["FIXTURES_SETUP"],
                         {"native_fixture_cab"})
        self.assertEqual(fx["native_lv2_cab_golden"]["FIXTURES_REQUIRED"],
                         {"native_fixture_cab"})
        self.assertEqual(fx["clean_cab"]["FIXTURES_CLEANUP"],
                         {"native_fixture_cab", "other"})

    def test_setup_and_cleanup_join_the_selection(self):
        fx = mf.parse_fixtures(CTEST)
        self.assertEqual(mf.with_fixture_tests(["native_lv2_cab_golden"], fx),
                         ["clean_cab", "native_host_fixture_cab",
                          "native_lv2_cab_golden"])

    def test_no_fixture_no_change(self):
        self.assertEqual(mf.with_fixture_tests(["a"], {}), ["a"])

    def test_transitive(self):
        fx = {"use": {"FIXTURES_REQUIRED": {"f1"}, "FIXTURES_SETUP": set(),
                      "FIXTURES_CLEANUP": set()},
              "s1": {"FIXTURES_REQUIRED": {"f2"}, "FIXTURES_SETUP": {"f1"},
                     "FIXTURES_CLEANUP": set()},
              "s2": {"FIXTURES_REQUIRED": set(), "FIXTURES_SETUP": {"f2"},
                     "FIXTURES_CLEANUP": set()}}
        self.assertEqual(mf.with_fixture_tests(["use"], fx), ["s1", "s2", "use"])

    def test_plan_builds_the_setup_executable(self):
        # The #939 case end to end: only plugin_driver is affected, yet the
        # plan must build sonora-dsp-measure, which the setup test runs.
        with tempfile.TemporaryDirectory() as b:
            with open(os.path.join(b, "CTestTestfile.cmake"), "w") as f:
                f.write(CTEST)
            targets = [T("plugin_driver", "plugin_driver"),
                       T("sonora-dsp-measure", "sonora-dsp-measure"),
                       T("cleaner", "cleaner"), T("other_tool", "other_tool")]
            listing = mt.ctest_listing(b)
            tests = mf.with_fixture_tests(
                mt.match_tests(listing, targets, ["plugin_driver"]),
                mf.read_fixtures(b))
            built = mt.needed_targets(listing, targets, tests)
        self.assertEqual(built, ["cleaner", "plugin_driver", "sonora-dsp-measure"])


if __name__ == "__main__":
    unittest.main()
