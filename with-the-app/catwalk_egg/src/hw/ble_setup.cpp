#include "ble_setup.h"

#include <Arduino.h>
#include <WiFi.h>
// Tells the core this sketch uses Bluetooth LE; without it the core frees the Bluetooth
// controller's memory at boot and the radio can never start.
#include <esp32-hal-alloc-ble-mem.h>
#include <esp_srp.h>
#include <esp_wifi.h>
#include <network_provisioning/scheme_ble.h>
#include <protocomm_ble.h>
#include <protocomm_security.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wifi_names.h"

namespace {

using Kind = luna::SetupNews::Kind;

// The service UUID Espressif's provisioning apps look for (021a9004-0382-4aea-bff4-6b3f1c5adfb4),
// as WiFiProv uses it, least significant byte first.
uint8_t kServiceUuid[16] = {0xb4, 0xdf, 0x5a, 0x1c, 0x3f, 0x6b, 0xf4, 0xbf,
                            0xea, 0x4a, 0x82, 0x03, 0x04, 0x90, 0x1a, 0x02};
constexpr uint32_t kCleanupMs = 1000;  // after stop: time for luna-commit's answer to reach the phone
constexpr uint32_t kGoneWaitMs = 4000;  // then the longest the core gets to take the manager down
constexpr int kSaltBytes = 16;
// How often freeing the manager after a failed join is tried again (freeManager).
constexpr int kFreeTries = 5;
// And how often the manager is told of a join's failure again (NETWORK_PROV_WIFI_CRED_FAIL).
constexpr int kMaxRetold = 3;
// When ending a join found no room in the event queue: how soon it is asked for again.
constexpr uint32_t kAskAgainMs = 2000;

// This file's own events, so that work asked for from the app's loop or put off runs on the event
// task, in turn with the manager's and the driver's.
ESP_EVENT_DEFINE_BASE(LUNA_SETUP_EVENT);
enum : int32_t {
  kFreeManager,  // freeManager, once more
  kJoinTooLong,  // the join in hand is past kJoinMs
  kConfirmJoin,  // confirmJoin's answer, a bool: the backend answers from the network joined, or not
};

// A transmit power as the log has it, "15.0": the driver counts quarters of a dBm.
struct Dbm {
  char text[16];
  explicit Dbm(int quarters) {
    const int tenths = quarters * 10 / 4;
    snprintf(text, sizeof(text), "%d.%d", tenths / 10, tenths % 10);
  }
};

// The power the driver has now.
Dbm powerNow() {
  int8_t quarters = 0;
  esp_wifi_get_max_tx_power(&quarters);
  return Dbm(quarters);
}

// The failures the manager ends a join for by itself: a wrong password, or no such network. For
// every other it starts the next try (network_provisioning's manager.c).
bool managerEnds(uint8_t reason) {
  switch (reason) {
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_NO_AP_FOUND:
      return true;
    default:
      return false;
  }
}

// A station told to stop by this side, not a try that failed: the driver reports the end of whatever
// esp_wifi_disconnect() stopped like any other. This file's own calls are known (ending_), but the
// core's WiFi library makes one too, once: at the first failure since power-on it disconnects and
// connects again by itself (STA.cpp, first_connect), whatever its auto-reconnect is set to.
bool ownLeaving(uint8_t reason) { return reason == WIFI_REASON_ASSOC_LEAVE || reason == WIFI_REASON_STA_LEAVING; }

// protocomm frees what a handler answers with.
esp_err_t reply(const std::string& answer, uint8_t** out, ssize_t* outLen) {
  *out = static_cast<uint8_t*>(malloc(answer.size()));
  if (!*out) return ESP_ERR_NO_MEM;
  memcpy(*out, answer.data(), answer.size());
  *outLen = static_cast<ssize_t>(answer.size());
  return ESP_OK;
}

}  // namespace

