#include "ota.h"

#include <string.h>

#include <algorithm>

#include "hal.h"

namespace luna {

namespace {

constexpr uint8_t kMagic[4] = {'O', 'T', 'A', '1'};

void putU32(uint8_t*& p, uint32_t v) {
  for (int i = 0; i < 4; i++) *p++ = static_cast<uint8_t>(v >> (8 * i));
}
uint32_t getU32(const uint8_t*& p) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(*p++) << (8 * i);
  return v;
}
void putBytes(uint8_t*& p, const void* v, size_t n) {
  memcpy(p, v, n);
  p += n;
}
void getBytes(const uint8_t*& p, void* v, size_t n) {
  memcpy(v, p, n);
  p += n;
}
// A text field read back from flash always ends in a NUL.
template <size_t N>
void getText(const uint8_t*& p, char (&out)[N]) {
  getBytes(p, out, N);
  out[N - 1] = '\0';
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;  // lowercase only, as the backend writes it
}

}  // namespace

bool OtaOffer::sameAs(const OtaOffer& o) const {
  return build == o.build && size == o.size && memcmp(sha256, o.sha256, sizeof(sha256)) == 0 &&
         strcmp(version, o.version) == 0 && strcmp(notes, o.notes) == 0;
}

const char* otaErrorCode(OtaError e) {
  switch (e) {
    case OtaError::None: return "";
    case OtaError::NoWifi: return "no_wifi";
    case OtaError::Withdrawn: return "withdrawn";
    case OtaError::Download: return "download";
    case OtaError::Server: return "server";
    case OtaError::TooBig: return "too_big";
    case OtaError::Flash: return "flash";
    case OtaError::Verify: return "verify";
    case OtaError::Image: return "image";
    case OtaError::Battery: return "battery";
    case OtaError::Stopped: return "stopped";
    case OtaError::RolledBack: return "rolled_back";
    case OtaError::Crashed: return "crashed";
    case OtaError::NoSlot: return "no_slot";
  }
  return "";
}

bool otaReported(OtaError e) {
  switch (e) {
    case OtaError::None:
    case OtaError::NoWifi:
    case OtaError::Withdrawn:
    case OtaError::Download:
    case OtaError::Battery:
    case OtaError::Stopped: return false;
    case OtaError::Server:
    case OtaError::TooBig:
    case OtaError::Flash:
    case OtaError::Verify:
    case OtaError::Image:
    case OtaError::RolledBack:
    case OtaError::Crashed:
    case OtaError::NoSlot: return true;
  }
  return false;
}

UpdatePower updatePower(int batteryPct, bool charging) {
  if (charging) return UpdatePower::Plugged;
  if (batteryPct < 0) return UpdatePower::Ok;  // no cell to read: running on USB
  if (batteryPct < kUpdateMinPct) return UpdatePower::TooLow;
  if (batteryPct < kUpdateLowPct) return UpdatePower::Low;
  return UpdatePower::Ok;
}

// ---------------------------------------------------------------- OtaState

UpdateNotice OtaState::notice(uint32_t runningBuild, uint32_t nowUtc, bool clockValid) const {
  if (!offer.valid() || offer.build <= runningBuild) return UpdateNotice::None;
  if (laterUntil && clockValid && nowUtc < laterUntil) return UpdateNotice::Badge;
  return UpdateNotice::Banner;
}

bool OtaState::takeOffer(const OtaOffer* offered, uint32_t runningBuild) {
  if (!offered || !offered->valid() || offered->build <= runningBuild) {
    if (!offer.valid()) return false;
    offer = OtaOffer();  // withdrawn, or this egg has it now; a download of it is left to be overwritten
    return true;
  }
  if (offer.sameAs(*offered)) return false;
  const bool newer = offered->build > offer.build;
  offer = *offered;
  if (newer) laterUntil = 0;  // a newer build than the one put off shows the banner again
  return true;
}

void OtaState::forgetProgress() {
  partBuild = 0;
  memset(partSha, 0, sizeof(partSha));
  partSlot = 0xff;
  partBytes = 0;
}

size_t OtaState::serialize(uint8_t* out, size_t cap) const {
  if (cap < kBlobBytes) return 0;
  memset(out, 0, kBlobBytes);
  uint8_t* p = out;
  putBytes(p, kMagic, 4);
  putU32(p, offer.build);
  putBytes(p, offer.version, sizeof(offer.version));
  putU32(p, offer.size);
  putBytes(p, offer.sha256, sizeof(offer.sha256));
  putBytes(p, offer.notes, sizeof(offer.notes));
  putU32(p, laterUntil);
  putU32(p, partBuild);
  putBytes(p, partSha, sizeof(partSha));
  *p++ = partSlot;
  putU32(p, partBytes);
  putU32(p, installBuild);
  putU32(p, installFrom);
  putU32(p, failedBuild);
  *p++ = static_cast<uint8_t>(failedError);
  return kBlobBytes;
}

