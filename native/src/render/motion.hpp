#pragma once
// The motion vocabulary of the TS view, reproduced exactly: CSS timing functions,
// CSS transitions (retargeted from wherever they are), CSS keyframe animations,
// and the view's damped springs, which step once per 60 Hz frame.
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>
#include <utility>

namespace gato {

/** A CSS cubic-bezier(x1, y1, x2, y2) timing function */
struct Ease {
  double x1, y1, x2, y2;
  double operator()(double t) const {
    if (t <= 0) return 0;
    if (t >= 1) return 1;
    // solve x(s) = t for s, then return y(s)
    auto bez = [](double a, double b, double s) { const double u = 1 - s; return 3 * u * u * s * a + 3 * u * s * s * b + s * s * s; };
    auto dbez = [](double a, double b, double s) { const double u = 1 - s; return 3 * u * u * a + 6 * u * s * (b - a) + 3 * s * s * (1 - b); };
    double s = t;
    for (int i = 0; i < 8; i++) {
      const double d = dbez(x1, x2, s);
      if (std::abs(d) < 1e-7) break;
      s = std::clamp(s - (bez(x1, x2, s) - t) / d, 0.0, 1.0);
    }
    double lo = 0, hi = 1;
    for (int i = 0; i < 30 && std::abs(bez(x1, x2, s) - t) > 1e-7; i++) {
      if (bez(x1, x2, s) < t) lo = s; else hi = s;
      s = (lo + hi) / 2;
    }
    return bez(y1, y2, s);
  }
};

constexpr Ease LINEAR{0, 0, 1, 1}, EASE{0.25, 0.1, 0.25, 1}, EASE_IN{0.42, 0, 1, 1}, EASE_OUT{0, 0, 0.58, 1}, EASE_IN_OUT{0.42, 0, 0.58, 1};

/** A CSS transition on one number: a new target starts from wherever the value is now */
struct Transition {
  double from = 0, to = 0, start = -1e18, dur = 0, delay = 0;
  Ease ease = LINEAR;
  bool primed = false;

  double value(double now) const {
    if (dur <= 0) return now - start >= delay ? to : from;
    const double k = (now - start - delay) / dur;
    if (k <= 0) return from;
    if (k >= 1) return to;
    return from + (to - from) * ease(k);
  }
  /** Moves towards target with the destination state's transition */
  void go(double target, double now, double duration, Ease e = EASE, double wait = 0) {
    if (!primed) { from = to = target; primed = true; return; }
    if (target == to) return;
    from = value(now);
    to = target;
    start = now;
    dur = duration;
    ease = e;
    delay = wait;
  }
  bool moving(double now) const { return now - start < delay + dur; }
};

/** Keyframes of one number, eased per segment like CSS; t is 0..1 through one iteration */
inline double keyframes(std::initializer_list<std::pair<double, double>> stops, double t, Ease e = EASE) {
  const std::pair<double, double>* prev = nullptr;
  for (const auto& s : stops) {
    if (prev && t <= s.first) {
      const double span = s.first - prev->first;
      const double k = span <= 0 ? 1 : e((t - prev->first) / span);
      return prev->second + (s.second - prev->second) * k;
    }
    if (!prev && t <= s.first) return s.second;
    prev = &s;
  }
  return prev ? prev->second : 0;
}

/** Progress 0..1 through the current iteration of an infinite animation, alternate or not */
inline double loop(double elapsed, double duration, bool alternate = false) {
  if (elapsed < 0) return 0;
  const double n = elapsed / duration;
  const double f = n - std::floor(n);
  return alternate && static_cast<long long>(std::floor(n)) % 2 == 1 ? 1 - f : f;
}

/** Restarts its clock whenever the CSS animation running on an element changes name, as a browser does */
struct Running {
  std::string name;
  double start = 0;
  double since(const std::string& now, double t) {
    if (now != name) { name = now; start = t; }
    return t - start;
  }
};

/** One step of a damped spring: pulled to rest, slowed by damp, pushed by kick (the TS view's spring()) */
struct Spring {
  double a = 0, v = 0;
  double step(double rest, double stiff, double damp, double kick, double max) {
    v += (rest - a) * stiff - v * damp + kick;
    a = std::clamp(a + v, -max, max);
    return a;
  }
};

}  // namespace gato
