#include "wifi_net.h"

#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <esp_sntp.h>
#include <string.h>
#include <time.h>

#include <algorithm>

#include "../core/civil_time.h"
#include "wifi_names.h"

namespace {

constexpr size_t kMaxSeen = 24;
// One try at joining a network: a join takes 1 to 2.5 s, and now and then up to 7.
constexpr uint32_t kTryMs = 8000;
// Not worth a try with less than this left.
constexpr uint32_t kMinTryMs = 2500;
// After a failed try, the radio stays quiet this long before the next.
constexpr uint32_t kRetryPauseMs = 500;
// reach(): not worth asking the backend with less than this left.
constexpr uint32_t kMinReachMs = 2500;
// reach(): the longest the connection itself gets (the handshake and the answer share the rest).
constexpr uint32_t kReachConnectMs = 2000;
// TX_POWER_SWEEP: each sync takes the next of these (config.h).
constexpr wifi_power_t kSweepPowers[] = {WIFI_POWER_19_5dBm, WIFI_POWER_15dBm, WIFI_POWER_11dBm, WIFI_POWER_8_5dBm};

// What the driver said during one try, set from the Wi-Fi event task: when it first associated,
// and the reason for each failed join or drop, in order (the driver retries on its own in between).
constexpr size_t kMaxReasons = 8;
volatile uint32_t associatedAtMs = 0;
volatile uint8_t reasons[kMaxReasons];
volatile size_t reasonCount = 0;

void onStaEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_CONNECTED) {
    if (!associatedAtMs) associatedAtMs = millis();
  } else if (event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    size_t n = reasonCount;
    if (n < kMaxReasons) reasons[n] = info.wifi_sta_disconnected.reason;
    reasonCount = n + 1;
  }
}

void startTry() {
  associatedAtMs = 0;
  reasonCount = 0;
}

// "reason 2 AUTH_EXPIRE x3, then 15 4WAY_HANDSHAKE_TIMEOUT", or "the driver gave no reason".
void printReasons() {
  size_t n = std::min(static_cast<size_t>(reasonCount), kMaxReasons);
  if (n == 0) {
    Serial.print("the driver gave no reason");
    return;
  }
  Serial.print(n == 1 ? "reason " : "reasons ");
  for (size_t i = 0; i < n;) {
    size_t j = i;
    while (j < n && reasons[j] == reasons[i]) j++;
    Serial.printf("%s%u %s", i ? ", then " : "", reasons[i],
                  WiFi.STA.disconnectReasonName(static_cast<wifi_err_reason_t>(reasons[i])));
    if (j - i > 1) Serial.printf(" x%u", static_cast<unsigned>(j - i));
    i = j;
  }
  if (reasonCount > kMaxReasons) Serial.printf(" and %u more", static_cast<unsigned>(reasonCount - kMaxReasons));
}

}  // namespace

