#include "test_hook.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace luna {

void CuttableNetwork::cut(bool off) {
  if (off && !cut_) {
    n_.closeDownload();
    n_.disconnect();
  }
  cut_ = off;
}

bool CuttableNetwork::connect(const NetworkList& nets, uint32_t timeoutMs, size_t& joined) {
  if (cut_) {
    n_.waitMs(timeoutMs);  // as a join that never gets an answer
    return false;
  }
  return n_.connect(nets, timeoutMs, joined);
}

int CuttableNetwork::postIngest(const std::string& body, const char* token, uint32_t timeoutMs, std::string& response) {
  return cut_ ? -1 : n_.postIngest(body, token, timeoutMs, response);
}

int CuttableNetwork::openDownload(const char* url, uint32_t from, uint32_t timeoutMs, uint32_t& length) {
  if (cut_) {
    length = 0;
    return kNoWifi;
  }
  return n_.openDownload(url, from, timeoutMs, length);
}

void InjectedInput::press(bool pwr, uint32_t holdMs, uint32_t nowMs) {
  if (pwr) {
    pwr_ = true;
    pwrUntil_ = nowMs + holdMs;
  } else {
    boot_ = true;
    bootUntil_ = nowMs + holdMs;
  }
}

void InjectedInput::tap(int16_t x, int16_t y, uint32_t nowMs) {
  touch_ = true;
  touchUntil_ = nowMs + kTapMs;
  x_ = x;
  y_ = y;
}

void InjectedInput::apply(Inputs& in, uint32_t nowMs) const {
  if (on(boot_, bootUntil_, nowMs)) in.bootDown = true;
  if (on(pwr_, pwrUntil_, nowMs)) in.pwrDown = true;
  if (on(touch_, touchUntil_, nowMs)) in.touch = Touch{true, x_, y_};
}

namespace {

// The next word of `p`, into `out`; false at the end of the line.
bool word(const char*& p, char* out, size_t cap) {
  while (*p == ' ' || *p == '\t') p++;
  if (!*p) return false;
  size_t n = 0;
  while (*p && *p != ' ' && *p != '\t') {
    if (n + 1 < cap) out[n++] = *p;
    p++;
  }
  out[n] = '\0';
  return true;
}

// A whole number from 0 to max, and nothing else.
bool number(const char* s, int max, int& out) {
  if (!*s) return false;
  char* end = nullptr;
  long v = strtol(s, &end, 10);
  if (*end || v < 0 || v > max) return false;
  out = static_cast<int>(v);
  return true;
}

void escaped(std::string& out, const char* s) {
  for (; *s; s++) {
    unsigned char c = static_cast<unsigned char>(*s);
    if (c == '"' || c == '\\') {
      out += '\\';
      out += static_cast<char>(c);
    } else if (c >= 0x20 && c < 0x7f) {
      out += static_cast<char>(c);
    } else {
      out += '?';
    }
  }
}

void field(std::string& out, const char* name, const char* value) {
  out += out.size() > 1 ? ",\"" : "\"";
  out += name;
  out += "\":\"";
  escaped(out, value);
  out += '"';
}

void field(std::string& out, const char* name, long value) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%ld", value);
  out += out.size() > 1 ? ",\"" : "\"";
  out += name;
  out += "\":";
  out += buf;
}

void flag(std::string& out, const char* name, bool value) {
  out += out.size() > 1 ? ",\"" : "\"";
  out += name;
  out += value ? "\":true" : "\":false";
}

const char* powerName(UpdatePower p) {
  switch (p) {
    case UpdatePower::Plugged: return "plugged";
    case UpdatePower::Ok: return "ok";
    case UpdatePower::Low: return "low";
    case UpdatePower::TooLow: return "too_low";
  }
  return "";
}

}  // namespace

HookCommand parseHookCommand(const char* line) {
  HookCommand c;
  const char* p = line;
  char w[16], x[16], y[16];
  if (!word(p, w, sizeof(w))) return c;
  c.kind = HookCommand::Kind::Unknown;
  bool hasX = word(p, x, sizeof(x));
  bool hasY = hasX && word(p, y, sizeof(y));
  char extra[4];
  if (hasY && word(p, extra, sizeof(extra))) return c;  // nothing takes three words
  if (strcmp(w, "state") == 0 && !hasX) {
    c.kind = HookCommand::Kind::State;
  } else if (strcmp(w, "screen") == 0 && !hasX) {
    c.kind = HookCommand::Kind::Screen;
  } else if (strcmp(w, "restart") == 0 && !hasX) {
    c.kind = HookCommand::Kind::Restart;
  } else if (strcmp(w, "crash") == 0 && !hasX) {
    c.kind = HookCommand::Kind::Crash;
  } else if (strcmp(w, "tap") == 0 && hasY) {
    if (number(x, kScreenW - 1, c.a) && number(y, kScreenH - 1, c.b)) c.kind = HookCommand::Kind::Tap;
  } else if (strcmp(w, "press") == 0 && hasY) {
    if ((strcmp(x, "boot") == 0 || strcmp(x, "pwr") == 0) && number(y, 60000, c.a) && c.a > 0) {
      c.pwr = strcmp(x, "pwr") == 0;
      c.kind = HookCommand::Kind::Press;
    }
  } else if (strcmp(w, "wifi") == 0 && hasX && !hasY) {
    if (strcmp(x, "off") == 0 || strcmp(x, "on") == 0) {
      c.on = strcmp(x, "on") == 0;
      c.kind = HookCommand::Kind::Wifi;
    }
  } else if (strcmp(w, "battery") == 0 && hasX) {
    if (strcmp(x, "real") == 0 && !hasY) {
      c.a = -1;
      c.kind = HookCommand::Kind::Battery;
    } else if (number(x, 100, c.a) && (!hasY || strcmp(y, "charging") == 0)) {
      c.on = hasY;
      c.kind = HookCommand::Kind::Battery;
    }
  }
  return c;
}

