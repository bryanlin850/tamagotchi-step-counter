// wifi_net.h
// Wi-Fi, NTP and the HTTPS POST to /ingest. The radio is only on inside a sync, and an update's
// download straight after one (src/core/ota.h).
#pragma once

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include "../core/hal.h"
#include "../core/networks.h"

class WifiNetwork : public luna::Network {
 public:
  // txPower for a first try at a network, retryPower for the second. sweep: each sync takes the next
  // of a few powers for both instead (TX_POWER_SWEEP).
  WifiNetwork(const char* url, wifi_power_t txPower, wifi_power_t retryPower, bool sweep)
      : url_(url), txPower_(txPower), retryPower_(retryPower), sweep_(sweep) {}

  uint32_t ms() override { return millis(); }
  void waitMs(uint32_t ms) override { delay(ms); }
  bool connect(const luna::NetworkList& nets, uint32_t timeoutMs, size_t& joined) override;
  int rssi() override { return WiFi.status() == WL_CONNECTED ? static_cast<int>(WiFi.RSSI()) : 0; }
  void startTimeSync() override;
  bool timeSynced(uint32_t& epoch) override;
  int postIngest(const std::string& body, const char* token, uint32_t timeoutMs, std::string& response) override;
  void disconnect() override;
  bool reach(uint32_t timeoutMs) override;
  int openDownload(const char* url, uint32_t from, uint32_t timeoutMs, uint32_t& length) override;
  int readDownload(uint8_t* buf, size_t cap, uint32_t waitMs) override;
  void closeDownload() override;

 private:
  const char* url_;
  wifi_power_t txPower_;
  wifi_power_t retryPower_;
  bool sweep_;
  // The download that is open, if one is.
  NetworkClientSecure dlClient_;
  HTTPClient dlHttp_;
  bool dlOpen_ = false;
};
