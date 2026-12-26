# haven-io: sets FIRMWARE_VERSION for the firmware (PlatformIO "pre:" script, runs in
# PlatformIO's own Python, so it works the same on Windows, Linux and in the CI).
# - Release build (CI on a v* tag): RELEASE_VERSION, without its leading "v" (v0.1.0 -> 0.1.0).
# - Any other build: the number in firmware/VERSION followed by "-dev" (0.1.0-dev).
# Raise firmware/VERSION before tagging the next release.
import os

Import("env")  # noqa: F821 (provided by PlatformIO)

with open(os.path.join(env.subst("$PROJECT_DIR"), "firmware", "VERSION"), encoding="utf-8") as f:  # noqa: F821
    base = f.read().strip()

release = os.environ.get("RELEASE_VERSION", "").strip()
if release[:1] in ("v", "V"):
    release = release[1:]
version = release or base + "-dev"

env.Append(CPPDEFINES=[("FIRMWARE_VERSION", env.StringifyMacro(version))])  # noqa: F821
print(f"Firmware version: {version}")
