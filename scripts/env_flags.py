"""Appends -D build flags from environment variables that are set.

CI sets FIRMWARE_VERSION to the git tag and THEFT_BEACON_URL /
THEFT_BEACON_TOKEN from repo variables/secrets so released binaries can reach
the theft-beacon endpoint. Local builds leave them unset and fall back to the
defaults in include/config.h / include/config_battery.h. Using env vars + this
pre-script instead of PLATFORMIO_BUILD_FLAGS keeps the override from replacing
build_flags (which would drop VARIANT_* and OTA_* defines).

Values land on the compiler command line — keep them free of quotes and spaces
(a hex or base64url token is fine).
"""

import os

Import("env")

for var in (
    "FIRMWARE_VERSION",
    "HOMEBASE_URL",
    "HOMEBASE_TOKEN",
    "THEFT_BEACON_URL",
    "THEFT_BEACON_TOKEN",
    "HEARTBEAT_URL",
):
    value = os.environ.get(var)
    if value:
        env.Append(BUILD_FLAGS=[f'-D{var}=\\"{value}\\"'])
