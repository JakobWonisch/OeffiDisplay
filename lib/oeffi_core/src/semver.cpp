#include "semver.h"

#include <cctype>
#include <cstdlib>

namespace oeffi {

SemVer parseSemVer(const std::string& tag) {
    SemVer v;
    if (tag.empty()) {
        return v;
    }

    size_t pos = 0;
    if (tag[pos] == 'v' || tag[pos] == 'V') {
        pos++;
    }

    auto parsePart = [&](int& out) -> bool {
        if (pos >= tag.size() || !std::isdigit(static_cast<unsigned char>(tag[pos]))) {
            return false;
        }
        long val = 0;
        while (pos < tag.size() && std::isdigit(static_cast<unsigned char>(tag[pos]))) {
            val = val * 10 + (tag[pos] - '0');
            if (val > 999999) {
                return false;
            }
            pos++;
        }
        out = static_cast<int>(val);
        return true;
    };

    if (!parsePart(v.major)) {
        return v;
    }
    if (pos >= tag.size() || tag[pos] != '.') {
        return v;
    }
    pos++;
    if (!parsePart(v.minor)) {
        return v;
    }
    if (pos < tag.size() && tag[pos] == '.') {
        pos++;
        if (!parsePart(v.patch)) {
            return v;
        }
    }

    // Allow end-of-string or pre-release/build suffix (-beta, +build)
    if (pos < tag.size()) {
        if (tag[pos] == '-') {
            v.prerelease = true;
        } else if (tag[pos] != '+') {
            return v;
        }
    }

    v.valid = true;
    return v;
}

bool isNewerVersion(const std::string& current, const std::string& candidate) {
    SemVer cur = parseSemVer(current);
    SemVer cand = parseSemVer(candidate);
    if (!cur.valid || !cand.valid) {
        return false;
    }
    if (cand.major != cur.major) {
        return cand.major > cur.major;
    }
    if (cand.minor != cur.minor) {
        return cand.minor > cur.minor;
    }
    if (cand.patch != cur.patch) {
        return cand.patch > cur.patch;
    }
    // Stable release is newer than a matching prerelease (e.g., 1.0.0 > 1.0.0-rc1)
    return cur.prerelease && !cand.prerelease;
}

bool isDevVersion(const std::string& version) {
    SemVer v = parseSemVer(version);
    if (!v.valid || !v.prerelease) {
        return false;
    }
    size_t dash = version.find('-');
    if (dash == std::string::npos) {
        return false;
    }
    size_t end = version.find('+', dash + 1);
    std::string pre = version.substr(dash + 1, end == std::string::npos ? std::string::npos : end - dash - 1);
    return pre == "dev" || pre.rfind("dev.", 0) == 0 || pre.rfind("dev-", 0) == 0;
}

JsonDocument makeGitHubReleaseFilter() {
    JsonDocument filter;
    filter["tag_name"] = true;
    JsonObject asset = filter["assets"][0].to<JsonObject>();
    asset["name"] = true;
    asset["browser_download_url"] = true;
    asset["size"] = true;
    return filter;
}

ReleaseAssetInfo extractReleaseAsset(const JsonDocument& doc, const std::string& assetName) {
    ReleaseAssetInfo info;
    const char* tag = doc["tag_name"] | "";
    if (tag[0] == '\0') {
        return info;
    }
    info.tagName = tag;

    JsonArrayConst assets = doc["assets"].as<JsonArrayConst>();
    for (JsonObjectConst asset : assets) {
        const char* name = asset["name"] | "";
        if (assetName == name) {
            const char* url = asset["browser_download_url"] | "";
            if (url[0] != '\0') {
                info.downloadUrl = url;
                info.size = asset["size"] | 0;
                info.found = true;
                return info;
            }
        }
    }
    return info;
}

}  // namespace oeffi
