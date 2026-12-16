#pragma once
// Runs the "hacker" show for a distracting site: the cat frowns, presses the shortcut that opens this
// system's terminal, types a command and hits Enter. The terminal is a window drawn by the app;
// nothing is executed. Port of src/main/hackerTerminal.ts.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../core/hacker.hpp"
#include "../core/types.hpp"
#include "ports.hpp"
#include "terminal_view.hpp"

namespace gato {

class HackerTerminal {
 public:
  struct Host {
    std::function<void(const CatInput&)> tellCat;
    CatWindow& window;
    /** The cat's window, in screen pixels */
    std::function<Rect()> cat;
  };
  HackerTerminal(std::string assetDir, Host host) : view_(std::move(assetDir)), host_(std::move(host)) {}

  /** While the show runs the cat does only its own thing: the user's keys and mouse don't reach it */
  bool busy(double now) const { return now < busyUntil_; }
  /** `mode` decides what the terminal says; `onClose` runs when the tab should close.
   *  Returns after how many ms the tab closes (the extension waits that long). */
  double play(const Target& site, CloseMode mode, std::function<void()> onClose, double now);
  /** Runs what is due and draws the terminal; returns ms until it is needed again */
  double tick(double now);
  void stop();

 private:
  struct Event { double at; std::function<void()> run; };
  TerminalView view_;
  Host host_;
  double busyUntil_ = 0;
  std::vector<Event> events_;
  std::optional<HackerShow> show_;
  double openedAt_ = -1;
  int x_ = 0, y_ = 0;
  double scale_ = 1;
  Image frame_;
};

}  // namespace gato
