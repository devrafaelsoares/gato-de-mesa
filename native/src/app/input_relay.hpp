#pragma once
#include <functional>
#include <optional>

#include "../core/types.hpp"
#include "ports.hpp"

namespace gato {

/**
 * Turns raw OS input into what the cat understands. Keeps a pointer
 * estimate (Wayland only gives relative motion) and throttles gaze updates.
 * Single threaded: the platform loop calls tick() regularly.
 */
class InputRelay {
 public:
  using Send = std::function<void(const CatInput&)>;
  using OnDevices = std::function<void(const Devices&)>;

  InputRelay(InputSource& source, std::function<Rect()> catBox, std::function<Rect()> desktop, Send send, OnDevices onDevices);

  void start(double nowMs);
  void stop();
  /**
   * Pointer position reported by the platform. `fresh` means it was read just now
   * (a motion event on our own window), so it also calibrates the estimate; a polled
   * position may be stale under XWayland and only corrects it.
   */
  void syncPointer(Point p, double nowMs, bool fresh = false);
  /** Sends a pending gaze once its throttle interval is over */
  void tick(double nowMs);
  /** Milliseconds until tick() has something to do, or -1 */
  double nextDue(double nowMs) const;
  const Devices& devices() const { return devices_; }

 private:
  void onRaw(const RawInput& raw);
  void scheduleGaze(double nowMs);

  InputSource& source_;
  /** The cat's drawing on screen */
  std::function<Rect()> catBox_;
  std::function<Rect()> desktop_;
  Send send_;
  OnDevices onDevices_;
  Point pointer_{0, 0};
  /** Screen pixels per raw device count: evdev gives counts before the compositor's acceleration */
  double gain_ = 1;
  /** Raw motion since the last fresh position, to learn gain_ from */
  double rawX_ = 0, rawY_ = 0;
  std::optional<Point> lastFresh_;
  double lastFreshAt_ = -1;
  double gazeDue_ = -1;
  double now_ = 0;
  Devices devices_;
};

}  // namespace gato
