#pragma once

namespace remote_config_client {

enum class SyncResult {
    Disabled,     // Remote sync toggled off locally
    Synced,       // Device and server are in sync (or server config was applied)
    RetryNeeded,  // Local dirty config not yet matched on server; retry with backoff
    Error,        // Transient network / HTTP error during clean check
};

// Synchronizes remote configuration with the backend API.
// - Respects persistence::loadRemoteSyncEnabled().
// - Registers unknown devices by uploading local config on 404.
// - Applies server config when local is clean and server differs.
// - Enforces local-wins when persistence::isConfigDirty() is true.
// If outConfigApplied is non-null, sets it to true when a new server config
// was saved locally.
SyncResult sync(bool* outConfigApplied = nullptr);

}  // namespace remote_config_client
