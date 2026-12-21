#include "cat_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <set>

#include "../core/catalog.hpp"

namespace gato {
namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double FRAME_MS = 1000.0 / 60;

// The cat faces the viewer, so its left paw is on the viewer's right
// and its right paw (the mouse paw) on the viewer's left. [0] = left, [1] = right.
constexpr Pt SHOULDER[2] = {{117, 108}, {83, 108}};
constexpr Pt REST[2] = {{114, 146}, {86, 146}};
constexpr Pt MOUSE{30, 186};
constexpr Pt PIVOT{100, 172};
constexpr double LEAN_DEG = -15;
/** How far the body shifts towards the mouse */
constexpr double MOUSE_SLIDE = -14;
/** Degrees of lean per unit the key sits off centre, and the most it leans while typing */
constexpr double KEY_LEAN = 0.15, KEY_LEAN_MAX = 8;
/** Longest a foreleg gets: beyond it the paw stops short instead of stretching */
constexpr double MAX_REACH = 112;
/** White sock length in units, counted back from the paw; Siamese points darken over this many units */
constexpr double SOCK_LENGTH = 2.5, POINT_LENGTH = 22;

// Keyboard in perspective, turned towards the cat: nearest row at the top, mirrored, centred.
// It always spans KB_WIDTH whatever the layout, and its keys shrink to fit.
constexpr double KB_TOP = 175, KB_BOTTOM = 206, KB_WIDTH = 148, BACK_SCALE = 0.9;
const std::set<int> ACCENT_KEYS = {1, 28, 96};

/** The head is drawn at translate(8 0) scale(.92) inside its group */
const Mat INNER = Mat::translate(8, 0) * Mat::scale(0.92);
const Mat INNER_INV = INNER.inverse();
constexpr Pt EAR_ORIGIN[2] = {{76, 52}, {124, 52}};

const Ease HEAD_EASE{0.2, 0.8, 0.3, 1}, PUPIL_EASE{0.3, 1.45, 0.5, 1}, PUPIL_SIZE_EASE{0.3, 1.3, 0.5, 1};
const Ease LID_EASE{0.2, 0.8, 0.3, 1}, STERN_EASE{0.3, 1.6, 0.5, 1}, EAR_EASE{0.3, 1.4, 0.5, 1}, BROW_EASE{0.3, 1.8, 0.5, 1};
const Ease CAP_UP{0.3, 1.6, 0.5, 1}, GLOW_FADE{0.2, 0.7, 0.3, 1}, ENTER_EASE{0.2, 1.4, 0.4, 1}, SAY_EASE{0.2, 1.3, 0.4, 1};
const Ease LASH_EASE{0.4, 0, 0.2, 1};

int idx(Paw p) { return p == Paw::Left ? 0 : 1; }
double lerp(double a, double b, double t) { return a + (b - a) * t; }
Pt approach(Pt from, Pt to, double k) { return {lerp(from.x, to.x, k), lerp(from.y, to.y, k)}; }

/** Pulls a paw target back so the leg never stretches past MAX_REACH */
Pt withinReach(Pt s, Pt target) {
  const double dx = target.x - s.x, dy = target.y - s.y, len = std::hypot(dx, dy);
  if (len <= MAX_REACH) return target;
  return {s.x + dx / len * MAX_REACH, s.y + dy / len * MAX_REACH};
}

/** A point of the body after the body leans by `deg` around its base */
Pt leaned(Pt p, double deg) {
  const double a = deg * PI / 180, dx = p.x - PIVOT.x, dy = p.y - PIVOT.y;
  return {PIVOT.x + dx * std::cos(a) - dy * std::sin(a), PIVOT.y + dx * std::sin(a) + dy * std::cos(a)};
}

/** Keeps a paw on its own half of the body, at most a little past the middle */
Pt ownSide(Paw paw, Pt p) { return {paw == Paw::Left ? std::max(p.x, 92.0) : std::min(p.x, 108.0), p.y}; }

double random01() {
  static std::mt19937 rng{std::random_device{}()};
  return std::uniform_real_distribution<double>(0, 1)(rng);
}

/** Relative luminance, to pick lines that show on any coat */
double luminance(uint32_t c) {
  return 0.2126 * ((c >> 16) & 255) / 255.0 + 0.7152 * ((c >> 8) & 255) / 255.0 + 0.0722 * (c & 255) / 255.0;
}
/** a towards b by t, plain RGB */
uint32_t mixRgb(uint32_t a, uint32_t b, double t) {
  auto ch = [&](int s) { return static_cast<uint32_t>(std::lround(lerp((a >> s) & 255, (b >> s) & 255, t))) << s; };
  return ch(16) | ch(8) | ch(0);
}

void fillUnits(Image& frame, const Path& path, const Mat& m, uint32_t color, const Mask* mask = nullptr, const Shader* shader = nullptr) {
  fill(frame, path.transformed(m), color, mask, shader);
}

/** A stroked polyline in units, round joins and caps */
void strokeUnits(Image& frame, const std::vector<Pt>& pts, double width, const Mat& m, uint32_t color, const Mask* mask = nullptr) {
  fill(frame, strokePath(pts, width).transformed(m), color, mask);
}

/** Strokes every contour of a path as its own polyline */
void strokeContours(Image& frame, const Path& p, double width, const Mat& m, uint32_t color, const Mask* mask = nullptr) {
  for (const auto& c : p.contours()) strokeUnits(frame, c, width, m, color, mask);
}

/** A two-stop linear gradient between points a and b (in the units of `m`), padded at both ends */
Shader linearGradient(const Mat& m, Pt a, Pt b, uint32_t from, uint32_t to) {
  const Mat inv = m.inverse();
  const double dx = b.x - a.x, dy = b.y - a.y, len2 = std::max(dx * dx + dy * dy, 1e-9);
  return [=](double x, double y) {
    const Pt u = inv.apply({x, y});
    return mixColor(from, to, std::clamp(((u.x - a.x) * dx + (u.y - a.y) * dy) / len2, 0.0, 1.0));
  };
}

/** Clip to the inside of a circle of radius r around the origin of `m`, anti-aliased */
Mask circleClip(const Mat& m, double r, double pxPerUnit) {
  const Mat inv = m.inverse();
  return [=](double x, double y) {
    const Pt u = inv.apply({x, y});
    return static_cast<float>(std::clamp((r - std::hypot(u.x, u.y)) * pxPerUnit + 0.5, 0.0, 1.0));
  };
}

/** A tail as a filled shape, thick at the root and tapering to a round tip; bend curls the far half */
Path taperedTail(double w0, double w1, double bend) {
  auto turn = [](Pt q, double deg) {
    const double a = deg * PI / 180, ox = 170, oy = 168, dx = q.x - ox, dy = q.y - oy;
    return Pt{ox + dx * std::cos(a) - dy * std::sin(a), oy + dx * std::sin(a) + dy * std::cos(a)};
  };
  const Pt P[4] = {{124, 160}, {170, 168}, turn({186, 134}, bend * 0.55), turn({168, 108}, bend)};
  std::vector<Pt> a, b;
  Pt tip{0, 0}, dir{0, 0};
  for (int i = 0; i <= 12; i++) {
    const double t = i / 12.0, u = 1 - t;
    const double x = u * u * u * P[0].x + 3 * u * u * t * P[1].x + 3 * u * t * t * P[2].x + t * t * t * P[3].x;
    const double y = u * u * u * P[0].y + 3 * u * u * t * P[1].y + 3 * u * t * t * P[2].y + t * t * t * P[3].y;
    const double tx = 3 * u * u * (P[1].x - P[0].x) + 6 * u * t * (P[2].x - P[1].x) + 3 * t * t * (P[3].x - P[2].x);
    const double ty = 3 * u * u * (P[1].y - P[0].y) + 6 * u * t * (P[2].y - P[1].y) + 3 * t * t * (P[3].y - P[2].y);
    const double len = std::hypot(tx, ty), w = lerp(w0, w1, t);
    a.push_back({x - ty / len * w, y + tx / len * w});
    b.push_back({x + ty / len * w, y - tx / len * w});
    tip = {x, y};
    dir = {tx / len, ty / len};
  }
  Path p;
  p.moveTo(a[0].x, a[0].y);
  for (size_t i = 1; i < a.size(); i++) p.lineTo(a[i].x, a[i].y);
  p.quadTo(tip.x + dir.x * w1 * 1.3, tip.y + dir.y * w1 * 1.3, b[12].x, b[12].y);
  for (int i = 11; i >= 0; i--) p.lineTo(b[i].x, b[i].y);
  return p;
}

/** Where the tail's tip is for a given bend */
Pt tailTip(double bend) {
  const double a = bend * PI / 180, ox = 170, oy = 168, dx = 168 - ox, dy = 108 - oy;
  return {ox + dx * std::cos(a) - dy * std::sin(a), oy + dx * std::sin(a) + dy * std::cos(a)};
}

/** Ear transform target, by the same rules (and the same precedence: the last one wins) as cat.css */
struct EarPose { double rot = 0, ty = 0, sy = 1; };
EarPose earPose(int i, const Pose& p, bool twitch, bool dragging) {
  const double s = i == 0 ? -1 : 1;  // the left ear turns negative
  EarPose e;
  if (twitch) e = {12 * s, 0, 1};
  if (p.petting) e = {7 * s, 1, 1};
  if (p.drowsy > 0) e = {9 * s * p.drowsy, p.drowsy, 1};
  if (p.hunting) e = {-4 * s, 0, 1};
  if (dragging) e = {10 * s, 0, 1};
  if (p.scolding) e = {17 * s, 2, 1};
  if (p.stern) e = {9 * s, 0, 1};
  if (p.fretting) e = {18 * s, 3, 1};
  if (i == 0 && p.button) e = {-8, 0, 1};  // a click: the ear on the mouse side flicks towards it
  if (p.hunt == Hunt::Stalk || p.hunt == Hunt::Wiggle) e = {-9 * s, 0, 0.9};
  if (p.hunt == Hunt::Pounce) e = {14 * s, 0, 0.82};
  if (p.hunt == Hunt::Caught) e = {-3 * s, 0, 1};
  if (p.hunt == Hunt::Missed) e = {16 * s, 0, 0.86};
  if (p.grooming) e = {5 * s, 0, 1};  // grooming: ears relaxed a little to the side
  return e;
}

/** A transform given in the head's inner units, applied around `o` */
Mat inner(const Mat& m, Pt o) { return INNER * Mat::around(o.x, o.y, m) * INNER_INV; }

}  // namespace

CatRenderer::CatRenderer(std::string assetDir) : assetDir_(std::move(assetDir)) {
  bubbleFont_.load(assetDir_, "glyphs-bubble");
  paws_[0] = REST[0];
  paws_[1] = REST[1];
  twitchChains_.push_back(4000 + random01() * 6000);
}

