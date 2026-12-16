#pragma once
// The cat's behaviour, a faithful port of src/domain/cat.ts. Keep the two in step.
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "keyboard.hpp"
#include "types.hpp"

namespace gato {

enum class Eyes { Open, Closed, Happy, Sleepy };
enum class LeftPaw { Rest, Key };
enum class RightPaw { Rest, Key, Mouse, Click };
enum class Wink { Off, L, R };
/** A hunt plays out like a real cat's: crouch, wiggle the hips, pounce, then caught or missed */
enum class Hunt { Off, Stalk, Wiggle, Pounce, Caught, Missed };

/** How long a caught cursor stays in the paws (a key press lets it go at once) */
constexpr double HOLD_MS = 3500;
/** Now and then, while it is quiet, it licks a paw: at random, every 25 to 70 s, never while busy or nodding off */
constexpr double GROOM_MS = 3400;

struct Gaze { double x = 0, y = 0; };

struct Pose {
  LeftPaw left = LeftPaw::Rest;
  RightPaw right = RightPaw::Rest;
  Eyes eyes = Eyes::Open;
  Gaze gaze;
  /** Where the pointer really is, in drawing units, when the platform can tell */
  std::optional<Gaze> pointer;
  /** Scan code of the key being pressed */
  std::optional<int> pressed;
  /** The key under each paw: two keys at once take both paws, and a held key keeps its paw down */
  std::optional<int> keyLeft, keyRight;
  bool sleeping = false;
  /** 0 wide awake .. 1 about to fall asleep: the eyelids sink and the head starts to nod */
  double drowsy = 0;
  bool petting = false;
  /** Typing fast or being petted: livelier tail, wider pupils */
  bool excited = false;
  /** Mouse button held down, and the wheel spinning up (1) or down (-1) */
  std::optional<MouseButton> button;
  int scroll = 0;
  /** Keyboard lights, following the lock keys */
  bool capsLock = false;
  bool numLock = true;
  /** Modifier held in a shortcut like Ctrl+C: the other paw presses it */
  std::optional<int> chord;
  /** Enter hit hard */
  bool slam = false;
  /** Yawning and stretching just before falling asleep */
  bool yawning = false;
  /** The pointer darts close by: crouch, wide pupils, and now and then a swat */
  bool hunting = false;
  Hunt hunt = Hunt::Off;
  bool swat = false;
  /** One eye closed for a moment */
  Wink wink = Wink::Off;
  /** A distracting site was just closed: ears back, a cross look and a few swats */
  bool scolding = false;
  /** Frowning brows and narrowed eyes: "não é para ficar mexendo nisso" */
  bool stern = false;
  /** Backspace again and again: ears drop, a worried look */
  bool fretting = false;
  /** Enter after a good stretch of typing: a pleased squint */
  bool proud = false;
  /** Dancing, paws up: a study block done */
  bool celebrating = false;
  /** On a study break, with a mug of coffee */
  bool onBreak = false;
  /** Licking one paw now and then while things are quiet */
  std::optional<Paw> grooming;
};

/** A label to pop up: from the paw that typed, from the mouse, or said over the head */
struct Bubble {
  enum class At { Paw, Mouse, Head };
  std::string label;
  Paw paw;
  At at;
};

/** The cat's behaviour, free of rendering and OS details. Time is injected (ms). */
class CatBrain {
 public:
  using Clock = std::function<double()>;
  using Random = std::function<double()>;
  CatBrain(Clock now, Random random);

  /** Feeds one input; returns what to pop up as a bubble, if anything */
  std::optional<Bubble> handle(const CatInput& input);
  /** One stroke of the pointer over the head; enough strokes in a row is petting */
  void stroke();
  Pose pose(bool privacy);

 private:
  struct Timed { int code; double until; };
  struct Held { Paw paw; double since; };
  bool pawBusy(Paw paw, double t, int code) const;
  bool holds(Paw paw, double t) const;
  /** Returns whether this move was prey (a dart by the cat), not the user working */
  bool noteDart(const Gaze& gaze, double t);
  Hunt huntPhase(double since);
  bool holding(double t) const;
  bool nearCat() const;
  void stopHunt();

  Clock now_;
  Random random_;
  double leftUntil_ = 0, rightUntil_ = 0, clickUntil_ = 0, mouseUntil_ = 0;
  std::optional<Timed> pressed_;
  std::optional<Timed> pawKey_[2];
  /** Keys still held down, with the paw on each and when it went down */
  std::map<int, Held> heldKeys_;
  Gaze gaze_;
  std::optional<Gaze> pointerAt_;
  double lastInput_;
  double nextBlink_;
  Wink wink_ = Wink::Off;
  double blinkUntil_ = 0;
  double petUntil_ = 0;
  std::vector<double> strokes_;
  Paw alternate_ = Paw::Left;
  std::vector<double> recentKeys_;
  std::optional<MouseButton> held_;
  std::optional<std::pair<int, double>> scroll_;  // direction, until
  bool capsLock_ = false;
  bool numLock_ = true;
  std::set<int> modifiers_;
  std::optional<Timed> chord_;
  double slamUntil_ = 0;
  struct { double x = 0, y = 0, t = 0; } lastGaze_;
  std::vector<double> darts_;
  double huntUntil_ = 0;
  double huntStart_, lastPrey_;
  /** Where the pointer was when the cat leapt, and whether it was still there on landing */
  std::optional<Gaze> preyAt_, preyPoint_;
  std::optional<bool> caught_;
  /** Something darting out of reach: eyes on it, no leap */
  double watchUntil_ = 0;
  double lastTurn_;
  Gaze lastMove_;
  double swatUntil_ = 0;
  double scoldFrom_ = 0, scoldUntil_ = 0, sternUntil_ = 0;
  std::vector<double> backspaces_;
  double fretUntil_ = 0;
  int typedSinceEnter_ = 0;
  double proudUntil_ = 0, celebrateUntil_ = 0, breakUntil_ = 0;
  double nextGroom_ = 0, groomUntil_ = 0;
  Paw groomPaw_ = Paw::Left;
};

/** Unit-length (at most) direction from the cat's head to the pointer */
Gaze gazeToward(double px, double py, double headX, double headY);

/** Whether a point in drawing units is somewhere the paws can get to */
bool withinPawReach(double x, double y);

/** The label the cat shows for a distracting site the focus guard reported, or empty */
std::string distractionName(const std::string& site);

}  // namespace gato
