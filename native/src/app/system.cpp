#include "system.hpp"

#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <fcntl.h>
#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace gato {
namespace {

struct Known {
  const char* id;
  const char* name;
  const char* page;
  std::vector<const char*> bins;  // Linux programs on the PATH
  const char* flatpak;
  const char* windows;  // under Program Files or LocalAppData
};

const std::vector<Known>& known() {
  static const std::vector<Known> k = {
      {"chrome", "Chrome", "chrome://extensions", {"google-chrome", "google-chrome-stable"}, "com.google.Chrome", "Google\\Chrome\\Application\\chrome.exe"},
      {"chromium", "Chromium", "chrome://extensions", {"chromium", "chromium-browser"}, "org.chromium.Chromium", "Chromium\\Application\\chrome.exe"},
      {"brave", "Brave", "brave://extensions", {"brave-browser", "brave"}, "com.brave.Browser", "BraveSoftware\\Brave-Browser\\Application\\brave.exe"},
      {"edge", "Edge", "edge://extensions", {"microsoft-edge", "microsoft-edge-stable"}, "com.microsoft.Edge", "Microsoft\\Edge\\Application\\msedge.exe"},
      {"vivaldi", "Vivaldi", "vivaldi://extensions", {"vivaldi", "vivaldi-stable"}, "com.vivaldi.Vivaldi", "Vivaldi\\Application\\vivaldi.exe"},
      {"firefox", "Firefox", "about:debugging#/runtime/this-firefox", {"firefox"}, "org.mozilla.firefox", "Mozilla Firefox\\firefox.exe"},
  };
  return k;
}

#ifdef _WIN32
std::wstring wide(const std::string& s) {
  if (s.empty()) return L"";
  std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
  return w;
}
std::string narrow(const std::wstring& w) {
  if (w.empty()) return "";
  std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
  return s;
}
std::string wenv(const wchar_t* name) {
  const wchar_t* v = _wgetenv(name);
  return v ? narrow(v) : "";
}
#else
bool onPath(const std::string& bin) {
  std::stringstream path(env("PATH"));
  std::string dir;
  while (std::getline(path, dir, ':'))
    if (!dir.empty() && access((dir + "/" + bin).c_str(), X_OK) == 0) return true;
  return false;
}
#endif

}  // namespace

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

double wallMs() {
  using namespace std::chrono;
  return static_cast<double>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

std::string today() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
#ifdef _WIN32
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char buf[11];
  std::strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
  return buf;
}

std::string homeDir() {
#ifdef _WIN32
  return wenv(L"USERPROFILE");
#else
  return env("HOME");
#endif
}

bool exists(const std::string& path) {
  std::error_code ec;
  return fs::exists(fs::u8path(path), ec);
}

std::optional<std::string> readFile(const std::string& path) {
  std::ifstream in(fs::u8path(path), std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

std::vector<Browser> installedBrowsers() {
  std::vector<Browser> found;
  for (const auto& k : known()) {
    Browser b{k.id, k.name, k.page, std::string(k.id) == "firefox", {}};
#ifdef _WIN32
    for (const auto& root : {wenv(L"PROGRAMFILES"), wenv(L"PROGRAMFILES(X86)"), wenv(L"LOCALAPPDATA")}) {
      if (root.empty()) continue;
      const std::string exe = root + "\\" + k.windows;
      if (exists(exe)) { b.run = {exe}; break; }
    }
#else
    for (const char* bin : k.bins)
      if (onPath(bin)) { b.run = {bin}; break; }
    if (b.run.empty() && (exists(homeDir() + "/.local/share/flatpak/app/" + k.flatpak) || exists(std::string("/var/lib/flatpak/app/") + k.flatpak)))
      b.run = {"flatpak", "run", k.flatpak};
#endif
    if (!b.run.empty()) found.push_back(std::move(b));
  }
  return found;
}

bool spawnDetached(const std::vector<std::string>& args) {
  if (args.empty()) return false;
#ifdef _WIN32
  // the program, then each argument quoted
  std::wstring params;
  for (size_t i = 1; i < args.size(); i++) params += (i > 1 ? L" \"" : L"\"") + wide(args[i]) + L"\"";
  const auto r = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide(args[0]).c_str(), params.empty() ? nullptr : params.c_str(), nullptr, SW_SHOWNORMAL));
  return r > 32;
#else
  std::vector<char*> argv;
  for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
  argv.push_back(nullptr);
  // a pipe tells whether the program really started: it closes on exec, or carries the error
  int ready[2];
  if (pipe(ready) != 0) return false;
  fcntl(ready[1], F_SETFD, FD_CLOEXEC);
  // forked twice: the program belongs to init, never left as a zombie, and outlives the cat
  const pid_t child = fork();
  if (child < 0) { close(ready[0]); close(ready[1]); return false; }
  if (child == 0) {
    close(ready[0]);
    setsid();
    if (fork() != 0) _exit(0);
    const int null = open("/dev/null", O_RDWR);
    if (null >= 0) {
      dup2(null, 0);
      dup2(null, 1);
      dup2(null, 2);
      if (null > 2) close(null);
    }
    execvp(argv[0], argv.data());
    const int err = errno;
    if (write(ready[1], &err, sizeof err) < 0) {}
    _exit(127);
  }
  close(ready[1]);
  int status = 0;
  waitpid(child, &status, 0);
  int err = 0;
  const bool failed = read(ready[0], &err, sizeof err) == static_cast<ssize_t>(sizeof err);
  close(ready[0]);
  return !failed;
#endif
}

bool openWithSystem(const std::string& target) {
#ifdef _WIN32
  return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide(target).c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
  return spawnDetached({"xdg-open", target});
#endif
}

std::string extensionDir(const std::string& assetDir) {
  // installed: next to the assets; from the source tree: the repo's own extension folder
  const fs::path assets = fs::u8path(assetDir);
  for (const fs::path& p : {assets.parent_path() / "extension", assets.parent_path().parent_path() / "extension",
                            assets.parent_path().parent_path().parent_path() / "extension"}) {
    std::error_code ec;
    if (fs::exists(p / "manifest.json", ec)) return fs::weakly_canonical(p, ec).u8string();
  }
  return (assets.parent_path() / "extension").u8string();
}

}  // namespace gato
