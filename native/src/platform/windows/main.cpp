// Windows entry point: a layered (per-pixel alpha) topmost window and
// low-level keyboard/mouse hooks. No libraries beyond the Win32 API.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../app/cat_app.hpp"
#include "../../app/ini_settings_store.hpp"
#include "../../app/system.hpp"

using namespace gato;

namespace {

std::wstring widen(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

std::string narrow(const std::wstring& w) {
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

// ---------------------------------------------------------------- input

/** Windows scan codes (set 1) that differ from Linux evdev numbering */
int toEvdev(DWORD scan, bool extended) {
  if (extended) {
    static const std::map<DWORD, int> EXT = {
        {0x1C, 96},  {0x1D, 97},  {0x35, 98},  {0x37, 99},  {0x38, 100}, {0x45, 69},  {0x47, 102}, {0x48, 103}, {0x49, 104}, {0x4B, 105},
        {0x4D, 106}, {0x4F, 107}, {0x50, 108}, {0x51, 109}, {0x52, 110}, {0x53, 111}, {0x5B, 125}, {0x5C, 126}, {0x5D, 127},
    };
    auto it = EXT.find(scan);
    return it == EXT.end() ? 0 : it->second;
  }
  if (scan == 0x73) return 89;  // ABNT2 /? key
  if (scan == 0x7E) return 83;  // ABNT2 keypad separator
  return static_cast<int>(scan);
}

/** Global keyboard and mouse hooks. They run on the main thread's message loop. */
class HookInput : public InputSource {
 public:
  void start(Emit emit) override {
    emit_ = std::move(emit);
    self = this;
    keyboard_ = SetWindowsHookExW(WH_KEYBOARD_LL, onKey, GetModuleHandleW(nullptr), 0);
    mouse_ = SetWindowsHookExW(WH_MOUSE_LL, onMouse, GetModuleHandleW(nullptr), 0);
  }
  void stop() override {
    if (keyboard_) UnhookWindowsHookEx(keyboard_);
    if (mouse_) UnhookWindowsHookEx(mouse_);
    keyboard_ = mouse_ = nullptr;
  }

 private:
  static LRESULT CALLBACK onKey(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && self) {
      const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
      const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
      const int evdev = toEvdev(k->scanCode, (k->flags & LLKHF_EXTENDED) != 0);
      // held keys repeat: only the first press counts
      const bool fresh = down ? self->held_.insert(evdev).second : self->held_.erase(evdev) > 0;
      if (evdev > 0 && fresh) {
        RawInput in{RawInput::Kind::Key};
        in.code = evdev;
        in.down = down;
        self->emit_(in);
      }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
  }

  static LRESULT CALLBACK onMouse(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && self) {
      const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
      RawInput in{RawInput::Kind::Button};
      bool have = true;
      switch (wp) {
        case WM_LBUTTONDOWN: case WM_LBUTTONUP: in.which = MouseButton::Left; in.down = wp == WM_LBUTTONDOWN; break;
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: in.which = MouseButton::Right; in.down = wp == WM_RBUTTONDOWN; break;
        case WM_MBUTTONDOWN: case WM_MBUTTONUP: in.which = MouseButton::Middle; in.down = wp == WM_MBUTTONDOWN; break;
        case WM_MOUSEWHEEL:
          in.kind = RawInput::Kind::Wheel;
          in.direction = static_cast<short>(HIWORD(m->mouseData)) > 0 ? 1 : -1;
          break;
        case WM_MOUSEMOVE:
          in.kind = RawInput::Kind::Point;
          in.x = m->pt.x;
          in.y = m->pt.y;
          break;
        default: have = false;
      }
      if (have) self->emit_(in);
    }
    return CallNextHookEx(nullptr, code, wp, lp);
  }

  static inline HookInput* self = nullptr;
  Emit emit_;
  HHOOK keyboard_ = nullptr, mouse_ = nullptr;
  std::set<int> held_;
};

// ---------------------------------------------------------------- window

/** A second launch asks the running cat to come back */
constexpr UINT WM_CALL_BACK = WM_APP + 1;

class Win32Window : public CatWindow {
 public:
  bool create(HINSTANCE inst) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = L"GatoDeMesa";
    // the cat's face from the .rc: big for Alt+Tab, small for the title and the tray
    wc.hIcon = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    RegisterClassExW(&wc);
    registerPanel(inst);
    hwnd_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"GatoDeMesa", L"Gato de Mesa", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                            inst, this);
    return hwnd_ != nullptr;
  }
  void attach(CatApp* app) { app_ = app; }
  bool running() const { return running_; }