bool BleSetup::start(const char* name, const char* code) {
  stop();
  if (!news_) news_ = xQueueCreate(16, sizeof(luna::SetupNews));
  if (!lock_) lock_ = xSemaphoreCreateMutex();
  if (!news_ || !lock_) return false;
  xQueueReset(news_);
  onNetwork_ = false;
  joined_ = false;
  committed_ = false;
  strncpy(name_, name, sizeof(name_) - 1);
  setInfo(R"({"v":1,"error":"not_ready"})");

  // The pairing code as the SRP6a password: only the salt and the verifier stay in memory.
  int verifierLen = 0;
  if (esp_srp_gen_salt_verifier(luna::kSrpUser, strlen(luna::kSrpUser), code, strlen(code), &salt_, kSaltBytes,
                                &verifier_, &verifierLen) != ESP_OK) {
    Serial.println("setup: could not make the SRP verifier");
    release();
    return false;
  }
  srp_.salt = salt_;
  srp_.salt_len = kSaltBytes;
  srp_.verifier = verifier_;
  srp_.verifier_len = static_cast<uint16_t>(verifierLen);

  // Only this file decides how often a join is tried (onJoinTryFailed): the core would start tries
  // of its own after a failure, behind the manager's back.
  WiFi.setAutoReconnect(false);
  // As WiFiProv does it: the Wi-Fi driver up in station mode, not joining anything yet.
  if (!WiFi.STA.begin(false)) {
    Serial.println("setup: Wi-Fi failed to start");
    release();
    return false;
  }
  network_prov_mgr_config_t config = {};
  config.scheme = network_prov_scheme_ble;
  // Keeps the Bluetooth controller's memory after a session (the FREE_* handlers give it back for
  // good), so setup mode can start again before the egg switches off.
  config.scheme_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE;
  config.app_event_handler = NETWORK_PROV_EVENT_HANDLER_NONE;
  managerGone_ = false;
  if (network_prov_mgr_init(config) != ESP_OK) {
    Serial.println("setup: provisioning manager failed to start");
    release();
    return false;
  }
  managerUp_ = true;
  esp_event_handler_register(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, onEvent, this);
  esp_event_handler_register(PROTOCOMM_TRANSPORT_BLE_EVENT, ESP_EVENT_ANY_ID, onEvent, this);
  esp_event_handler_register(PROTOCOMM_SECURITY_SESSION_EVENT, ESP_EVENT_ANY_ID, onEvent, this);
  esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, onEvent, this);
  esp_event_handler_register(LUNA_SETUP_EVENT, ESP_EVENT_ANY_ID, onEvent, this);

  bool ok = network_prov_mgr_disable_auto_stop(kCleanupMs) == ESP_OK &&
            network_prov_mgr_set_app_info("luna", "1", const_cast<const char**>(luna::kCapabilities),
                                          luna::kCapabilityCount) == ESP_OK &&
            network_prov_mgr_endpoint_create("luna-info") == ESP_OK &&
            network_prov_mgr_endpoint_create("luna-commit") == ESP_OK &&
            network_prov_scheme_ble_set_service_uuid(kServiceUuid) == ESP_OK;
  // Once provisioning runs, only stop() ends it.
  running_ = ok && network_prov_mgr_start_provisioning(NETWORK_PROV_SECURITY_2, &srp_, name_, nullptr) == ESP_OK;
  ok = running_ && network_prov_mgr_endpoint_register("luna-info", onInfo, this) == ESP_OK &&
       network_prov_mgr_endpoint_register("luna-commit", onCommit, this) == ESP_OK;
  if (!ok) {
    Serial.println("setup: Bluetooth provisioning failed to start");
    stop();
    return false;
  }
  // The scans the phone asks for, and a join's first try, at the power a sync starts with: the
  // driver's own is its full power, and it is back at that every time the radio starts.
  setPower(txPower_);
  Serial.printf("setup: advertising as %s, Wi-Fi at %s dBm\n", name_, powerNow().text);
  return true;
}

void BleSetup::setInfo(const std::string& answer) {
  if (!lock_) return;
  xSemaphoreTake(lock_, portMAX_DELAY);
  info_ = answer;
  xSemaphoreGive(lock_);
}

luna::SetupNews BleSetup::poll() {
  // A join past its time is ended on the event task, like one out of tries.
  uint32_t deadline = joinDeadlineMs_;
  if (deadline && static_cast<int32_t>(millis() - deadline) >= 0 && joinDeadlineMs_.compare_exchange_strong(deadline, 0) &&
      esp_event_post(LUNA_SETUP_EVENT, kJoinTooLong, nullptr, 0, 0) != ESP_OK) {
    // No room in the event queue: asked again shortly, unless the event task has set a time of its
    // own meanwhile (the next join's).
    uint32_t none = 0;
    const uint32_t again = millis() + kAskAgainMs;
    joinDeadlineMs_.compare_exchange_strong(none, again ? again : 1);
  }
  luna::SetupNews n;
  if (!news_ || xQueueReceive(news_, &n, 0) != pdTRUE) return luna::SetupNews();
  return n;
}