bool CatRenderer::setup(const Skin& skin, int widthPx) {
  if (skin.id == coat_ && widthPx == width_) return true;
  width_ = widthPx;
  height_ = static_cast<int>(std::lround(widthPx * ASPECT));
  scale_ = widthPx / VIEW_W;
  view_ = Mat::scale(scale_) * Mat::translate(-VIEW_X, 0);
  skin_ = skin;
  coat_ = skin.id;
  lidColor_ = luminance(skin.body) < 0.35 ? 0xe4ded3 : 0x3a3236;
  keyboardDirty_ = true;
  xmas_.load(assetDir_, "xmas", scale_);
  return sprites_.load(assetDir_, skin.id, scale_);
}

void CatRenderer::setDesk(uint32_t keyboardColor, uint32_t mouseColor, uint32_t background) {
  if (keyboardColor != keyboardColor_ || background != background_) keyboardDirty_ = true;
  keyboardColor_ = keyboardColor;
  mouseColor_ = mouseColor;
  background_ = background;
}

void CatRenderer::showDevices(const Devices& devices) {
  if (devices.keyboard.features != features_) keyboardDirty_ = true;
  features_ = devices.keyboard.features;
  laptop_ = devices.keyboard.laptop;
  touchpad_ = devices.pointer.touchpad;
}

void CatRenderer::setDragging(bool on, double nowMs) {
  if (dragging_ == on) return;
  dragging_ = on;
  if (!on) landingAt_ = nowMs;  // put down: lands on its seat with a soft squash
}

void CatRenderer::twitchEars(double nowMs) { twitchChains_.push_back(nowMs + 4000 + random01() * 6000); }

void CatRenderer::bubble(const Bubble& b, double nowMs) {
  if (b.at == Bubble::At::Head) {
    // a speech bubble over the head, one at a time
    bubbles_.erase(std::remove_if(bubbles_.begin(), bubbles_.end(), [](const LiveBubble& l) { return l.at == Bubble::At::Head; }), bubbles_.end());
    bubbles_.push_back({b.label, 0, 0, nowMs, b.at});
    return;
  }
  const bool atMouse = b.at == Bubble::At::Mouse;
  const double x = atMouse ? mouseX_ + mouseOffset_.x : REST[idx(b.paw)].x + (b.paw == Paw::Left ? 26 : -26);
  // rapid clicks replace the mouse label instead of stacking copies
  if (atMouse) bubbles_.erase(std::remove_if(bubbles_.begin(), bubbles_.end(), [](const LiveBubble& l) { return l.at == Bubble::At::Mouse; }), bubbles_.end());
  bubbles_.push_back({b.label, x, atMouse ? 167.0 : 136.0, nowMs, b.at});
  auto labels = std::count_if(bubbles_.begin(), bubbles_.end(), [](const LiveBubble& l) { return l.at != Bubble::At::Head; });
  for (auto it = bubbles_.begin(); labels > 4 && it != bubbles_.end();) {
    if (it->at != Bubble::At::Head) { it = bubbles_.erase(it); labels--; } else ++it;
  }
}

bool CatRenderer::overHead(double x, double y) const {
  // the pet zone: an ellipse over the head, in the head's inner units
  const Pt u = headMat_.inverse().apply({x, y});
  const double dx = (u.x - 100) / 46, dy = (u.y - 62) / 40;
  return dx * dx + dy * dy <= 1;
}

void CatRenderer::sprite(Image& frame, const std::string& name, const Mat& m, float opacity, const Mask* mask) {
  if (opacity <= 0.001f) return;
  if (const Sprite* s = sprites_.get(name)) blit(frame, s->img, m * s->toUnits(), std::min(opacity, 1.f), mask);
}

void CatRenderer::xmasSprite(Image& frame, const std::string& name, const Mat& m) {
  if (const Sprite* s = xmas_.get(name)) blit(frame, s->img, m * s->toUnits());
}

// ---------------------------------------------------------------- where things go

Pt CatRenderer::toWorld(Pt p) const {
  const Pt q = leaned(p, lean_);
  return {q.x + slide_, q.y + dip_};
}

std::optional<int> CatRenderer::keyFor(Paw paw, const Pose& pose) const {
  const auto own = paw == Paw::Left ? pose.keyLeft : pose.keyRight;
  if (own) return own;
  if (pose.chord && paw == Paw::Left) return pose.chord;
  return pose.pressed;
}

std::optional<double> CatRenderer::keyX(Paw paw, const Pose& pose) const {
  const auto code = keyFor(paw, pose);
  if (!code) return std::nullopt;
  const auto it = keyCenters_.find(*code);
  if (it == keyCenters_.end()) return std::nullopt;
  return it->second.x;
}

Pt CatRenderer::holdPoint() const { return {std::clamp(prey_.x, 44.0, 156.0), std::clamp(prey_.y, 166.0, 194.0)}; }

Pt CatRenderer::preyPoint(const Pose& pose) const {
  // the real spot when known: on the desk, beside the head, wherever it really is within reach
  if (pose.pointer) return {std::clamp(pose.pointer->x, -14.0, 190.0), std::clamp(pose.pointer->y, 20.0, 196.0)};
  const Pt head = toWorld({100, 62});
  const double x = std::clamp(pose.gaze.x, -0.95, 0.95), y = std::clamp(pose.gaze.y, -0.6, 0.8);
  // the swipe goes out to the side at chin height or lower, so the arms sweep beside the face, not across it
  return {head.x + x * 80, std::max(head.y + 40, head.y + y * 70)};
}

/** Both paws come down on the prey: the lead one on top, the other just under it, both below the chin */
Pt CatRenderer::slap(bool lead) const {
  const Pt p{prey_.x + (lead ? huntDir_ * 2 : -huntDir_ * 9), prey_.y + (lead ? -3 : 7)};
  // the trailing paw never crosses far over the body: it stops just past the middle
  return lead ? p : ownSide(huntDir_ > 0 ? Paw::Right : Paw::Left, p);
}

Pt CatRenderer::huntPaw(Paw paw, const Pose& pose, double now) const {
  const int i = idx(paw);
  const double since = now - huntAt_;
  const int dir = huntDir_;
  // the paw on the prey's side leads; the other comes in under the chin
  const bool lead = (paw == Paw::Left) == (dir > 0);
  if (pose.hunt == Hunt::Stalk || pose.hunt == Hunt::Wiggle) {
    const double knead = pose.hunt == Hunt::Wiggle ? std::sin(now / 90 + (paw == Paw::Left ? 0 : PI)) * 1.5 : 0;
    return {REST[i].x + (paw == Paw::Left ? -5 : 5), REST[i].y + 9 + knead};
  }
  if (pose.hunt == Hunt::Pounce) {
    // first both paws rear up beside the head, then they swing out and down onto the prey together
    if (since < 120) {
      const Pt s = toWorld(SHOULDER[i]);
      return {s.x + (paw == Paw::Left ? 20 : -20), s.y - 24};
    }
    return slap(lead);
  }
  if (pose.hunt == Hunt::Caught) {
    // pins it down on the desk edge, then lifts the lead paw twice for a peek at the prize
    const Pt hold = holdPoint();
    auto peekAt = [&](double from) { return since > from && since < from + 480 ? std::sin(PI * (since - from) / 480) : 0.0; };
    const double peek = peekAt(420) + peekAt(2000);
    // one paw pins it; the other rests on its own side of the desk instead of reaching across the body
    if (lead) return {hold.x + dir * (2 + peek * 3), hold.y - 1 - peek * 7};
    return ownSide(paw, {REST[i].x - dir * 4, std::min(hold.y + 2, 184.0)});
  }
  // missed: the paws slap empty air, then one comes up to the mouth for a casual lick, as if nothing happened
  if (since < 260) return slap(lead);
  if (lead) return {REST[i].x, REST[i].y + 4};
  const double lick = std::sin(now / 95) * 1.6;
  return toWorld({100.0 - dir * 11, 88 + lick});
}

Pt CatRenderer::pawTarget(Paw paw, const Pose& pose, double now) const {
  const int i = idx(paw);
  if (dragging_) {
    const Pt s = toWorld(SHOULDER[i]);
    const double sway = std::sin(now / 160 + (paw == Paw::Left ? 0 : 1.4)) * 2.5;
    return {s.x + (paw == Paw::Left ? 4 : -4) + sway, s.y + 50};
  }
  if (pose.hunt != Hunt::Off) return huntPaw(paw, pose, now);
  // grooming: the paw comes up to the mouth and bobs with each lick
  if (pose.grooming == paw) return toWorld({paw == Paw::Left ? 111.0 : 89.0, 89 + std::sin(now / 120) * 1.8});
  if (paw == Paw::Right && (pose.right == RightPaw::Mouse || pose.right == RightPaw::Click)) {
    // fingers move onto the button being pressed; the wheel gets a rolling nudge
    Pt press{0, 0};
    if (pose.button == MouseButton::Left) press = {3.5, 3};
    else if (pose.button == MouseButton::Right) press = {-3.5, 3};
    else if (pose.button == MouseButton::Middle || pose.scroll != 0) press = {0, 3.5};
    const double roll = pose.scroll != 0 ? std::sin(now / 40) * 1.2 : 0;
    return {mouseX_ + mouseOffset_.x + press.x, MOUSE.y - 5 + mouseOffset_.y + press.y + roll + (pose.right == RightPaw::Click ? 1.5 : 0)};
  }
  if (pose.swat && paw == Paw::Right) {
    const Pt s = toWorld(SHOULDER[1]);
    return {s.x + pose.gaze.x * MAX_REACH, s.y + 20 + pose.gaze.y * 30};
  }
  if (pose.celebrating) {
    // paws up over the head, waving in turns
    const double beat = std::sin(now / 160 + (paw == Paw::Left ? 0 : PI));
    return toWorld({paw == Paw::Left ? 146 + beat * 3 : 54 - beat * 3, 58 + beat * 7});
  }
  if (pose.yawning) {
    // stretch: both paws reach out over the keyboard
    return {REST[i].x + (paw == Paw::Left ? 10 : -10), REST[i].y + 22};
  }
  const bool onKey = paw == Paw::Left ? pose.left == LeftPaw::Key : pose.right == RightPaw::Key;
  if (onKey) {
    // in a shortcut the cat's left paw (outer side of the keyboard) holds the modifier
    const auto code = keyFor(paw, pose);
    const auto it = code ? keyCenters_.find(*code) : keyCenters_.end();
    if (it != keyCenters_.end()) {
      lastKey_[i] = Pt{it->second.x, it->second.y - 1};
      return *lastKey_[i];
    }
    // a key the drawn keyboard lacks (volume, media): stay on the last key rather than land on another
    return lastKey_[i] ? *lastKey_[i] : toWorld(REST[i]);
  }
  return toWorld(REST[i]);
}

