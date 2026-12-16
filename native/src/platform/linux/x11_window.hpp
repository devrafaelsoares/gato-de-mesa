#pragma once
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
// X11/X.h defines `#define None 0L`, which breaks `enum class ... { None, ... }`
#undef None

#include <memory>
#include <string>
#include <vector>

#include "../../app/ports.hpp"
#include "../../render/assets.hpp"

namespace gato {

class CatApp;

/** The cat's window on X11 (and XWayland): ARGB, borderless, always on top */
class X11Window : public CatWindow {
 public:
  explicit X11Window(const std::string& assetDir);
  ~X11Window() override;
  bool ok() const { return win_ != 0; }
  int fd() const { return ConnectionNumber(dpy_); }
  bool running() const { return running_; }
  void stopRunning() { running_ = false; }
  /** Dispatches every pending X event to the app or its settings panel */
  void processEvents(CatApp& app, double nowMs);
  /** Closes a panel the pointer left long ago, where the grab could not catch clicks elsewhere (Wayland) */
  void tick(CatApp& app, double nowMs);

  void resize(int width, int height) override;
  void move(int x, int y) override;
  Point position() override { return {static_cast<double>(x_), static_cast<double>(y_)}; }
  Rect desktop() override;
  Rect workArea(Point near) override;
  void present(const Image& frame) override;
  void showPanel(const Image& frame, int x, int y) override;
  void hidePanel() override;
  void showOverlay(const Image& frame, int x, int y) override;
  void hideOverlay() override;
  double uiScale() override;
  std::optional<Point> cursor() override;
  void holdPointer(bool hold) override;
  void quit() override { running_ = false; }

 private:
  void createImage();
  void destroyImage();
  void put();
  void setFixedSize();
  void refreshPosition();
  /** Panel events; false when the event is not the panel's */
  bool handlePanel(CatApp& app, const XEvent& e, double nowMs);

  Window grabLayer_ = 0;
  Cursor blankCursor_ = 0;
  double grabbedAt_ = 0;

  Display* dpy_ = nullptr;
  int screen_ = 0;
  Window root_ = 0, win_ = 0;
  Visual* visual_ = nullptr;
  Colormap cmap_ = 0;
  GC gc_ = nullptr;
  XImage* image_ = nullptr;
  XShmSegmentInfo shm_{};
  bool useShm_ = false;
  int w_ = 1, h_ = 1, x_ = 0, y_ = 0;
  bool running_ = true;
  bool hasFrame_ = false;

  // the settings panel's window
  Window panel_ = 0;
  XImage* panelImage_ = nullptr;
  int panelW_ = 0, panelH_ = 0, panelX_ = 0, panelY_ = 0;
  bool panelGrabbed_ = false;
  double panelLeftAt_ = -1;
  bool panelPressed_ = false;

  // the hacker terminal's window
  Window overlay_ = 0;
  XImage* overlayImage_ = nullptr;
  int overlayW_ = 0, overlayH_ = 0, overlayX_ = 0, overlayY_ = 0;
};

}  // namespace gato
