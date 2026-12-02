// cat_studio.h
// Drawing a hatched cat on the egg (catpaint.h). It takes seconds, so it goes on away from the app's
// loop: on the egg a task of its own calls work() (src/hw/studio_task), and a computer's tests call it
// themselves. The app asks for two things:
//
//   preview(): his idle clip, a frame at a time into a sprite the screens draw as soon as its first
//   frame is in (MEET YOUR CAT and the bow tie page). His bow tie is drawn in four stand-in colours
//   and shown in the one picked (setBow()), so a new pick shows at once without drawing him again.
//
//   pack(): his clips as one pack (cat_pack.h), as the egg keeps and draws him: all but find and
//   present (catpaint.h's CP_PACK_NOW, which hold his idle clip meanwhile), so he hatches sooner;
//   packLater() then draws those two into it in the background (CP_PACK_LATER). Drawn in
//   the stand-in colours too, from KEEP on, and put in the bow tie picked (setBow()) as it is taken,
//   so picking one never draws him again. Given a helper (setHelper()), each clip's frames are drawn
//   on its core too, at the same time: the same pack in about half the time on the egg's two cores.
//
// A new request stops the one going on; cancel() stops both.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <atomic>
#include <mutex>

#include "../art/lunasprite.h"
#include "catpaint.h"

namespace luna {

class CatStudio {
 public:
  static constexpr int kMaxPreviewFrames = 32;

  CatStudio(const uint8_t* rig, size_t rigLen) : rigBytes_(rig), rigLen_(rigLen) {}
  ~CatStudio();
  CatStudio(const CatStudio&) = delete;
  CatStudio& operator=(const CatStudio&) = delete;

  // The app's side.
  void preview(const cp_cat& cat, int bow);
  void setBow(int bow);  // the preview's bow tie, at once, and the pack's when it is taken
  // The preview as far as it has got: a sprite with the frames drawn so far (frame_count 0 before
  // the first), and a number that changes with every new frame or a new preview.
  LunaSprite previewSprite() const;
  uint32_t previewSerial() const { return previewSerial_.load(); }
  bool previewDone() const;
  // His preview let go of, and the memory it held (about 0.6 MB) given back for the pack: once
  // nothing can show it again (the hatching screen). The next preview() draws one afresh.
  void releasePreview();

  void pack(const cp_cat& cat, int bow);
  // Find and present drawn into `now`, a pack() of this cat as taken (cp_pack_owes_later()): the
  // whole pack, as takePack() gives it. `now` is only read, and must stay until this is done or
  // stopped (the app keeps the cat it draws until the swap after next).
  void packLater(const cp_cat& cat, int bow, const uint8_t* now, size_t nowLen);
  // -1: no pack being drawn or waiting; else how far it has got, 0 to 100.
  int packPct() const { return packPct_.load(); }
  // A finished pack, malloc'd, for the caller to keep (and free()); nullptr until there is one.
  uint8_t* takePack(size_t& len);
  bool packFailed() const { return packFailed_.load(); }

  void cancel();
  bool busy() const;  // something is being drawn, or waits to be

  // Another core for the pack's frames (catpaint.h's cp_helper); set before the first pack().
  void setHelper(const cp_helper& helper) {
    helper_ = helper;
    hasHelper_ = true;
  }

  // The worker's side: draws the next frame of the preview, or the whole pack. False when there was
  // nothing to do. `yield` is called between frames (the egg's task lets the idle task run).
  bool work(void (*yield)() = nullptr);

 private:
  struct Preview {
    uint16_t palette[256] = {};
    uint16_t frameMs[kMaxPreviewFrames] = {};
    uint32_t frameOffset[kMaxPreviewFrames] = {};
    uint8_t* data = nullptr;
    int colors = 0;
    int bowIndex[4] = {-1, -1, -1, -1};  // the palette entries of the bow tie's stand-in colours
    std::atomic<int> frames{0};
  };
  bool openRig();
  bool previewFrame(void (*yield)());
  bool previewBuffers();  // under lock_
  void freePreview();     // under lock_
  void runPack(void (*yield)());
  void packLocked(const cp_cat& cat, int bow, int stage, const uint8_t* now, size_t nowLen);  // under lock_
  static int packProgress(void* ctx, int done, int total);

  const uint8_t* rigBytes_;
  size_t rigLen_;
  cp_rig* rig_ = nullptr;
  bool rigTried_ = false;
  int idleClip_ = -1, idleW_ = 0, idleH_ = 0, idleFrames_ = 0, idleMs_ = 0;
  uint32_t frameCap_ = 0;  // bytes kept for each frame of a preview
  uint8_t* rgb_ = nullptr;
  uint8_t* alpha_ = nullptr;
  uint8_t* lookup_ = nullptr;  // RGB565 -> palette index + 1, for the preview being drawn
  cp_helper helper_{};
  bool hasHelper_ = false;

  mutable std::mutex lock_;
  // Under lock_.
  Preview previews_[2];
  int shown_ = 0;          // the preview the app shows
  bool previewWanted_ = false;
  bool previewDrawing_ = false;  // previewFrame() is painting into rgb_ and alpha_
  bool releaseWanted_ = false;   // releasePreview() came while it was
  int previewNext_ = 0;    // its next frame to draw
  cp_cat previewCat_{};
  int bow_ = 0;
  static void recolourBow(uint8_t* pack, size_t len, int bow);
  bool packWanted_ = false;
  cp_cat packCat_{};
  int packStage_ = CP_PACK_NOW;
  const uint8_t* packNow_ = nullptr;  // CP_PACK_LATER's
  size_t packNowLen_ = 0;
  uint8_t* packOut_ = nullptr;
  size_t packLen_ = 0;
  uint32_t job_ = 0;  // goes up with every request and cancel(): a pack being drawn for an older one stops

  std::atomic<uint32_t> previewSerial_{0};
  std::atomic<int> packPct_{-1};
  std::atomic<bool> packFailed_{false};
  std::atomic<uint32_t> packJob_{0};  // the job the pack being drawn is for
};

// The colours a bow tie is drawn in (catpaint.h: BOW_TONES), the picked one's.
void bowTones(int bow, cp_rgb out[4]);

}  // namespace luna