/** 0..1: how far the head has sunk in its nodding-off cycle; a slow sink, then a quick jerk awake */
double CatRenderer::nod(double drowsy, double now) {
  const double dt = nodAt_ < 0 ? 0 : std::clamp(now - nodAt_, 0.0, 250.0);
  nodAt_ = now;
  if (drowsy < 0.35) {
    nodPhase_ = 0;
    return 0;
  }
  const double period = 4800 - drowsy * 1200;
  nodPhase_ = std::fmod(nodPhase_ + dt / period, 1.0);
  const double p = nodPhase_;
  const double sink = p < 0.82 ? std::pow(p / 0.82, 2.2) : std::max(0.0, 1 - (p - 0.82) / 0.05);
  return sink * std::min(1.0, (drowsy - 0.35) / 0.4);
}

// ---------------------------------------------------------------- physics, one 60 Hz frame (CatView.animate)

void CatRenderer::step(const Pose& pose, double now, bool firstOfFrame) {
  // a hunt takes the paw off the mouse
  const bool onMouse = pose.hunt == Hunt::Off && (pose.right == RightPaw::Mouse || pose.right == RightPaw::Click);
  // the body follows the paw: it leans towards the key and sinks a little into the press
  std::optional<double> kx;
  for (Paw paw : {Paw::Left, Paw::Right}) {
    const bool onKey = paw == Paw::Left ? pose.left == LeftPaw::Key : pose.right == RightPaw::Key;
    if (onKey && !kx) kx = keyX(paw, pose);
  }
  if (kx) { typedX_ = kx; typedUntil_ = now + 380; }
  const bool typing = typedX_ && now < typedUntil_;
  const std::optional<double> dance = pose.celebrating ? std::optional<double>(std::sin(now / 210)) : std::nullopt;
  const Hunt hunt = pose.hunt;
  const double huntSide = std::clamp(pose.gaze.x, -1.0, 1.0);
  const double wiggle = hunt == Hunt::Wiggle ? std::sin(now / 52) : 0;
  const double since = now - huntAt_;
  const Pt hold = holdPoint();
  const double leanTo = hunt == Hunt::Pounce ? huntDir_ * 9
                        : hunt == Hunt::Caught ? std::clamp((hold.x - 100) * 0.12, -7.0, 7.0)
                        : hunt == Hunt::Missed ? (since < 260 ? huntDir_ * 8 : -huntDir_ * 3)
                        : hunt != Hunt::Off ? huntSide * 4 + wiggle * 3.2
                        : dance ? *dance * 7
                        : onMouse ? LEAN_DEG
                        : typing ? std::clamp((*typedX_ - PIVOT.x) * KEY_LEAN, -KEY_LEAN_MAX, KEY_LEAN_MAX)
                        : 0;
  lean_ = lerp(lean_, leanTo, hunt == Hunt::Pounce ? 0.45 : hunt == Hunt::Wiggle ? 0.35 : hunt != Hunt::Off ? 0.12 : onMouse ? 0.2 : kx ? 0.3 : 0.07);
  // dragged across the screen, the body lags behind the window and swings back
  if (firstOfFrame) {
    const double moved = lastWinX_ ? windowX_ - *lastWinX_ : 0;
    lastWinX_ = windowX_;
    lean_ += std::clamp(-moved * 0.12, -3.0, 3.0);
  }
  // reaching for the mouse, the cat shifts its whole body that way instead of stretching one leg
  const double slideTo = onMouse ? MOUSE_SLIDE : hunt == Hunt::Wiggle ? wiggle * 1.6 : hunt == Hunt::Pounce ? huntDir_ * 6
                         : hunt == Hunt::Caught ? std::clamp((hold.x - 100) * 0.12, -6.0, 6.0) : 0;
  slide_ = lerp(slide_, slideTo, hunt != Hunt::Off ? 0.35 : 0.15);
  // the crouch deepens through the wiggle: coiling up before the leap; after landing, hunched over the prize
  const double crouch = hunt == Hunt::Stalk ? 5 : hunt == Hunt::Wiggle ? 6.5 + std::abs(wiggle) * 0.8
                        : hunt == Hunt::Caught ? 4 + std::max(0.0, hold.y - 166) * 0.45 : hunt == Hunt::Missed ? 2 : 0;
  if (hunt == Hunt::Pounce) dip_ = lerp(dip_, -11, 0.5);
  else if (crouch) dip_ = lerp(dip_, crouch, 0.18);
  else dip_ = lerp(dip_, dance ? -std::abs(*dance) * 3 : kx ? (pose.slam ? 3.2 : 1.6) : pose.yawning ? -3 : 0, dance ? 0.3 : kx ? 0.45 : 0.08);
  const double lastMouseX = mouseOffset_.x;
  // the mouse only slides outwards and up/down, never onto the keyboard
  mouseOffset_ = approach(mouseOffset_, onMouse ? Pt{std::min(1.0, pose.gaze.x * 6), pose.gaze.y * 3} : Pt{0, 0}, 0.3);
  // pushed sideways it tips a little and settles
  mouseTilt_ = mouseSpring_.step(0, 0.25, 0.25, (mouseOffset_.x - lastMouseX) * 1.6, 8);
  if (pose.stern && !wasStern_) {
    dip_ -= 3.5;
    headSpring_.v -= 2.2;
    hatSpring_.v += 2.5;
  }
  wasStern_ = pose.stern;
  // springs carry the hunt: the head ducks into the crouch, the leap flings hat and tail, the landing squashes
  if (hunt != lastHunt_) {
    huntAt_ = now;
    if (hunt == Hunt::Pounce) {
      // the leap is aimed once, at where the prey was: if it slips away, the paws hit empty air
      huntDir_ = (pose.pointer ? pose.pointer->x - 100 : huntSide) >= 0 ? 1 : -1;
      prey_ = preyPoint(pose);
    }
    if (hunt == Hunt::Stalk) { headSpring_.v += 1.4; tailSpring2_.v -= 3; }
    if (hunt == Hunt::Pounce) { headSpring_.v -= 2.6; hatSpring_.v -= 4; pomSpring_.v -= 6; tailSpring2_.v += 9; }
    if (hunt == Hunt::Caught || hunt == Hunt::Missed) { dip_ += 5; hatSpring_.v += 3; pomSpring_.v += 5; tailSpring_.v += 4; }
    if (hunt == Hunt::Caught) tailSpring2_.v += 8;
    if (hunt == Hunt::Missed) { headSpring_.v += 2.4; whiskerSpring_.v += 4; }
  }
  if (hunt == Hunt::Wiggle) tailSpring2_.v += std::cos(now / 52) * 0.9;
  lastHunt_ = hunt;

  // cloth lags behind the body: the hat wobbles, the scarf ends swing and hang with gravity
  const double turn = lean_ - lastLean_, sink = dip_ - lastDip_;
  lastLean_ = lean_;
  lastDip_ = dip_;
  headLag_ = headSpring_.step(0, 0.2, 0.24, -turn * 0.7 + sink * 0.8, 6);
  hat_ = hatSpring_.step(0, 0.14, 0.2, -turn * 0.8 + sink * 0.9, 10);
  tails_ = tailSpring_.step(-lean_ * 0.85, 0.07, 0.14, -turn * 0.6 - sink * 1.2, 24);
  const double lookTurn = look_.x - lastLookX_;
  lastLookX_ = look_.x;
  // the pompom hangs off the tip: it swings with the hat and bobs on its own
  pom_ = pomSpring_.step(std::sin(now / 1800) * 4, 0.09, 0.12, -hatSpring_.v * 0.5 + sink * 0.9, 16);
  // whiskers trail the head when it turns
  whisker_ = whiskerSpring_.step(0, 0.22, 0.2, -turn * 0.8 - lookTurn * 6, 7);
  // the far half of the tail lags and curls, with a slow idle curl of its own
  bend_ = tailSpring2_.step(std::sin(now / 1400) * 7, 0.06, 0.1, -turn * 1.3 + sink * 1.8, 20);

  for (Paw paw : {Paw::Left, Paw::Right}) {
    const int i = idx(paw);
    const bool pressing = paw == Paw::Left ? pose.left == LeftPaw::Key : (pose.right == RightPaw::Key || pose.right == RightPaw::Click);
    const Pt goal = pawTarget(paw, pose, now);
    const Pt target = withinReach(SHOULDER[i], leaned({goal.x - slide_, goal.y - dip_}, -lean_));
    paws_[i] = approach(paws_[i], target, pressing ? 0.55 : hunt == Hunt::Pounce ? 0.42 : hunt == Hunt::Caught ? 0.3 : 0.22);
    // the paw lifts while travelling and lands on the target: an arc, not a slide
    lift_[i] = std::min(9.0, std::hypot(target.x - paws_[i].x, target.y - paws_[i].y) * 0.45);
  }
}

// ---------------------------------------------------------------- keyboard

void CatRenderer::layoutKeyboard() {
  caps_.clear();
  keyCenters_.clear();
  lastKey_[0] = lastKey_[1] = std::nullopt;
  const KeyboardLayout layout = buildLayout(features_);
  const double cx = PIVOT.x, unit = KB_WIDTH / layout.width;
  const double step = (KB_BOTTOM - KB_TOP - 3) / layout.rows, keyH = step * 0.78;
  auto scaleAt = [](double y) { return lerp(BACK_SCALE, 1, (y - KB_TOP) / (KB_BOTTOM - KB_TOP)); };
  for (const auto& k : layout.keys) {
    const double y = KB_TOP + 1.5 + (layout.rows - 1 - k.row) * step;
    const double s = scaleAt(y + keyH / 2);
    const double x = cx + (layout.width - k.x - k.w - layout.width / 2) * unit * s + 0.45 * s;
    const double w = k.w * unit * s - 0.9 * s;
    if (!keyCenters_.count(k.code)) keyCenters_[k.code] = {x + w / 2, y + keyH / 2};
    caps_.push_back({k.code, x, y, w, keyH, ACCENT_KEYS.count(k.code) > 0});
  }
  auto half = [&](double s) { return layout.width / 2 * unit * s + 3; };
  kbLeft_ = cx - half(1);
  kbRight_ = cx + half(1);
  // the mouse sits beside the keyboard, on the cat's right, up by the far corner, with a clear gap
  mouseX_ = cx - half(BACK_SCALE) - 16;
}