  void resize(int width, int height) override {
    w_ = width;
    h_ = height;
    if (dib_) DeleteObject(dib_);
    if (!memDC_) memDC_ = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w_;
    bi.bmiHeader.biHeight = -h_;  // top-down rows, like Image
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    dib_ = CreateDIBSection(memDC_, &bi, DIB_RGB_COLORS, &bits_, nullptr, 0);
    SelectObject(memDC_, dib_);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, w_, h_, SWP_NOMOVE | SWP_NOACTIVATE);
    if (!shown_) {
      ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
      shown_ = true;
    }
  }

  void move(int x, int y) override {
    x_ = x;
    y_ = y;
    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
  }

  Point position() override { return {static_cast<double>(x_), static_cast<double>(y_)}; }

  Rect desktop() override {
    return {static_cast<double>(GetSystemMetrics(SM_XVIRTUALSCREEN)), static_cast<double>(GetSystemMetrics(SM_YVIRTUALSCREEN)),
            static_cast<double>(GetSystemMetrics(SM_CXVIRTUALSCREEN)), static_cast<double>(GetSystemMetrics(SM_CYVIRTUALSCREEN))};
  }

  Rect workArea(Point around) override {
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromPoint({static_cast<LONG>(around.x), static_cast<LONG>(around.y)}, MONITOR_DEFAULTTOPRIMARY), &mi);
    const RECT& r = mi.rcWork;
    return {static_cast<double>(r.left), static_cast<double>(r.top), static_cast<double>(r.right - r.left), static_cast<double>(r.bottom - r.top)};
  }

  bool onScreen(Point p) override {
    return MonitorFromPoint({static_cast<LONG>(p.x), static_cast<LONG>(p.y)}, MONITOR_DEFAULTTONULL) != nullptr;
  }

  void present(const Image& frame) override {
    if (!bits_ || frame.w != w_ || frame.h != h_) return;
    // premultiplied BGRA is exactly what a layered window wants
    std::memcpy(bits_, frame.px.data(), frame.px.size() * 4);
    POINT src{0, 0}, dst{x_, y_};
    SIZE size{w_, h_};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screen = GetDC(nullptr);
    UpdateLayeredWindow(hwnd_, screen, &dst, &size, memDC_, &src, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
  }

  // ------------------------------------------------ settings panel: a second layered window beside the cat

  void showPanel(const Image& frame, int x, int y) override {
    if (!panel_) {
      panel_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"GatoDeMesaPanel", L"Gato de Mesa", WS_POPUP, x, y, frame.w, frame.h,
                               nullptr, nullptr, GetModuleHandleW(nullptr), this);
      if (!panel_) return;
      ShowWindow(panel_, SW_SHOW);
      // it takes the focus, so the site box gets the keys and a click elsewhere closes it, like a menu
      SetForegroundWindow(panel_);
      panelShownAt_ = monotonicMs();
      panelTracking_ = false;
    }
    if (panelW_ != frame.w || panelH_ != frame.h) {
      if (panelDib_) DeleteObject(panelDib_);
      if (!panelDC_) panelDC_ = CreateCompatibleDC(nullptr);
      BITMAPINFO bi{};
      bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bi.bmiHeader.biWidth = frame.w;
      bi.bmiHeader.biHeight = -frame.h;
      bi.bmiHeader.biPlanes = 1;
      bi.bmiHeader.biBitCount = 32;
      bi.bmiHeader.biCompression = BI_RGB;
      panelDib_ = CreateDIBSection(panelDC_, &bi, DIB_RGB_COLORS, &panelBits_, nullptr, 0);
      SelectObject(panelDC_, panelDib_);
      panelW_ = frame.w;
      panelH_ = frame.h;
    }
    if (!panelBits_) return;
    std::memcpy(panelBits_, frame.px.data(), frame.px.size() * 4);
    POINT src{0, 0}, dst{x, y};
    SIZE size{frame.w, frame.h};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screen = GetDC(nullptr);
    UpdateLayeredWindow(panel_, screen, &dst, &size, panelDC_, &src, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
  }

  void hidePanel() override {
    if (!panel_) return;
    HWND w = panel_;
    panel_ = nullptr;
    DestroyWindow(w);
    if (panelDib_) DeleteObject(panelDib_);
    panelDib_ = nullptr;
    panelBits_ = nullptr;
    panelW_ = panelH_ = 0;
  }

  double uiScale() override {
    using GetDpi = UINT(WINAPI*)(HWND);
    UINT dpi = 0;
    if (auto get = reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"))) dpi = get(hwnd_);
    if (!dpi) {
      HDC dc = GetDC(nullptr);
      dpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
      ReleaseDC(nullptr, dc);
    }
    return std::clamp(dpi / 96.0, 1.0, 3.0);
  }

  void showOverlay(const Image& frame, int x, int y) override {
    if (!overlay_) {
      // shown, never focused, and clicks go through it
      overlay_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"GatoDeMesaPanel", L"Gato de Mesa",
                                 WS_POPUP, x, y, frame.w, frame.h, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
      if (!overlay_) return;
      ShowWindow(overlay_, SW_SHOWNOACTIVATE);
    }
    if (overlayW_ != frame.w || overlayH_ != frame.h) {
      if (overlayDib_) DeleteObject(overlayDib_);
      if (!overlayDC_) overlayDC_ = CreateCompatibleDC(nullptr);
      BITMAPINFO bi{};
      bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
      bi.bmiHeader.biWidth = frame.w;
      bi.bmiHeader.biHeight = -frame.h;
      bi.bmiHeader.biPlanes = 1;
      bi.bmiHeader.biBitCount = 32;
      bi.bmiHeader.biCompression = BI_RGB;
      overlayDib_ = CreateDIBSection(overlayDC_, &bi, DIB_RGB_COLORS, &overlayBits_, nullptr, 0);
      SelectObject(overlayDC_, overlayDib_);
      overlayW_ = frame.w;
      overlayH_ = frame.h;
    }
    if (!overlayBits_) return;
    std::memcpy(overlayBits_, frame.px.data(), frame.px.size() * 4);
    POINT src{0, 0}, dst{x, y};
    SIZE size{frame.w, frame.h};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    HDC screen = GetDC(nullptr);
    UpdateLayeredWindow(overlay_, screen, &dst, &size, overlayDC_, &src, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screen);
  }

  void hideOverlay() override {
    if (!overlay_) return;
    DestroyWindow(overlay_);
    overlay_ = nullptr;
    if (overlayDib_) DeleteObject(overlayDib_);
    overlayDib_ = nullptr;
    overlayBits_ = nullptr;
    overlayW_ = overlayH_ = 0;
  }

  static void registerPanel(HINSTANCE inst) {
    WNDCLASSEXW wc{sizeof wc};
    wc.lpfnWndProc = panelProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"GatoDeMesaPanel";
    RegisterClassExW(&wc);
  }

  std::optional<Point> cursor() override {
    POINT p;
    if (!GetCursorPos(&p)) return std::nullopt;
    return Point{static_cast<double>(p.x), static_cast<double>(p.y)};
  }

  void quit() override { running_ = false; }

 private:
  static LRESULT CALLBACK proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self || !self->app_) return DefWindowProcW(hwnd, msg, wp, lp);
    const double x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp), now = monotonicMs();
    switch (msg) {
      case WM_LBUTTONDOWN:
        // a click on the cat closes the panel, like a click anywhere else
        self->app_->closePanel();
        SetCapture(hwnd);
        self->app_->pointerDown(MouseButton::Left, x, y, self->x_ + x, self->y_ + y, now);
        return 0;
      case WM_LBUTTONUP:
        ReleaseCapture();
        self->app_->pointerUp(MouseButton::Left, now);
        return 0;
      case WM_RBUTTONUP:
        self->app_->pointerDown(MouseButton::Right, x, y, self->x_ + x, self->y_ + y, now);
        return 0;
      case WM_MOUSEMOVE: self->app_->pointerMove(x, y, self->x_ + x, self->y_ + y, now); return 0;
      case WM_MOUSEACTIVATE: return MA_NOACTIVATE;  // clicking the cat never steals focus
      case WM_CALL_BACK: self->app_->callBack(); return 0;
      case WM_CLOSE: self->running_ = false; return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  static LRESULT CALLBACK panelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
    auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self || !self->app_ || hwnd != self->panel_) return DefWindowProcW(hwnd, msg, wp, lp);
    CatApp& app = *self->app_;
    const double x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp), now = monotonicMs();
    switch (msg) {
      case WM_MOUSEMOVE:
        if (!self->panelTracking_) {
          TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, hwnd, 0};
          self->panelTracking_ = TrackMouseEvent(&t);
        }
        app.panelPointerMove(x, y);
        return 0;
      case WM_MOUSELEAVE:
        self->panelTracking_ = false;
        app.panelPointerLeave();
        return 0;
      case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        app.panelPointerDown(x, y, now);
        return 0;
      case WM_LBUTTONUP:
        ReleaseCapture();
        app.panelPointerUp(x, y, now);
        return 0;
      case WM_MOUSEWHEEL: app.panelWheel(GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1); return 0;
      case WM_KEYDOWN: {
        std::optional<PanelKey> key;
        switch (wp) {
          case VK_ESCAPE: key = PanelKey::Escape; break;
          case VK_RETURN: key = PanelKey::Enter; break;
          case VK_BACK: key = PanelKey::Backspace; break;
          case VK_DELETE: key = PanelKey::Delete; break;
          case VK_LEFT: key = PanelKey::Left; break;
          case VK_RIGHT: key = PanelKey::Right; break;
          case VK_HOME: key = PanelKey::Home; break;
          case VK_END: key = PanelKey::End; break;
          case VK_TAB: key = PanelKey::Tab; break;
        }
        if (key) app.panelKey(*key, now);
        return 0;
      }
      case WM_CHAR:
        if (wp >= 32 && wp != 127) {
          const wchar_t ch[2] = {static_cast<wchar_t>(wp), 0};
          app.panelText(narrow(ch), now);
        }
        return 0;
      case WM_ACTIVATE:
        // like a menu: clicking anywhere else closes it (a blur right as it appears is ignored)
        if (LOWORD(wp) == WA_INACTIVE && now - self->panelShownAt_ > 400) app.closePanel();
        return 0;
      case WM_CLOSE: app.closePanel(); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
  }

  HWND overlay_ = nullptr;
  HDC overlayDC_ = nullptr;
  HBITMAP overlayDib_ = nullptr;
  void* overlayBits_ = nullptr;
  int overlayW_ = 0, overlayH_ = 0;

  HWND panel_ = nullptr;
  HDC panelDC_ = nullptr;
  HBITMAP panelDib_ = nullptr;
  void* panelBits_ = nullptr;
  int panelW_ = 0, panelH_ = 0;
  double panelShownAt_ = 0;
  bool panelTracking_ = false;

  HWND hwnd_ = nullptr;
  HDC memDC_ = nullptr;
  HBITMAP dib_ = nullptr;
  void* bits_ = nullptr;
  int w_ = 1, h_ = 1, x_ = 0, y_ = 0;
  bool shown_ = false, running_ = true;
  CatApp* app_ = nullptr;
};

