#pragma once

#include <WebServer.h>
#include <functional>

#include "ota_updater.h"

class AdminServer {
  public:
    using OtaTriggerCallback = std::function<ota_updater::OtaCheckResult()>;
    using RotationChangeCallback = std::function<void(uint8_t)>;

    AdminServer();

    void begin(OtaTriggerCallback onOtaCheck,
               RotationChangeCallback onRotationChange = nullptr);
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

    WebServer server_;
    OtaTriggerCallback onOtaCheck_;
    RotationChangeCallback onRotationChange_;
    bool clientSeen_ = false;
    bool startRequested_ = false;
};
