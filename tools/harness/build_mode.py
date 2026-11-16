"""Where heavy builds run on this host: in the sonora-* containers
("docker") or straight on the host with cmake, ninja and ctest ("native").

The owner's machine moved from Windows + Docker Desktop to a native Ubuntu
host without Docker (2026-11-16). The daemon held every build pool there
for good, since `docker info` never answers on a host that has no Docker.
tools/lib/build-mode.sh makes the same choice for the shell scripts.

SONORA_BUILD_MODE=native|docker forces it; `auto` (the default) is docker on
Windows and on GitHub's runners (the gate runs in the published images,
ADR-0061), and on Linux docker only when the docker CLI is installed.
"""
import os
import shutil
import sys

MODES = ("native", "docker")


def build_mode(env=None, platform=None, which=shutil.which):
    env = os.environ if env is None else env
    platform = sys.platform if platform is None else platform
    forced = (env.get("SONORA_BUILD_MODE") or "auto").strip().lower()
    if forced in MODES:
        return forced
    if platform == "win32" or env.get("GITHUB_ACTIONS"):
        return "docker"
    return "docker" if which("docker") else "native"
