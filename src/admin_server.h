#pragma once

#include <WebServer.h>
#include <functional>

#include "ota_updater.h"

class AdminServer {
  public:
    using OtaTriggerCallback = std::function<ota_updater::OtaCheckResult()>;

    AdminServer();

    void begin(OtaTriggerCallback onOtaCheck);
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
    void handleAuth();
    void handleOtaStatus();
    void handleOtaCheck();

    WebServer server_;
    OtaTriggerCallback onOtaCheck_;
    bool clientSeen_ = false;
    bool startRequested_ = false;
};