void CatRenderer::drawCap(Image& frame, const Mat& m, const Cap& c, const CapMotion* motion, double now) {
  const double top = motion ? motion->top.value(now) : 0, glow = motion ? motion->glow.value(now) : 0;
  const double side = motion ? motion->side.value(now) : 0;  // 0 up .. 1 pressed
  // the side squashes from its bottom edge as the key goes down
  const double sideY = c.y + 1.5, sideH = c.h;
  const Mat sideM = m * Mat::translate(0, 0.4 * side) * Mat::around(0, sideY + sideH, Mat::scale(1, lerp(1, 0.7, side)));
  fillUnits(frame, Path().roundRect(c.x, sideY, c.w, sideH, 0.8), sideM, premul(c.accent ? 0xc99543 : 0xc9c0ae));
  const Mat topM = m * Mat::translate(0, top);
  if (motion && motion->down) {
    fillUnits(frame, Path().roundRect(c.x, c.y, c.w, c.h, 0.8), topM, premul(0xf29b3b));
  } else if (c.accent) {
    fillUnits(frame, Path().roundRect(c.x, c.y, c.w, c.h, 0.8), topM, premul(0xf3c77a));
  } else {
    const Shader shine = linearGradient(topM, {c.x, c.y}, {c.x, c.y + c.h}, premul(0xffffff), premul(0xebe5d8));
    fillUnits(frame, Path().roundRect(c.x, c.y, c.w, c.h, 0.8), topM, 0, nullptr, &shine);
  }
  // a typed key glows for a moment after the paw leaves, leaving a fading trail of what was typed
  if (glow > 0.003) fillUnits(frame, Path().roundRect(c.x, c.y, c.w, c.h, 0.8), topM, premul(0xf29b3b, glow));
}

void CatRenderer::buildKeyboardCache() {
  keyboardDirty_ = false;
  layoutKeyboard();
  deckCache_.resize(width_, height_);
  const double cx = PIVOT.x, B = KB_BOTTOM, T = KB_TOP;
  const KeyboardLayout layout = buildLayout(features_);
  const double unit = KB_WIDTH / layout.width;
  auto half = [&](double s) { return layout.width / 2 * unit * s + 3; };
  const double tl = cx - half(BACK_SCALE), tr = cx + half(BACK_SCALE), bl = cx - half(1), br = cx + half(1);
  Path front;
  front.moveTo(bl, B - 2).lineTo(br, B - 2).lineTo(br, B + 6).quadTo(br, B + 9, br - 3, B + 9).lineTo(bl + 3, B + 9).quadTo(bl, B + 9, bl, B + 6);
  Path deck;
  deck.moveTo(tl + 2, T - 1.5).lineTo(tr - 2, T - 1.5).quadTo(tr, T - 1.5, tr + 1, T + 1).lineTo(br, B - 1).quadTo(br, B + 1, br - 3, B + 1)
      .lineTo(bl + 3, B + 1).quadTo(bl, B + 1, bl, B - 1).lineTo(tl - 1, T + 1).quadTo(tl, T - 1.5, tl + 2, T - 1.5);

  Image& k = deckCache_;
  fillUnits(k, Path().ellipse(cx, B + 9, (br - bl) / 2 + 2, 4), view_, premul(0, 0.2));
  fillUnits(k, front, view_, premul(keyboardColor_));
  // kb-front: darker towards the bottom edge
  const Shader frontShade = linearGradient(view_, {0, B - 2}, {0, B + 9}, premul(0, 0.18), premul(0, 0.42));
  fillUnits(k, front, view_, 0, nullptr, &frontShade);
  fillUnits(k, deck, view_, premul(keyboardColor_));
  std::vector<Pt> rim = deck.contours().front();
  rim.push_back(rim.front());
  strokeUnits(k, rim, 0.8, view_, premul(0, 0.25));
  // kb-deck: light from the top left corner of its box, shade at the bottom right
  {
    const double bx = tl - 1, by = T - 1.5, bw = (tr + 1) - bx, bh = (B + 1) - by;
    const Mat inv = view_.inverse();
    const uint32_t a = premul(0xffffff, 0.35), b = premul(0, 0.12);
    const Shader deckShade = [=](double x, double y) {
      const Pt u = inv.apply({x, y});
      return mixColor(a, b, std::clamp(((u.x - bx) / bw + (u.y - by) / bh) / 2, 0.0, 1.0));
    };
    fillUnits(k, deck, view_, 0, nullptr, &deckShade);
  }
  // lock lights
  const uint32_t off = premul(0x6b6b70), on = premul(0x7dffa0);
  fillUnits(k, Path().ellipse(bl + 7, B + 3.6, 0.9, 0.9), view_, numLock_ ? on : off);
  fillUnits(k, Path().ellipse(bl + 10.5, B + 3.6, 0.9, 0.9), view_, capsLock_ ? on : off);
  fillUnits(k, Path().ellipse(bl + 14, B + 3.6, 0.9, 0.9), view_, off);

  keyboardCache_ = deckCache_;
  for (const auto& c : caps_) drawCap(keyboardCache_, view_, c, nullptr, 0);
}

void CatRenderer::drawKeyboard(Image& frame, const Pose& pose, double now) {
  if (pose.numLock != numLock_ || pose.capsLock != capsLock_) {
    numLock_ = pose.numLock;
    capsLock_ = pose.capsLock;
    keyboardDirty_ = true;
  }
  if (keyboardDirty_) buildKeyboardCache();

  // a pressed key sinks fast under the paw and springs back up with a tiny overshoot
  std::set<int> down;
  for (auto code : {pose.pressed, pose.chord, pose.keyLeft, pose.keyRight})
    if (code) down.insert(*code);
  for (int code : down) capMotion_[code];
  bool animating = false;
  for (auto it = capMotion_.begin(); it != capMotion_.end();) {
    CapMotion& m = it->second;
    const bool d = down.count(it->first) > 0;
    m.down = d;
    if (d) {
      m.top.go(1.5, now, 45, EASE_IN);
      m.glow.go(1, now, 30, EASE);
      m.side.go(1, now, 45, EASE_IN);
    } else {
      m.top.go(0, now, 150, CAP_UP);
      m.glow.go(0, now, 900, GLOW_FADE);
      m.side.go(0, now, 150, CAP_UP);
    }
    if (!d && !m.top.moving(now) && !m.glow.moving(now) && !m.side.moving(now) && m.glow.primed && m.glow.to == 0) {
      it = capMotion_.erase(it);
      continue;
    }
    animating = true;
    ++it;
  }

  // Enter hit hard: the keyboard thumps
  if (pose.slam && !wasSlam_) slamAt_ = now;
  wasSlam_ = pose.slam;
  double ty = 0, sy = 1;
  if (pose.slam) {
    const double k = std::clamp((now - slamAt_) / 260, 0.0, 1.0);
    ty = keyframes({{0, 0}, {0.3, 1.6}, {1, 0}}, k, EASE_OUT);
    sy = keyframes({{0, 1}, {0.3, 0.985}, {1, 1}}, k, EASE_OUT);
  }
  const Mat m = view_ * Mat::translate(0, ty) * Mat::scale(1, sy);
  const Mat px = m * view_.inverse();
  if (!animating) {
    blit(frame, keyboardCache_, px);
  } else {
    blit(frame, deckCache_, px);
    for (const auto& c : caps_) {
      const auto it = capMotion_.find(c.code);
      drawCap(frame, m, c, it == capMotion_.end() ? nullptr : &it->second, now);
    }
  }
  if (theme_ == Theme::Christmas) drawLights(frame, m, pose, now);
}

/** Christmas lights draped along the front of the keyboard, sagging between bulbs; a slow chase, livelier while typing */
void CatRenderer::drawLights(Image& frame, const Mat& m, const Pose& pose, double now) {
  static const uint32_t COLORS[4] = {0xff4b55, 0xffd23f, 0x47d16c, 0x4aa8ff};
  const double left = kbLeft_, right = kbRight_;
  const int count = std::max(6, static_cast<int>(std::lround((right - left) / 9)));
  const double step = (right - left) / count, y = KB_BOTTOM + 8.6, sag = 2.2;
  Path wire;
  wire.moveTo(left - 1, y - 1);
  for (int i = 1; i <= count; i++) wire.quadTo(left + i * step - step / 2, y + sag, left + i * step, y);
  strokeContours(frame, wire, 0.7, m, premul(0x1f3a26));
  const double period = pose.sleeping ? 6000 : pose.excited ? 800 : 2400;
  for (int i = 0; i < count; i++) {
    // twinkle: each bulb a quarter period ahead of the last
    const double k = loop(now + (i % 4) * period / 4, period);
    const double glass = keyframes({{0, 1}, {0.5, 0.35}, {1, 1}}, k, EASE_IN_OUT);
    const double glow = keyframes({{0, 0.38}, {0.5, 0.06}, {1, 0.38}}, k, EASE_IN_OUT);
    const Mat b = m * Mat::translate(left + i * step + step / 2, y + sag * 0.55) * Mat::rotate(i % 2 ? 16 : -16);
    const uint32_t c = COLORS[i % 4];
    fillUnits(frame, Path().roundRect(-0.9, -0.4, 1.8, 1.3, 0.3), b, premul(0x2d3a2e));
    fillUnits(frame, Path().ellipse(0, 3, 3.4, 3.8), b, premul(c, glow));
    fillUnits(frame, Path().ellipse(0, 2.6, 1.45, 2.1), b, premul(c, glass));
    fillUnits(frame, Path().ellipse(-0.45, 2, 0.4, 0.7), b, premul(0xffffff, 0.7));
  }
}

// ---------------------------------------------------------------- mouse