// From the app's loop, once it has asked the backend from the network the egg joined. What follows
// runs on the event task, in turn with a phone that leaves at the same moment.
void BleSetup::confirmJoin(bool online) {
  if (!running_) return;
  if (esp_event_post(LUNA_SETUP_EVENT, kConfirmJoin, &online, sizeof(online), pdMS_TO_TICKS(200)) != ESP_OK)
    Serial.println("setup: the event queue is full: the join stays unconfirmed, and the phone has to send it again");
}

void BleSetup::stop() {
  if (running_) {
    running_ = false;
    network_prov_mgr_stop_provisioning();
    // The manager stops kCleanupMs later on the event task, and the core's WiFi library then takes
    // it down there too (network_prov_mgr_deinit, when NETWORK_PROV_END comes). A call into the
    // manager meanwhile could take its lock as it is freed, so this only waits to hear it went.
    const uint32_t t0 = millis();
    while (!managerGone_ && millis() - t0 < kCleanupMs + kGoneWaitMs) delay(20);
    if (managerGone_)
      Serial.printf("setup: provisioning ended after %lu ms\n", static_cast<unsigned long>(millis() - t0));
    else
      Serial.println("setup: no word that provisioning ended; ending it here");
  }
  release();
}

// Everything start() set up, in reverse; also the end of a start() that failed halfway.
void BleSetup::release() {
  if (managerUp_) {
    if (!managerGone_) network_prov_mgr_deinit();  // it never started, or the core didn't end it
    esp_event_handler_unregister(NETWORK_PROV_EVENT, ESP_EVENT_ANY_ID, onEvent);
    esp_event_handler_unregister(PROTOCOMM_TRANSPORT_BLE_EVENT, ESP_EVENT_ANY_ID, onEvent);
    esp_event_handler_unregister(PROTOCOMM_SECURITY_SESSION_EVENT, ESP_EVENT_ANY_ID, onEvent);
    esp_event_handler_unregister(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, onEvent);
    esp_event_handler_unregister(LUNA_SETUP_EVENT, ESP_EVENT_ANY_ID, onEvent);
    managerUp_ = false;
  }
  // No handler runs any more: whatever join was in hand is over.
  joining_ = ending_ = noAnswer_ = left_ = false;
  tries_ = freeTries_ = retold_ = 0;
  joinDeadlineMs_ = 0;
  WiFi.setAutoReconnect(true);  // as a sync's joins have it
  // Wi-Fi off through the core, which keeps its own idea of the driver's state. The manager saved
  // the phone's network in the driver's flash (it sets the storage to flash for that, whatever
  // WiFi.persistent says), and the egg keeps its networks in its own list (and only after a
  // commit), so the station's settings are blanked first. (This used to be
  // esp_wifi_restore, which also put the driver back in its default access-point mode behind the
  // core's back. Switching off then freed the station's interface without telling WiFi.STA, and
  // the first WiFi.begin after setup, in the same boot, wrote into it.)
  if (WiFi.getMode() != WIFI_MODE_NULL) WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
  onNetwork_ = false;
  joined_ = false;
  memset(ssid_, 0, sizeof(ssid_));
  free(salt_);
  free(verifier_);
  salt_ = verifier_ = nullptr;
  srp_ = {};
  setInfo("");
}

void BleSetup::post(const luna::SetupNews& n) {
  if (news_ && xQueueSend(news_, &n, 0) != pdTRUE) Serial.println("setup: news queue full, dropped one");
}

void BleSetup::post(Kind kind) {
  luna::SetupNews n;
  n.kind = kind;
  post(n);
}

