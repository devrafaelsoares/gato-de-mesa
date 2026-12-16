#pragma once
// Presses keys for the user through the desktop's Remote Desktop portal: the Wayland way (KDE, GNOME…).
// The system asks the user in its own dialog; with "persist", the answer is remembered through a
// restore token, so later sessions start without asking again until the user revokes it.
// Port of src/infrastructure/keyboardPortal.ts, speaking D-Bus on the session bus socket itself.
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace gato {

class KeyboardPortal {
 public:
  enum class State { Off, Starting, Ready, Refused, Failed };
  ~KeyboardPortal();
  /** Whether this session can have one at all (a Wayland session on Linux) */
  static bool available();
  /** Opens a session in the background; the system dialog only shows when it has no saved answer */
  void start(const std::string& restoreToken);
  State state() const { return state_.load(); }
  /** The token to keep for next time, once Ready */
  std::string token() const;
  /** Ctrl+W: closes the tab in front, in the window that has the focus */
  bool closeTabInFront();
  void stop();

 private:
  struct Conn;
  void run(std::string restoreToken);
  std::atomic<State> state_{State::Off};
  std::atomic<bool> stopping_{false};
  std::thread thread_;
  mutable std::mutex mutex_;
  std::shared_ptr<Conn> conn_;
  std::string session_, token_;
};

}  // namespace gato