void CatRenderer::drawMouse(Image& frame, const Pose& pose, double now) {
  const double M = MOUSE.y;
  if (touchpad_) {
    // laptop users get a touchpad where the mouse would be
    const Mat m = view_ * Mat::translate(mouseX_, 0);
    fillUnits(frame, Path().roundRect(-13, M - 8, 26, 20, 4), m, premul(0, 0.22));
    fillUnits(frame, Path().roundRect(-13, M - 10, 26, 20, 4), m, premul(mouseColor_));
    fillUnits(frame, Path().roundRect(-13.75, M - 10.75, 27.5, 21.5, 4.75).roundRect(-12.25, M - 9.25, 24.5, 18.5, 3.25, true), m, premul(0, 0.45));
    strokeUnits(frame, {{-13, M + 5}, {13, M + 5}}, 1, m, premul(0, 0.3));
    return;
  }
  const double press = pose.right == RightPaw::Click ? 0.6 : 0;
  const Mat m = view_ * Mat::translate(mouseX_ + mouseOffset_.x, mouseOffset_.y + press) * Mat::around(0, M, Mat::rotate(mouseTilt_));
  fillUnits(frame, Path().ellipse(1.5, M + 5, 11.5, 13.5), m, premul(0, 0.2));
  fillUnits(frame, Path().ellipse(0, M + 3, 10, 13), m, premul(mouseColor_));
  fillUnits(frame, Path().ellipse(0, M + 3, 10, 13), m, premul(0, 0.32));
  fillUnits(frame, Path().ellipse(0, M, 10, 13), m, premul(mouseColor_));
  {
    // mouse-shine: a radial highlight from the top left, shade at the rim
    const Mat inv = m.inverse();
    const uint32_t c0 = premul(0xffffff, 0.45), c1 = premul(0xffffff, 0), c2 = premul(0, 0.22);
    const Shader shine = [=](double x, double y) {
      const Pt u = inv.apply({x, y});
      const double d = std::hypot((u.x + 10) / 20 - 0.35, (u.y - (M - 13)) / 26 - 0.3) / 0.8;
      return d < 0.55 ? mixColor(c0, c1, d / 0.55) : mixColor(c1, c2, std::min(1.0, (d - 0.55) / 0.45));
    };
    fillUnits(frame, Path().ellipse(0, M, 10, 13), m, 0, nullptr, &shine);
  }
  const Mat inv = m.inverse();
  const double ppu = scale_;
  const Mask inside = [=](double x, double y) {
    const Pt u = inv.apply({x, y});
    const double d = std::hypot(u.x / 10, (u.y - M) / 13);
    return static_cast<float>(std::clamp((1 - d) * 10 * ppu + 0.5, 0.0, 1.0));
  };
  // the pressed button lights up (buttons point away from the cat: its left button is on the viewer's right)
  buttonLeft_.go(pose.button == MouseButton::Left ? 0.85 : 0, now, 60);
  buttonRight_.go(pose.button == MouseButton::Right ? 0.85 : 0, now, 60);
  if (const double a = buttonLeft_.value(now); a > 0.003) fillUnits(frame, Path().rect(0, M + 2, 10, 12), m, premul(0xf29b3b, a), &inside);
  if (const double a = buttonRight_.value(now); a > 0.003) fillUnits(frame, Path().rect(-10, M + 2, 10, 12), m, premul(0xf29b3b, a), &inside);
  fillUnits(frame, Path().ellipse(-3, M - 5, 4, 5), m, premul(0xffffff, 0.18), &inside);
  Path seam;
  seam.moveTo(-9.6, M + 2.4).quadTo(0, M, 9.6, M + 2.4);
  strokeContours(frame, seam, 0.9, m, premul(0, 0.4));
  strokeUnits(frame, {{0, M + 1.2}, {0, M + 13}}, 0.9, m, premul(0, 0.4));
  wheelLit_.go(pose.button == MouseButton::Middle || pose.scroll != 0 ? 1 : 0, now, 60);
  fillUnits(frame, Path().roundRect(-1.6, M + 3.5, 3.2, 6, 1.6), m, premul(mixRgb(0x55565c, 0xf29b3b, wheelLit_.value(now))));
  // the wheel rolls
  const double roll = pose.scroll == 0 ? 0 : loop(now, 180) * 1.5 * -pose.scroll;
  for (double ry : {5.0, 6.5, 8.0}) strokeUnits(frame, {{-1.1, M + ry + roll}, {1.1, M + ry + roll}}, 0.5, m, premul(0xffffff, 0.55));
  // outline: a ring, so the top stays the mouse's own color
  fillUnits(frame, Path().ellipse(0, M, 10.7, 13.7).ellipse(0, M, 9.3, 12.3, true), m, premul(0, 0.45));
}

// ---------------------------------------------------------------- Christmas

/** Snow drifting down and sparkles twinkling around the cat, behind it */
void CatRenderer::drawSeason(Image& frame, double now) {
  const double t = now / 1000;
  const double flakes[8][2] = {{-10, 0}, {8, 3.2}, {30, 1.4}, {150, 2.4}, {172, .6}, {188, 4}, {-18, 5.2}, {184, 6.4}};
  for (int i = 0; i < 8; i++) {
    const double period = 7 + (i % 3) * 1.6;
    if (t < flakes[i][1]) continue;  // waits for its delay
    const double k = loop(t - flakes[i][1], period);
    const double opacity = keyframes({{0, 0}, {0.1, 0.85}, {0.85, 0.7}, {1, 0}}, k, LINEAR);
    const double r = 0.9 + (i % 3) * 0.35;
    fillUnits(frame, Path().ellipse(flakes[i][0] + (i % 2 ? 6 : -6) * k, -6 + 190 * k, r, r), view_, premul(0xffffff, opacity));
  }
  const double stars[5][4] = {{-8, 52, 3.6, 0}, {176, 28, 3, 1.1}, {186, 96, 2.4, 2.3}, {4, 116, 2.2, 1.7}, {24, 22, 2, 2.9}};
  for (const auto& st : stars) {
    if (t < st[3]) continue;
    const double k = loop(t - st[3], 3.4);
    const double opacity = keyframes({{0, 0}, {0.45, 0.95}, {0.6, 0.9}, {1, 0}}, k, EASE_IN_OUT);
    const double scale = keyframes({{0, 0.4}, {0.45, 1}, {0.6, 0.95}, {1, 0.4}}, k, EASE_IN_OUT);
    const double turn = keyframes({{0, 0}, {0.45, 0}, {0.6, 20}, {1, 0}}, k, EASE_IN_OUT);
    const double r = st[2], q = r * 0.18;
    Path star;
    star.moveTo(0, -r).quadTo(q, -q, r, 0).quadTo(q, q, 0, r).quadTo(-q, q, -r, 0).quadTo(-q, -q, 0, -r);
    fillUnits(frame, star, view_ * Mat::translate(st[0], st[1]) * Mat::scale(scale) * Mat::rotate(turn), premul(0xffe7a3, opacity));
  }
}

// ---------------------------------------------------------------- the cat's live parts

void CatRenderer::drawTail(Image& frame, const Mat& m) {
  // long fur: a bushy tail
  const Path tail = skin_.fluffy ? taperedTail(5.5, 5, bend_) : taperedTail(4, 3.6, bend_);
  fillUnits(frame, tail, m, premul(skin_.body));
  if (skin_.pattern == Pattern::Pointed) {
    // Siamese: the tip takes the point color
    const Mat inv = m.inverse();
    const Mask tip = [=](double x, double y) {
      const Pt u = inv.apply({x, y});
      return u.x >= 150 && u.x <= 200 && u.y >= 90 && u.y <= 132 ? 1.f : 0.f;
    };
    fillUnits(frame, tail, m, premul(skin_.accent), &tip);
  }
}

/**
 * A foreleg grows out of the body: thick at the shoulder, slimmer at the wrist,
 * bowed at the elbow; fur colored, shading into the paw color along the forearm.
 */
void CatRenderer::drawArm(Image& frame, Paw paw, const Mat& m, const Mask* clip) {
  const int i = idx(paw);
  const Pt s = SHOULDER[i];
  const Pt p{paws_[i].x, paws_[i].y - lift_[i]};
  // the elbow bows outwards, more when the leg is folded against the chest, less as it reaches
  const double folded = std::max(0.0, 72 - std::hypot(p.x - s.x, p.y - s.y));
  const double bow = 3 + folded * 0.17;
  const Pt c{(s.x + p.x) / 2 + (paw == Paw::Left ? bow : -bow), (s.y + p.y) / 2 + folded * 0.05};
  std::vector<Pt> a, b;
  for (int k = 0; k <= 8; k++) {
    const double t = k / 8.0, u = 1 - t;
    const double x = u * u * s.x + 2 * u * t * c.x + t * t * p.x, y = u * u * s.y + 2 * u * t * c.y + t * t * p.y;
    const double tx = 2 * u * (c.x - s.x) + 2 * t * (p.x - c.x), ty = 2 * u * (c.y - s.y) + 2 * t * (p.y - c.y);
    const double len = std::hypot(tx, ty) > 0 ? std::hypot(tx, ty) : 1;
    // forearm muscle; the wrist ends slimmer than the paw, so the paw always covers the leg's end
    const double w = lerp(10, 6.2, t) + std::sin(t * PI) * 1.1;
    a.push_back({x - ty / len * w, y + tx / len * w});
    b.push_back({x + ty / len * w, y - tx / len * w});
  }
  std::vector<Pt> outline = a;
  outline.insert(outline.end(), b.rbegin(), b.rend());
  Path limb;
  // a round start exactly as wide as the leg there, so its sides run into it without a bump or a corner
  limb.polygon(outline).ellipse(s.x, s.y, 10, 10);
  // the leg's direction where it meets the paw: the curve's end, not the straight line from the shoulder
  const double endTurn = std::atan2(p.y - c.y, p.x - c.x);
  const Pt dir{std::cos(endTurn), std::sin(endTurn)};

  // fur, then the paw color fading in: a crisp sock, or Siamese points darkening slowly
  const uint32_t pawRgb = pawColor(skin_);
  const double len = std::max(std::hypot(p.x - s.x, p.y - s.y), 1.0);
  const bool pointed = skin_.pattern == Pattern::Pointed;
  const double from = pointed ? std::max(0.15, 1 - POINT_LENGTH / len) : std::max(0.3, 1 - SOCK_LENGTH / len);
  const double span = pointed ? std::min(0.6, 10 / len) : 2 / len;
  // measured back from the paw along the wrist, so the sock's edge sits square across it
  const Pt ga{p.x - dir.x * len * (1 - from), p.y - dir.y * len * (1 - from)};
  const Pt gb{p.x - dir.x * len * (1 - from - span), p.y - dir.y * len * (1 - from - span)};
  const Shader shade = linearGradient(m, ga, gb, premul(skin_.body), premul(pawRgb));
  fillUnits(frame, limb, m, 0, clip, &shade);
  // legs read as legs: a faint edge where they cross the body
  const uint32_t edge = premul(mixRgb(skin_.body, 0xffffff, 0.24), 0.8);
  // from a little below the shoulder, so the round start stays clean
  strokeUnits(frame, std::vector<Pt>(a.begin() + 2, a.end()), 1.1, m, edge, clip);
  strokeUnits(frame, std::vector<Pt>(b.begin() + 2, b.end()), 1.1, m, edge, clip);

  // the paw is the leg's rounded end, pointing along it; it squashes while it presses, more on a hard Enter
  const bool pressing = pressing_[i];
  const double sx = pressing && slamming_ ? 1.14 : pressing ? 1 : 0.86;
  const double sy = pressing && slamming_ ? 0.7 : pressing ? 0.83 : 1;
  const double turn = endTurn * 180 / PI - 90;
  const Mat pad = m * Mat::translate(p.x, p.y) * Mat::rotate(turn) * Mat::scale(sx, sy);
  Path shape;
  // a domed top, so the sock meets the leg in a curve instead of a straight cut
  shape.moveTo(-7.3, -5).cubicTo(-7.6, 2, -6, 7, 0, 7.6).cubicTo(6, 7, 7.6, 2, 7.3, -5).cubicTo(6, -8.4, -6, -8.4, -7.3, -5);
  fillUnits(frame, shape, pad, premul(pawRgb), clip);
  // only the toes get a soft rim, so a white paw still reads against a white chest
  Path rim;
  rim.moveTo(-7.2, 1.2).cubicTo(-6.6, 6, -4, 7.6, 0, 7.6).cubicTo(4, 7.6, 6.6, 6, 7.2, 1.2);
  strokeContours(frame, rim, 0.8, pad, premul(0, 0.16), clip);
  const uint32_t seam = luminance(pawRgb) < 0.35 ? premul(0xffffff, 0.18) : premul(0, 0.14);
  strokeUnits(frame, {{-2.5, 7.2}, {-2.2, 4.4}}, 1.1, pad, seam, clip);
  strokeUnits(frame, {{2.5, 7.2}, {2.2, 4.4}}, 1.1, pad, seam, clip);
}