bool WifiNetwork::connect(const luna::NetworkList& nets, uint32_t timeoutMs, size_t& joined) {
  const uint32_t start = millis();
  static bool hooked = false;
  if (!hooked) hooked = WiFi.onEvent(onStaEvent) != 0;
  static size_t syncs = 0;
  const wifi_power_t swept = kSweepPowers[syncs++ % (sizeof(kSweepPowers) / sizeof(kSweepPowers[0]))];
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  // A quick active scan (about 120 ms a channel) to try the strongest known network first.
  int found = WiFi.scanNetworks(false, false, false, 120);
  String names[kMaxSeen];
  luna::SeenNetwork seen[kMaxSeen];
  size_t seenCount = found > 0 ? std::min(static_cast<size_t>(found), kMaxSeen) : 0;
  for (size_t i = 0; i < seenCount; i++) {
    names[i] = WiFi.SSID(i);
    seen[i] = {names[i].c_str(), static_cast<int>(WiFi.RSSI(i))};
  }
  size_t order[luna::NetworkList::kCapacity];
  size_t n = luna::orderNetworks(nets, seen, seenCount, order);

  // What the scan made of each saved network, so a failed join can be told apart from one out of range.
  Serial.printf("Wi-Fi: the scan found %d network(s)", found > 0 ? found : 0);
  for (size_t k = 0; k < n; k++) {
    const char* ssid = nets[order[k]].ssid;
    int i = -1;
    for (size_t s = 0; s < seenCount && i < 0; s++)
      if (names[s] == ssid) i = static_cast<int>(s);
    if (i < 0)
      Serial.printf("; \"%s\" not among them", ssid);
    else
      Serial.printf("; \"%s\" at %d dBm, channel %ld, %s", ssid, static_cast<int>(WiFi.RSSI(i)),
                    static_cast<long>(WiFi.channel(i)), wifiAuthName(WiFi.encryptionType(i)));
  }
  Serial.println();
  WiFi.scanDelete();

  // The strongest saved network, then that one again at the retry power (a router sometimes ignores
  // the egg for a few seconds, and a detuned antenna can fail at one power and join at a lower one),
  // then the others while there is time.
  for (size_t k = 0; n > 0 && k <= n; k++) {
    const bool retry = k == 1;
    const size_t index = order[k == 0 ? 0 : k - 1];
    const luna::SavedNetwork& net = nets[index];
    uint32_t used = millis() - start;
    if (used + kMinTryMs > timeoutMs) break;
    uint32_t budget = std::min(timeoutMs - used, kTryMs);

    // Every time: core 3.x resets TX power whenever the radio stops.
    WiFi.setTxPower(sweep_ ? swept : retry ? retryPower_ : txPower_);
    Serial.printf("Wi-Fi: joining \"%s\" at %.1f dBm%s\n", net.ssid, static_cast<int>(WiFi.getTxPower()) / 4.0f,
                  retry ? ", second try" : "");
    uint32_t t0 = millis();
    startTry();
    WiFi.begin(net.ssid, net.pass);
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < budget) delay(50);
    uint32_t associated = associatedAtMs;
    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("Wi-Fi: connected in %lu ms (associated at %lu ms), RSSI %d dBm", millis() - t0,
                    associated ? associated - t0 : 0, WiFi.RSSI());
      if (reasonCount) {
        Serial.print(", after ");
        printReasons();
      }
      Serial.println();
      joined = index;
      return true;
    }
    // "Associated": the router took the egg in, and then the key exchange or the address failed.
    Serial.printf("Wi-Fi: \"%s\" failed after %lu ms (status %d, ", net.ssid, millis() - t0, WiFi.status());
    if (associated) Serial.printf("associated at %lu ms, ", associated - t0);
    printReasons();
    Serial.println(")");
    WiFi.disconnect();
    delay(kRetryPauseMs);  // also lets the event task hand over this try's last events
  }
  return false;
}

void WifiNetwork::startTimeSync() {
  // configTzTime rewrites TZ, so hand it a copy of the zone the clock already uses.
  char tz[64];
  const char* current = getenv("TZ");
  strncpy(tz, current ? current : "UTC0", sizeof(tz));
  tz[sizeof(tz) - 1] = '\0';
  sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
  configTzTime(tz, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
}

bool WifiNetwork::timeSynced(uint32_t& epoch) {
  if (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) return false;
  time_t now = time(nullptr);
  if (now < static_cast<time_t>(luna::kEarliestValidEpoch)) return false;
  epoch = static_cast<uint32_t>(now);
  return true;
}

int WifiNetwork::postIngest(const std::string& body, const char* token, uint32_t timeoutMs, std::string& response) {
  const uint32_t t0 = millis();
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();
  client.setHandshakeTimeout(std::max<uint32_t>(1, timeoutMs / 1000));  // seconds; the default is 120
  HTTPClient http;
  http.setConnectTimeout(std::min<uint32_t>(timeoutMs, 8000));
  http.setTimeout(static_cast<uint16_t>(std::min<uint32_t>(timeoutMs, 15000)));
  if (!http.begin(client, url_)) return -1;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + token);
  int status = http.POST(reinterpret_cast<uint8_t*>(const_cast<char*>(body.data())), body.size());
  if (status > 0) response = http.getString().c_str();
  if (status < 0)
    Serial.printf("ingest: HTTP %d (%s) after %lu ms, sent %u bytes\n", status, HTTPClient::errorToString(status).c_str(),
                  millis() - t0, static_cast<unsigned>(body.size()));
  else
    Serial.printf("ingest: HTTP %d in %lu ms, sent %u bytes\n", status, millis() - t0, static_cast<unsigned>(body.size()));
  http.end();
  return status;
}

