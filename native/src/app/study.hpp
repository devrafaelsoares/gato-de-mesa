#pragma once
// Study mode and the focus guard, as src/main/main.ts and src/main/studyMode.ts run them:
// timed blocks with a dance and a coffee break, the browser extension's bridge, and,
// without the extension, a look at the browsers' open tabs every few seconds.
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "../core/focus.hpp"
#include "../core/types.hpp"
#include "focus_bridge.hpp"

namespace gato {

class Study {
 public:
  struct Host {
    std::function<const Settings&()> settings;
    /** Saves a change to the settings and shows it */
    std::function<void(const Settings&)> update;
    std::function<void(const CatInput&)> tellCat;
    std::string assetDir;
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
  void scold(const Target& site, bool closing);

  Host host_;
  FocusBridge bridge_;
  std::function<void(const Target&)> closeTab_;
  double extensionSeen_ = -1e18;
  bool extensionWasConnected_ = false;
  double lastNag_ = -1e18;
  double nextWatch_ = 0, nextExtensionCheck_ = 0;
  /** Wall-clock deadlines: the break starts after the dance, the block resumes after the break */
  std::optional<double> breakStartsAt_, breakEndsAt_;
  int pendingPause_ = 0;
  /** Ctrl+W lands a beat after the cat starts its scolding */
  std::optional<std::pair<double, Target>> closeAt_;
};

}  // namespace gato