void CatRenderer::drawEye(Image& frame, const Mat& faceShift, bool left, const Pose& pose, double now) {
  const int i = left ? 0 : 1;
  const Mat eye = faceShift * Mat::translate(left ? 78 : 122, 70) * Mat::scale(1.15);
  // the lids close toward the middle of everything inside the eye, the eyelid included
  const double top = std::min(-9.0, -24 + lidDrop_ * 13), oy = (top + 9) / 2;
  const bool winked = pose.wink == (left ? Wink::L : Wink::R);
  const double sx = winked ? 1 : eyeScaleX_.value(now), sy = winked ? 0.05 : eyeScaleY_.value(now);
  const Mat open = eye * Mat::around(0, oy, Mat::scale(sx, sy));
  const double opacity = winked ? 0 : eyeOpacity_.value(now);
  if (opacity > 0.003) {
    const auto a = opacity;
    const double ppu = scale_ * 0.92 * 1.15 * std::max(std::min(sx, sy), 0.05);
    const Mask clip = circleClip(open, 9, ppu);
    fillUnits(frame, Path().ellipse(0, 0, 9, 9), open, premul(left ? skin_.eyeLeft : skin_.eyeRight, a));
    // pupils follow where it looks, widen when excited or hunting, shrink to dots when picked up
    const double ps = pupilScale_.value(now) * pupilDrag_.value(now);
    const Mat pupil = open * Mat::translate(pupilX_.value(now), pupilY_.value(now)) * Mat::scale(ps);
    fillUnits(frame, Path().ellipse(0, 0, 5.6, 5.6), pupil, premul(0x111111, a), &clip);
    fillUnits(frame, Path().ellipse(-3.2, -3.6, 1.7, 1.7), open, premul(0xffffff, 0.9 * a), &clip);
    fillUnits(frame, Path().ellipse(2.6, 2.4, 0.8, 0.8), open, premul(0xffffff, 0.55 * a), &clip);
    // drowsy: the lid comes down over the eye (the eye keeps its shape)
    const Mat lid = open * Mat::translate(0, lidDrop_ * 13);
    Path lidShape;
    lidShape.moveTo(-12, -24).lineTo(12, -24).lineTo(12, -12.5).quadTo(0, -8, -12, -12.5);
    fillUnits(frame, lidShape, lid, premul(skin_.body, a), &clip);
    Path lidLine;
    lidLine.moveTo(-11, -12.2).quadTo(0, -7.6, 11, -12.2);
    strokeContours(frame, lidLine, 1.5, lid, premul(lidColor_, a), &clip);
    // cross: the upper lid comes down slanted, low by the nose and high at the outer corner; it drops in and overshoots
    if (const double k = angry_.value(now); k > 0.003) {
      const double s = left ? 1 : -1;  // the left eye's inner corner is on its right
      constexpr double outer = -6.2, innerY = 0.2, mid = (outer + innerY) / 2;
      const Mat drop = open * Mat::translate(0, (1 - k) * -15);
      Path angry;
      angry.moveTo(-12 * s, -24).lineTo(12 * s, -24).lineTo(12 * s, innerY).quadTo(0, mid - 1.2, -12 * s, outer);
      fillUnits(frame, angry, drop, premul(skin_.body, a), &clip);
      Path edge;
      edge.moveTo(11 * s, innerY - 0.3).quadTo(0, mid - 1.5, -11 * s, outer - 0.3);
      strokeContours(frame, edge, 1.6, drop, premul(lidColor_, a), &clip);
    }
  }
  const Mat sprites = faceShift * INNER_INV;
  const char* side = left ? "L" : "R";
  sprite(frame, std::string("eye-line-") + side, sprites, static_cast<float>(eyeLine_[i].value(now)));
  sprite(frame, std::string("eye-happy-") + side, sprites, static_cast<float>(eyeHappy_[i].value(now)));
}

void CatRenderer::drawMug(Image& frame, double now) {
  const double opacity = mugOpacity_.value(now);
  if (opacity < 0.003) return;
  sprite(frame, "mug", view_, static_cast<float>(opacity));
  // steam rises off the coffee
  const Mat m = view_ * Mat::translate(186, 190);
  const double delays[2] = {0, 700};
  for (int i = 0; i < 2; i++) {
    if (now < delays[i]) continue;
    const double k = loop(now - delays[i], 2200);
    const double a = keyframes({{0, 0}, {0.4, 1}, {1, 0}}, k, EASE_IN_OUT) * opacity;
    const double y = keyframes({{0, 2}, {1, -5}}, k, EASE_IN_OUT);
    const double x = i == 0 ? -2 : 2;
    Path steam;
    steam.moveTo(x, -3).cubicTo(x - 2, -6, x + 2, -8, x, -12);
    strokeContours(frame, steam, 1.2, m * Mat::translate(0, y), premul(0xffffff, 0.75 * a));
  }
}

/** The cursor drawn between the paws while it is caught: under the paw that pins it, tip poking out */
void CatRenderer::drawCaughtCursor(Image& frame, const Mat& lean, double now) {
  const double opacity = caughtOpacity_.value(now);
  if (opacity < 0.003) return;
  const Pt pin = paws_[huntDir_ > 0 ? 0 : 1];
  const Mat m = lean * Mat::translate(pin.x - 5 + huntDir_ * 9, pin.y - 21) * Mat::around(4.5, 7, Mat::rotate(huntDir_ * 22)) * Mat::scale(1.55);
  static const std::vector<Pt> arrow{{0, 0}, {0, 12}, {3.1, 9.2}, {5.4, 14}, {7.4, 13.1}, {5.2, 8.4}, {9, 8.3}};
  std::vector<Pt> ring(arrow);
  ring.push_back(arrow[0]);
  fillUnits(frame, Path().polygon(arrow), m, premul(0xffffff, opacity));
  strokeUnits(frame, ring, 1.1, m, premul(0x151515, opacity));
}

void CatRenderer::drawBubbles(Image& frame, double now) {
  bubbles_.erase(std::remove_if(bubbles_.begin(), bubbles_.end(),
                                [&](const LiveBubble& b) { return now - b.born >= (b.at == Bubble::At::Head ? 2800 : 650); }),
                 bubbles_.end());
  const double textScale = scale_ / 2;  // the bubble font was drawn at 2 px per unit, 8 units tall
  for (const auto& b : bubbles_) {
    const auto chars = static_cast<double>(codepoints(b.label).size());
    if (b.at == Bubble::At::Head) {
      // speech: pops in, stays to be read, floats off; its tail points at the cat
      const double k = (now - b.born) / 2800;
      const double a = keyframes({{0, 0}, {0.1, 1}, {0.86, 1}, {1, 0}}, k, SAY_EASE);
      const double ty = keyframes({{0, 4}, {0.1, 0}, {0.86, 0}, {1, -4}}, k, SAY_EASE);
      const double sc = keyframes({{0, 0.85}, {0.1, 1}, {1, 1}}, k, SAY_EASE);
      const double width = std::min(190.0, 14 + chars * 4.7);
      const double x = std::clamp(100.0, -20 + width / 2, 196 - width / 2);
      const Mat m = view_ * Mat::translate(0, ty) * Mat::around(x, 23, Mat::scale(sc));
      fillUnits(frame, Path().roundRect(x - width / 2 - 0.5, 2.5, width + 1, 16, 8).roundRect(x - width / 2 + 0.5, 3.5, width - 1, 14, 7, true), m, premul(0x222222, a));
      fillUnits(frame, Path().roundRect(x - width / 2 + 0.5, 3.5, width - 1, 14, 7), m, premul(0xffffff, a));
      fillUnits(frame, Path().polygon({{96, 17.5}, {100, 23}, {104, 17.5}}), m, premul(0xffffff, a));
      const double s = textScale * 7.6 / 8 * sc;
      const Pt at = m.apply({x, 13.4});
      bubbleFont_.draw(frame, b.label, at.x - bubbleFont_.measure(b.label) * s / 2, at.y, premul(0x222222, a), s);
      continue;
    }
    // keycap labels rise and fade
    const double e = EASE_OUT(std::min(1.0, (now - b.born) / 650));
    const double opacity = 1 - e;
    const double width = 8 + chars * 5.2;
    const Mat m = view_ * Mat::translate(0, -16 * e);
    const double x = b.x - width / 2, y = b.y;
    fillUnits(frame, Path().roundRect(x - 0.5, y - 0.5, width + 1, 13, 3.5).roundRect(x + 0.5, y + 0.5, width - 1, 11, 2.5, true), m, premul(0x222222, opacity));
    fillUnits(frame, Path().roundRect(x + 0.5, y + 0.5, width - 1, 11, 2.5), m, premul(0xffffff, opacity));
    const Pt at = m.apply({b.x, y + 9});
    bubbleFont_.draw(frame, b.label, at.x - bubbleFont_.measure(b.label) * textScale / 2, at.y, premul(0x222222, opacity), textScale);
  }
}

// ---------------------------------------------------------------- the frame

