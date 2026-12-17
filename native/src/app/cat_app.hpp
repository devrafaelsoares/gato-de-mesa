#pragma once
#include <memory>
#include <string>

#include "../core/cat_brain.hpp"
#include "../render/cat_renderer.hpp"
#include "hacker_terminal.hpp"
#include "input_relay.hpp"
#include "panel.hpp"
#include "ports.hpp"
#include "study.hpp"
#include "updater.hpp"

namespace gato {

/** The one clock everything uses, in milliseconds */
double monotonicMs();

/**
 * The composition every platform shares: settings, the brain, the drawing,
 * dragging, petting and the menu. A platform feeds it pointer events and
 * calls tick(); it answers how long it can sleep.
 */
class CatApp {
 public:
  CatApp(std::string assetDir, SettingsStore& store, InputSource& input, CatWindow& window);

  /** Opens the window at its saved (or default) place and starts listening */
  void start(double nowMs);
  void stop();

  /** Pointer events over the cat window: window pixels and screen pixels */
  void pointerDown(MouseButton button, double x, double y, double screenX, double screenY, double nowMs);
  void pointerMove(double x, double y, double screenX, double screenY, double nowMs);
  void pointerUp(MouseButton button, double nowMs);

  /** Events over the settings panel's window, in its own device pixels */
  void panelPointerMove(double x, double y);
  void panelPointerLeave();
  void panelPointerDown(double x, double y, double nowMs);
  void panelPointerUp(double x, double y, double nowMs);
  void panelWheel(int direction);
  void panelText(const std::string& utf8, double nowMs);
  void panelKey(PanelKey key, double nowMs);
  /** A click outside it, or it lost focus: it closes like a menu */
  void closePanel();
  bool panelOpen() const { return panel_.isOpen(); }
  bool panelWantsKeyboard() const { return panel_.wantsKeyboard(); }

  /** A second launch: the cat comes back to the monitor the pointer is on */
  void callBack();

  /** Runs whatever is due; returns milliseconds until it is needed again */
  double tick(double nowMs);

  const Settings& settings() const { return settings_; }
  /** Opens the browser extension's installer page */
  void openInstaller() { study_.openInstaller(); }
  /** Window size for the current settings */
  std::pair<int, int> size() const;

 private:
  void apply(const Settings& next);
  void onInput(const CatInput& input);
  void wake() { nextFrame_ = 0; }
  void refreshTheme();
  void togglePanel();
  /** Bottom-right of the monitor the user is looking at (where the pointer is) */
  Point homeSpot();
  PanelModel panelModel() const;
  void showPanel(double nowMs);

  std::string assetDir_;
  SettingsStore& store_;
  CatWindow& window_;
  Settings settings_;
  CatBrain brain_;
  CatRenderer renderer_;
  InputRelay relay_;
  Image frame_;
  double now_ = 0;
  double nextFrame_ = 0;
  double nextCursorPoll_ = 0;
  std::optional<Point> lastCursor_;
  struct Drag { double sx, sy; Point origin; bool moved; };
  std::optional<Drag> drag_;
  double nextThemeCheck_ = 0;
  bool holdingPointer_ = false;
  /** The "hacker" show: a terminal beside the cat while it closes a distracting tab */
  HackerTerminal hacker_;
  /** Study mode, the browser extension's bridge and its installer page */
  Study study_;
  /** Background GitHub Releases auto-updater */
  Updater updater_;
  /** The settings panel, beside the cat: the same one as the TS version */
  SettingsPanel panel_;
  int panelX_ = 0, panelY_ = 0, panelBottom_ = 0;
  double nextPanelModel_ = 0;
};

}  // namespace gato
