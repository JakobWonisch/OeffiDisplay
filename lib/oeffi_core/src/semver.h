#pragma once

#include <ArduinoJson.h>
#include <cstddef>
#include <string>

namespace oeffi {

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool prerelease = false;
    bool valid = false;
};

struct ReleaseAssetInfo {
    std::string tagName;
    std::string downloadUrl;
    size_t size = 0;
    bool found = false;
};

SemVer parseSemVer(const std::string& tag);
bool isNewerVersion(const std::string& current, const std::string& candidate);
// True for dev builds (e.g. "0.0.0-dev", "v0.0.0-dev"); auto-OTA skips these
// while manual "check for updates" still compares against releases normally.
bool isDevVersion(const std::string& version);

// Builds an ArduinoJson filter for GitHub's /releases/latest response.
JsonDocument makeGitHubReleaseFilter();

// Extracts tag_name and matching firmware asset URL/size from a filtered GitHub release doc.
ReleaseAssetInfo extractReleaseAsset(const JsonDocument& doc, const std::string& assetName);

}  // namespace oeffi