// A blob longer than this firmware's is from a newer one (the egg went back to this one after an
// update): fields are only ever added at the end, so the start still reads.
bool OtaState::deserialize(const uint8_t* in, size_t len) {
  if (len < kBlobBytes || memcmp(in, kMagic, 4) != 0) return false;
  OtaState s;
  const uint8_t* p = in + 4;
  s.offer.build = getU32(p);
  getText(p, s.offer.version);
  s.offer.size = getU32(p);
  getBytes(p, s.offer.sha256, sizeof(s.offer.sha256));
  getText(p, s.offer.notes);
  s.laterUntil = getU32(p);
  s.partBuild = getU32(p);
  getBytes(p, s.partSha, sizeof(s.partSha));
  s.partSlot = *p++;
  s.partBytes = getU32(p);
  s.installBuild = getU32(p);
  s.installFrom = getU32(p);
  s.failedBuild = getU32(p);
  uint8_t e = *p++;
  s.failedError = e <= static_cast<uint8_t>(OtaError::NoSlot) ? static_cast<OtaError>(e) : OtaError::Download;
  *this = s;
  return true;
}

// ---------------------------------------------------------------- OtaInstaller

void OtaInstaller::begin(const OtaOffer& offer, const std::string& url, OtaState& st, FirmwareSlot& slot,
                         Storage& storage, uint32_t nowMs) {
  offer_ = offer;
  url_ = url;
  st_ = &st;
  slot_ = &slot;
  storage_ = &storage;
  stage_ = Stage::Downloading;
  error_ = OtaError::None;
  open_ = false;
  tries_ = 0;
  nextTryMs_ = lastDataMs_ = nowMs_ = nowMs;
  chunkLen_ = 0;
  verified_ = 0;
  hash_.reset();
  written_ = erasedTo_ = savedAt_ = openedAt_ = 0;
  const uint32_t room = slot.spareBytes();
  if (room == 0) return fail(nullptr, OtaError::NoSlot);
  if (offer.size > room) return fail(nullptr, OtaError::TooBig);

  // Flash already holds part of this very file, in this slot: carry on from there. The bytes past
  // the saved mark may be half-written, so the block at the mark is erased again before use.
  const bool resume = st.partBuild == offer.build && memcmp(st.partSha, offer.sha256, sizeof(st.partSha)) == 0 &&
                      st.partSlot == slot.spareIndex() && st.partBytes <= offer.size &&
                      (st.partBytes % kSaveEvery == 0 || st.partBytes == offer.size);
  if (!resume) {
    st.forgetProgress();
    st.partBuild = offer.build;
    memcpy(st.partSha, offer.sha256, sizeof(st.partSha));
    st.partSlot = slot.spareIndex();
    storage.saveOta(st);
  }
  written_ = erasedTo_ = savedAt_ = st.partBytes;
  if (written_ == offer.size) stage_ = Stage::Verifying;
}

OtaInstaller::Stage OtaInstaller::step(Network& net, uint32_t budgetMs, bool batteryOk) {
  net_ = &net;
  nowMs_ = net.ms();
  if (stage_ != Stage::Downloading && stage_ != Stage::Verifying) return stage_;
  if (!batteryOk) {
    fail(&net, OtaError::Battery);
    return stage_;
  }
  const uint32_t untilMs = nowMs_ + budgetMs;
  if (stage_ == Stage::Downloading) download(net, untilMs);
  if (stage_ == Stage::Verifying) verify(untilMs);
  return stage_;
}

void OtaInstaller::wifiBack(uint32_t nowMs) {
  if (stage_ != Stage::NeedWifi) return;
  stage_ = Stage::Downloading;
  nextTryMs_ = lastDataMs_ = nowMs;
}

void OtaInstaller::stop(Network& net, OtaError why) {
  if (stage_ == Stage::Ready || stage_ == Stage::Failed || stage_ == Stage::Idle) return;
  fail(&net, why);
}

void OtaInstaller::fail(Network* net, OtaError e) {
  if (open_ && net) net->closeDownload();
  open_ = false;
  chunkLen_ = 0;  // never flashed: the next try fetches it again
  stage_ = Stage::Failed;
  error_ = e;
}

bool OtaInstaller::flush() {
  if (chunkLen_ == 0) return true;
  const uint32_t end = written_ + static_cast<uint32_t>(chunkLen_);
  while (erasedTo_ < end) {
    if (!slot_->erase(erasedTo_, kBlock)) return false;
    erasedTo_ += kBlock;
  }
  if (!slot_->write(written_, chunk_, chunkLen_)) return false;
  written_ = end;
  chunkLen_ = 0;
  saveProgress();
  return true;
}

void OtaInstaller::saveProgress() {
  const uint32_t mark = written_ == offer_.size ? written_ : written_ / kSaveEvery * kSaveEvery;
  if (mark == savedAt_) return;
  savedAt_ = st_->partBytes = mark;
  storage_->saveOta(*st_);
}

