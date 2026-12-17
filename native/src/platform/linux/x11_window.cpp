#include "x11_window.hpp"

#include <X11/Xatom.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>
#include <sys/ipc.h>
#include <sys/shm.h>

#include <algorithm>
#include <cstring>

#include "../../app/cat_app.hpp"

namespace gato {
namespace {

Atom atom(Display* d, const char* name) { return XInternAtom(d, name, False); }

/** Asks the window manager to add (1) or remove (0) a _NET_WM_STATE */
void netState(Display* d, Window root, Window w, const char* state, long add) {
  XEvent e{};
  e.xclient.type = ClientMessage;
  e.xclient.window = w;
  e.xclient.message_type = atom(d, "_NET_WM_STATE");
  e.xclient.format = 32;
  e.xclient.data.l[0] = add;
  e.xclient.data.l[1] = static_cast<long>(atom(d, state));
  e.xclient.data.l[3] = 1;
  XSendEvent(d, root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}

XImage* plainImage(Display* d, Visual* v, int w, int h) {
  char* data = static_cast<char*>(std::calloc(static_cast<size_t>(w) * h, 4));
  if (!data) return nullptr;
  XImage* img = XCreateImage(d, v, 32, ZPixmap, 0, data, w, h, 32, 0);
  if (!img) std::free(data);
  return img;
}

void copyInto(XImage* img, const Image& frame) {
  for (int y = 0; y < frame.h && y < img->height; y++)
    std::memcpy(img->data + static_cast<size_t>(y) * img->bytes_per_line, &frame.px[static_cast<size_t>(y) * frame.w],
                static_cast<size_t>(std::min(frame.w, img->width)) * 4);
}

/** Same as the cat's hold, plus a margin: the pointer is never kept longer than this, whatever happens */
constexpr double MAX_GRAB_MS = 4200;

}  // namespace

// ---------------------------------------------------------------- window

/** The cat's face as the window icon (task switcher, panels), at 64 and 32 px: _NET_WM_ICON wants plain ARGB in longs */
static void setIcon(Display* dpy, Window win, const std::string& png) {
  const Image full = loadPng(png);
  if (full.w <= 0 || full.h <= 0) return;
  std::vector<unsigned long> data;
  for (int size : {64, 32}) {
    data.push_back(static_cast<unsigned long>(size));
    data.push_back(static_cast<unsigned long>(size));
    for (int y = 0; y < size; y++)
      for (int x = 0; x < size; x++) {
        // a box average over the source pixels this one covers
        const int x0 = x * full.w / size, x1 = std::max(x0 + 1, (x + 1) * full.w / size);
        const int y0 = y * full.h / size, y1 = std::max(y0 + 1, (y + 1) * full.h / size);
        double a = 0, r = 0, g = 0, b = 0;
        for (int sy = y0; sy < y1; sy++)
          for (int sx = x0; sx < x1; sx++) {
            const uint32_t p = full.px[static_cast<size_t>(sy) * full.w + sx];
            a += p >> 24, r += (p >> 16) & 255, g += (p >> 8) & 255, b += p & 255;
          }
        const double n = (x1 - x0) * (y1 - y0);
        a /= n, r /= n, g /= n, b /= n;
        // the frame is premultiplied; the icon is not
        const auto un = [&](double c) { return static_cast<unsigned long>(a > 0 ? std::min(255.0, c * 255 / a) : 0); };
        data.push_back((static_cast<unsigned long>(a) << 24) | (un(r) << 16) | (un(g) << 8) | un(b));
      }
  }
  XChangeProperty(dpy, win, XInternAtom(dpy, "_NET_WM_ICON", False), XA_CARDINAL, 32, PropModeReplace,
                  reinterpret_cast<const unsigned char*>(data.data()), static_cast<int>(data.size()));
}

X11Window::X11Window(const std::string& assetDir) {
  dpy_ = XOpenDisplay(nullptr);
  if (!dpy_) return;
  screen_ = DefaultScreen(dpy_);
  root_ = RootWindow(dpy_, screen_);
  XVisualInfo vi;
  if (!XMatchVisualInfo(dpy_, screen_, 32, TrueColor, &vi)) return;  // no transparency available
  visual_ = vi.visual;
  cmap_ = XCreateColormap(dpy_, root_, visual_, AllocNone);

  XSetWindowAttributes a{};
  a.colormap = cmap_;
  a.border_pixel = 0;
  a.background_pixel = 0;
  a.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | StructureNotifyMask;
  win_ = XCreateWindow(dpy_, root_, 0, 0, w_, h_, 0, 32, InputOutput, visual_, CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &a);

  XStoreName(dpy_, win_, "Gato de Mesa");
  XClassHint cls{const_cast<char*>("gato-de-mesa"), const_cast<char*>("Gato de Mesa")};
  XSetClassHint(dpy_, win_, &cls);
  setIcon(dpy_, win_, assetDir + "/web/gato.png");
  // no title bar or border
  const long motif[5] = {2, 0, 0, 0, 0};
  XChangeProperty(dpy_, win_, atom(dpy_, "_MOTIF_WM_HINTS"), atom(dpy_, "_MOTIF_WM_HINTS"), 32, PropModeReplace,
                  reinterpret_cast<const unsigned char*>(motif), 5);
  // above other windows, on every workspace, out of the taskbar
  const Atom states[4] = {atom(dpy_, "_NET_WM_STATE_ABOVE"), atom(dpy_, "_NET_WM_STATE_STICKY"), atom(dpy_, "_NET_WM_STATE_SKIP_TASKBAR"),
                          atom(dpy_, "_NET_WM_STATE_SKIP_PAGER")};
  XChangeProperty(dpy_, win_, atom(dpy_, "_NET_WM_STATE"), XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(states), 4);
  const Atom utility = atom(dpy_, "_NET_WM_WINDOW_TYPE_UTILITY");
  XChangeProperty(dpy_, win_, atom(dpy_, "_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&utility), 1);

  gc_ = XCreateGC(dpy_, win_, 0, nullptr);
  int major, minor;
  Bool pixmaps;
  useShm_ = XShmQueryVersion(dpy_, &major, &minor, &pixmaps);
}

X11Window::~X11Window() {
  if (dpy_) holdPointer(false);
  if (dpy_ && blankCursor_) XFreeCursor(dpy_, blankCursor_);
  if (dpy_) hidePanel();
  if (dpy_) hideOverlay();
  destroyImage();
  if (dpy_) {
    if (gc_) XFreeGC(dpy_, gc_);
    if (win_) XDestroyWindow(dpy_, win_);
    if (cmap_) XFreeColormap(dpy_, cmap_);
    XCloseDisplay(dpy_);
  }
}

void X11Window::setFixedSize() {
  XSizeHints* hints = XAllocSizeHints();
  hints->flags = PMinSize | PMaxSize | USPosition | PPosition;
  hints->min_width = hints->max_width = w_;
  hints->min_height = hints->max_height = h_;
  hints->x = x_;
  hints->y = y_;
  XSetWMNormalHints(dpy_, win_, hints);
  XFree(hints);
}

void X11Window::resize(int width, int height) {
  const bool first = !hasFrame_ && image_ == nullptr;
  w_ = width;
  h_ = height;
  setFixedSize();
  XResizeWindow(dpy_, win_, w_, h_);
  destroyImage();
  createImage();
  if (first) {
    XMapWindow(dpy_, win_);
    // some window managers only honour these once the window is mapped
    netState(dpy_, root_, win_, "_NET_WM_STATE_ABOVE", 1);
    netState(dpy_, root_, win_, "_NET_WM_STATE_SKIP_TASKBAR", 1);
  }
  XFlush(dpy_);
}

void X11Window::move(int x, int y) {
  x_ = x;
  y_ = y;
  XMoveWindow(dpy_, win_, x, y);
  XFlush(dpy_);
}

void X11Window::refreshPosition() {
  int x, y;
  Window child;
  if (XTranslateCoordinates(dpy_, win_, root_, 0, 0, &x, &y, &child)) {
    x_ = x;
    y_ = y;
  }
}

Rect X11Window::desktop() { return {0, 0, static_cast<double>(DisplayWidth(dpy_, screen_)), static_cast<double>(DisplayHeight(dpy_, screen_))}; }

Rect X11Window::workArea(Point) {
  Atom type;
  int format;
  unsigned long count, after;
  unsigned char* data = nullptr;
  Rect area = desktop();
  if (XGetWindowProperty(dpy_, root_, atom(dpy_, "_NET_WORKAREA"), 0, 4, False, XA_CARDINAL, &type, &format, &count, &after, &data) == Success &&
      data && count >= 4) {
    const long* v = reinterpret_cast<const long*>(data);
    area = {static_cast<double>(v[0]), static_cast<double>(v[1]), static_cast<double>(v[2]), static_cast<double>(v[3])};
  }
  if (data) XFree(data);
  return area;
}

void X11Window::createImage() {
  if (useShm_) {
    image_ = XShmCreateImage(dpy_, visual_, 32, ZPixmap, nullptr, &shm_, w_, h_);
    if (image_) {
      shm_.shmid = shmget(IPC_PRIVATE, static_cast<size_t>(image_->bytes_per_line) * image_->height, IPC_CREAT | 0600);
      if (shm_.shmid >= 0) {
        void* addr = shmat(shm_.shmid, nullptr, 0);
        if (addr != reinterpret_cast<void*>(-1)) {
          shm_.shmaddr = image_->data = static_cast<char*>(addr);
          shm_.readOnly = False;
          if (XShmAttach(dpy_, &shm_)) {
            XSync(dpy_, False);
            shmctl(shm_.shmid, IPC_RMID, nullptr);  // freed once both sides detach
            return;
          }
          shmdt(addr);
        }
        shmctl(shm_.shmid, IPC_RMID, nullptr);
      }
      image_->data = nullptr;
      XDestroyImage(image_);
      image_ = nullptr;
    }
    useShm_ = false;
  }
  image_ = plainImage(dpy_, visual_, w_, h_);
}

void X11Window::destroyImage() {
  if (!image_) return;
  if (useShm_) {
    XShmDetach(dpy_, &shm_);
    XSync(dpy_, False);
    image_->data = nullptr;
    XDestroyImage(image_);
    shmdt(shm_.shmaddr);
  } else {
    XDestroyImage(image_);
  }
  image_ = nullptr;
}

void X11Window::put() {
  if (!image_) return;
  if (useShm_) XShmPutImage(dpy_, win_, gc_, image_, 0, 0, 0, 0, w_, h_, False);
  else XPutImage(dpy_, win_, gc_, image_, 0, 0, 0, 0, w_, h_);
  XFlush(dpy_);
}

void X11Window::present(const Image& frame) {
  if (!image_ || frame.w != w_ || frame.h != h_) return;
  copyInto(image_, frame);
  hasFrame_ = true;
  put();
}

// ---------------------------------------------------------------- settings panel

void X11Window::showPanel(const Image& frame, int x, int y) {
  if (!panel_) {
    XSetWindowAttributes a{};
    a.colormap = cmap_;
    a.border_pixel = 0;
    a.background_pixel = 0;
    a.override_redirect = True;
    a.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask | KeyPressMask;
    panel_ = XCreateWindow(dpy_, root_, x, y, frame.w, frame.h, 0, 32, InputOutput, visual_,
                           CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &a);
    const Atom type = atom(dpy_, "_NET_WM_WINDOW_TYPE_POPUP_MENU");
    XChangeProperty(dpy_, panel_, atom(dpy_, "_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&type), 1);
    XStoreName(dpy_, panel_, "Gato de Mesa");
    XMapRaised(dpy_, panel_);
    panelW_ = frame.w, panelH_ = frame.h, panelX_ = x, panelY_ = y;
    panelLeftAt_ = -1;
    panelPressed_ = false;
    // like a menu: a click anywhere else closes it, and the site box gets the keys
    XSync(dpy_, False);
    panelGrabbed_ = XGrabPointer(dpy_, panel_, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask | EnterWindowMask | LeaveWindowMask,
                                 GrabModeAsync, GrabModeAsync, 0L, 0L, CurrentTime) == GrabSuccess;
    XGrabKeyboard(dpy_, panel_, True, GrabModeAsync, GrabModeAsync, CurrentTime);
  } else if (frame.w != panelW_ || frame.h != panelH_ || x != panelX_ || y != panelY_) {
    panelW_ = frame.w, panelH_ = frame.h, panelX_ = x, panelY_ = y;
    XMoveResizeWindow(dpy_, panel_, x, y, frame.w, frame.h);
  }
  if (!panelImage_ || panelImage_->width != frame.w || panelImage_->height != frame.h) {
    if (panelImage_) XDestroyImage(panelImage_);
    panelImage_ = plainImage(dpy_, visual_, frame.w, frame.h);
  }
  copyInto(panelImage_, frame);
  XPutImage(dpy_, panel_, gc_, panelImage_, 0, 0, 0, 0, frame.w, frame.h);
  XFlush(dpy_);
}

void X11Window::hidePanel() {
  if (!panel_) return;
  XUngrabPointer(dpy_, CurrentTime);
  XUngrabKeyboard(dpy_, CurrentTime);
  XDestroyWindow(dpy_, panel_);
  panel_ = 0;
  if (panelImage_) XDestroyImage(panelImage_);
  panelImage_ = nullptr;
  XFlush(dpy_);
}

void X11Window::showOverlay(const Image& frame, int x, int y) {
  if (!overlay_) {
    XSetWindowAttributes a{};
    a.colormap = cmap_;
    a.border_pixel = 0;
    a.background_pixel = 0;
    a.override_redirect = True;
    a.event_mask = ExposureMask;
    overlay_ = XCreateWindow(dpy_, root_, x, y, frame.w, frame.h, 0, 32, InputOutput, visual_,
                             CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWEventMask, &a);
    const Atom type = atom(dpy_, "_NET_WM_WINDOW_TYPE_NOTIFICATION");
    XChangeProperty(dpy_, overlay_, atom(dpy_, "_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(&type), 1);
    // an empty input shape: clicks fall through to whatever is below
    XShapeCombineRectangles(dpy_, overlay_, ShapeInput, 0, 0, nullptr, 0, ShapeSet, Unsorted);
    XMapRaised(dpy_, overlay_);
    overlayW_ = frame.w, overlayH_ = frame.h, overlayX_ = x, overlayY_ = y;
  } else if (frame.w != overlayW_ || frame.h != overlayH_ || x != overlayX_ || y != overlayY_) {
    overlayW_ = frame.w, overlayH_ = frame.h, overlayX_ = x, overlayY_ = y;
    XMoveResizeWindow(dpy_, overlay_, x, y, frame.w, frame.h);
  }
  if (!overlayImage_ || overlayImage_->width != frame.w || overlayImage_->height != frame.h) {
    if (overlayImage_) XDestroyImage(overlayImage_);
    overlayImage_ = plainImage(dpy_, visual_, frame.w, frame.h);
  }
  copyInto(overlayImage_, frame);
  XPutImage(dpy_, overlay_, gc_, overlayImage_, 0, 0, 0, 0, frame.w, frame.h);
  XFlush(dpy_);
}

void X11Window::hideOverlay() {
  if (!overlay_) return;
  XDestroyWindow(dpy_, overlay_);
  overlay_ = 0;
  if (overlayImage_) XDestroyImage(overlayImage_);
  overlayImage_ = nullptr;
  XFlush(dpy_);
}

double X11Window::uiScale() {
  // KDE and GNOME publish their scale to X11 apps as Xft.dpi (96 per 1x)
  double scale = 1;
  if (const char* rms = XResourceManagerString(dpy_)) {
    const std::string db(rms);
    const auto at = db.find("Xft.dpi:");
    if (at != std::string::npos) scale = std::atof(db.c_str() + at + 8) / 96;
  }
  if (const char* env = std::getenv("GATO_SCALE")) scale = std::atof(env);
  return std::clamp(std::round(scale * 4) / 4, 1.0, 3.0);
}

void X11Window::tick(CatApp& app, double nowMs) {
  if (panel_ && !app.panelOpen()) hidePanel();
  if (panel_ && !panelGrabbed_ && panelLeftAt_ >= 0 && nowMs - panelLeftAt_ > 3000 && !app.panelWantsKeyboard()) app.closePanel();
}

std::optional<Point> X11Window::cursor() {
  Window r, child;
  int rx, ry, wx, wy;
  unsigned mask;
  if (!XQueryPointer(dpy_, root_, &r, &child, &rx, &ry, &wx, &wy, &mask)) return std::nullopt;
  return Point{static_cast<double>(rx), static_cast<double>(ry)};
}

void X11Window::holdPointer(bool hold) {
  if (!hold) {
    if (!grabLayer_) return;
    XUngrabPointer(dpy_, CurrentTime);
    XDestroyWindow(dpy_, grabLayer_);
    grabLayer_ = 0;
    XFlush(dpy_);
    return;
  }
  if (grabLayer_ || panel_) return;
  if (!blankCursor_) {
    static const char empty[1] = {0};
    const Pixmap bits = XCreateBitmapFromData(dpy_, root_, empty, 1, 1);
    XColor black{};
    blankCursor_ = XCreatePixmapCursor(dpy_, bits, bits, &black, &black, 0, 0);
    XFreePixmap(dpy_, bits);
  }
  // a clear layer over every screen: almost transparent, since fully clear windows let clicks fall through on some systems
  XSetWindowAttributes a{};
  a.colormap = cmap_;
  a.border_pixel = 0;
  a.background_pixel = 0x01000000;
  a.override_redirect = True;
  a.cursor = blankCursor_;
  a.event_mask = ButtonPressMask | ButtonReleaseMask | PointerMotionMask;
  const Rect d = desktop();
  grabLayer_ = XCreateWindow(dpy_, root_, 0, 0, static_cast<unsigned>(d.width), static_cast<unsigned>(d.height), 0, 32, InputOutput, visual_,
                             CWColormap | CWBorderPixel | CWBackPixel | CWOverrideRedirect | CWCursor | CWEventMask, &a);
  XMapRaised(dpy_, grabLayer_);
  // where X11 allows it, also hold the pointer itself; never the keyboard: any key press lets go
  XGrabPointer(dpy_, grabLayer_, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, 0L,
               blankCursor_, CurrentTime);
  grabbedAt_ = monotonicMs();
  XFlush(dpy_);
}

bool X11Window::handlePanel(CatApp& app, const XEvent& e, double nowMs) {
  const bool mine = e.xany.window == panel_;
  const bool inside = [&] {
    if (e.type == ButtonPress || e.type == ButtonRelease) return mine && e.xbutton.x >= 0 && e.xbutton.y >= 0 && e.xbutton.x < panelW_ && e.xbutton.y < panelH_;
    return mine;
  }();
  switch (e.type) {
    case Expose:
      if (!mine) return false;
      if (panelImage_) XPutImage(dpy_, panel_, gc_, panelImage_, 0, 0, 0, 0, panelW_, panelH_);
      return true;
    case KeyPress: {
      char buf[16] = {};
      KeySym ks = 0;
      const int n = XLookupString(const_cast<XKeyEvent*>(&e.xkey), buf, sizeof buf - 1, &ks, nullptr);
      std::optional<PanelKey> key;
      switch (ks) {
        case XK_Escape: key = PanelKey::Escape; break;
        case XK_Return: case XK_KP_Enter: key = PanelKey::Enter; break;
        case XK_BackSpace: key = PanelKey::Backspace; break;
        case XK_Delete: case XK_KP_Delete: key = PanelKey::Delete; break;
        case XK_Left: case XK_KP_Left: key = PanelKey::Left; break;
        case XK_Right: case XK_KP_Right: key = PanelKey::Right; break;
        case XK_Home: case XK_KP_Home: key = PanelKey::Home; break;
        case XK_End: case XK_KP_End: key = PanelKey::End; break;
        case XK_Tab: key = PanelKey::Tab; break;
      }
      if (key) app.panelKey(*key, nowMs);
      else if (n > 0 && !(e.xkey.state & ControlMask)) app.panelText(std::string(buf, n), nowMs);
      return true;
    }
    case EnterNotify:
      if (mine) panelLeftAt_ = -1;
      return mine;
    case LeaveNotify:
      if (!mine) return false;
      panelLeftAt_ = nowMs;
      if (!panelPressed_) app.panelPointerLeave();
      return true;
    case MotionNotify:
      if (!mine) return false;
      app.panelPointerMove(e.xmotion.x, e.xmotion.y);
      return true;
    case ButtonPress:
      if (e.xbutton.button == 4 || e.xbutton.button == 5) {
        if (inside) app.panelWheel(e.xbutton.button == 4 ? -1 : 1);
        return mine;
      }
      if (inside) {
        if (e.xbutton.button == 1) {
          panelPressed_ = true;
          app.panelPointerDown(e.xbutton.x, e.xbutton.y, nowMs);
        }
        return true;
      }
      // a click anywhere else closes it, like a menu; a right click on the cat only closes it
      app.closePanel();
      return e.xany.window != win_ || e.xbutton.button == 3;
    case ButtonRelease:
      if (!mine) return false;
      if (e.xbutton.button == 1 && panelPressed_) {
        panelPressed_ = false;
        app.panelPointerUp(e.xbutton.x, e.xbutton.y, nowMs);
      }
      return true;
  }
  return false;
}

void X11Window::processEvents(CatApp& app, double nowMs) {
  // it always lets go on its own
  if (grabLayer_ && nowMs - grabbedAt_ > MAX_GRAB_MS) holdPointer(false);
  while (XPending(dpy_)) {
    XEvent e;
    XNextEvent(dpy_, &e);
    if (panel_ && handlePanel(app, e, nowMs)) continue;
    if (e.xany.window != win_) continue;
    auto button = [](unsigned b) { return b == 1 ? MouseButton::Left : b == 3 ? MouseButton::Right : MouseButton::Middle; };
    switch (e.type) {
      case Expose:
        if (hasFrame_) put();
        break;
      case ConfigureNotify: refreshPosition(); break;
      case ButtonPress:
        if (e.xbutton.button <= 3) app.pointerDown(button(e.xbutton.button), e.xbutton.x, e.xbutton.y, e.xbutton.x_root, e.xbutton.y_root, nowMs);
        break;
      case ButtonRelease:
        if (e.xbutton.button <= 3) app.pointerUp(button(e.xbutton.button), nowMs);
        break;
      case MotionNotify: app.pointerMove(e.xmotion.x, e.xmotion.y, e.xmotion.x_root, e.xmotion.y_root, nowMs); break;
    }
  }
}

}  // namespace gato