std::string exeDir() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  return narrow(std::filesystem::path(path).parent_path().wstring());
}

std::string settingsFile() {
  wchar_t appdata[MAX_PATH];
  const DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
  const std::filesystem::path base = n > 0 && n < MAX_PATH ? std::filesystem::path(appdata) : std::filesystem::path(exeDir());
  return narrow((base / L"GatoDeMesa" / L"settings.ini").wstring());
}

/** Window and pointer coordinates in real pixels on every monitor */
void beDpiAware() {
  using SetContext = BOOL(WINAPI*)(HANDLE);
  if (auto set = reinterpret_cast<SetContext>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext"))) {
    if (set(reinterpret_cast<HANDLE>(-4))) return;  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
  }
  SetProcessDPIAware();
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
  // --instalar: the browser extension's installer page; served by the cat, so a running one is used
  const bool installer = cmdLine && wcsstr(cmdLine, L"--instalar") != nullptr;
  // one cat at a time: a second launch just quits
  CreateMutexW(nullptr, TRUE, L"GatoDeMesa.SingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    if (installer) openWithSystem("http://127.0.0.1:" + std::to_string(FOCUS_BRIDGE_PORT) + "/instalar");
    // otherwise the running cat comes back to the monitor the pointer is on
    else if (HWND running = FindWindowW(L"GatoDeMesa", nullptr)) PostMessageW(running, WM_CALL_BACK, 0, 0);
    return 0;
  }
  beDpiAware();

  Win32Window window;
  if (!window.create(inst)) return 1;
  HookInput input;
  IniSettingsStore store(settingsFile());
  CatApp app(exeDir() + "/assets", store, input, window);
  window.attach(&app);
  app.start(monotonicMs());
  if (installer) app.openInstaller();

  // a precise timer, so 60 fps frames are not rounded to the 15.6 ms system tick
  HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /* CREATE_WAITABLE_TIMER_HIGH_RESOLUTION */, TIMER_ALL_ACCESS);
  if (!timer) timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);

  MSG msg;
  while (window.running()) {
    const double wait = app.tick(monotonicMs());
    LARGE_INTEGER due;
    due.QuadPart = -static_cast<LONGLONG>(wait * 10000);  // 100 ns units, relative
    SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
    MsgWaitForMultipleObjectsEx(1, &timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) window.quit();
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
  }
  app.stop();
  CloseHandle(timer);
  return 0;
}
