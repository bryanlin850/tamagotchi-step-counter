// serial_ui.h
// Each screen as a line of text over USB serial, beside the real screen (src/hw/screen_ui).
#pragma once

#include "../core/ui.h"

class SerialUi : public luna::Ui {
 public:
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
  void showHold(uint32_t) override {}  // the bar filling is only worth seeing on the screen
  void showOffHold(uint32_t) override {}
  void showGame(const luna::GameView& v) override;
  void showFind(const luna::FindView& v) override;
  void showTreasures(const luna::TreasuresView& v) override;
  void showToys(const luna::ToysView& v) override;

 private:
  luna::Pet pet_ = luna::Pet::Dog;
  uint32_t lastSteps_ = 0;  // a cat's idle screen refreshes every second; log it when this changes
  bool lastCharging_ = false;  // or this
  // A game comes on every pass of the loop: logged when the pet starts something new or the count moves.
  luna::PetMove lastMove_ = luna::PetMove::Ready;
  uint16_t lastCount_ = UINT16_MAX;
};
