#include "input_relay.hpp"

#include <algorithm>
#include <cmath>

#include "../core/cat_brain.hpp"
#include "../core/keyboard.hpp"

namespace gato {
namespace {
constexpr double GAZE_INTERVAL_MS = 33;
/** Two fresh positions this close in time, with this much raw motion between, teach the gain */
constexpr double CALIBRATE_WITHIN_MS = 400, CALIBRATE_MIN_RAW = 12, CALIBRATE_MIN_PX = 6;
constexpr double MIN_GAIN = 0.15, MAX_GAIN = 6;
}

InputRelay::InputRelay(InputSource& source, std::function<Rect()> catBox, std::function<Rect()> desktop, Send send, OnDevices onDevices)
    : source_(source), catBox_(std::move(catBox)), desktop_(std::move(desktop)), send_(std::move(send)), onDevices_(std::move(onDevices)) {}

void InputRelay::start(double nowMs) {
  now_ = nowMs;
  const Rect d = desktop_();
  pointer_ = {d.x + d.width / 2, d.y + d.height / 2};
  source_.start([this](const RawInput& raw) { onRaw(raw); });
}

void InputRelay::stop() { source_.stop(); }

void InputRelay::syncPointer(Point p, double nowMs, bool fresh) {
  now_ = nowMs;
  if (fresh) {
    // compare the real travel with the raw counts behind it: that is the compositor's acceleration
    const double raw = std::hypot(rawX_, rawY_);
    if (lastFresh_ && nowMs - lastFreshAt_ < CALIBRATE_WITHIN_MS && raw >= CALIBRATE_MIN_RAW) {
      const double real = std::hypot(p.x - lastFresh_->x, p.y - lastFresh_->y);
      if (real >= CALIBRATE_MIN_PX) gain_ += (std::clamp(real / raw, MIN_GAIN, MAX_GAIN) - gain_) * 0.25;
    }
    lastFresh_ = p;
    lastFreshAt_ = nowMs;
    rawX_ = rawY_ = 0;
  }
  pointer_ = p;
  scheduleGaze(nowMs);
}

void InputRelay::scheduleGaze(double nowMs) {
  if (gazeDue_ < 0) gazeDue_ = nowMs + GAZE_INTERVAL_MS;
}

void InputRelay::tick(double nowMs) {
  now_ = nowMs;
  if (gazeDue_ < 0 || nowMs < gazeDue_) return;
  gazeDue_ = -1;
  const Rect box = catBox_();
  // the head sits at x = 100 of a drawing spanning -24..200
  const Gaze g = gazeToward(pointer_.x, pointer_.y, box.x + box.width * (124.0 / 224.0), box.y + box.height / 3.0);
  CatInput in{CatInput::Type::Gaze};
  in.x = g.x;
  in.y = g.y;
  // the pointer in the cat's drawing units (viewBox -24 0 224 222, fitted to the window)
  const double scale = std::min(box.width / 224.0, box.height / 222.0);
  if (scale > 0) {
    const double offX = (box.width - 224 * scale) / 2, offY = (box.height - 222 * scale) / 2;
    in.at = {{-24 + (pointer_.x - box.x - offX) / scale, (pointer_.y - box.y - offY) / scale}};
  }
  send_(in);
}

double InputRelay::nextDue(double nowMs) const { return gazeDue_ < 0 ? -1 : std::max(0.0, gazeDue_ - nowMs); }

void InputRelay::onRaw(const RawInput& raw) {
  switch (raw.kind) {
    case RawInput::Kind::Key: {
      CatInput in{CatInput::Type::Key};
      in.code = raw.code;
      in.label = labelForScanCode(raw.code);
      in.down = raw.down;
      return send_(in);
    }
    case RawInput::Kind::Button: {
      CatInput in{CatInput::Type::Button};
      in.which = raw.which;
      in.down = raw.down;
      return send_(in);
    }
    case RawInput::Kind::Wheel: {
      CatInput in{CatInput::Type::Wheel};
      in.direction = raw.direction;
      return send_(in);
    }
    case RawInput::Kind::Move: {
      const Rect d = desktop_();
      rawX_ += raw.dx;
      rawY_ += raw.dy;
      pointer_.x = std::clamp(pointer_.x + raw.dx * gain_, d.x, d.x + d.width);
      pointer_.y = std::clamp(pointer_.y + raw.dy * gain_, d.y, d.y + d.height);
      return scheduleGaze(now_);
    }
    case RawInput::Kind::Point: return syncPointer({raw.x, raw.y}, now_);
    case RawInput::Kind::Device:
      if (raw.keyboard) {
        devices_.keyboard.name = raw.name;
        devices_.keyboard.laptop = raw.builtIn;
        devices_.keyboard.features = raw.features.value_or(KeyboardFeatures{});
      } else {
        devices_.pointer.name = raw.name;
        devices_.pointer.touchpad = raw.builtIn;
      }
      return onDevices_(devices_);
  }
}

}  // namespace gato
