// Linux entry point: X11 window (works under XWayland too) + evdev input.
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "../../app/cat_app.hpp"
#include "../../app/system.hpp"
#include "../../app/ini_settings_store.hpp"
#include "evdev_input.hpp"
#include "x11_window.hpp"

using namespace gato;
namespace fs = std::filesystem;

namespace {

volatile std::sig_atomic_t stopRequested = 0;
/** A second launch asked the running cat to come back (SIGUSR1) */
volatile std::sig_atomic_t callBackRequested = 0;

/** assets/ next to the program, or one level up while developing */
std::string findAssets() {
  if (const char* env = std::getenv("GATO_ASSETS")) return env;
  std::error_code ec;
  const fs::path exe = fs::read_symlink("/proc/self/exe", ec).parent_path();
  for (const fs::path& dir : {exe / "assets", exe.parent_path() / "assets", exe / "../share/gato-de-mesa/assets"})
    if (fs::exists(dir / "glyphs-panel-400-14.png")) return dir.string();
  return "assets";
}

std::string settingsFile() {
  const char* xdg = std::getenv("XDG_CONFIG_HOME");
  const char* home = std::getenv("HOME");
  const fs::path base = xdg && *xdg ? fs::path(xdg) : fs::path(home ? home : ".") / ".config";
  return (base / "gato-de-mesa" / "settings.ini").string();
}

std::string lockFile() {
  const char* runtime = std::getenv("XDG_RUNTIME_DIR");
  return std::string(runtime && *runtime ? runtime : "/tmp") + "/gato-de-mesa.lock";
}

/** One cat at a time; the lock file holds the running cat's pid, so a second launch can call it back */
bool firstInstance() {
  const int fd = open(lockFile().c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) != 0) return false;  // fd stays open while we run
  const std::string pid = std::to_string(getpid());
  if (ftruncate(fd, 0) == 0 && write(fd, pid.data(), pid.size()) < 0) {}
  return true;
}

/** Asks the running cat to come back to the monitor the pointer is on */
void callRunningCat() {
  FILE* f = std::fopen(lockFile().c_str(), "r");
  if (!f) return;
  long pid = 0;
  if (std::fscanf(f, "%ld", &pid) == 1 && pid > 1) kill(static_cast<pid_t>(pid), SIGUSR1);
  std::fclose(f);
}

/** A desktop notification, without a shell */
void notify(const char* title, const char* body) {
  std::fprintf(stderr, "%s: %s\n", title, body);
  gato::spawnDetached({"notify-send", "-a", "Gato de Mesa", title, body});
}

}  // namespace

int main(int argc, char** argv) {
  // --instalar: the browser extension's installer page; served by the cat, so a running one is used
  const bool installer = argc > 1 && std::string(argv[1]) == "--instalar";
  if (!firstInstance()) {
    if (installer) gato::openWithSystem("http://127.0.0.1:" + std::to_string(gato::FOCUS_BRIDGE_PORT) + "/instalar");
    else callRunningCat();
    return 0;
  }
  std::signal(SIGUSR1, [](int) { callBackRequested = 1; });
  std::signal(SIGINT, [](int) { stopRequested = 1; });
  std::signal(SIGTERM, [](int) { stopRequested = 1; });
  // SIGCHLD keeps its default: every child is reaped (spawnDetached forks twice, popen has pclose),
  // and ignoring it would make waitpid fail, so the updater would take a failed curl or tar for success

  const std::string assets = findAssets();
  X11Window window(assets);
  if (!window.ok()) {
    std::fprintf(stderr, "Gato de Mesa: não consegui abrir uma janela transparente no X11/XWayland.\n");
    return 1;
  }

  bool warned = false;
  EvdevInput input([&](const std::string&) {
    if (warned) return;
    warned = true;
    notify("O gato ainda não consegue ver o teclado",
           "No Linux ele lê as teclas direto do sistema. Rode uma vez no terminal e depois saia e entre na sessão: "
           "sudo usermod -aG input $USER");
  });
  IniSettingsStore store(settingsFile());
  CatApp app(assets, store, input, window);
  app.start(monotonicMs());
  if (installer) app.openInstaller();

  std::vector<pollfd> fds;
  while (window.running() && !stopRequested) {
    double now = monotonicMs();
    window.processEvents(app, now);
    if (callBackRequested) {
      callBackRequested = 0;
      app.callBack();
    }
    double wait = app.tick(now);
    window.tick(app, now);
    if (app.panelOpen()) wait = std::min(wait, 250.0);

    fds.clear();
    fds.push_back({window.fd(), POLLIN, 0});
    for (int fd : input.fds()) fds.push_back({fd, POLLIN, 0});
    const int ready = poll(fds.data(), fds.size(), static_cast<int>(wait + 0.999));
    if (ready <= 0) continue;
    for (size_t i = 1; i < fds.size(); i++)
      if (fds[i].revents & (POLLIN | POLLERR | POLLHUP)) input.readable(fds[i].fd);
  }
  app.stop();
  return 0;
}
