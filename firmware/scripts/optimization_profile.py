# Copyright (c) 2026 sqidram. Licensed under the Apache License, Version 2.0 (see LICENSE).
# haven-io: optimisation chosen per file (PlatformIO "pre:" script).
# The radio path is built for speed (-O3, from build_flags): the radio timings, the frames and
# their AES signature. Everything else waits for the network or for a person (web server, MQTT,
# Home Assistant discovery, screen, console, files): it is built for size (-Os). Together with
# no C++ streams, this saves ~210 KB (LilyGo T3: 87 % -> 76 % of the firmware partition).
# A new file is built for size unless it is added to RADIO_PATH.
Import("env")  # noqa: F821 (provided by PlatformIO)

RADIO_PATH = (
    "firmware/src/radio/iohc_radio",
    "firmware/src/radio/sx1276.",       # sx1276.cpp / .h (not the register dump, a console tool)
    "firmware/src/radio/ticker_us",
    "firmware/src/protocol/",           # frames, AES, signatures
    "firmware/src/devices/remote_1w",   # builds and signs the 1W frames
    "firmware/src/main.cpp",            # receives the frames
)
SPEED_FLAGS = ("-O3", "-O2")


def built_for_size(env, node):
    path = node.srcnode().get_path().replace("\\", "/")
    if "firmware/src/" not in path or any(part in path for part in RADIO_PATH):
        return node
    flags = [flag for flag in env["CCFLAGS"] if flag not in SPEED_FLAGS]
    return env.Object(node, CCFLAGS=flags + ["-Os"])


# The unit tests on the PC keep their own flags (-O0 for the coverage).
if env.get("PIOPLATFORM") != "native":  # noqa: F821
    env.AddBuildMiddleware(built_for_size)  # noqa: F821
