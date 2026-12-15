"""Appends -DFIRMWARE_VERSION from the FIRMWARE_VERSION environment variable.

CI sets FIRMWARE_VERSION to the git tag; local builds fall back to the
default in include/config.h. Using an env var + this pre-script instead of
PLATFORMIO_BUILD_FLAGS keeps the override from replacing build_flags
(which would drop VARIANT_* and OTA_* defines).
"""

import os

Import("env")

version = os.environ.get("FIRMWARE_VERSION")
if version:
    env.Append(BUILD_FLAGS=[f'-DFIRMWARE_VERSION=\\"{version}\\"'])
