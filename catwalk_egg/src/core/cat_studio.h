// cat_studio.h
// Drawing a hatched cat on the egg (catpaint.h). It takes seconds, so it goes on away from the app's
// loop: on the egg a task of its own calls work() (src/hw/studio_task), and a computer's tests call it
// themselves. The app asks for two things:
//
//   preview(): his idle clip, a frame at a time into a sprite the screens draw as soon as its first
//   frame is in (MEET YOUR CAT and the bow tie page). His bow tie is drawn in four stand-in colours
//   and shown in the one picked (setBow()), so a new pick shows at once without drawing him again.
//
//   pack(): all 20 of his clips as one pack (cat_pack.h), as the egg keeps and draws him. Drawn in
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

  void pack(const cp_cat& cat, int bow);
  // -1: no pack being drawn or waiting; else how far it has got, 0 to 100.
  int packPct() const { return packPct_.load(); }
  // A finished pack, malloc'd, for the caller to keep (and free()); nullptr until there is one.
  uint8_t* takePack(size_t& len);
  bool packFailed() const { return packFailed_.load(); }

  void cancel();
  bool busy() const;  // something is being drawn, or waits to be

  // The preview's buffers let go (about 0.75 MB, more room for the pack's two painters): once
  // HATCHING is up nothing shows him from them again. Done on the worker's side between frames;
  // the next preview() has them made again.
  void dropPreview();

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
  bool previewBuffers();  // under lock_: the preview's buffers, made if they aren't there
  void dropPreviewIfAsked();  // the worker's side of dropPreview()
  bool previewFrame(void (*yield)());
  void runPack(void (*yield)());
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
  bool dropPreviewWanted_ = false;
  int previewNext_ = 0;    // its next frame to draw
  cp_cat previewCat_{};
  int bow_ = 0;
  static void recolourBow(uint8_t* pack, size_t len, int bow);
  bool packWanted_ = false;
  cp_cat packCat_{};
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
