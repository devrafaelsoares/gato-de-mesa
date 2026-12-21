#include "cat_app.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <random>

#include "../core/catalog.hpp"

namespace gato {
namespace {

// A click is not a drag: the cat is only "picked up" once the pointer really moves
constexpr double PICK_UP_PX = 5;
constexpr double CURSOR_POLL_MS = 120;
// asleep, a late look at the cursor costs nothing: it only wakes the program less often on a weak PC
constexpr double CURSOR_POLL_ASLEEP_MS = 500;
// Frames per second the cat needs: smooth while active, slow while resting
constexpr double BUSY_MS = 1000.0 / 60, IDLE_MS = 1000.0 / 10, ASLEEP_MS = 1000.0 / 6;
// falling snow needs a few more frames than a resting cat
constexpr double FESTIVE_MS = 1000.0 / 24;
constexpr uint32_t GREEN_SCREEN = 0xff00b140;

double random01() {
  static std::mt19937 rng{std::random_device{}()};
  return std::uniform_real_distribution<double>(0, 1)(rng);
}

}  // namespace

/** Today's month (1..12) and day, local time */
static std::pair<int, int> monthDay() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  return {local.tm_mon + 1, local.tm_mday};
}

double monotonicMs() {
  using namespace std::chrono;
  return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

CatApp::CatApp(std::string assetDir, SettingsStore& store, InputSource& input, CatWindow& window)
    : assetDir_(assetDir),
      store_(store),
      window_(window),
      brain_(monotonicMs, random01),
      renderer_(assetDir),
      relay_(
          input,
          [this] {
            const Point p = window_.position();
            const auto [w, h] = size();
            return Rect{p.x, p.y, static_cast<double>(w), static_cast<double>(h)};
          },
          [this] { return window_.desktop(); },
          // while the show runs the cat does only its own thing: the user's keys and mouse don't reach it
          [this](const CatInput& in) {
            if (!hacker_.busy(now_)) onInput(in);
          },
          [this](const Devices& d) {
            renderer_.showDevices(d);
            wake();
          }),
      hacker_(assetDir, HackerTerminal::Host{[this](const CatInput& in) { onInput(in); }, window,
                                             [this] {
                                               const Point p = window_.position();
                                               const auto [w, h] = size();
                                               return Rect{p.x, p.y, static_cast<double>(w), static_cast<double>(h)};
                                             }}),
      study_(Study::Host{[this]() -> const Settings& { return settings_; }, [this](const Settings& s) { apply(s); },
                         [this](const CatInput& in) { onInput(in); }, assetDir,
                         [this](const Target& site, CloseMode mode, std::function<void()> onClose) {
                           return hacker_.play(site, mode, std::move(onClose), now_);
                         },
                         [this] { return hacker_.busy(now_); }, [this] { return panel_.isOpen() && panel_.wantsKeyboard(); }}),
      updater_(loadConfig(assetDir)),
      panel_(assetDir) {}

std::pair<int, int> CatApp::size() const {
  const int w = widthFor(settings_.size);
  return {w, static_cast<int>(std::lround(w * ASPECT))};
}

void CatApp::start(double nowMs) {
  now_ = nowMs;
  settings_ = store_.load();
  const auto [w, h] = size();
  renderer_.setup(resolveSkin(settings_), w);
  renderer_.setDesk(settings_.keyboardColor, settings_.mouseColor, settings_.greenScreen ? GREEN_SCREEN : 0);
  window_.resize(w, h);
  // the saved place only if the cat would still be seen there: a monitor that was unplugged would leave it
  // off screen, and with no taskbar button it could then be neither reached nor closed
  if (settings_.position && window_.onScreen({settings_.position->first + w / 2.0, settings_.position->second + h / 2.0})) {
    window_.move(settings_.position->first, settings_.position->second);
  } else {
    const Point at = homeSpot();
    window_.move(static_cast<int>(at.x), static_cast<int>(at.y));
  }
  refreshTheme();
  relay_.start(nowMs);
  study_.start();
}

void CatApp::stop() {
  if (holdingPointer_) window_.holdPointer(false);
  holdingPointer_ = false;
  relay_.stop();
  study_.stop();
  hacker_.stop();
  closePanel();
}

/** "Automático" turns Christmas on and off by itself, even if the app never restarts */
void CatApp::refreshTheme() {
  const auto [month, day] = monthDay();
  renderer_.setTheme(activeTheme(settings_.theme, month, day));
  nextThemeCheck_ = now_ + 60000;
}

void CatApp::apply(const Settings& next) {
  const bool resized = next.size != settings_.size;
  const Settings before = settings_;
  settings_ = next;
  store_.save(settings_);
  const auto [w, h] = size();
  renderer_.setup(resolveSkin(settings_), w);
  renderer_.setDesk(settings_.keyboardColor, settings_.mouseColor, settings_.greenScreen ? GREEN_SCREEN : 0);
  if (resized) window_.resize(w, h);
  refreshTheme();
  study_.settingsChanged(before);
  if (panel_.isOpen()) panel_.setModel(panelModel());
  wake();
}

Point CatApp::homeSpot() {
  const auto [w, h] = size();
  const Rect work = window_.workArea(window_.cursor().value_or(Point{0, 0}));
  return {work.x + work.width - w - 40, work.y + work.height - h - 20};
}

void CatApp::callBack() {
  closePanel();
  const Point at = homeSpot();
  const int x = static_cast<int>(at.x), y = static_cast<int>(at.y);
  window_.move(x, y);
  Settings next = settings_;
  next.position = {{x, y}};
  apply(next);
}

// ---------------------------------------------------------------- settings panel

PanelModel CatApp::panelModel() const {
  return {settings_, relay_.devices(), study_.statusLine(), study_.closedToday(),
          study_.extensionConnected(), study_.keyControlAvailable(), updater_.snapshot()};
}

void CatApp::togglePanel() {
  if (panel_.isOpen()) return closePanel();
  PanelHandlers on;
  on.update = [this](const Settings& s) { apply(s); };
  on.study = [this](int minutes) {
    study_.startStudy(minutes);
    panel_.setModel(panelModel());
  };
  on.installer = [this] {
    closePanel();
    study_.openInstaller();
  };
  on.quit = [this] {
    closePanel();
    window_.quit();
  };
  on.close = [this] { closePanel(); };
  on.keyControl = [this] { study_.toggleKeyControl(); };
  on.checkUpdate = [this] { updater_.check(true); panel_.setModel(panelModel()); };
  on.installUpdate = [this] { updater_.downloadAndInstall(); panel_.setModel(panelModel()); };
  on.openRelease = [this] { updater_.openReleasePage(); };
  const double scale = window_.uiScale();
  const auto [w, h] = size();
  const Point at = window_.position();
  const Rect work = window_.workArea({at.x + w / 2.0, at.y + h / 2.0});
  panel_.setMaxHeight(static_cast<int>(std::max(240.0, work.height - 16)));
  panel_.open(panelModel(), on, scale);
  // beside the cat, on whichever side has room, bottom-aligned with it (src/main/menuWindow.ts)
  const int pw = panel_.width(), gap = static_cast<int>(std::lround(8 * scale));
  const bool left = at.x - pw - gap >= work.x;
  panelX_ = static_cast<int>(left ? at.x - pw - gap : std::min(at.x + w + gap, work.x + work.width - pw));
  panelBottom_ = static_cast<int>(std::min(at.y + h, work.y + work.height - 8));
  nextPanelModel_ = now_ + 1000;
  showPanel(now_);
}

void CatApp::showPanel(double nowMs) {
  static Image img;
  panel_.render(img, nowMs);
  // it grows and shrinks with its tab, keeping its bottom edge
  const Point at = window_.position();
  const Rect work = window_.workArea({at.x, at.y});
  panelY_ = static_cast<int>(std::max(work.y + 8, static_cast<double>(panelBottom_ - img.h)));
  window_.showPanel(img, panelX_, panelY_);
}

void CatApp::closePanel() {
  if (!panel_.isOpen()) return;
  panel_.close();
  window_.hidePanel();
}

void CatApp::panelPointerMove(double x, double y) { panel_.pointerMove(x, y); }
void CatApp::panelPointerLeave() { panel_.pointerLeave(); }
void CatApp::panelPointerDown(double x, double y, double nowMs) { panel_.pointerDown(x, y, nowMs); }
void CatApp::panelPointerUp(double x, double y, double nowMs) { panel_.pointerUp(x, y, nowMs); }
void CatApp::panelWheel(int direction) { panel_.wheel(direction); }
void CatApp::panelText(const std::string& utf8, double nowMs) { panel_.text(utf8, nowMs); }
void CatApp::panelKey(PanelKey key, double nowMs) { panel_.key(key, nowMs); }

void CatApp::onInput(const CatInput& input) {
  // any key lets go of a held cursor at once
  if (input.type == CatInput::Type::Key && input.down && holdingPointer_) {
    holdingPointer_ = false;
    window_.holdPointer(false);
  }
  if (auto bubble = brain_.handle(input); bubble && !settings_.privacy) renderer_.bubble(*bubble, now_);
  wake();
}

void CatApp::pointerDown(MouseButton button, double, double, double screenX, double screenY, double nowMs) {
  now_ = nowMs;
  if (button == MouseButton::Left) {
    drag_ = Drag{screenX, screenY, window_.position(), false};
    return;
  }
  if (button == MouseButton::Right) togglePanel();
}

void CatApp::pointerMove(double x, double y, double screenX, double screenY, double nowMs) {
  now_ = nowMs;
  // over our own window the position is exact, also under Wayland: right where the cat hunts
  relay_.syncPointer({screenX, screenY}, nowMs, true);
  if (drag_) {
    const double dx = screenX - drag_->sx, dy = screenY - drag_->sy;
    if (!drag_->moved && std::hypot(dx, dy) < PICK_UP_PX) return;
    drag_->moved = true;
    renderer_.setDragging(true, nowMs);
    window_.move(static_cast<int>(std::lround(drag_->origin.x + dx)), static_cast<int>(std::lround(drag_->origin.y + dy)));
    wake();
    return;
  }
  // strokes over the head: enough of them in a row is petting
  if (renderer_.overHead(x, y)) {
    brain_.stroke();
    wake();
  }
}

void CatApp::pointerUp(MouseButton button, double nowMs) {
  now_ = nowMs;
  if (button != MouseButton::Left || !drag_) return;
  if (drag_->moved) {
    renderer_.setDragging(false, nowMs);
    const Point p = window_.position();
    settings_.position = {{static_cast<int>(p.x), static_cast<int>(p.y)}};
    store_.save(settings_);
  } else {
    renderer_.twitchEars(nowMs);  // a tap on the cat: it flicks its ears
  }
  drag_.reset();
  wake();
}

double CatApp::tick(double nowMs) {
  now_ = nowMs;
  relay_.tick(nowMs);

  // where the platform reports the real pointer, use it to correct the estimate
  if (nowMs >= nextCursorPoll_) {
    nextCursorPoll_ = nowMs + (renderer_.pace() == Pace::Asleep ? CURSOR_POLL_ASLEEP_MS : CURSOR_POLL_MS);
    const auto c = window_.cursor();
    if (c && (!lastCursor_ || c->x != lastCursor_->x || c->y != lastCursor_->y)) relay_.syncPointer(*c, nowMs);
    lastCursor_ = c;
  }

  if (nowMs >= nextThemeCheck_) refreshTheme();

  if (nowMs >= nextFrame_) {
    const Pose pose = brain_.pose(settings_.privacy);
    // caught the cursor: the pointer is the cat's while it holds it
    const bool hold = pose.hunt == Hunt::Caught && settings_.pointerGrab && !settings_.privacy && !drag_ && !hacker_.busy(nowMs);
    if (hold != holdingPointer_) {
      holdingPointer_ = hold;
      window_.holdPointer(hold);
    }
    renderer_.render(pose, nowMs, frame_);
    window_.present(frame_);
    const Pace pace = renderer_.pace();
    // GATO_FPS=1: print how many frames are drawn, to check the cat rests when idle
    static const bool countFrames = std::getenv("GATO_FPS") != nullptr;
    static int frames = 0;
    static double since = nowMs;
    if (countFrames && ++frames && nowMs - since >= 5000) {
      std::fprintf(stderr, "%.1f fps (%s)\n", frames * 1000 / (nowMs - since), pace == Pace::Busy ? "busy" : pace == Pace::Idle ? "idle" : "asleep");
      frames = 0;
      since = nowMs;
    }
    nextFrame_ = nowMs + (pace == Pace::Busy ? BUSY_MS : pace == Pace::Asleep ? ASLEEP_MS : renderer_.festive() ? FESTIVE_MS : IDLE_MS);
  }

  const double studyWait = std::min(study_.tick(nowMs), hacker_.tick(nowMs));
  if (updater_.tick(nowMs)) {
    if (updater_.takeQuitRequested()) {
      closePanel();
      window_.quit();
      return 0;
    }
    if (auto notice = updater_.takeAvailableNotice()) {
      CatInput say;
      say.type = CatInput::Type::Say;
      say.label = *notice;
      onInput(say);
    }
    if (panel_.isOpen()) panel_.setModel(panelModel());
  }
  double wait = std::min({nextFrame_ - nowMs, nextCursorPoll_ - nowMs, studyWait});
  if (panel_.isOpen()) {
    // the study countdown and the extension's state keep moving while it is open
    if (nowMs >= nextPanelModel_) {
      nextPanelModel_ = nowMs + 1000;
      panel_.setModel(panelModel());
    }
    if (panel_.isOpen() && panel_.dirty(nowMs)) showPanel(nowMs);
    if (panel_.isOpen()) wait = std::min({wait, panel_.wait(nowMs), nextPanelModel_ - nowMs});
  }
  const double gaze = relay_.nextDue(nowMs);
  if (gaze >= 0) wait = std::min(wait, gaze);
  return std::max(0.0, wait);
}

}  // namespace gato
