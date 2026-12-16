#include "cat_brain.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace gato {
namespace {

const std::map<int, std::string> LABEL_OF = {{29, "Ctrl"}, {97, "Ctrl"}, {56, "Alt"}, {100, "AltGr"}, {125, "❖"}};
const std::set<int> MODIFIERS = {29, 97, 56, 100, 125};  // Ctrl, Alt, AltGr, Super
const std::set<int> ENTER = {28, 96};
constexpr int KEY_CAPS_LOCK = 58, KEY_NUM_LOCK = 69, BACKSPACE = 14;
constexpr double NEVER = -1e18;
constexpr double GROOM_IDLE_MS = 6000, GROOM_EVERY_MS = 25000, GROOM_SPREAD_MS = 45000;

/** When each phase of a hunt starts, in ms from locking on; the leap lands at LANDS_AT */
constexpr double WIGGLE_AT = 500, POUNCE_AT = 1150, LANDS_AT = 1480, HUNT_SEQUENCE_MS = 2650, HUNT_COOLDOWN_MS = 3600;
/** How far the pointer may slip away during the leap and still end up under the paws */
constexpr double CATCH_SLACK = 0.2;
/** The same, in drawing units, when the real pointer position is known: about a paw's width */
constexpr double CATCH_REACH = 16;
/** Where the paws can get to, in drawing units: from the shoulders, over the desk but never under it */
constexpr Gaze SHOULDERS[2] = {{83, 108}, {117, 108}};
constexpr double PAW_REACH = 108;
/** Farther than the paws reach, but still close enough to be watched */
constexpr double NOTICE_REACH = 170;
constexpr double DESK_FRONT = 200;
/** After a hunt, the pointer still by the head is watched, not taken for the user's mouse */
constexpr double AFTER_HUNT_MS = 900;

/** Keys typed before an Enter that make the cat proud of you */
constexpr int PROUD_AFTER_KEYS = 40;
constexpr double YAWN_MS = 3000;
// gaze is a direction scaled down only when the pointer is near the head
constexpr double NEAR = 0.95;
/** Moves this soon after a dart are still play, even when one overshoots the hunting zone */
constexpr double PLAY_MS = 700;
constexpr double DART_SPEED = 2.5;  // gaze units per second
constexpr size_t DARTS_TO_HUNT = 3;
constexpr double HUNT_MS = 1600;
constexpr double SCOLD_MS = 1600;
constexpr int SCOLD_SWATS = 3;
constexpr double SCOLD_SWAT_EVERY_MS = 360;
/** Where the scolding paw aims: out towards the screen, on the mouse side */
constexpr Gaze SCOLD_GAZE{-0.85, -0.2};

constexpr double TAP_MS = 140, HOLD_MAX_MS = 4000, MOUSE_HOLD_MS = 1100;
/** Drowsy after 25 s without input, asleep at 70 s (with a yawn just before) */
constexpr double SLEEPY_MS = 25000, SLEEP_MS = 70000;
constexpr size_t PET_STROKES = 8;
constexpr double PET_WINDOW_MS = 1000;
constexpr size_t EXCITED_KEYS = 6;
constexpr double EXCITED_WINDOW_MS = 1500, SCROLL_MS = 220;

/** Keeps only the moments of the last `window` ms */
void keepRecent(std::vector<double>& moments, double t, double window) {
  moments.erase(std::remove_if(moments.begin(), moments.end(), [&](double m) { return t - m >= window; }), moments.end());
}

const char* buttonLabel(MouseButton b) {
  switch (b) {
    case MouseButton::Left: return "Esq";
    case MouseButton::Right: return "Dir";
    default: return "Meio";
  }
}

int idx(Paw p) { return p == Paw::Left ? 0 : 1; }

}  // namespace

std::string distractionName(const std::string& site) {
  static const std::map<std::string, std::string> NAMES = {{"instagram", "Instagram"}, {"tiktok", "TikTok"}, {"facebook", "Facebook"},
                                                           {"x", "X"},           {"youtube", "YouTube"}, {"reddit", "Reddit"}};
  const auto it = NAMES.find(site);
  return it == NAMES.end() ? "" : it->second;
}