void BleSetup::onEvent(void* arg, esp_event_base_t base, int32_t id, void* data) {
  BleSetup* self = static_cast<BleSetup*>(arg);
  if (base == PROTOCOMM_TRANSPORT_BLE_EVENT) {
    if (id == PROTOCOMM_TRANSPORT_BLE_CONNECTED) {
      self->post(Kind::PhoneConnected);
    } else if (id == PROTOCOMM_TRANSPORT_BLE_DISCONNECTED) {
      // The next phone must find the egg free to list networks and to take one: whatever this
      // phone had it doing with Wi-Fi is undone, unless it told the egg to keep the pairing.
      if (!self->committed_) {
        if (self->joining_ && !self->ending_) {
          Serial.printf("setup: the phone left while \"%s\" was being joined: ending the join\n", self->ssid_);
          self->left_ = true;
          self->endJoin(nullptr);
        } else if (self->onNetwork_) {
          self->leaveNetwork("the phone left before the pairing was kept");
        }
      }
      self->post(Kind::PhoneLeft);
    }
  } else if (base == PROTOCOMM_SECURITY_SESSION_EVENT) {
    if (id == PROTOCOMM_SECURITY_SESSION_SETUP_OK) self->post(Kind::CodeOk);
    else if (id == PROTOCOMM_SECURITY_SESSION_CREDENTIALS_MISMATCH) self->post(Kind::WrongCode);
  } else if (base == WIFI_EVENT) {
    // Registered for WIFI_EVENT_STA_DISCONNECTED only. Once this side ends a join, what the driver
    // reports is this side's own doing (endJoin).
    if (self->joining_ && !self->ending_)
      self->onJoinTryFailed(*static_cast<const wifi_event_sta_disconnected_t*>(data));
  } else if (base == LUNA_SETUP_EVENT) {
    if (id == kFreeManager) {
      self->freeManager();
    } else if (id == kConfirmJoin) {
      if (!*static_cast<const bool*>(data)) self->leaveNetwork("the backend doesn't answer from there");
      else if (self->onNetwork_) self->joined_ = true;  // a phone that left meanwhile took the egg off it
    } else if (id == kJoinTooLong && self->joining_ && !self->ending_) {
      Serial.printf("setup: \"%s\" not joined %lu s after the phone sent it: ending the join\n", self->ssid_,
                    static_cast<unsigned long>((millis() - self->joinStartMs_) / 1000));
      self->noAnswer_ = true;
      self->endJoin(nullptr);
    }
  } else if (base == NETWORK_PROV_EVENT) {
    switch (id) {
      case NETWORK_PROV_DEINIT:
        self->managerGone_ = true;
        break;
      case NETWORK_PROV_WIFI_CRED_RECV: {
        const wifi_sta_config_t* sta = static_cast<const wifi_sta_config_t*>(data);
        luna::SetupNews n;
        n.kind = Kind::Joining;
        // Neither field is terminated when it is full length.
        memcpy(n.ssid, sta->ssid, strnlen(reinterpret_cast<const char*>(sta->ssid), sizeof(sta->ssid)));
        memcpy(n.pass, sta->password, strnlen(reinterpret_cast<const char*>(sta->password), sizeof(sta->password)));
        self->joined_ = false;
        self->post(n);
        memset(n.pass, 0, sizeof(n.pass));
        // The join starts: its tries are counted from here, and it has kJoinMs.
        memset(self->ssid_, 0, sizeof(self->ssid_));
        strncpy(self->ssid_, n.ssid, sizeof(self->ssid_) - 1);
        self->joining_ = true;
        self->ending_ = self->noAnswer_ = self->left_ = false;
        self->tries_ = self->freeTries_ = self->retold_ = 0;
        self->joinStartMs_ = self->tryStartMs_ = millis();
        const uint32_t deadline = self->joinStartMs_ + kJoinMs;
        self->joinDeadlineMs_ = deadline ? deadline : 1;  // 0 is no join
        self->setPower(self->powerFor(1));
        Serial.printf("setup: joining \"%s\": try 1 of %d at %s dBm\n", self->ssid_, kMaxJoinTries, powerNow().text);
        break;
      }
      case NETWORK_PROV_WIFI_CRED_FAIL: {
        // Neither a join in hand nor a network joined: a join that was ended twice over says so twice.
        if (!self->joining_ && !self->onNetwork_) break;
        luna::SetupNews n;
        n.kind = Kind::JoinFailed;
        n.noAnswer = self->noAnswer_;
        n.notFound = !n.noAnswer &&
                     *static_cast<network_prov_wifi_sta_fail_reason_t*>(data) == NETWORK_PROV_WIFI_STA_AP_NOT_FOUND;
        // The phone asks the manager how the join went, and the manager answers with what the driver
        // told it last. Since it called the join failed that can be a disconnect of this side's own
        // (ownLeaving), which it takes for a try to make again, and the phone would hear
        // "connecting" until it gave up. So the manager is told of the failure once more, behind
        // that, and the NETWORK_PROV_WIFI_CRED_FAIL that follows comes here again.
        network_prov_wifi_sta_state_t state = NETWORK_PROV_WIFI_STA_DISCONNECTED;
        if (network_prov_mgr_get_wifi_state(&state) == ESP_OK && state == NETWORK_PROV_WIFI_STA_CONNECTING &&
            self->retold_ < kMaxRetold) {
          self->retold_++;
          Serial.printf("setup: the manager is trying \"%s\" again after calling it failed: telling it once more\n",
                        self->ssid_);
          self->endJoin(nullptr, n.notFound ? WIFI_REASON_NO_AP_FOUND : WIFI_REASON_AUTH_FAIL);
          break;
        }
        self->onNetwork_ = false;
        self->joined_ = false;
        self->post(n);
        Serial.printf("setup: \"%s\" not joined, %d failed tr%s in %lu ms: %s\n", self->ssid_, self->tries_,
                      self->tries_ == 1 ? "y" : "ies", static_cast<unsigned long>(millis() - self->joinStartMs_),
                      n.noAnswer ? "the router never let the egg in"
                      : self->left_ ? "ended here"
                      : n.notFound ? "no such network"
                                   : "wrong password");
        // Stops the tries and lets the phone send another network.
        self->freeManager();
        break;
      }
      case NETWORK_PROV_WIFI_CRED_SUCCESS: {
        // On the network. luna-commit waits for confirmJoin: the app's loop asks the backend from
        // here first (Joined is its cue).
        self->onNetwork_ = true;
        self->post(Kind::Joined);
        wifi_ap_record_t ap = {};
        const bool known = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
        Serial.printf("setup: joined \"%s\" on try %d in %lu ms at %s dBm: channel %u, %s, %d dBm\n", self->ssid_,
                      self->tries_ + 1, static_cast<unsigned long>(millis() - self->joinStartMs_), powerNow().text,
                      known ? ap.primary : 0, known ? wifiAuthName(ap.authmode) : "security unknown",
                      known ? ap.rssi : 0);
        // The power that got in stays until setup mode ends.
        self->joining_ = false;
        self->joinDeadlineMs_ = 0;
        break;
      }
      default:
        break;
    }
  }
}