uint32_t stampedBuild(const volatile char* stamp, uint32_t fallback) {
  const size_t tag = sizeof(kBuildStampTag) - 1;
  for (size_t i = 0; i < tag; i++)
    if (stamp[i] != kBuildStampTag[i]) return fallback;
  uint64_t v = 0;
  for (size_t i = tag; i < tag + kBuildStampDigits; i++) {
    char c = stamp[i];
    if (c < '0' || c > '9') return fallback;
    v = v * 10 + static_cast<uint64_t>(c - '0');
  }
  return v > 0 && v <= UINT32_MAX ? static_cast<uint32_t>(v) : fallback;
}

const char* updateStageName(UpdateStage s) {
  switch (s) {
    case UpdateStage::Offer: return "offer";
    case UpdateStage::UpToDate: return "up_to_date";
    case UpdateStage::NoSlot: return "no_slot";
    case UpdateStage::Done: return "done";
    case UpdateStage::Stopped: return "stopped";
    case UpdateStage::Undone: return "undone";
    case UpdateStage::Checking: return "checking";
    case UpdateStage::Downloading: return "downloading";
    case UpdateStage::Reconnecting: return "reconnecting";
    case UpdateStage::Verifying: return "verifying";
    case UpdateStage::Restarting: return "restarting";
    case UpdateStage::Finishing: return "finishing";
  }
  return "";
}

const char* updateReportName(UpdateReport r) {
  switch (r) {
    case UpdateReport::None: return "none";
    case UpdateReport::Sending: return "sending";
    case UpdateReport::Sent: return "sent";
    case UpdateReport::Later: return "later";
  }
  return "";
}

const char* updateNoticeName(UpdateNotice n) {
  switch (n) {
    case UpdateNotice::None: return "none";
    case UpdateNotice::Banner: return "banner";
    case UpdateNotice::Badge: return "badge";
  }
  return "";
}

std::string hookState(const App& app, const UpdateView& v, const HookInfo& info) {
  const OtaState& ota = app.ota();
  std::string s = "{";
  field(s, "device", info.device);
  field(s, "pet", petText(app.config().pet));
  field(s, "mode", modeName(app.mode()));
  field(s, "build", static_cast<long>(info.build));
  field(s, "variant", info.variant);
  field(s, "running", v.running);
  field(s, "stage", updateStageName(v.stage));
  flag(s, "checking", v.checking);
  field(s, "version", v.version);
  field(s, "error", otaErrorCode(v.error));
  field(s, "report", updateReportName(v.report));
  field(s, "done", static_cast<long>(v.done));
  field(s, "size", static_cast<long>(v.size));
  field(s, "notice", updateNoticeName(app.updateNotice()));
  field(s, "offer", static_cast<long>(ota.offer.build));
  field(s, "part_build", static_cast<long>(ota.partBuild));
  field(s, "part_bytes", static_cast<long>(ota.partBytes));
  field(s, "install_build", static_cast<long>(ota.installBuild));
  field(s, "failed_build", static_cast<long>(ota.failedBuild));
  field(s, "failed_error", otaErrorCode(ota.failedError));
  field(s, "power", powerName(v.power));
  field(s, "battery", v.batteryPct);
  flag(s, "charging", app.charging());
  flag(s, "lit", app.screenOn());
  flag(s, "wifi_cut", info.wifiCut);
  field(s, "sync", syncOutcomeName(app.lastSync().outcome));
  field(s, "syncs", static_cast<long>(app.syncs()));
  field(s, "slots", info.slots);
  field(s, "ms", static_cast<long>(info.ms));
  s += '}';
  return s;
}

size_t base64(const uint8_t* in, size_t n, char* out) {
  static const char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = static_cast<uint32_t>(in[i]) << 16;
    if (i + 1 < n) v |= static_cast<uint32_t>(in[i + 1]) << 8;
    if (i + 2 < n) v |= in[i + 2];
    out[o++] = kAlphabet[(v >> 18) & 63];
    out[o++] = kAlphabet[(v >> 12) & 63];
    out[o++] = i + 1 < n ? kAlphabet[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? kAlphabet[v & 63] : '=';
  }
  out[o] = '\0';
  return o;
}

uint32_t fnv1a(const uint8_t* data, size_t n, uint32_t h) {
  for (size_t i = 0; i < n; i++) {
    h ^= data[i];
    h *= 16777619u;
  }
  return h;
}

}  // namespace luna