CatBrain::CatBrain(Clock now, Random random) : now_(std::move(now)), random_(std::move(random)) {
  lastInput_ = now_();
  nextBlink_ = lastInput_ + 3000;
  nextGroom_ = lastInput_ + GROOM_EVERY_MS * 0.6 + random_() * GROOM_SPREAD_MS;
  huntStart_ = lastPrey_ = lastTurn_ = NEVER;
}

bool CatBrain::pawBusy(Paw paw, double t, int code) const {
  const auto& k = pawKey_[idx(paw)];
  return k && k->code != code && (t < k->until || holds(paw, t));
}

bool CatBrain::holds(Paw paw, double t) const {
  for (const auto& [code, h] : heldKeys_)
    if (h.paw == paw && t - h.since < HOLD_MAX_MS) return true;
  return false;
}

std::optional<Bubble> CatBrain::handle(const CatInput& input) {
  const double t = now_();
  lastInput_ = t;
  // anything happening interrupts the grooming
  groomUntil_ = 0;
  switch (input.type) {
    case CatInput::Type::Key: {
      if (MODIFIERS.count(input.code)) {
        if (input.down) modifiers_.insert(input.code);
        else modifiers_.erase(input.code);
      }
      if (!input.down) {
        heldKeys_.erase(input.code);
        return std::nullopt;
      }
      if (input.code == KEY_CAPS_LOCK) capsLock_ = !capsLock_;
      if (input.code == KEY_NUM_LOCK) numLock_ = !numLock_;
      keepRecent(recentKeys_, t, EXCITED_WINDOW_MS);
      recentKeys_.push_back(t);
      Paw paw;
      if (auto hand = handForKey(input.code)) paw = *hand;
      else paw = alternate_ = (alternate_ == Paw::Left ? Paw::Right : Paw::Left);
      // that paw is still on another key: the free one takes this key
      const Paw other = paw == Paw::Left ? Paw::Right : Paw::Left;
      if (pawBusy(paw, t, input.code) && !pawBusy(other, t, input.code)) paw = other;
      stopHunt();
      pawKey_[idx(paw)] = Timed{input.code, t + TAP_MS};
      heldKeys_[input.code] = Held{paw, t};
      if (paw == Paw::Left) leftUntil_ = t + TAP_MS;
      else { rightUntil_ = t + TAP_MS; mouseUntil_ = 0; }
      pressed_ = Timed{input.code, t + TAP_MS};
      // a shortcut takes both paws: one holds the modifier, the other taps the key
      std::optional<int> modifier;
      if (!MODIFIERS.count(input.code) && !modifiers_.empty()) modifier = *modifiers_.begin();
      if (modifier) {
        chord_ = Timed{*modifier, t + TAP_MS * 2};
        leftUntil_ = rightUntil_ = t + TAP_MS * 2;
        mouseUntil_ = 0;
      }
      if (ENTER.count(input.code)) {
        slamUntil_ = t + 260;
        if (typedSinceEnter_ >= PROUD_AFTER_KEYS) proudUntil_ = t + 1100;
        typedSinceEnter_ = 0;
      } else if (input.code == BACKSPACE) {
        keepRecent(backspaces_, t, 1500);
        backspaces_.push_back(t);
        if (backspaces_.size() >= 4) fretUntil_ = t + 1000;
      } else if (!MODIFIERS.count(input.code)) {
        typedSinceEnter_++;
      }
      const std::string label = modifier ? LABEL_OF.at(*modifier) + "+" + input.label : input.label;
      return Bubble{label, paw, Bubble::At::Paw};
    }
    case CatInput::Type::Button:
      if (holding(t) && input.down) return std::nullopt;
      if (!input.down) {
        if (held_ == input.which) held_.reset();
        return std::nullopt;
      }
      held_ = input.which;
      stopHunt();
      clickUntil_ = t + TAP_MS;
      mouseUntil_ = t + MOUSE_HOLD_MS;
      return Bubble{buttonLabel(input.which), Paw::Right, Bubble::At::Mouse};
    case CatInput::Type::Wheel: {
      if (holding(t)) return std::nullopt;
      // one bubble per scroll gesture, not one per wheel notch
      const bool fresh = !scroll_ || t > scroll_->second || scroll_->first != input.direction;
      scroll_ = {{input.direction, t + SCROLL_MS}};
      stopHunt();
      mouseUntil_ = t + MOUSE_HOLD_MS;
      if (!fresh) return std::nullopt;
      return Bubble{input.direction > 0 ? "↑" : "↓", Paw::Right, Bubble::At::Mouse};
    }
    case CatInput::Type::Distraction: {
      scoldFrom_ = t;
      scoldUntil_ = t + SCOLD_MS;
      petUntil_ = huntUntil_ = 0;
      const std::string name = !input.name.empty() ? input.name : distractionName(input.site);
      return Bubble{name.empty() ? "Foco!" : name + " não!", Paw::Right, Bubble::At::Paw};
    }
    case CatInput::Type::Say: return Bubble{input.label, Paw::Right, Bubble::At::Head};
    case CatInput::Type::Celebrate:
      celebrateUntil_ = t + std::min(input.ms, 10000.0);
      return std::nullopt;
    case CatInput::Type::Break:
      breakUntil_ = input.ms > 0 ? t + input.ms : 0;
      return std::nullopt;
    case CatInput::Type::Stern:
      sternUntil_ = t + std::clamp(input.ms, 0.0, 15000.0);
      petUntil_ = huntUntil_ = 0;
      return std::nullopt;
    case CatInput::Type::Gaze: {
      // a dart right by the head is prey, not someone using the mouse: the paw stays off it
      pointerAt_.reset();
      if (input.at) pointerAt_ = Gaze{input.at->first, input.at->second};
      gaze_ = {input.x, input.y};
      // the pointer right by the cat is something to watch or hunt, not the user working:
      // only clicks, the wheel or moves away from the cat put the paw on the mouse
      if (noteDart(gaze_, t)) lastPrey_ = t;
      // near enough to notice is not near enough to grab: out of the paws' reach it only watches,
      // and the paw keeps working the mouse
      const bool inReach = nearCat() && (!pointerAt_ || withinPawReach(pointerAt_->x, pointerAt_->y));
      const bool hunted = t - lastPrey_ < PLAY_MS || (inReach && t < huntUntil_ + AFTER_HUNT_MS);
      if (hunted) mouseUntil_ = 0;
      else if (!inReach) mouseUntil_ = std::max(mouseUntil_, t + MOUSE_HOLD_MS);
      return std::nullopt;
    }
  }
  return std::nullopt;
}