void BleSetup::setPower(wifi_power_t power) {
  const esp_err_t err = esp_wifi_set_max_tx_power(static_cast<int8_t>(power));
  if (err != ESP_OK)
    Serial.printf("setup: could not set the transmit power to %s dBm (error 0x%x)\n", Dbm(power).text, err);
}

// A try at the phone's network failed. The manager starts the next by itself, unless the failure
// is one it ends the join for (then NETWORK_PROV_WIFI_CRED_FAIL follows). The last try's failure
// ends the join here.
void BleSetup::onJoinTryFailed(const wifi_event_sta_disconnected_t& d) {
  if (ownLeaving(d.reason)) {
    // The core's WiFi library starting the try over: the one it starts is the join's next, at the
    // power the failure before it set.
    Serial.printf("setup: reason %u %s is the egg's own disconnect, not a failed try\n", d.reason,
                  WiFi.STA.disconnectReasonName(static_cast<wifi_err_reason_t>(d.reason)));
    return;
  }
  const uint32_t now = millis();
  tries_++;
  const bool managers = managerEnds(d.reason);
  const bool last = tries_ >= kMaxJoinTries;
  char next[64] = "";
  if (last) {
    snprintf(next, sizeof(next), ": that was the last try");
  } else if (!managers) {
    setPower(powerFor(tries_ + 1));
    snprintf(next, sizeof(next), ": try %d at %s dBm", tries_ + 1, powerNow().text);
  }
  Serial.printf("setup: try %d of %d failed after %lu ms, reason %u %s, router %02x:%02x:%02x:%02x:%02x:%02x at %d dBm%s\n",
                tries_, kMaxJoinTries, static_cast<unsigned long>(now - tryStartMs_), d.reason,
                WiFi.STA.disconnectReasonName(static_cast<wifi_err_reason_t>(d.reason)), d.bssid[0], d.bssid[1],
                d.bssid[2], d.bssid[3], d.bssid[4], d.bssid[5], d.rssi, next);
  tryStartMs_ = now;
  if (managers || !last) return;  // the manager ends the join for this failure, or starts the next try
  noAnswer_ = true;
  endJoin(&d);
}

// Ends the join in hand as failed. The manager only does that for a failure it knows, so it is
// handed one: a failed sign-on by default, which is what it then tells the phone
// (NETWORK_PROV_WIFI_CRED_FAIL comes next, and frees the manager).
void BleSetup::endJoin(const wifi_event_sta_disconnected_t* last, uint8_t reason) {
  ending_ = true;
  joinDeadlineMs_ = 0;
  esp_wifi_disconnect();  // the try in hand: the manager starts one after every failure
  wifi_event_sta_disconnected_t told = {};
  if (last) told = *last;
  told.reason = reason;
  if (esp_event_post(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, &told, sizeof(told), 0) == ESP_OK) return;
  // No room in the event queue: the join goes on for now, and poll() asks again shortly.
  Serial.println("setup: the event queue is full; ending the join in a moment");
  ending_ = false;
  const uint32_t again = millis() + kAskAgainMs;
  joinDeadlineMs_ = again ? again : 1;
}

