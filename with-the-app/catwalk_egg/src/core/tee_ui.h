// tee_ui.h
// Sends every screen to two Uis: the real screen and the serial log beside it.
#pragma once

#include "ui.h"

namespace luna {

class TeeUi : public Ui {
 public:
  TeeUi(Ui& a, Ui& b) : a_(a), b_(b) {}
  void showIdle(const IdleView& v) override {
    a_.showIdle(v);
    b_.showIdle(v);
  }
  void showWalking(const WalkingView& v) override {
    a_.showWalking(v);
    b_.showWalking(v);
  }
  void showSummary(const SummaryView& v) override {
    a_.showSummary(v);
    b_.showSummary(v);
  }
  void showStats(const StatsView& v) override {
    a_.showStats(v);
    b_.showStats(v);
  }
  void showInfo(const InfoView& v) override {
    a_.showInfo(v);
    b_.showInfo(v);
  }
  void showSetup(const SetupView& v) override {
    a_.showSetup(v);
    b_.showSetup(v);
  }
  void showSyncing() override {
    a_.showSyncing();
    b_.showSyncing();
  }
  void showSyncResult(const SyncResult& r) override {
    a_.showSyncResult(r);
    b_.showSyncResult(r);
  }
  void showPowerOff() override {
    a_.showPowerOff();
    b_.showPowerOff();
  }
  void showSwitchingOff() override {
    a_.showSwitchingOff();
    b_.showSwitchingOff();
  }
  void showMenu(const MenuView& v) override {
    a_.showMenu(v);
    b_.showMenu(v);
  }
  void showCare(const CareView& v) override {
    a_.showCare(v);
    b_.showCare(v);
  }
  void showGame(const GameView& v) override {
    a_.showGame(v);
    b_.showGame(v);
  }
  void showFind(const FindView& v) override {
    a_.showFind(v);
    b_.showFind(v);
  }
  void showTreasures(const TreasuresView& v) override {
    a_.showTreasures(v);
    b_.showTreasures(v);
  }
  void showToys(const ToysView& v) override {
    a_.showToys(v);
    b_.showToys(v);
  }
  void showUpdate(const UpdateView& v) override {
    a_.showUpdate(v);
    b_.showUpdate(v);
  }
  void showRing(const RingView& v) override {
    a_.showRing(v);
    b_.showRing(v);
  }
  void setStyle(const ScreenStyle& st) override {
    a_.setStyle(st);
    b_.setStyle(st);
  }
  void keyPressed(Key k) override {
    a_.keyPressed(k);
    b_.keyPressed(k);
  }
  void showHold(uint32_t heldMs) override {
    a_.showHold(heldMs);
    b_.showHold(heldMs);
  }
  void showOffHold(uint32_t heldMs) override {
    a_.showOffHold(heldMs);
    b_.showOffHold(heldMs);
  }

 private:
  Ui& a_;
  Ui& b_;
};

}  // namespace luna
