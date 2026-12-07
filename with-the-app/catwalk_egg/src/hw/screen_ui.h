// screen_ui.h
// The 240 x 280 screen. A task of its own draws src/core/screens into a frame in PSRAM and pushes
// the parts that changed to the ST7789, so the pet keeps moving while the app's loop is busy (a
// sync blocks it for up to 20 s). The app's Ui calls only update what the screen shows.
//
// The screen also owns the backlight (EspBoard::setBacklight comes here): it lights up once a
// fresh picture is on the panel, and while dark the panel sleeps and the task stays off the SPI
// bus, so the processor can light-sleep.
#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "../../config.h"
#include "../core/screens.h"
#include "../core/ui.h"

class Arduino_DataBus;
class Arduino_GFX;
class EspBoard;

class ScreenUi : public luna::Ui {
 public:
  explicit ScreenUi(EspBoard& board) : board_(board) {}

  // Starts the screen task. False when there is no memory for the frame (PSRAM not enabled in the
  // Tools menu); the egg then runs on without a screen.
  bool begin();
  void setLit(bool on);

  void showIdle(const luna::IdleView& v) override;
  void showWalking(const luna::WalkingView& v) override;
  void showSummary(const luna::SummaryView& v) override;
  void showStats(const luna::StatsView& v) override;
  void showInfo(const luna::InfoView& v) override;
  void showSetup(const luna::SetupView& v) override;
  void showSyncing() override;
  void showSyncResult(const luna::SyncResult& r) override;
  void showPowerOff() override;
  void showSwitchingOff() override;
  void showMenu(const luna::MenuView& v) override;
  void showCare(const luna::CareView& v) override;
  void showUpdate(const luna::UpdateView& v) override;
  void showRing(const luna::RingView& v) override;
  void setStyle(const luna::ScreenStyle& st) override;
  void keyPressed(luna::Key k) override;
  void showHold(uint32_t heldMs) override;
  void showOffHold(uint32_t heldMs) override;
  void showGame(const luna::GameView& v) override;
  void showFind(const luna::FindView& v) override;
  void showTreasures(const luna::TreasuresView& v) override;
  void showToys(const luna::ToysView& v) override;
  // The screen as it is now, drawn into `out` (kScreenW x kScreenH RGB565), for the update test
  // hook's screenshots. False when there is no screen.
  bool snapshot(uint16_t* out);

  // While the dog walks or the cat trots: how the screen keeps up with the pet's frames, which come
  // quicker the quicker the owner walks (WalkingView::stepMs, IdleView::stepMs). The loop prints it
  // on a computer's USB.
  struct WalkTiming {
    uint32_t frames = 0;  // the pet area pushed while the pet walks (a new frame of hers, or new numbers)
    uint32_t shown = 0;   // new frames of hers among them that came straight after one of the pet's pushes: clipMs and realMs are over these
    uint32_t clipMs = 0;  // how far the pet's clock ran (luna::walkClipFrameMs() a frame: so many were due)
    uint32_t realMs = 0;  // and the real time that took
    uint32_t drawUs = 0, drawMaxUs = 0;  // drawing each of them into the frame, in all and the longest
    uint32_t pushUs = 0, pushMaxUs = 0;  // sending them to the panel
  };
  WalkTiming takeWalkTiming();  // since the last call

#if SCREEN_TEST
  // The screen test build's (config.h): how hard the task works, and its gap after each frame
  // switched off, which is how it ran before the gap was made a delay of its own.
  struct Load {
    uint32_t frames = 0, pushes = 0;     // frames drawn, and those whose pet area went to the panel
    uint32_t drawUs = 0, drawMaxUs = 0;  // drawing them, in all and the longest
    uint32_t pushUs = 0, pushMaxUs = 0;  // sending them
    uint32_t busyMaxMs = 0;              // the longest the task went without waiting: 5000 trips the watchdog
    uint32_t stackFree = 0;              // bytes of its stack never used
  };
  Load takeLoad();  // since the last call
  void setFrameGap(bool on);
#endif

 private:
  template <typename Change>
  void change(Change&& c);
  static void taskMain(void* self);
  void run();
  bool push(bool all);  // true when the pet area went out
  void sleepPanel(bool sleep);

  EspBoard& board_;
  Arduino_DataBus* bus_ = nullptr;
  Arduino_GFX* gfx_ = nullptr;
  uint16_t* frame_ = nullptr;
  TaskHandle_t task_ = nullptr;
  SemaphoreHandle_t lock_ = nullptr;
  SemaphoreHandle_t parked_ = nullptr;  // given by the task once it is off the bus while dark

  // Shared with the task, under lock_.
  luna::ScreenModel model_;
  luna::ScreenStyle style_;
  bool lit_ = false;
  bool backlight_ = false;
  WalkTiming timing_;

  // The task's own.
  bool panelAwake_ = false;
  uint32_t lastSleepCmdMs_ = 0;
  uint32_t pushedHash_[2] = {0, 0};  // what is on the panel: the pet area and the touch bar
  uint32_t lastWalkClock_ = 0, lastWalkFrame_ = 0, lastWalkMs_ = 0;
  bool walkTimed_ = false;  // the frame before was one of hers
#if SCREEN_TEST
  Load load_;  // under lock_
  bool gap_ = true;
  uint32_t busySinceUs_ = 0;
#endif
};