Hunt CatBrain::huntPhase(double since) {
  if (since < 0) return Hunt::Off;
  const Hunt scripted = since >= HUNT_SEQUENCE_MS ? Hunt::Off : since < WIGGLE_AT ? Hunt::Stalk : since < POUNCE_AT ? Hunt::Wiggle : Hunt::Pounce;
  if (scripted == Hunt::Pounce && !preyAt_) {
    preyAt_ = gaze_;
    preyPoint_ = pointerAt_;
  }
  if (since < LANDS_AT) return scripted;
  if (!caught_) {
    // with the real position: did it stay under the paws? Without it, did the direction hold?
    if (preyPoint_ && pointerAt_) {
      caught_ = std::hypot(pointerAt_->x - preyPoint_->x, pointerAt_->y - preyPoint_->y) < CATCH_REACH;
    } else {
      const Gaze from = preyAt_.value_or(gaze_);
      caught_ = std::hypot(gaze_.x - from.x, gaze_.y - from.y) < CATCH_SLACK;
    }
  }
  // a catch is held for a few seconds; a miss is shrugged off quickly
  const double ends = *caught_ ? LANDS_AT + HOLD_MS : HUNT_SEQUENCE_MS;
  if (*caught_) huntUntil_ = std::max(huntUntil_, huntStart_ + ends + 200);
  if (since >= ends) return Hunt::Off;
  return *caught_ ? Hunt::Caught : Hunt::Missed;
}

bool CatBrain::holding(double t) const {
  return caught_.value_or(false) && t - huntStart_ >= LANDS_AT && t - huntStart_ < LANDS_AT + HOLD_MS;
}

bool CatBrain::nearCat() const {
  if (pointerAt_)
    return std::any_of(std::begin(SHOULDERS), std::end(SHOULDERS),
                       [&](const Gaze& s) { return std::hypot(pointerAt_->x - s.x, pointerAt_->y - s.y) <= NOTICE_REACH; });
  return std::hypot(gaze_.x, gaze_.y) < NEAR;
}

