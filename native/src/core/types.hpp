#pragma once
// Plain data shared by every layer. No OS, no drawing.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace gato {

enum class MouseButton { Left, Right, Middle };

/** What a physical keyboard has, as reported by the device */
struct KeyboardFeatures {
  bool functionRow = true;
  bool numpad = true;
  bool fn = false;
  bool operator==(const KeyboardFeatures& o) const { return functionRow == o.functionRow && numpad == o.numpad && fn == o.fn; }
  bool operator!=(const KeyboardFeatures& o) const { return !(*this == o); }
};

enum class Pattern { Solid, Tuxedo, Bicolor, Tabby, Calico, Pointed };

/** A coat. The drawing itself comes from its sprites; these colors are the
 *  parts drawn live (eyes, legs). Colors are 0xRRGGBB. */
struct Skin {
  std::string id;
  std::string name;
  Pattern pattern;
  uint32_t body, belly, accent, accent2, eyeLeft, eyeRight, nose;
  /** Long fur: a bushy tail */
  bool fluffy = false;
};

enum class Size { Big, Small, Mini };

/** Seasonal outfit drawn over any coat */
enum class Theme { Off, Christmas };
/** What the user picked: a theme, or let the calendar decide */
enum class ThemeChoice { Auto, Off, Christmas };

/** Pressing Ctrl+W through the system (Wayland's portal): not asked yet, allowed, or refused */
enum class KeyControl { Ask, Granted, Denied };

struct Settings {
  std::string skinId = "preto-verde";
  Size size = Size::Small;
  uint32_t keyboardColor = 0xefe9dc;
  uint32_t mouseColor = 0xefe9dc;
  bool privacy = false;
  bool greenScreen = false;
  ThemeChoice theme = ThemeChoice::Auto;
  /** A caught cursor is held for a few seconds (any key lets go) */
  bool pointerGrab = true;
  /** Domains study mode closes (subdomains included); empty until loaded means the defaults */
  std::vector<std::string> blockedSites;
  /** Listen for the browser extension's focus guard */
  bool focusGuard = true;
  /** Study mode: off (nullopt), until a wall-clock time (ms since 1970), or 0 for until turned off */
  std::optional<double> studyUntil;
  /** Length of a study block, to start the next one after the break; nullopt for "until turned off" */
  std::optional<double> studyLength;
  /** The break between study blocks runs until this wall-clock time */
  std::optional<double> breakUntil;
  /** Tabs the cat closed today, for the score */
  std::string closedDay;
  int closedCount = 0;
  std::optional<std::pair<int, int>> position;
  KeyControl keyControl = KeyControl::Ask;
  /** The portal's restore token: the system's saved answer, so it does not ask again */
  std::string keyToken;
};

/** What the cat reacts to, already independent of OS and device */
struct CatInput {
  /** Distraction: the focus guard closed a distracting site (site id, name from the user's own list);
   *  Stern: a stern face for ms; Say: a line over the head (label); Celebrate: a dance for ms;
   *  Break: a study break with coffee for ms (0 ends it) */
  enum class Type { Key, Button, Wheel, Gaze, Distraction, Stern, Say, Celebrate, Break } type;
  int code = 0;
  std::string label;
  bool down = false;
  MouseButton which = MouseButton::Left;
  int direction = 0;
  double x = 0, y = 0;
  double ms = 0;
  std::string site, name;
  /** Gaze: where the pointer really is, in drawing units, when known */
  std::optional<std::pair<double, double>> at;
};

/** The keyboard and pointer the user is touching right now */
struct Devices {
  struct { std::string name; bool laptop = false; KeyboardFeatures features; } keyboard;
  struct { std::string name; bool touchpad = false; } pointer;
};

}  // namespace gato