void WifiNetwork::disconnect() {
  closeDownload();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Asks the backend from the network the radio is on, which setup mode has just joined: a GET of the
// ingest address, over TLS as a sync's upload is. Any answer at all is the backend's (it says to
// POST instead). A sign-in page can't answer as the backend, since its certificate isn't the
// backend's; a router with no way out doesn't answer. Twice at most, as the first question on a new
// network can go missing.
//
// timeoutMs is for the whole call. A request has three waits, one after the other (the connection,
// the TLS handshake, the answer), and each given all the time left could together take three times
// that. So they get shares that add up to what is left: a quarter for the connection
// (kReachConnectMs at most), half for the handshake in whole seconds, the rest for the answer.
// Finding the address comes before them and is the core's own wait.
bool WifiNetwork::reach(uint32_t timeoutMs) {
  const uint32_t start = millis();
  for (int attempt = 1; attempt <= 2; attempt++) {
    const uint32_t used = millis() - start;
    if (used + kMinReachMs > timeoutMs) break;
    const uint32_t budget = timeoutMs - used;
    const uint32_t t0 = millis();
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();
    const uint32_t connectMs = std::min<uint32_t>(budget / 4, kReachConnectMs);
    const uint32_t handshakeS = std::max<uint32_t>(1, budget / 2000);
    const uint32_t answerMs = budget - connectMs - handshakeS * 1000;  // a quarter of it or more
    client.setHandshakeTimeout(handshakeS);
    HTTPClient http;
    http.setConnectTimeout(static_cast<int32_t>(connectMs));
    http.setTimeout(static_cast<uint16_t>(std::min<uint32_t>(answerMs, 60000)));
    int status = -1;
    if (http.begin(client, url_)) {
      status = http.GET();
      http.end();
    }
    if (status > 0) {
      Serial.printf("Wi-Fi: the backend answers from this network (HTTP %d in %lu ms)\n", status, millis() - t0);
      return true;
    }
    Serial.printf("Wi-Fi: no answer from the backend on this network (%d %s after %lu ms, try %d)\n", status,
                  HTTPClient::errorToString(status).c_str(), millis() - t0, attempt);
  }
  return false;
}

// An update's download: a GET of the signed link, from byte `from` on. The body is read straight off
// the connection, so it has to come with its length (Content-Length), not in chunks.
int WifiNetwork::openDownload(const char* url, uint32_t from, uint32_t timeoutMs, uint32_t& length) {
  closeDownload();
  length = 0;
  if (WiFi.status() != WL_CONNECTED) return kNoWifi;
  const uint32_t t0 = millis();
  dlClient_.useBuiltinCACertBundle();
  dlClient_.setHandshakeTimeout(std::max<uint32_t>(1, timeoutMs / 1000));
  dlHttp_.setConnectTimeout(std::min<uint32_t>(timeoutMs, 8000));
  dlHttp_.setTimeout(static_cast<uint16_t>(std::min<uint32_t>(timeoutMs, 15000)));
  dlHttp_.setReuse(false);
  dlHttp_.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!dlHttp_.begin(dlClient_, url)) return -1;
  if (from) dlHttp_.addHeader("Range", String("bytes=") + static_cast<unsigned long>(from) + "-");
  dlHttp_.addHeader("Accept-Encoding", "identity");
  int status = dlHttp_.GET();
  if (status < 0) {
    Serial.printf("update: download HTTP %d (%s) after %lu ms\n", status, HTTPClient::errorToString(status).c_str(),
                  millis() - t0);
    dlHttp_.end();
    return WiFi.status() == WL_CONNECTED ? status : kNoWifi;
  }
  const int size = dlHttp_.getSize();
  Serial.printf("update: download HTTP %d in %lu ms, from byte %lu, %d bytes to come\n", status, millis() - t0,
                static_cast<unsigned long>(from), size);
  if ((status == 200 || status == 206) && size < 0) {
    Serial.println("update: the server sent no length (chunked): not taken");
    dlHttp_.end();
    return -2;
  }
  length = size > 0 ? static_cast<uint32_t>(size) : 0;
  dlOpen_ = true;
  return status;
}

int WifiNetwork::readDownload(uint8_t* buf, size_t cap, uint32_t waitMs) {
  if (!dlOpen_) return -1;
  NetworkClient* stream = dlHttp_.getStreamPtr();
  const uint32_t t0 = millis();
  for (;;) {
    const int avail = stream ? stream->available() : 0;
    if (avail > 0) {
      const int n = stream->read(buf, std::min<size_t>(cap, static_cast<size_t>(avail)));
      return n > 0 ? n : -1;
    }
    if (!stream || !stream->connected() || WiFi.status() != WL_CONNECTED) return -1;
    if (millis() - t0 >= waitMs) return 0;
    delay(1);
  }
}

void WifiNetwork::closeDownload() {
  if (!dlOpen_) return;
  dlOpen_ = false;
  dlHttp_.end();
  dlClient_.stop();
}
