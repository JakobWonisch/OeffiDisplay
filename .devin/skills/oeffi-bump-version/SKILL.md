---
name: oeffi-bump-version
description: Bump the OeffiDisplay firmware version by tagging main with the next vX.Y.Z release tag to trigger the GitHub Actions OTA release workflow
---

# oeffi-bump-version

Releases in `JakobWonisch/OeffiDisplay` are driven by `vX.Y.Z` git tags via `.github/workflows/firmware.yml` (which injects `FIRMWARE_VERSION` from the tag and publishes `firmware-wall.bin`, `firmware-battery.bin`, and `firmware.bin` as GitHub Release assets for OTA).

Do NOT edit `FIRMWARE_VERSION` in `include/config.h` — it stays `"0.0.0-dev"` so local dev builds skip auto-OTA updates.

## Steps

1. Fetch the latest `origin/main` and tags:
   ```bash
   git fetch --tags origin main
   ```
2. Find the latest `v*` release tag and check what commits are unreleased on `origin/main` since it:
   ```bash
   git tag --sort=-v:refname | grep '^v' | head -n 5
   git log <latest-tag>..origin/main --oneline
   ```
   If there are no new commits on `origin/main` since the latest tag, stop and ask the user before tagging.
3. Choose the next version: bump the **patch** version by default (e.g. `v1.0.8` -> `v1.0.9`), unless the user asks for a minor or major bump.
4. Create an annotated tag directly on `origin/main` with just the version as the tag message (no AI/agent trailers) and push it:
   ```bash
   git tag -a vX.Y.Z origin/main -m "vX.Y.Z"
   git push origin vX.Y.Z
   ```
5. Verify the `Firmware Build & OTA Release` GitHub Actions workflow started for `vX.Y.Z` (e.g. `gh run list -R JakobWonisch/OeffiDisplay --limit 3`) and share the workflow link with the user.
