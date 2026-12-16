#pragma once
// Study mode and the focus guard, as src/main/main.ts and src/main/studyMode.ts run them:
// timed blocks with a dance and a coffee break, the browser extension's bridge, and,
// without the extension, a look at the browsers' open tabs every few seconds.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../core/focus.hpp"
#include "../core/hacker.hpp"
#include "../core/types.hpp"
#include "focus_bridge.hpp"
#include "keyboard_portal.hpp"

namespace gato {

class Study {
 public:
  struct Host {
    std::function<const Settings&()> settings;
    /** Saves a change to the settings and shows it */
    std::function<void(const Settings&)> update;
    std::function<void(const CatInput&)> tellCat;
    std::string assetDir;
    /** The hacker show for a site; returns after how many ms the tab closes */
    std::function<double(const Target&, CloseMode, std::function<void()>)> hack;
    std::function<bool()> hackerBusy;
    /** One of the cat's own windows has the keyboard: a Ctrl+W now would land on the cat, not the browser */
    std::function<bool()> catHasFocus;
  };

  explicit Study(Host host);

  /** After the settings load: the bridge, the watcher, and a break that was running when the app closed */
  void start();
  void stop();
  /** The settings changed (from the menu or the page): follow them */
  void settingsChanged(const Settings& before);
  /** Runs what is due; returns ms until it needs to run again */
  double tick(double nowMs);

  /** Opens the installer page in the default browser */
  void openInstaller();
  bool extensionConnected() const;
  /** "Estudando: faltam 12 min", for the menu */
  std::string statusLine() const;
  int closedToday() const;
  /** 25, 50, 0 (no time) or -1 (off) */
  void startStudy(int minutes);

  /** Wayland only: whether the cat may press Ctrl+W through the system, and the switch for it */
  bool keyControlAvailable() const { return usePortal_; }
  void toggleKeyControl();

  /** How this system lets the app close a tab, or null where it can't */
  static std::function<void(const Target&)> tabCloser();

 private:
  Reply page(const std::string& method, const std::string& path, const std::string& body);
  std::string state() const;
  Target reported(const std::string& site, const std::string& domain) const;
  bool studyActive() const;
  void countClosed();
  void endStudyBlock();
  void startBreak();
  void backToStudy();
  void watch();
  /** The blocked tab is the one in front of a browser the user touched in the last seconds */
  bool siteInFront(const Target& site) const;
  /** A blocked site on the tab in front of a browser the user touched in the last seconds */
  std::optional<Target> blockedInFront() const;
  /** Right before pressing Ctrl+W: whatever blocked site is in front now, and the keyboard not on the cat */
  void pressCtrlW(const Target& planned);
  /** Asks the system for the keyboard (its own dialog), or reopens the session it already allowed */
  void startPortal();

  Host host_;
  FocusBridge bridge_;
  std::function<void(const Target&)> closeTab_;
  double extensionSeen_ = -1e18;
  bool extensionWasConnected_ = false;
  double lastNag_ = -1e18;
  /** When the cat last pressed Ctrl+W: the browser writes the closed tab down a few seconds late */
  double pressedAt_ = -1e18;
  double nextWatch_ = 0, nextExtensionCheck_ = 0;
  /** Wall-clock deadlines: the break starts after the dance, the block resumes after the break */
  std::optional<double> breakStartsAt_, breakEndsAt_;
  int pendingPause_ = 0;
  /** On Wayland, with the user's permission, the cat presses Ctrl+W itself through the system */
  const bool usePortal_ = KeyboardPortal::available();
  KeyboardPortal portal_;
  KeyboardPortal::State portalSeen_ = KeyboardPortal::State::Off;
};

}  // namespace gato
