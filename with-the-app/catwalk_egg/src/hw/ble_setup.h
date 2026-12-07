// ble_setup.h
// Setup mode's radio (core/pairing.h): ESP-IDF unified provisioning (network_provisioning) over
// Bluetooth LE, as Espressif's ESPProvision library on the phone expects it. Security 2 (SRP6a)
// with the pairing code as the password, the luna-info and luna-commit endpoints, and auto-stop
// off, so the session stays open after Wi-Fi joins until the phone commits.
//
// The manager and the Bluetooth stack call back from their own tasks; what they report waits in a
// queue for the app's loop (poll()).
//
// Joining the network the phone sends is the manager's work, but how hard it tries is decided here:
// the manager only calls a join failed for a wrong password or a network that isn't there, and
// tries anything else again for ever without a word to the phone (a router that doesn't answer,
// reason 2, which is also what a wrong password looks like on some WPA3 networks). While it tries,
// it takes no other network and can't scan, so the phone can only lose the egg. So a join gets
// kMaxJoinTries tries, at the transmit powers a sync uses (config.h TX_POWER, TX_POWER_RETRY: the
// radio's own full power is what some boards can't be heard at), and is then ended as failed, so
// the phone hears it and can send the password again or another network.
//
// The core's WiFi library takes a hand once as well: at the first failure since power-on it
// disconnects and connects again by itself. That disconnect isn't a try that failed, so it isn't
// counted as one; and when it comes behind a failure the manager ended the join for, the manager
// takes it for a try to make again and would tell the phone "connecting" from then on, so it is told
// of the failure once more (NETWORK_PROV_WIFI_CRED_FAIL in ble_setup.cpp).
//
// A phone that leaves before luna-commit leaves the egg as it found it: a join in hand is ended, and
// an egg that had joined goes off its network again. The next phone starts with the list of networks,
// and a manager that has joined gives neither that (it takes a scan's results only before it has a
// network, so the phone's request for the list never ends) nor a way to send another network.
//
// An egg on the phone's network isn't yet one the pairing can be kept on: the app's loop first asks
// the backend from there (core/app, Network::reach) and says how it went with confirmJoin. Only
// then is luna-commit taken; a network that leads nowhere is left, as when the phone leaves.
#pragma once

#include <WiFi.h>
#include <esp_err.h>
#include <esp_event.h>
#include <esp_wifi_types.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <network_provisioning/manager.h>
#include <sys/types.h>

#include <atomic>
#include <string>

#include "../core/hal.h"

class BleSetup : public luna::SetupRadio {
 public:
  // The tries a join gets before it is ended as failed. One takes about 9 s (a scan of every
  // channel with Bluetooth sharing the radio, then the router's second to answer), and the app
  // waits a minute for the join.
  static constexpr int kMaxJoinTries = 4;
  // And the longest a join may take whatever it is doing (a router that lets the egg in and then
  // gives it no address says nothing more): past the tries, short of the app's minute.
  static constexpr uint32_t kJoinMs = 45000;
  // luna-commit waits for the check of a network just joined to end, however long that takes (an
  // app from before that check commits as soon as the manager says the egg is connected). The check
  // always ends; this is only the most a Bluetooth request can be kept waiting, short of the 30 s
  // after which the phone's side drops the link.
  static constexpr uint32_t kCommitWaitMs = 25000;

  // txPower for a join's first and third tries and for the scans, retryPower for its second and
  // fourth, as a sync has them (WifiNetwork).
  BleSetup(wifi_power_t txPower, wifi_power_t retryPower) : txPower_(txPower), retryPower_(retryPower) {}

  bool start(const char* name, const char* code) override;
  void setInfo(const std::string& answer) override;
  luna::SetupNews poll() override;
  void confirmJoin(bool online) override;
  void stop() override;

 private:
  static void onEvent(void* self, esp_event_base_t base, int32_t id, void* data);
  static esp_err_t onInfo(uint32_t session, const uint8_t* in, ssize_t inLen, uint8_t** out, ssize_t* outLen, void* self);
  static esp_err_t onCommit(uint32_t session, const uint8_t* in, ssize_t inLen, uint8_t** out, ssize_t* outLen,
                            void* self);
  void post(const luna::SetupNews& n);
  void post(luna::SetupNews::Kind kind);
  void release();
  // The rest runs on the event task, as onEvent does.
  wifi_power_t powerFor(int tryNumber) const { return tryNumber % 2 ? txPower_ : retryPower_; }
  void setPower(wifi_power_t power);
  void onJoinTryFailed(const wifi_event_sta_disconnected_t& d);
  void endJoin(const wifi_event_sta_disconnected_t* last, uint8_t reason = WIFI_REASON_AUTH_FAIL);
  void freeManager();
  void joinOver();
  void leaveNetwork(const char* why);

  wifi_power_t txPower_;
  wifi_power_t retryPower_;
  bool running_ = false;
  bool managerUp_ = false;
  std::atomic<bool> managerGone_{false};  // NETWORK_PROV_DEINIT came: the core took the manager down
  QueueHandle_t news_ = nullptr;
  SemaphoreHandle_t lock_ = nullptr;  // guards info_
  std::string info_;
  std::atomic<bool> onNetwork_{false};  // the manager has the egg on the phone's network, with an address
  std::atomic<bool> joined_{false};     // and the backend answers from there: luna-commit is taken
  std::atomic<bool> committed_{false};  // luna-commit was accepted: the pairing is the egg's to keep
  // A join, from the phone's network to its end. Only the event task touches these.
  bool joining_ = false;     // the manager is trying the network the phone sent
  bool ending_ = false;      // this side ended the join: what the driver says now is its own doing
  bool noAnswer_ = false;    // ended here: the router never let the egg in
  bool left_ = false;        // ended here: the phone left
  int tries_ = 0;            // the tries that have failed
  int freeTries_ = 0;        // the times freeing the manager was put off
  int retold_ = 0;           // the times the manager was told of the failure again
  uint32_t joinStartMs_ = 0;
  uint32_t tryStartMs_ = 0;
  char ssid_[33] = "";       // the network, for the log
  // When the join in hand has taken too long, 0 with none in hand: set on the event task, watched
  // from poll().
  std::atomic<uint32_t> joinDeadlineMs_{0};
  // These must stay put while the manager runs: it keeps the pointers.
  char name_[luna::kRadioNameMax] = "";
  char* salt_ = nullptr;      // from esp_srp_gen_salt_verifier, freed in release()
  char* verifier_ = nullptr;
  network_prov_security2_params_t srp_{};
};