void CatRenderer::render(const Pose& pose, double now, Image& frame) {
  if (enterAt_ < 0) enterAt_ = now;
  if (frame.w != width_ || frame.h != height_) frame.resize(width_, height_);
  frame.clear(background_);
  if (keyboardDirty_) buildKeyboardCache();

  // the view's physics run at 60 Hz, like requestAnimationFrame, however often this frame is drawn
  const double from = lastStep_ < 0 ? now - FRAME_MS : lastStep_;
  const int steps = std::clamp(static_cast<int>(std::lround((now - from) / FRAME_MS)), 1, 30);
  for (int k = 1; k <= steps; k++) step(pose, from + (now - from) * k / steps, k == 1);
  lastStep_ = now;
  if (pose.grooming) groomedAt_ = now;

  // where the eyes look: at the prize, sheepishly away after a miss, at you when stern, down at the keys while typing
  const bool typing = typedX_ && now < typedUntil_ && !pose.scolding && !pose.stern && !dragging_;
  const double since = now - huntAt_;
  Gaze want = pose.gaze;
  if (pose.hunt == Hunt::Caught) want = {huntDir_ * 0.45, 0.95};
  else if (pose.hunt == Hunt::Missed && since > 300) want = {-huntDir_ * 0.25, 0.55};
  else if (pose.stern) want = {0, -0.1};
  else if (pose.grooming) want = {*pose.grooming == Paw::Left ? 0.3 : -0.3, 0.6};
  else if (typing) want = {std::clamp((*typedX_ - PIVOT.x) / 60, -1.0, 1.0), 0.9};
  for (int k = 0; k < steps; k++) {
    const double kk = typing ? 0.35 : 0.2;
    look_ = {lerp(look_.x, want.x, kk), lerp(look_.y, want.y, kk)};
  }
  const double x = look_.x, y = look_.y;
  // drowsy: heavy lids, and past halfway the head nods off slowly and jerks back awake
  const double n = nod(pose.drowsy, now);
  lidDrop_ = pose.drowsy > 0 ? std::min(0.95, 0.25 + pose.drowsy * 0.5 + n * 0.3) : 0;
  pressing_[0] = pose.left == LeftPaw::Key;
  pressing_[1] = pose.right == RightPaw::Key || pose.right == RightPaw::Click;
  slamming_ = pose.slam;

  // ---- CSS: transitions retarget to the state's values (same values, durations and curves as cat.css)
  double hx = x * 2.5, hy = y * 1.6 + n * 5, tilt = x * 5 - n * 6;
  if (pose.sleeping) { hx = 0; hy = 5; tilt = -6; }
  if (pose.petting) { hx = 0; hy = -2; tilt = 5; }
  const double headDur = pose.drowsy > 0 ? 120 : 350;
  headX_.go(hx, now, headDur, HEAD_EASE);
  headY_.go(hy, now, headDur, HEAD_EASE);
  headTilt_.go(tilt, now, headDur, HEAD_EASE);
  faceX_.go(2.5 + x * 5, now, 350, HEAD_EASE);
  faceY_.go(y * 2.5, now, 350, HEAD_EASE);
  pupilX_.go(dragging_ ? 0 : x * 3.2, now, 160, PUPIL_EASE);
  pupilY_.go(dragging_ ? 0 : y * 2.6, now, 160, PUPIL_EASE);
  pupilDrag_.go(dragging_ ? 0.6 : 1, now, 160, PUPIL_EASE);
  double pupil = 1;
  if (pose.excited) pupil = 1.25;
  if (pose.hunting) pupil = 1.45;
  if (dragging_) pupil = 0.7;
  if (pose.stern) pupil = 0.72;
  if (pose.hunt == Hunt::Stalk || pose.hunt == Hunt::Wiggle) pupil = 1.6;
  if (pose.hunt == Hunt::Pounce) pupil = 1.75;
  if (pose.hunt == Hunt::Caught) pupil = 1.5;
  if (pose.hunt == Hunt::Missed) pupil = 0.85;
  pupilScale_.go(pupil, now, 350, PUPIL_SIZE_EASE);
  // eyelids: shut fast, open a little slower, both eyes together
  const bool shut = pose.eyes == Eyes::Closed || pose.eyes == Eyes::Happy;
  double ex = 1, ey = 1;
  if (shut) ey = 0.05;
  if (dragging_) ex = ey = 1.12;
  if (pose.scolding) { ex = 1; ey = 0.58; }
  // stern: round eyes, the slanted lids do the frowning
  if (pose.stern) { ex = 1; ey = 1; }
  if (pose.fretting) { ex = 1; ey = 0.82; }
  const double eyeDur = pose.stern ? 220 : shut ? 70 : 130;
  const Ease eyeEase = pose.stern ? STERN_EASE : shut ? EASE_IN : LID_EASE;
  eyeScaleX_.go(ex, now, eyeDur, eyeEase);
  eyeScaleY_.go(ey, now, eyeDur, eyeEase);
  eyeOpacity_.go(shut ? 0 : 1, now, 0, LINEAR, shut ? 70 : 0);
  for (int i = 0; i < 2; i++) {
    const bool winked = pose.wink == (i == 0 ? Wink::L : Wink::R);
    eyeLine_[i].go(pose.eyes == Eyes::Closed || winked ? 1 : 0, now, 90);
    eyeHappy_[i].go(pose.eyes == Eyes::Happy ? 1 : 0, now, 90);
  }
  // stern: slanted lids drop in and overshoot, a pout
  angry_.go(pose.stern ? 1 : 0, now, 240, BROW_EASE);
  mouthFlat_.go(pose.stern ? 1 : 0, now, 120);
  feetY_.go(dragging_ ? 5 : 0, now, 200);
  huntSink_.go(pose.hunting ? 1 : 0, now, 200, EASE_OUT);
  mugOpacity_.go(pose.onBreak ? 1 : 0, now, 300);
  caughtOpacity_.go(pose.hunt == Hunt::Caught ? 1 : 0, now, 120, EASE_OUT);
  // now and then one ear flicks, twice, like a real cat listening
  for (double& at : twitchChains_) {
    if (now < at) continue;
    twitchAt_ = at;
    twitchLeft_ = random01() < 0.5;
    at = now + 4000 + random01() * 6000;
  }
  const double sinceTwitch = now - twitchAt_;
  const bool twitching = (sinceTwitch >= 0 && sinceTwitch < 130) || (sinceTwitch >= 260 && sinceTwitch < 390);
  for (int i = 0; i < 2; i++) {
    const EarPose e = earPose(i, pose, twitching && twitchLeft_ == (i == 0), dragging_);
    ears_[i].rot.go(e.rot, now, 180, EAR_EASE);
    ears_[i].ty.go(e.ty, now, 180, EAR_EASE);
    ears_[i].sy.go(e.sy, now, 180, EAR_EASE);
  }

  // ---- the frame, back to front, in the SVG's order
  const bool xmas = theme_ == Theme::Christmas;
  // the cat pops in when the app starts
  const double enterK = std::min(1.0, (now - enterAt_) / 600);
  const double enterE = ENTER_EASE(enterK);
  const Mat saved = view_;
  if (enterK < 1) {
    const double cx = width_ / 2.0, cy = height_ / 2.0, s = 0.94 + 0.06 * enterE;
    view_ = Mat::translate(cx, cy + 12 * (1 - enterE)) * Mat::scale(s) * Mat::translate(-cx, -cy) * view_;
  }

  if (xmas && background_ == 0) drawSeason(frame, now);
  drawMouse(frame, pose, now);

  const Mat lean = view_ * Mat::translate(slide_, dip_) * Mat::around(PIVOT.x, PIVOT.y, Mat::rotate(lean_));

  // tail: lazy sway, a quick wag when excited, a lash when stern; hanging when picked up
  const double sway = dragging_ ? 28 : keyframes({{0, 0}, {0.5, 9}, {1, 0}}, loop(tailSway_.since("sway", now), 3200), EASE_IN_OUT);
  double wag = 0;
  {
    std::string name;
    double dur = 350;
    Ease e = EASE_IN_OUT;
    if (pose.excited) { name = "wag"; dur = 350; }
    if (pose.hunting) dur = 350;
    if (pose.scolding) { name = "wag"; dur = 220; }
    if (pose.stern) { name = "lash"; dur = 1100; e = LASH_EASE; }
    if (pose.hunt == Hunt::Wiggle) dur = 220;
    const double t = tailWag_.since(name, now);
    if (name == "wag") wag = keyframes({{0, 0}, {0.5, -8}, {1, 0}}, loop(t, dur), e);
    else if (name == "lash") wag = keyframes({{0, 3}, {0.35, -11}, {1, 3}}, loop(t, dur), e);
  }
  const Mat tail = lean * Mat::around(136, 162, Mat::rotate(sway)) * Mat::around(136, 162, Mat::rotate(wag));
  drawTail(frame, tail);
  if (xmas) {
    // the tail bell hangs off the tip and swings with it
    const Pt tip = tailTip(bend_);
    const Mat bell = tail * Mat::translate(tip.x, tip.y) * Mat::rotate(bend_ * 0.6);
    const double swing = keyframes({{0, -9}, {0.5, 9}, {1, -9}}, loop(bellSwing_.since("swing", now), pose.excited ? 500 : 1600), EASE_IN_OUT);
    xmasSprite(frame, "tail-bell", bell * Mat::translate(-168, -108));
    xmasSprite(frame, "tail-bell-swing", bell * Mat::around(0, 1.5, Mat::rotate(swing)) * Mat::translate(-168, -108));
  }

  // the body breathes; stretches in a yawn; sits a touch lower to hunt; lands with a squash when put down
  Mat breath;
  if (now - landingAt_ < 380) {
    const double k = (now - landingAt_) / 380;
    const double ty = keyframes({{0, -4}, {0.45, 0}, {0.75, 0}, {1, 0}}, k, EASE_OUT);
    const double sx = keyframes({{0, 1}, {0.45, 1.04}, {0.75, 0.98}, {1, 1}}, k, EASE_OUT);
    const double sy = keyframes({{0, 1}, {0.45, 0.94}, {0.75, 1.02}, {1, 1}}, k, EASE_OUT);
    breath = Mat::around(100, 172, Mat::translate(0, ty) * Mat::scale(sx, sy));
    breath_.since("land", now);
  } else if (pose.hunting) {
    breath = Mat::translate(0, huntSink_.value(now));
    breath_.since("none", now);
  } else if (pose.yawning) {
    const double k = std::min(1.0, breath_.since("stretch", now) / 3000);
    const double sx = keyframes({{0, 1}, {0.4, 1.03}, {0.7, 1.03}, {1, 1}}, k, EASE_IN_OUT);
    const double sy = keyframes({{0, 1}, {0.4, 1.06}, {0.7, 1.06}, {1, 1}}, k, EASE_IN_OUT);
    breath = Mat::around(100, 172, Mat::scale(sx, sy));
  } else {
    // a short breath when stern, a slow one asleep or on a break
    const double dur = pose.onBreak ? 4800 : pose.stern ? 1500 : pose.sleeping ? 5500 : 3600;
    const double k = loop(breath_.since("breathe", now), dur);
    breath = Mat::around(100, 172, Mat::scale(keyframes({{0, 1}, {0.5, 1.012}, {1, 1}}, k, EASE_IN_OUT),
                                              keyframes({{0, 1}, {0.5, 1.024}, {1, 1}}, k, EASE_IN_OUT)));
  }
  const Mat body = lean * breath;

  // hind feet sit behind the body, only their tips peek out; they hang when picked up
  sprite(frame, "feet", body * Mat::translate(0, feetY_.value(now)));
  sprite(frame, "torso", body);
  if (xmas) xmasSprite(frame, "scarf-back", body);

  // the head follows the pointer and the body a beat late; it shakes when scolding
  double hX = headX_.value(now), hY = headY_.value(now), hT = headTilt_.value(now);
  if (pose.scolding) {
    const double t = headShake_.since("shake", now);
    if (t < 720) {
      const double k = loop(t, 360);
      hX = keyframes({{0, hX}, {0.25, -1.5}, {0.75, 1.5}, {1, hX}}, k, EASE_IN_OUT);
      hY = keyframes({{0, hY}, {0.25, 0}, {0.75, 0}, {1, hY}}, k, EASE_IN_OUT);
      hT = keyframes({{0, hT}, {0.25, -3}, {0.75, 3}, {1, hT}}, k, EASE_IN_OUT);
    }
  } else {
    headShake_.since("", now);
  }
  const Mat head = body * Mat::around(100, 104, Mat::translate(hX, hY) * Mat::rotate(hT)) * Mat::around(100, 104, Mat::rotate(headLag_));
  headMat_ = head * INNER;

  for (int i = 0; i < 2; i++) {
    if (xmas && i == 1) continue;  // the hat covers the right ear
    const Mat ear = Mat::rotate(ears_[i].rot.value(now)) * Mat::translate(0, ears_[i].ty.value(now)) * Mat::scale(1, ears_[i].sy.value(now));
    sprite(frame, i == 0 ? "ear-left" : "ear-right", head * inner(ear, EAR_ORIGIN[i]));
  }
  sprite(frame, "head-base", head);

  // the face slides a little towards the pointer, inside the head's outline
  const Mat faceShift = head * INNER * Mat::translate(faceX_.value(now), faceY_.value(now));
  if (const Sprite* shape = sprites_.get("head-shape")) {
    const Mat inv = (head * shape->toUnits()).inverse();
    const Image* img = &shape->img;
    const Mask clip = [=](double px, double py) {
      const Pt p = inv.apply({px, py});
      return sampleAlpha(*img, p.x, p.y);
    };
    sprite(frame, "face", faceShift * INNER_INV, 1.f, &clip);
  }
  drawEye(frame, faceShift, true, pose, now);
  drawEye(frame, faceShift, false, pose, now);
  const Mat faceSprites = faceShift * INNER_INV;
  // missed: a casual lick, as if nothing happened; grooming: a few licks at the paw
  if (pose.hunt == Hunt::Missed || pose.grooming) {
    const bool grooming = pose.hunt != Hunt::Missed;
    const double t = lick_.since(grooming ? "groom" : "lick", now) - (grooming ? 350 : 300);
    if (t >= 0) {
      const double k = EASE_IN_OUT(loop(t, grooming ? 240 : 190, true));
      const Mat tongue = faceShift * Mat::around(100, 92, Mat::scale(1, lerp(0.3, 1, k)) * Mat::translate(0, 0.6 * k)) * INNER_INV;
      sprite(frame, "lick-tongue", tongue, static_cast<float>(k));
    }
  } else {
    lick_.since("", now);
  }
  sprite(frame, "mouth-flat", faceSprites, static_cast<float>(mouthFlat_.value(now)));
  sprite(frame, "nose", faceSprites);
  if (pose.yawning) {
    // the mouth opens wide, from its top edge
    const double k = std::min(1.0, yawn_.since("yawn", now) / 3000);
    const double sx = keyframes({{0, 1}, {0.4, 1.1}, {0.7, 1.1}, {1, 1}}, k, EASE_IN_OUT);
    const double sy = keyframes({{0, 0.2}, {0.4, 1.3}, {0.7, 1.3}, {1, 0.2}}, k, EASE_IN_OUT);
    sprite(frame, "yawn", faceShift * Mat::around(100, 88.5, Mat::scale(sx, sy)) * INNER_INV);
  } else {
    yawn_.since("", now);
    if (!pose.stern) sprite(frame, "mouth", faceSprites);
  }
  // whiskers trail the head when it turns, flick now and then, spread when excited
  const Mat whiskers = faceShift * Mat::around(100, 88, Mat::rotate(whisker_));
  for (int i = 0; i < 2; i++) {
    double angle;
    if (pose.excited) {
      angle = i == 0 ? -5 : 5;
    } else {
      const double t = now - (i == 0 ? 0 : 1300);
      angle = t < 0 ? 0 : keyframes({{0, 0}, {0.9, 0}, {0.94, i == 0 ? 6.0 : -6.0}, {1, 0}}, loop(t, 7000), EASE_IN_OUT);
    }
    const Pt o = i == 0 ? Pt{88, 90} : Pt{112, 90};
    sprite(frame, i == 0 ? "whiskers-l" : "whiskers-r", whiskers * Mat::around(o.x, o.y, Mat::rotate(angle)) * INNER_INV);
  }
  if (xmas) {
    // the hat wobbles on the head; its pompom swings off the tip
    const Mat hat = head * INNER * Mat::around(112, 44, Mat::rotate(hat_));
    xmasSprite(frame, "hat", hat * INNER_INV);
    const Mat pomTilt = Mat::translate(-5, 5) * Mat::around(116, 40, Mat::rotate(14));
    xmasSprite(frame, "hat-pom", hat * pomTilt * Mat::around(146, 28, Mat::rotate(pom_)) * pomTilt.inverse() * INNER_INV);
  }

  // forelegs, from the shoulders to the paws
  drawArm(frame, Paw::Left, body, nullptr);
  drawArm(frame, Paw::Right, body, nullptr);

  if (xmas) {
    xmasSprite(frame, "scarf", body);
    xmasSprite(frame, "scarf-tails", body * Mat::around(84, 110, Mat::rotate(tails_)));
    // the bell swings while typing fast, and jingles on a hard Enter
    double bell = 0;
    if (pose.excited) bell = keyframes({{0, -9}, {0.5, 9}, {1, -9}}, loop(scarfBell_.since("swing", now), 500), EASE_IN_OUT);
    else if (pose.slam) bell = keyframes({{0, 0}, {0.2, -22}, {0.45, 16}, {0.7, -7}, {1, 0}}, std::min(1.0, scarfBell_.since("jingle", now) / 500), CAP_UP);
    else scarfBell_.since("", now);
    xmasSprite(frame, "bell", body * Mat::around(104, 113, Mat::rotate(bell)));
  }

  drawMug(frame, now);
  drawKeyboard(frame, pose, now);

  // the cat sits behind the keyboard: only the paws reaching onto the keys are drawn again in front of it
  const double clipY = view_.apply({0, KB_TOP - 4}).y;
  const Mask overKeyboard = [=](double, double py) { return py >= clipY ? 1.f : 0.f; };
  for (Paw paw : {Paw::Right, Paw::Left}) {
    // a contact shadow on the keys: faint while the paw hovers, darker as it lands
    const int i = idx(paw);
    const double l = lift_[i];
    const bool over = paws_[i].y > KB_TOP - 1;
    const double a = over ? std::max(0.0, 0.32 - l * 0.035) : 0;
    if (a > 0.003) {
      const Mat m = lean * Mat::translate(paws_[i].x, paws_[i].y + 5);
      const Mat inv = m.inverse();
      const double soft = 0.6;
      const Shader blur = [=](double px, double py) {
        const Pt u = inv.apply({px, py});
        const double d = std::hypot(u.x / 7, u.y / 2.2);
        return premul(0, a * std::clamp(0.5 + (1 - d) * 2.2 / (2 * soft), 0.0, 1.0));
      };
      fillUnits(frame, Path().ellipse(0, 0, 7 + soft * 2, 2.2 + soft * 2), m, 0, &overKeyboard, &blur);
    }
  }
  drawArm(frame, Paw::Right, lean, &overKeyboard);
  drawArm(frame, Paw::Left, lean, &overKeyboard);

  drawCaughtCursor(frame, lean, now);

  // a cross mark over the head while the cat is stern
  if (pose.stern) {
    const double k = EASE_IN_OUT(loop(cross_.since("cross", now), 700, true));
    const Mat m = view_ * Mat::translate(54, 42) * Mat::scale(lerp(1, 1.25, k));
    Path cross;
    cross.moveTo(-4, -1.5).quadTo(-1.5, -1.5, -1.5, -4).moveTo(4, -1.5).quadTo(1.5, -1.5, 1.5, -4);
    cross.moveTo(-4, 1.5).quadTo(-1.5, 1.5, -1.5, 4).moveTo(4, 1.5).quadTo(1.5, 1.5, 1.5, 4);
    strokeContours(frame, cross, 1.6, m, premul(0xe0364b));
  } else {
    cross_.since("", now);
  }
  // asleep: z z; petted: a heart
  if (pose.sleeping) {
    const double k = loop(zzz_.since("float", now), 2400);
    sprite(frame, "zzz", view_ * Mat::translate(0, keyframes({{0, 0}, {0.5, -5}, {1, 0}}, k, EASE_IN_OUT)),
           static_cast<float>(keyframes({{0, 1}, {0.5, 0.6}, {1, 1}}, k, EASE_IN_OUT)));
  } else {
    zzz_.since("", now);
  }
  if (pose.petting) {
    const double k = loop(heart_.since("float", now), 1000);
    sprite(frame, "heart", view_ * Mat::translate(0, keyframes({{0, 0}, {0.5, -5}, {1, 0}}, k, EASE_OUT)),
           static_cast<float>(keyframes({{0, 1}, {0.5, 0.6}, {1, 1}}, k, EASE_OUT)));
  } else {
    heart_.since("", now);
  }
  drawBubbles(frame, now);

  view_ = saved;
  if (enterK < 1) {
    // fading in
    const double k = std::clamp(enterE, 0.0, 1.0);
    for (auto& p : frame.px) p = mixColor(0, p, k);
  }

  // how soon the next frame is needed: smooth while anything moves, slow while it rests
  const bool transitions = headX_.moving(now) || headY_.moving(now) || headTilt_.moving(now) || faceX_.moving(now) || pupilScale_.moving(now) ||
                           pupilX_.moving(now) || eyeScaleY_.moving(now) || eyeLine_[0].moving(now) || eyeHappy_[0].moving(now) ||
                           angry_.moving(now) || ears_[0].rot.moving(now) || ears_[1].rot.moving(now) || feetY_.moving(now) ||
                           mugOpacity_.moving(now) || caughtOpacity_.moving(now) || !capMotion_.empty();
  const bool pawsMoving = lift_[0] > 0.1 || lift_[1] > 0.1;
  const bool springs = std::abs(headSpring_.a) + std::abs(hatSpring_.a) + std::abs(whiskerSpring_.a) + std::abs(mouseSpring_.a) > 0.05 ||
                       std::abs(tailSpring_.a + lean_ * 0.85) > 0.3;
  const bool settled = std::abs(look_.x - want.x) + std::abs(look_.y - want.y) < 0.01 && std::abs(dip_) < 0.05 &&
                       (pose.right == RightPaw::Mouse || (std::abs(lean_) < 0.05 && std::abs(slide_) < 0.05));
  const bool busy = enterK < 1 || dragging_ || now - landingAt_ < 380 || !bubbles_.empty() || pawsMoving || transitions || springs ||
                    !settled || pose.excited || pose.hunting || pose.petting || pose.yawning || pose.grooming || now - groomedAt_ < 700 || pose.slam || pose.scroll != 0 ||
                    pose.left == LeftPaw::Key || pose.right == RightPaw::Key || pose.right == RightPaw::Click || pose.stern ||
                    pose.celebrating || pose.fretting || twitching;
  pace_ = busy ? Pace::Busy : pose.sleeping ? Pace::Asleep : Pace::Idle;
}

}  // namespace gato
