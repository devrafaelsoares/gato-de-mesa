#pragma once
// Draws the cat and the desk: a faithful port of src/renderer/catView.ts and
// static/cat.css. Static parts come from sprites exported from that same SVG
// (npm run sprites); everything that bends or moves is drawn live from the
// same numbers, with the same springs, transitions and keyframes. Keep the two in step.
#include <map>
#include <string>
#include <vector>

#include "../core/cat_brain.hpp"
#include "../core/keyboard.hpp"
#include "../core/types.hpp"
#include "assets.hpp"
#include "canvas.hpp"
#include "motion.hpp"

namespace gato {

/** How often the cat wants to be redrawn right now */
enum class Pace { Busy, Idle, Asleep };

class CatRenderer {
 public:
  explicit CatRenderer(std::string assetDir);

  /** Window width in pixels; reloads the coat at that scale when it changed */
  bool setup(const Skin& skin, int widthPx);
  void setDesk(uint32_t keyboardColor, uint32_t mouseColor, uint32_t background);
  void showDevices(const Devices& devices);
  void setTheme(Theme theme) { theme_ = theme; }
  /** Something on screen keeps moving even while the cat rests (snow, lights) */
  bool festive() const { return theme_ == Theme::Christmas; }
  void setDragging(bool on, double nowMs);
  /** Where the window is on screen: dragged across it, the body lags and swings back */
  void setWindowX(double x) { windowX_ = x; }
  /** Now and then one ear flicks, twice; a tap on the cat starts another round of it */
  void twitchEars(double nowMs);
  void bubble(const Bubble& b, double nowMs);

  /** Advances the animation to nowMs and draws into the frame */
  void render(const Pose& pose, double nowMs, Image& frame);
  Pace pace() const { return pace_; }
  /** Whether a point of the window (pixels) is over the head, for petting */
  bool overHead(double x, double y) const;
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  struct LiveBubble { std::string label; double x, y, born; Bubble::At at; };
  struct Cap { int code; double x, y, w, h; bool accent; };
  struct CapMotion { Transition top, glow, side; bool down = false; };
  struct EarMotion { Transition rot, ty, sy; };

  // one 60 Hz step of the view's physics (springs and lerps), like one requestAnimationFrame of the TS view
  void step(const Pose& pose, double now, bool firstOfFrame);
  Pt pawTarget(Paw paw, const Pose& pose, double now) const;
  Pt huntPaw(Paw paw, const Pose& pose, double now) const;
  Pt slap(bool lead) const;
  Pt preyPoint(const Pose& pose) const;
  Pt holdPoint() const;
  Pt toWorld(Pt p) const;
  std::optional<int> keyFor(Paw paw, const Pose& pose) const;
  std::optional<double> keyX(Paw paw, const Pose& pose) const;
  double nod(double drowsy, double now);
  /** Where the nodding-off cycle is, 0..1, advanced by elapsed time: the period shortens as it gets sleepier,
   *  and a phase taken from the clock modulo that period would jump around every frame (it shook) */
  double nodPhase_ = 0, nodAt_ = -1;

  void layoutKeyboard();
  void buildKeyboardCache();
  void drawKeyboard(Image& frame, const Pose& pose, double now);
  void drawCap(Image& frame, const Mat& m, const Cap& c, const CapMotion* motion, double now);
  void drawLights(Image& frame, const Mat& m, const Pose& pose, double now);
  void drawMouse(Image& frame, const Pose& pose, double now);
  void drawSeason(Image& frame, double now);
  void drawTail(Image& frame, const Mat& m);
  void drawArm(Image& frame, Paw paw, const Mat& m, const Mask* clip);
  void drawEye(Image& frame, const Mat& faceShift, bool left, const Pose& pose, double now);
  void drawMug(Image& frame, double now);
  void drawCaughtCursor(Image& frame, const Mat& lean, double now);
  void drawBubbles(Image& frame, double now);
  void sprite(Image& frame, const std::string& name, const Mat& m, float opacity = 1.f, const Mask* mask = nullptr);
  void xmasSprite(Image& frame, const std::string& name, const Mat& m);

  std::string assetDir_;
  SpriteSet sprites_, xmas_;
  Font bubbleFont_;
  std::string coat_;
  Skin skin_{};
  Theme theme_ = Theme::Off;
  int width_ = 0, height_ = 0;
  double scale_ = 1;  // pixels per unit
  Mat view_;          // units -> pixels

  // desk
  uint32_t keyboardColor_ = 0xefe9dc, mouseColor_ = 0xefe9dc, background_ = 0;
  KeyboardFeatures features_;
  bool laptop_ = false, touchpad_ = false;
  std::map<int, Pt> keyCenters_;
  /** Where each paw last pressed a key, for keys the drawn keyboard lacks */
  mutable std::optional<Pt> lastKey_[2];
  std::vector<Cap> caps_;
  double kbLeft_ = 0, kbRight_ = 0, mouseX_ = 30;
  Image keyboardCache_, deckCache_;
  bool keyboardDirty_ = true;
  bool numLock_ = true, capsLock_ = false;
  std::map<int, CapMotion> capMotion_;
  Running thump_;

  // the view's state, as in CatView
  Pt paws_[2];
  double lean_ = 0, dip_ = 0, slide_ = 0;
  std::optional<double> lastWinX_;
  double windowX_ = 0;
  Gaze look_;
  Spring hatSpring_, tailSpring_, tailSpring2_, whiskerSpring_, pomSpring_, headSpring_, mouseSpring_;
  double lastLean_ = 0, lastDip_ = 0, lastLookX_ = 0;
  double headLag_ = 0, hat_ = 0, pom_ = 0, tails_ = 0, whisker_ = 0, bend_ = 0, mouseTilt_ = 0;
  bool wasStern_ = false;
  Hunt lastHunt_ = Hunt::Off;
  double huntAt_ = 0;
  int huntDir_ = 1;
  Pt prey_{100, 60};
  std::optional<double> typedX_;
  double typedUntil_ = 0;
  Pt mouseOffset_{0, 0};
  double lift_[2] = {0, 0};
  bool dragging_ = false;
  double landingAt_ = -1e18;
  double lastStep_ = -1;
  double enterAt_ = -1;

  // CSS transitions and animations
  Transition headX_, headY_, headTilt_, faceX_, faceY_, pupilX_, pupilY_, pupilDrag_, pupilScale_;
  Transition eyeScaleX_, eyeScaleY_, eyeOpacity_, eyeLine_[2], eyeHappy_[2];
  /** Last frame with a paw at the mouth: the paw still settles back down for a moment after */
  double groomedAt_ = -1e18;
  Transition angry_, mouthFlat_, feetY_, huntSink_, mugOpacity_, caughtOpacity_;
  Transition buttonLeft_, buttonRight_, wheelLit_;
  EarMotion ears_[2];
  Running breath_, tailSway_, tailWag_, bellSwing_, scarfBell_, headShake_, cross_, zzz_, heart_, yawn_, lick_;
  std::vector<double> twitchChains_;
  double twitchAt_ = -1e18;
  bool twitchLeft_ = true;
  bool wasSlam_ = false;
  double slamAt_ = -1e18;

  // per frame, for the parts drawn live
  double lidDrop_ = 0;
  uint32_t lidColor_ = 0xe4ded3;
  bool pressing_[2] = {false, false};
  bool slamming_ = false;

  Mat headMat_;  // head inner units -> pixels, for petting hits
  std::vector<LiveBubble> bubbles_;
  Pace pace_ = Pace::Busy;
};

}  // namespace gato