// After a failed join: the manager back to taking a network and scanning, and nothing joining. Its
// own way back blanks the station's settings, which the driver refuses while a try is in hand, and
// the manager starts a try at every failure it doesn't know: this side's disconnect makes one, and
// the core starts one more after the first failure of a start-up. Both calls run in one go on the
// event task, where the manager can't come between them; if the core's did, once more behind it.
void BleSetup::freeManager() {
  esp_wifi_disconnect();
  const esp_err_t err = network_prov_mgr_reset_wifi_sm_state_on_failure();
  if (err != ESP_OK && ++freeTries_ <= kFreeTries &&
      esp_event_post(LUNA_SETUP_EVENT, kFreeManager, nullptr, 0, 0) == ESP_OK)
    return;
  if (err != ESP_OK)
    Serial.printf("setup: the manager kept the failed join (error 0x%x): setup mode has to start again\n", err);
  joinOver();
}

// No join in hand any more; the scans the phone asks for next are at the first power again.
void BleSetup::joinOver() {
  joining_ = ending_ = noAnswer_ = left_ = false;
  tries_ = freeTries_ = retold_ = 0;
  joinDeadlineMs_ = 0;
  setPower(txPower_);
}

// The egg is on the phone's network and isn't to stay: the phone left before it told the egg to keep
// the pairing, or the network leads nowhere. The manager's own way of starting over takes the egg
// off the network and has it list and take networks again; luna-commit is refused until the next
// join. Nothing to do when the egg is on no network (it has left already).
void BleSetup::leaveNetwork(const char* why) {
  if (!onNetwork_.exchange(false)) return;
  joined_ = false;
  esp_err_t err = network_prov_mgr_reset_wifi_sm_state_for_reprovision();
  if (err != ESP_OK) {
    esp_wifi_disconnect();  // it blanks the station's settings first, which wants nothing in hand
    err = network_prov_mgr_reset_wifi_sm_state_for_reprovision();
  }
  setPower(txPower_);
  if (err == ESP_OK)
    Serial.printf("setup: off \"%s\" again: %s\n", ssid_, why);
  else
    Serial.printf("setup: %s, and the manager kept \"%s\" (error 0x%x): setup mode has to start again\n", why, ssid_,
                  err);
}

esp_err_t BleSetup::onInfo(uint32_t, const uint8_t*, ssize_t, uint8_t** out, ssize_t* outLen, void* arg) {
  BleSetup* self = static_cast<BleSetup*>(arg);
  xSemaphoreTake(self->lock_, portMAX_DELAY);
  std::string answer = self->info_;
  xSemaphoreGive(self->lock_);
  return reply(answer, out, outLen);
}

esp_err_t BleSetup::onCommit(uint32_t, const uint8_t* in, ssize_t inLen, uint8_t** out, ssize_t* outLen, void* arg) {
  BleSetup* self = static_cast<BleSetup*>(arg);
  // On the network, with the app's loop still asking the backend from there (confirmJoin hasn't
  // come): an app from before that check commits the moment the manager calls the egg connected, so
  // its commit waits here for the answer and isn't refused. The wait ends as well when the egg goes
  // off the network: the check failed, or the phone left.
  const uint32_t t0 = millis();
  while (self->onNetwork_ && !self->joined_ && millis() - t0 < kCommitWaitMs) vTaskDelay(pdMS_TO_TICKS(50));
  if (millis() - t0 >= 50)
    Serial.printf("setup: luna-commit waited %lu ms for the check of the network\n",
                  static_cast<unsigned long>(millis() - t0));
  bool accepted = false;
  luna::Pet pet = luna::Pet::Unset;
  std::string answer = luna::commitAnswer(reinterpret_cast<const char*>(in), inLen > 0 ? static_cast<size_t>(inLen) : 0,
                                          self->joined_, accepted, pet);
  if (accepted) {
    self->committed_ = true;  // before the answer goes: the phone leaves as soon as it has it
    luna::SetupNews n;
    n.kind = Kind::Committed;
    n.pet = pet;
    self->post(n);
  }
  return reply(answer, out, outLen);
}