OtaInstaller::Stage OtaInstaller::download(Network& net, uint32_t untilMs) {
  // At most this much per step, so a fast link still hands the loop back now and then.
  size_t budgetBytes = 16 * kChunk;
  while (stage_ == Stage::Downloading && static_cast<int32_t>(untilMs - net.ms()) > 0 && budgetBytes > 0) {
    nowMs_ = net.ms();
    if (!open_) {
      if (static_cast<int32_t>(nextTryMs_ - nowMs_) > 0) return stage_;  // between tries
      uint32_t length = 0;
      int status = net.openDownload(url_.c_str(), written_, kOpenMs, length);
      nowMs_ = net.ms();
      if (status == Network::kNoWifi) {
        stage_ = Stage::NeedWifi;
        tries_++;
        return stage_;
      }
      if (status == 200 && written_ > 0) {
        // The server ignored the range and sends the whole file: take it from the start.
        written_ = erasedTo_ = savedAt_ = 0;
        st_->partBytes = 0;
        storage_->saveOta(*st_);
      } else if (status == 416 && written_ > 0) {
        // The range is past the end: what flash holds can't be this file. Start over next try.
        net.closeDownload();
        written_ = erasedTo_ = savedAt_ = 0;
        st_->partBytes = 0;
        storage_->saveOta(*st_);
        status = -1;
      }
      if (status != 200 && status != 206) {
        net.closeDownload();
        if (++tries_ >= kMaxTries) {
          fail(&net, status >= 400 ? OtaError::Server : OtaError::Download);
          return stage_;
        }
        nextTryMs_ = nowMs_ + kRetryMs;
        continue;
      }
      if (length != 0 && length != offer_.size - written_) {
        net.closeDownload();
        fail(&net, OtaError::Server);  // not the file the backend described
        return stage_;
      }
      open_ = true;
      openedAt_ = written_;
      lastDataMs_ = nowMs_;
    }

    const size_t want = std::min<size_t>(kChunk - chunkLen_, offer_.size - written_ - chunkLen_);
    int n = net.readDownload(chunk_ + chunkLen_, want, 20);
    nowMs_ = net.ms();
    if (n < 0 || (n == 0 && nowMs_ - lastDataMs_ >= kStallMs)) {
      // Dropped. What isn't in flash yet is fetched again; a connection that brought a block or
      // more was worth it, so only ones that brought less count towards giving up.
      net.closeDownload();
      open_ = false;
      chunkLen_ = 0;
      tries_ = written_ - openedAt_ >= kBlock ? 1 : tries_ + 1;
      if (tries_ >= kMaxTries) {
        fail(&net, OtaError::Download);
        return stage_;
      }
      nextTryMs_ = nowMs_ + kRetryMs;
      continue;
    }
    if (n == 0) continue;
    lastDataMs_ = nowMs_;
    chunkLen_ += static_cast<size_t>(n);
    budgetBytes = budgetBytes > static_cast<size_t>(n) ? budgetBytes - static_cast<size_t>(n) : 0;
    if (chunkLen_ == kChunk || written_ + chunkLen_ == offer_.size) {
      if (!flush()) {
        fail(&net, OtaError::Flash);
        return stage_;
      }
    }
    if (written_ == offer_.size) {
      net.closeDownload();
      open_ = false;
      stage_ = Stage::Verifying;
      hash_.reset();
      verified_ = 0;
    }
  }
  return stage_;
}

// The whole slot, read back from flash, against the backend's SHA-256: what counts is what the chip
// will boot, not what came over the air.
OtaInstaller::Stage OtaInstaller::verify(uint32_t untilMs) {
  Network& net = *net_;
  size_t budgetBytes = 64 * kChunk;
  while (verified_ < offer_.size && budgetBytes > 0 && static_cast<int32_t>(untilMs - net.ms()) > 0) {
    const size_t n = std::min<size_t>(kChunk, offer_.size - verified_);
    if (!slot_->read(verified_, chunk_, n)) {
      fail(nullptr, OtaError::Flash);
      return stage_;
    }
    hash_.add(chunk_, n);
    verified_ += static_cast<uint32_t>(n);
    budgetBytes -= n;
  }
  if (verified_ < offer_.size) return stage_;
  uint8_t digest[kSha256Bytes];
  hash_.finish(digest);
  if (memcmp(digest, offer_.sha256, sizeof(digest)) != 0) {
    st_->forgetProgress();  // whatever went wrong, the next try fetches it all again
    storage_->saveOta(*st_);
    fail(nullptr, OtaError::Verify);
    return stage_;
  }
  stage_ = Stage::Ready;
  return stage_;
}

// ---------------------------------------------------------------- hex

bool parseSha256Hex(const char* hex, uint8_t out[kSha256Bytes]) {
  if (!hex || strlen(hex) != 2 * kSha256Bytes) return false;
  for (size_t i = 0; i < kSha256Bytes; i++) {
    int hi = hexDigit(hex[2 * i]), lo = hexDigit(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = static_cast<uint8_t>(hi << 4 | lo);
  }
  return true;
}

void sha256Hex(const uint8_t in[kSha256Bytes], char out[2 * kSha256Bytes + 1]) {
  static const char kDigits[] = "0123456789abcdef";
  for (size_t i = 0; i < kSha256Bytes; i++) {
    out[2 * i] = kDigits[in[i] >> 4];
    out[2 * i + 1] = kDigits[in[i] & 15];
  }
  out[2 * kSha256Bytes] = '\0';
}

}  // namespace luna