void CatBrain::stopHunt() {
  huntUntil_ = 0;
  huntStart_ = lastPrey_ = NEVER;
  watchUntil_ = 0;
  darts_.clear();
}

bool CatBrain::noteDart(const Gaze& gaze, double t) {
  const double dt = std::max(t - lastGaze_.t, 1.0);
  const Gaze move{gaze.x - lastGaze_.x, gaze.y - lastGaze_.y};
  const double speed = std::hypot(move.x, move.y) / dt * 1000;
  lastGaze_ = {gaze.x, gaze.y, t};
  // prey jinks back and forth; a pointer sweeping past in one direction is just passing by
  const bool turned = move.x * lastMove_.x + move.y * lastMove_.y < 0;
  lastMove_ = move;
  const bool near = nearCat();
  // strokes over the head are petting, not prey
  const bool petted = std::any_of(strokes_.begin(), strokes_.end(), [&](double s) { return t - s < PET_WINDOW_MS; });
  if (!near || speed < DART_SPEED || petted) return false;
  // out of reach (under the desk, too far): it watches, wide-eyed, but never leaps at what it can't get
  if (pointerAt_ && !withinPawReach(pointerAt_->x, pointerAt_->y)) {
    watchUntil_ = t + HUNT_MS;
    // its paw stays on the mouse: only prey it could reach takes it off
    return false;
  }
  keepRecent(darts_, t, 500);
  darts_.push_back(t);
  if (turned) lastTurn_ = t;
  if (darts_.size() < DARTS_TO_HUNT || t - lastTurn_ > 500) return true;
  // locking on starts the whole hunt; more darts keep it going but never restart it mid-pounce
  if (t - huntStart_ >= HUNT_COOLDOWN_MS + (caught_.value_or(false) ? HOLD_MS : 0)) {
    huntStart_ = t;
    preyAt_.reset();
    preyPoint_.reset();
    caught_.reset();
  }
  huntUntil_ = std::max(t + HUNT_MS, huntStart_ + HUNT_SEQUENCE_MS + 200);
  return true;
}

void CatBrain::stroke() {
  const double t = now_();
  keepRecent(strokes_, t, PET_WINDOW_MS);
  strokes_.push_back(t);
  if (strokes_.size() >= PET_STROKES) {
    petUntil_ = t + 1500;
    huntUntil_ = swatUntil_ = 0;
    huntStart_ = NEVER;
    lastInput_ = t;
  }
}

