#include "cat_studio.h"

#include <algorithm>

#include <stdlib.h>
#include <string.h>

#include "cat_pack.h"
#include "cat_roller.h"

namespace luna {

namespace {

// The preview's stand-ins for the bow tie's four tones: colours no cat is drawn in, each its own
// panel colour, so the pixels that are bow tie can be found again in the palette and shown in the
// bow tie picked.
const cp_rgb kStandIn[4] = {{0, 252, 0}, {0, 252, 8}, {0, 252, 16}, {0, 252, 24}};

uint16_t standIn565(int i) { return cp_snap565(&kStandIn[i].r); }

}  // namespace

void bowTones(int bow, cp_rgb out[4]) {
  cp_cat c{};
  setBow(c, bow);
  memcpy(out, c.bow, sizeof(c.bow));
}

CatStudio::~CatStudio() {
  if (rig_) cp_rig_close(rig_);
  free(rgb_);
  free(alpha_);
  free(lookup_);
  free(previews_[0].data);
  free(previews_[1].data);
  free(packOut_);
  free(aheadRgb_);
  free(aheadAlpha_);
}

bool CatStudio::openRig() {
  if (rig_) return true;
  if (rigTried_) return false;
  rigTried_ = true;
  rig_ = cp_rig_open(rigBytes_, rigLen_);
  if (!rig_) return false;
  for (int c = 0; c < cp_clip_count(rig_); c++) {
    const char* name = nullptr;
    int w = 0, h = 0, n = 0;
    if (!cp_clip_info(rig_, c, &name, &w, &h, &n)) continue;
    if (w > 4 && h > 4) aheadPixels_ = std::max(aheadPixels_, static_cast<size_t>(w - 4) * static_cast<size_t>(h - 4));
    if (name && strcmp(name, cp_pack_clips[0]) == 0) {
      idleClip_ = c;
      idleW_ = w - 4;  // cp_fit's canvas
      idleH_ = h - 4;
      idleFrames_ = n < kMaxPreviewFrames ? n : kMaxPreviewFrames;
      idleMs_ = cp_clip_ms(rig_, c);
    }
  }
  if (idleClip_ < 0 || idleW_ <= 0 || idleH_ <= 0 || idleW_ > LUNA_SPRITE_MAX_STORED_W) return false;
  // Each row as runs of at most 128 indices, each run a byte longer.
  frameCap_ = static_cast<uint32_t>(idleH_) * static_cast<uint32_t>(idleW_ + (idleW_ + 127) / 128);
  rgb_ = static_cast<uint8_t*>(malloc(static_cast<size_t>(idleW_) * idleH_ * 3));
  alpha_ = static_cast<uint8_t*>(malloc(static_cast<size_t>(idleW_) * idleH_));
  lookup_ = static_cast<uint8_t*>(malloc(65536));
  for (Preview& p : previews_) p.data = static_cast<uint8_t*>(malloc(static_cast<size_t>(frameCap_) * idleFrames_));
  {
    std::lock_guard<std::mutex> g(aheadLock_);
    aheadRgb_ = static_cast<uint8_t*>(malloc(aheadPixels_ * 3));
    aheadAlpha_ = static_cast<uint8_t*>(malloc(aheadPixels_));
  }
  return rgb_ && alpha_ && lookup_ && previews_[0].data && previews_[1].data;
}

void CatStudio::preview(const cp_cat& cat, int bow) {
  std::lock_guard<std::mutex> g(lock_);
  job_++;
  packWanted_ = false;
  packPct_.store(-1);
  // Into the one not shown, which the screens may still be drawing for a moment: it is shown from now.
  shown_ ^= 1;
  Preview& p = previews_[shown_];
  p.frames.store(0);
  p.colors = 1;  // index 0 is the see-through key
  p.palette[0] = 0;
  for (int& i : p.bowIndex) i = -1;
  previewCat_ = cat;
  memcpy(previewCat_.bow, kStandIn, sizeof(kStandIn));
  bow_ = bow;
  previewNext_ = 0;
  previewWanted_ = true;
  previewSerial_.fetch_add(1);
}

void CatStudio::setBow(int bow) {
  std::lock_guard<std::mutex> g(lock_);
  bow_ = bow;
  cp_rgb tones[4];
  bowTones(bow, tones);
  Preview& p = previews_[shown_];
  for (int i = 0; i < 4; i++)
    if (p.bowIndex[i] >= 0) p.palette[p.bowIndex[i]] = cp_snap565(&tones[i].r);
  previewSerial_.fetch_add(1);
}

LunaSprite CatStudio::previewSprite() const {
  std::lock_guard<std::mutex> g(lock_);
  const Preview& p = previews_[shown_];
  LunaSprite s{};
  // He stands still on his first frame until the whole idle clip is painted, then plays it: a clip
  // looping over the frames drawn so far jumps back to its start every few frames.
  // (Stopped part way, as KEEP's pack stops it, he stays still too.)
  const int drawn = p.frames.load();
  const int n = drawn < idleFrames_ ? std::min(1, drawn) : drawn;
  if (n <= 0 || !p.data) return s;
  s.width = s.stored_w = static_cast<uint16_t>(idleW_);
  s.height = s.stored_h = static_cast<uint16_t>(idleH_);
  s.scale = 1;
  s.frame_count = static_cast<uint16_t>(n);
  s.color_count = 256;
  s.key = 0;
  s.palette = p.palette;
  s.frame_ms = p.frameMs;
  s.frame_offset = p.frameOffset;
  s.data = p.data;
  s.loop_ms = static_cast<uint32_t>(idleMs_) * static_cast<uint32_t>(n);
  return s;
}

bool CatStudio::previewDone() const {
  std::lock_guard<std::mutex> g(lock_);
  return !previewWanted_ && previews_[shown_].frames.load() > 0;
}

void CatStudio::pack(const cp_cat& cat, int bow) {
  std::lock_guard<std::mutex> g(lock_);
  job_++;
  previewWanted_ = false;  // what is drawn of the preview stays shown
  packCat_ = cat;
  memcpy(packCat_.bow, kStandIn, sizeof(kStandIn));
  bow_ = bow;
  packWanted_ = true;
  packFailed_.store(false);
  packPct_.store(0);
  free(packOut_);
  packOut_ = nullptr;
  packLen_ = 0;
}

uint8_t* CatStudio::takePack(size_t& len) {
  std::lock_guard<std::mutex> g(lock_);
  len = 0;
  if (!packOut_) return nullptr;
  uint8_t* out = packOut_;
  len = packLen_;
  recolourBow(out, len, bow_);
  packOut_ = nullptr;
  packLen_ = 0;
  packPct_.store(-1);
  return out;
}

// The stand-in colours in every clip's palette, as the bow tie's: the same pixels as drawing him in
// it, as each of his colours is one palette entry.
void CatStudio::recolourBow(uint8_t* bytes, size_t len, int bow) {
  CatPack pack;
  if (!readCatPack(bytes, len, pack)) return;
  cp_rgb tones[4];
  bowTones(bow, tones);
  uint16_t from[4], to[4];
  for (int i = 0; i < 4; i++) {
    from[i] = standIn565(i);
    to[i] = cp_snap565(&tones[i].r);
  }
  for (int k = 0; k < kCatPackClips; k++) {
    for (int side = 0; side < 2; side++) {
      if (side && !pack.hasFarSide[k]) continue;
      const LunaSprite& s = side ? pack.farSide[k] : pack.clips[k];
      uint16_t* palette = const_cast<uint16_t*>(s.palette);  // into `bytes`, ours to change
      for (int p = 0; p < s.color_count; p++)
        for (int i = 0; i < 4; i++)
          if (palette[p] == from[i]) palette[p] = to[i];
    }
  }
}

void CatStudio::cancel() {
  std::lock_guard<std::mutex> g(lock_);
  job_++;
  previewWanted_ = packWanted_ = false;
  packPct_.store(-1);
  free(packOut_);
  packOut_ = nullptr;
  packLen_ = 0;
}

bool CatStudio::busy() const {
  std::lock_guard<std::mutex> g(lock_);
  return previewWanted_ || packWanted_ || packJob_.load() != 0;
}

bool CatStudio::work(void (*yield)()) {
  bool pack = false, preview = false;
  {
    std::lock_guard<std::mutex> g(lock_);
    pack = packWanted_;
    preview = previewWanted_;
  }
  if (!pack && !preview) return false;
  if (!openRig()) {
    std::lock_guard<std::mutex> g(lock_);
    previewWanted_ = false;
    if (packWanted_) packFailed_.store(true);
    packWanted_ = false;
    packPct_.store(-1);
    return false;
  }
  if (pack) runPack(yield);
  else previewFrame(yield);
  return true;
}

// The preview's next frame: painted, its colours looked up in (or added to) the preview's palette,
// each row stored as runs of up to 128 indices, then counted in, which shows it.
bool CatStudio::previewFrame(void (*yield)()) {
  cp_cat cat;
  int frame, which;
  uint32_t job;
  {
    std::lock_guard<std::mutex> g(lock_);
    if (!previewWanted_) return false;
    cat = previewCat_;
    frame = previewNext_;
    which = shown_;
    job = job_;
    if (frame == 0) memset(lookup_, 0, 65536);
  }
  const int err = cp_fit(rig_, idleClip_, frame, &cat, rgb_, alpha_);
  if (yield) yield();
  std::lock_guard<std::mutex> g(lock_);
  if (job != job_ || !previewWanted_) return false;  // another cat, or none, since
  Preview& p = previews_[which];
  if (err != 0) {
    previewWanted_ = false;
    return false;
  }
  uint16_t s565[4];
  for (int i = 0; i < 4; i++) s565[i] = standIn565(i);
  cp_rgb tones[4];
  bowTones(bow_, tones);
  uint8_t* out = p.data + static_cast<size_t>(frameCap_) * frame;
  uint8_t* o = out;
  uint8_t row[LUNA_SPRITE_MAX_STORED_W];
  for (int y = 0; y < idleH_; y++) {
    for (int x = 0; x < idleW_; x++) {
      const int k = y * idleW_ + x;
      if (!alpha_[k]) {
        row[x] = 0;
        continue;
      }
      const uint16_t v = cp_snap565(rgb_ + 3 * k);
      uint8_t idx = lookup_[v];
      if (!idx) {
        if (p.colors >= 256) {
          idx = 1;  // more colours than a palette holds: never so for a cat, but drawn rather than lost
        } else {
          idx = static_cast<uint8_t>(p.colors++);
          lookup_[v] = idx;
          uint16_t shown = v;
          for (int i = 0; i < 4; i++)
            if (v == s565[i]) {
              p.bowIndex[i] = idx;
              shown = cp_snap565(&tones[i].r);
            }
          p.palette[idx] = shown;
        }
      }
      row[x] = idx;
    }
    for (int x = 0; x < idleW_;) {
      const int n = idleW_ - x < 128 ? idleW_ - x : 128;
      *o++ = static_cast<uint8_t>(n - 1);
      memcpy(o, row + x, static_cast<size_t>(n));
      o += n;
      x += n;
    }
  }
  p.frameMs[frame] = static_cast<uint16_t>(idleMs_);
  p.frameOffset[frame] = static_cast<uint32_t>(out - p.data);
  p.frames.store(frame + 1);
  previewNext_ = frame + 1;
  if (previewNext_ >= idleFrames_) previewWanted_ = false;
  previewSerial_.fetch_add(1);
  return true;
}

namespace {
struct PackCtx {
  CatStudio* studio;
  void (*yield)();
  uint32_t run;
};
}  // namespace

int CatStudio::packProgress(void* ctx, int done, int total) {
  PackCtx* c = static_cast<PackCtx*>(ctx);
  CatStudio* s = c->studio;
  if (c->yield) c->yield();
  s->packPct_.store(total > 0 ? static_cast<int>(static_cast<int64_t>(done) * 99 / total) : 0);
  std::lock_guard<std::mutex> g(s->lock_);
  return s->job_ != s->packJob_.load() || !s->packWanted_ ? 1 : 0;  // a newer request, or cancel(): stop
}

// A frame of the pack (cp_pack_fit). The one the helper was asked for is taken from it, once painted;
// any other is painted here, and the helper, if there is one and it is free, asked for the next. So
// the two paint a clip's frames in turns, at the same time.
int CatStudio::fitFrame(void* ctx, const cp_rig* rig, int clip, int frame, const cp_cat* cat, uint8_t* rgb,
                        uint8_t* alpha) {
  PackCtx* c = static_cast<PackCtx*>(ctx);
  CatStudio* s = c->studio;
  int w = 0, h = 0, frames = 0;
  const char* name = nullptr;
  if (!cp_clip_info(rig, clip, &name, &w, &h, &frames)) return cp_fit(rig, clip, frame, cat, rgb, alpha);
  const size_t pixels = static_cast<size_t>(w - 4) * static_cast<size_t>(h - 4);
  bool mine = false;
  {
    std::lock_guard<std::mutex> g(s->aheadLock_);
    mine = s->ahead_ != Ahead::Idle && s->aheadRun_ == c->run && s->aheadClip_ == clip && s->aheadFrame_ == frame &&
           s->aheadCat_.far_side == cat->far_side;
    if (!mine) {
      if (s->ahead_ == Ahead::Wanted || s->ahead_ == Ahead::Done) s->ahead_ = Ahead::Idle;  // not wanted after all
      if (s->ahead_ == Ahead::Idle && s->helper_.load() && frame + 1 < frames && s->aheadRgb_ && s->aheadAlpha_ &&
          pixels <= s->aheadPixels_) {
        s->aheadRun_ = c->run;
        s->aheadClip_ = clip;
        s->aheadFrame_ = frame + 1;
        s->aheadCat_ = *cat;
        s->ahead_ = Ahead::Wanted;
      }
    }
  }
  if (!mine) return cp_fit(rig, clip, frame, cat, rgb, alpha);
  for (;;) {
    {
      std::lock_guard<std::mutex> g(s->aheadLock_);
      if (s->ahead_ == Ahead::Done) {
        memcpy(rgb, s->aheadRgb_, pixels * 3);
        memcpy(alpha, s->aheadAlpha_, pixels);
        s->ahead_ = Ahead::Idle;
        return s->aheadErr_;
      }
    }
    if (c->yield) c->yield();
  }
}

bool CatStudio::help() {
  int clip, frame;
  cp_cat cat;
  {
    std::lock_guard<std::mutex> g(aheadLock_);
    if (ahead_ != Ahead::Wanted) return false;
    ahead_ = Ahead::Busy;
    clip = aheadClip_;
    frame = aheadFrame_;
    cat = aheadCat_;
  }
  // Only this side touches the buffers while Busy, and the rig is only read.
  const int err = cp_fit(rig_, clip, frame, &cat, aheadRgb_, aheadAlpha_);
  std::lock_guard<std::mutex> g(aheadLock_);
  aheadErr_ = err;
  ahead_ = Ahead::Done;
  return true;
}

void CatStudio::runPack(void (*yield)()) {
  cp_cat cat;
  {
    std::lock_guard<std::mutex> g(lock_);
    if (!packWanted_) return;
    cat = packCat_;
    packJob_.store(job_);
  }
  PackCtx ctx{this, yield, ++packRun_};
  uint8_t* out = nullptr;
  size_t len = 0;
  const int err = cp_pack_fit(rig_, &cat, &out, &len, packProgress, &ctx, fitFrame, &ctx);
  std::lock_guard<std::mutex> g(lock_);
  const bool current = packJob_.load() == job_ && packWanted_;
  packJob_.store(0);
  if (!current) {
    free(out);
    return;
  }
  packWanted_ = false;
  if (err != 0 || !out) {
    free(out);
    packFailed_.store(true);
    packPct_.store(-1);
    return;
  }
  packOut_ = out;
  packLen_ = len;
  packPct_.store(100);
}

}  // namespace luna
