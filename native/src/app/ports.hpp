#pragma once
// What the application needs from the operating system.
#include <functional>
#include <optional>
#include <string>

#include "../core/types.hpp"

namespace gato {

/** Raw input as an OS adapter sees it: scan codes and pointer motion */
struct RawInput {
  enum class Kind { Key, Button, Wheel, Move, Point, Device } kind;
  int code = 0;
  bool down = false;
  MouseButton which = MouseButton::Left;
  int direction = 0;
  double dx = 0, dy = 0;  // Move
  double x = 0, y = 0;    // Point
  // Device: the user switched to this keyboard or pointer; builtIn = part of a laptop
  bool keyboard = false;
  std::string name;
  bool builtIn = false;
  std::optional<KeyboardFeatures> features;
};

class InputSource {
 public:
  using Emit = std::function<void(const RawInput&)>;
  virtual ~InputSource() = default;
  virtual void start(Emit emit) = 0;
  virtual void stop() = 0;
};

class SettingsStore {
 public:
  virtual ~SettingsStore() = default;
  virtual Settings load() = 0;
  virtual void save(const Settings& settings) = 0;
};

struct Point { double x, y; };
struct Rect { double x, y, width, height; };

}  // namespace gato

#include <vector>

#include "../render/canvas.hpp"

namespace gato {

/** The cat's window, as each OS provides it. Positions are screen pixels. */
class CatWindow {
 public:
  virtual ~CatWindow() = default;
  virtual void resize(int width, int height) = 0;
  virtual void move(int x, int y) = 0;
  virtual Point position() = 0;
  /** The whole desktop, all monitors */
  virtual Rect desktop() = 0;
  /** The work area of the monitor under this point, without panels */
  virtual Rect workArea(Point around) = 0;
  /** Whether this point is on some monitor (one that was unplugged is not) */
  virtual bool onScreen(Point p) {
    const Rect d = desktop();
    return p.x >= d.x && p.y >= d.y && p.x <= d.x + d.width && p.y <= d.y + d.height;
  }
  virtual void present(const Image& frame) = 0;
  /** The settings panel's own window, beside the cat: the app draws it, the platform shows the image at
   *  (x, y) (screen pixels, keeping it above everything) and sends its events to CatApp::panel*(). */
  virtual void showPanel(const Image& frame, int x, int y) = 0;
  virtual void hidePanel() = 0;
  /** A window that only shows (the hacker terminal): above everything, never focused, clicks pass through it */
  virtual void showOverlay(const Image& frame, int x, int y) = 0;
  virtual void hideOverlay() = 0;
  /** Device pixels per CSS pixel, for the panel (1 on a plain screen, 2 on HiDPI) */
  virtual double uiScale() { return 1; }
  /** Where the pointer is, when the platform can tell */
  virtual std::optional<Point> cursor() = 0;
  /** While the cat holds a caught cursor: hide the pointer and swallow clicks, never the keyboard.
   *  Must let go on its own after a few seconds, whatever happens. */
  virtual void holdPointer(bool hold) { (void)hold; }
  virtual void quit() = 0;
};

}  // namespace gato