Pose CatBrain::pose(bool privacy) {
  const double t = now_();
  if (t >= nextBlink_) {
    const double r = random_();
    // both eyes blink together; a one-eyed blink read as a glitch. Mostly single blinks, some doubles
    wink_ = Wink::Off;
    blinkUntil_ = t + 140;
    nextBlink_ = r > 0.75 ? t + 280 : t + 2500 + random_() * 4000;
  }
  const double idle = t - lastInput_;
  const bool sleeping = idle > SLEEP_MS;
  const bool yawning = !privacy && idle > SLEEP_MS - YAWN_MS && !sleeping;
  const bool petting = t < petUntil_;
  const bool scolding = t < scoldUntil_;
  // a few quick swats at the start of the scolding, then a cross stare
  const double sinceScold = t - scoldFrom_;
  const bool scoldSwat = scolding && sinceScold < SCOLD_SWATS * SCOLD_SWAT_EVERY_MS &&
                         std::fmod(sinceScold, SCOLD_SWAT_EVERY_MS) < SCOLD_SWAT_EVERY_MS / 2;
  const bool onMouse = t < mouseUntil_;
  if (t >= groomUntil_ && t >= nextGroom_) {
    const bool calm = !privacy && !petting && !scolding && idle >= GROOM_IDLE_MS && idle < SLEEPY_MS - GROOM_MS && t >= huntUntil_ &&
                      t >= watchUntil_ && t >= sternUntil_ && t >= celebrateUntil_ && t >= breakUntil_;
    if (calm) {
      groomUntil_ = t + GROOM_MS;
      groomPaw_ = random_() < 0.5 ? Paw::Left : Paw::Right;
      nextGroom_ = t + GROOM_EVERY_MS + random_() * GROOM_SPREAD_MS;
    } else {
      // busy just then: try again in a little while
      nextGroom_ = t + 5000;
    }
  }
  const bool grooming = !privacy && t < groomUntil_;

  Pose p;
  p.eyes = petting || grooming || (!privacy && (t < proudUntil_ || t < celebrateUntil_)) ? Eyes::Happy
           : scolding && !privacy ? Eyes::Open
           : privacy || sleeping || yawning ? Eyes::Closed
           : idle > SLEEPY_MS ? Eyes::Sleepy
           // a hunter locked on its prey does not blink
           : t < blinkUntil_ && wink_ == Wink::Off && t >= huntUntil_ ? Eyes::Closed
           : Eyes::Open;
  p.left = t < leftUntil_ || holds(Paw::Left, t) ? LeftPaw::Key : LeftPaw::Rest;
  p.right = t < rightUntil_ || holds(Paw::Right, t) ? RightPaw::Key : t < clickUntil_ ? RightPaw::Click : onMouse ? RightPaw::Mouse : RightPaw::Rest;
  p.pointer = pointerAt_;
  if (scolding) p.gaze = SCOLD_GAZE;
  else if (p.eyes == Eyes::Open || p.eyes == Eyes::Sleepy) p.gaze = gaze_;
  if (!privacy && pressed_ && t < pressed_->until) p.pressed = pressed_->code;
  for (Paw paw : {Paw::Left, Paw::Right}) {
    const auto& k = pawKey_[idx(paw)];
    if (!privacy && k && (t < k->until || holds(paw, t))) (paw == Paw::Left ? p.keyLeft : p.keyRight) = k->code;
  }
  p.sleeping = sleeping && !scolding;
  p.drowsy = p.eyes == Eyes::Sleepy ? std::clamp((idle - SLEEPY_MS) / (SLEEP_MS - YAWN_MS - SLEEPY_MS), 0.0, 1.0) : 0;
  p.petting = petting;
  const auto typedFast = std::count_if(recentKeys_.begin(), recentKeys_.end(), [&](double k) { return t - k < EXCITED_WINDOW_MS; });
  p.excited = petting || t < huntUntil_ || t < celebrateUntil_ || static_cast<size_t>(typedFast) >= EXCITED_KEYS;
  p.button = held_;
  p.scroll = scroll_ && t < scroll_->second ? scroll_->first : 0;
  p.capsLock = capsLock_;
  p.numLock = numLock_;
  if (chord_ && t < chord_->until) p.chord = chord_->code;
  p.slam = t < slamUntil_;
  p.yawning = yawning;
  p.wink = p.eyes == Eyes::Open && t < blinkUntil_ ? wink_ : Wink::Off;
  p.hunting = !privacy && !sleeping && !petting && (t < huntUntil_ || t < watchUntil_);
  if (!privacy && !sleeping && !petting && !scolding && t < huntUntil_) p.hunt = huntPhase(t - huntStart_);
  p.swat = scoldSwat || (!privacy && !sleeping && !petting && t < swatUntil_);
  p.scolding = scolding;
  p.stern = !privacy && (scolding || t < sternUntil_);
  p.fretting = !privacy && t < fretUntil_;
  p.proud = !privacy && t < proudUntil_;
  p.celebrating = !privacy && t < celebrateUntil_;
  p.onBreak = t < breakUntil_;
  if (grooming) p.grooming = groomPaw_;
  return p;
}

/** In front of the face, above the chin: a cat never leaps at its own face; there it only watches (and gets petted) */
constexpr double FACE_X = 100, FACE_HALF_WIDTH = 52, CHIN = 104;

bool withinPawReach(double x, double y) {
  if (y < CHIN && std::abs(x - FACE_X) < FACE_HALF_WIDTH) return false;
  return y <= DESK_FRONT &&
         std::any_of(std::begin(SHOULDERS), std::end(SHOULDERS), [&](const Gaze& s) { return std::hypot(x - s.x, y - s.y) <= PAW_REACH; });
}

Gaze gazeToward(double px, double py, double headX, double headY) {
  const double dx = px - headX, dy = py - headY;
  const double scale = 1 / std::max(std::hypot(dx, dy), 250.0);
  return {dx * scale, dy * scale};
}

}  // namespace gato
