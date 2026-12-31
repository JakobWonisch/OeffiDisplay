#pragma once

#include <WebServer.h>
#include <functional>

#include "ota_updater.h"
#include "remote_config_client.h"

class AdminServer {
  public:
    using OtaTriggerCallback = std::function<ota_updater::OtaCheckResult()>;
    using RotationChangeCallback = std::function<void(uint8_t)>;
    using ConfigChangeCallback = std::function<void()>;
    using RemotePushCallback = std::function<remote_config_client::PushResult()>;
    using RemotePullCallback = std::function<remote_config_client::PullResult()>;

    AdminServer();

    void begin(OtaTriggerCallback onOtaCheck,
               RotationChangeCallback onRotationChange = nullptr,
               ConfigChangeCallback onConfigChange = nullptr,
               RemotePushCallback onRemotePush = nullptr,
               RemotePullCallback onRemotePull = nullptr);
    void handleClient();

    bool wasClientSeen() const { return clientSeen_; }
    bool wasStartRequested() const { return startRequested_; }
    void resetStartRequested() { startRequested_ = false; }

  private:
    bool requireAuth();
    void handleRoot();
    void handleStops();
    void handleStart();
    void handleQuiet();
    void handleRefresh();
    void handleRotation();
    void handleAuth();
    void handleOtaStatus();
    void handleOtaCheck();
    void handleRemotePush();
    void handleRemotePull();

    WebServer server_;
    OtaTriggerCallback onOtaCheck_;
    RotationChangeCallback onRotationChange_;
    ConfigChangeCallback onConfigChange_;
    RemotePushCallback onRemotePush_;
    RemotePullCallback onRemotePull_;
    bool clientSeen_ = false;
    bool startRequested_ = false;
};
