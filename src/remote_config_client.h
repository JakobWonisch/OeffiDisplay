#pragma once

#include <string>

namespace remote_config_client {

enum class SyncResult {
    Disabled,     // Remote sync toggled off locally
    Synced,       // Device and server are in sync (or server config was applied)
    RetryNeeded,  // Local dirty config not yet matched on server; retry with backoff
    Error,        // Transient network / HTTP error during clean check
};

struct PushResult {
    bool ok = false;
    bool queued = false;
    std::string message;
};

struct PullResult {
    bool ok = false;
    bool applied = false;
    std::string message;
};

// Synchronizes remote configuration with the backend API.
// - Respects persistence::loadRemoteSyncEnabled().
// - Registers unknown devices by uploading local config on 404.
// - Applies server config when local is clean and server differs.
// - Enforces local-wins when persistence::isConfigDirty() is true.
// If outConfigApplied is non-null, sets it to true when a new server config
// was saved locally.
SyncResult sync(bool* outConfigApplied = nullptr);

// Returns true when HOMEBASE_URL is configured to a non-placeholder server.
bool isConfigured();

// Immediately pushes the current local configuration to the remote server.
// Clears the local dirty flag once the server echoes the matching config.
PushResult pushLocalConfig();

// Immediately fetches the remote configuration from the server and applies it
// locally (overwriting any unpushed local edits and clearing the dirty flag).
PullResult pullServerConfig();

}  // namespace remote_config_client
