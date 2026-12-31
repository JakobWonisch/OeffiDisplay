"""Appends -D build flags from environment variables that are set.

CI sets FIRMWARE_VERSION to the git tag and HOMEBASE_URL / HOMEBASE_TOKEN from
the "Deploy" GitHub environment so released binaries can reach the homebase server.
Local builds leave them unset and fall back to the defaults in include/config.h.
Using env vars + this pre-script instead of PLATFORMIO_BUILD_FLAGS keeps the
override from replacing build_flags (which would drop VARIANT_* and OTA_*
defines).

Values land on the compiler command line — keep them free of quotes and spaces
(a hex or base64url token is fine).
"""

import os

Import("env")

for var in (
    "FIRMWARE_VERSION",
    "HOMEBASE_URL",
    "HOMEBASE_TOKEN",
    "HEARTBEAT_URL",
):
    value = os.environ.get(var)
    if value:
        env.Append(BUILD_FLAGS=[f'-D{var}=\\"{value}\\"'])
