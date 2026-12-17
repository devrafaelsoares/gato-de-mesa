#include "study.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <map>

#include "browser_tabs.hpp"
#include "system.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif

namespace gato {
namespace {

/** The extension asks every 30 s; a minute and a half of silence means it is gone (or the browser closed) */
constexpr double EXTENSION_GONE_MS = 90000;
/** While the extension is around, it is the one that closes tabs */
constexpr double EXTENSION_ACTS_MS = 75000;
constexpr double CHECK_EVERY_MS = 2000;
constexpr double NAG_EVERY_MS = 25000;
/** The tab in front of a browser the user touched in the last seconds, if it is on that site */
constexpr double FRONT_FRESH_MS = 30000;
/** Until the browser has written a closed tab down, it still reads as open (and in front): wait for it, this long at most */
constexpr double CLOSE_SETTLES_MS = 8000;

CatInput input(CatInput::Type type, double ms = 0, std::string label = "") {
  CatInput in{type};
  in.ms = ms;
  in.label = std::move(label);
  return in;
}

/** What the study watch decided and why, so a tab that did not close can be explained: ~/.cache/gato-de-mesa/estudo.log */
void trace(const std::string& line) {
#ifndef _WIN32
  static const std::string dir = homeDir() + "/.cache/gato-de-mesa";
  static const bool ready = [] { std::error_code ec; std::filesystem::create_directories(dir, ec); return !ec; }();
  if (!ready) return;
  const std::string file = dir + "/estudo.log";
  // keep it small: start over past 256 KB
  FILE* f = std::fopen(file.c_str(), "a");
  if (!f) return;
  if (std::ftell(f) > 256 * 1024) { std::fclose(f); f = std::fopen(file.c_str(), "w"); if (!f) return; }
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  localtime_r(&t, &tm);
  char stamp[16];
  std::strftime(stamp, sizeof stamp, "%H:%M:%S", &tm);
  std::fprintf(f, "%s %s\n", stamp, line.c_str());
  std::fclose(f);
#else
  (void)line;
#endif
}

std::string plural(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

/** Window classes (Linux) and program names (Windows) of the browsers the cat may press Ctrl+W in */
bool isBrowser(std::string name) {
  for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  static const char* const names[] = {"chrome", "chromium", "brave", "msedge", "microsoft-edge", "firefox", "vivaldi", "opera", "librewolf", "waterfox", "floorp", "zen"};
  return std::any_of(std::begin(names), std::end(names), [&](const char* b) { return name.find(b) != std::string::npos; });
}

std::string env(const char* name) {
  const char* v = std::getenv(name);
  return v ? v : "";
}

/** The files the installer page is made of, and nothing else from disk */
const std::map<std::string, std::pair<std::string, std::string>>& pageFiles() {
  static const std::map<std::string, std::pair<std::string, std::string>> files = {
      {"/instalar", {"web/instalar.html", "text/html; charset=utf-8"}},
      {"/instalar/instalar.css", {"web/instalar.css", "text/css; charset=utf-8"}},
      {"/instalar/instalar.js", {"web/instalar.js", "text/javascript; charset=utf-8"}},
      {"/instalar/gato.png", {"web/gato.png", "image/png"}},
  };
  return files;
}

}  // namespace

Study::Study(Host host)
    : host_(std::move(host)),
      bridge_(FocusBridge::Handlers{
          [this](const std::string& site, const std::string& domain) {
            const Target target = reported(site, domain);
            // a distracting tab: the cat "hacks" it closed from a terminal; in privacy mode it only scolds
            if (host_.settings().privacy) {
              CatInput in{CatInput::Type::Distraction};
              in.site = target.id;
              in.name = target.name;
              host_.tellCat(in);
              return 0;
            }
            countClosed();
            return static_cast<int>(host_.hack(target, CloseMode::Extension, nullptr));
          },
          [this] {
            const bool was = extensionConnected();
            extensionSeen_ = wallMs();
            if (!was) extensionWasConnected_ = true;
            return studyActive();
          },
          [this] { return host_.settings().blockedSites; },
          [this](const std::string& method, const std::string& path, const std::string& body) { return page(method, path, body); },
      }),
      closeTab_(tabCloser()) {}

void Study::start() {
  if (host_.settings().focusGuard) bridge_.start();
  // already studying when the app opens: get the keyboard ready (the first time the system asks)
  if (studyActive() && usePortal_ && host_.settings().keyControl != KeyControl::Denied) {
    if (host_.settings().keyControl == KeyControl::Ask) host_.tellCat(input(CatInput::Type::Say, 0, "posso fechar as abas com Ctrl+W? 🔑"));
    startPortal();
  }
  // a break was running when the app closed
  breakStartsAt_.reset();
  if (host_.settings().breakUntil) breakEndsAt_ = wallMs() + 1500, pendingPause_ = -1;
}

void Study::stop() {
  bridge_.stop();
  portal_.stop();
}

void Study::startPortal() {
  if (!usePortal_) return;
  const auto st = portal_.state();
  if (st == KeyboardPortal::State::Ready || st == KeyboardPortal::State::Starting) return;
  portal_.start(host_.settings().keyToken);
}

void Study::toggleKeyControl() {
  if (!usePortal_) return;
  Settings next = host_.settings();
  if (next.keyControl == KeyControl::Granted) {
    portal_.stop();
    next.keyControl = KeyControl::Denied;
    next.keyToken.clear();
    return host_.update(next);
  }
  // the system shows its own dialog: allowing there is the answer
  host_.tellCat(input(CatInput::Type::Say, 0, "posso fechar as abas com Ctrl+W? 🔑"));
  startPortal();
}

/**
 * Ctrl+W, only when the window in front is a browser: nothing is searched by title (a title like "X" matches
 * almost any window) and nothing is brought forward, so no other app ever gets the keys. The caller also
 * checks the blocked tab is the one in front, right before.
 */
std::function<void(const Target&)> Study::tabCloser() {
#ifdef _WIN32
  return [](const Target&) {
    HWND front = GetForegroundWindow();
    DWORD pid = 0;
    if (!front || !GetWindowThreadProcessId(front, &pid)) return;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return;
    wchar_t path[MAX_PATH];
    DWORD size = MAX_PATH;
    const bool named = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!named) return;
    std::string exe;
    for (DWORD i = 0; i < size; i++) exe += path[i] < 128 ? static_cast<char>(path[i]) : '_';
    exe = exe.substr(exe.find_last_of("\\/") + 1);
    if (!isBrowser(exe)) return;
    INPUT keys[4] = {};
    for (auto& k : keys) k.type = INPUT_KEYBOARD;
    keys[0].ki.wVk = VK_CONTROL;
    keys[1].ki.wVk = 'W';
    keys[2].ki.wVk = 'W';
    keys[2].ki.dwFlags = KEYEVENTF_KEYUP;
    keys[3].ki.wVk = VK_CONTROL;
    keys[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, keys, sizeof(INPUT));
  };
#else
  // Wayland: apps may not touch other apps' windows, so no
  if (env("XDG_SESSION_TYPE") == "x11" && (exists("/usr/bin/xdotool") || exists("/usr/local/bin/xdotool"))) {
    return [](const Target&) {
      // a fixed command, nothing from the user in it
      FILE* p = popen("xdotool getactivewindow getwindowclassname 2>/dev/null", "r");
      if (!p) return;
      char buf[256] = {};
      const size_t n = std::fread(buf, 1, sizeof buf - 1, p);
      pclose(p);
      if (n > 0 && isBrowser(std::string(buf, n))) spawnDetached({"xdotool", "key", "--clearmodifiers", "ctrl+w"});
    };
  }
  return nullptr;
#endif
}

bool Study::extensionConnected() const { return wallMs() - extensionSeen_ < EXTENSION_GONE_MS; }

bool Study::studyActive() const {
  const auto& until = host_.settings().studyUntil;
  return until && (*until == 0 || *until > wallMs());
}

int Study::closedToday() const {
  const Settings& s = host_.settings();
  return s.closedDay == today() ? s.closedCount : 0;
}

void Study::countClosed() {
  Settings next = host_.settings();
  next.closedCount = closedToday() + 1;
  next.closedDay = today();
  host_.update(next);
}

/**
 * What the extension reported, as the cat will name it. A domain is only trusted when it is on the
 * user's own list; otherwise the known site's name, or just "Site": text from the network is never shown.
 */
Target Study::reported(const std::string& site, const std::string& domain) const {
  const auto& blocked = host_.settings().blockedSites;
  if (const auto d = normalizeDomain(domain); d && matchUrl("https://" + *d + "/", blocked)) return targetOf(*d);
  if (site != "other")
    for (const auto& b : blocked)
      if (targetOf(b).id == site) return targetOf(b);
  if (site == "other") return {"other", "site", "Site"};
  return targetOf(domainOf(site));
}

std::string Study::statusLine() const {
  const Settings& s = host_.settings();
  const double now = wallMs();
  auto left = [&](double until) { return std::to_string(std::max(1, static_cast<int>(std::ceil((until - now) / 60000)))); };
  if (s.breakUntil) return "Pausa: volta em " + left(*s.breakUntil) + " min";
  if (s.studyUntil && *s.studyUntil == 0) return "Estudando até você desligar";
  if (s.studyUntil) return "Estudando: faltam " + left(*s.studyUntil) + " min";
  return "Modo estudo desligado";
}

void Study::startStudy(int minutes) {
  Settings next = host_.settings();
  if (minutes < 0) {
    next.studyUntil.reset();
    next.studyLength.reset();
    next.breakUntil.reset();
  } else if (minutes == 0) {
    next.studyUntil = 0;
    next.studyLength.reset();
    next.breakUntil.reset();
  } else {
    next.studyUntil = wallMs() + minutes * 60000.0;
    next.studyLength = minutes * 60000.0;
    next.breakUntil.reset();
  }
  host_.update(next);
}

void Study::settingsChanged(const Settings& before) {
  const Settings& s = host_.settings();
  if (s.focusGuard != before.focusGuard) s.focusGuard ? (void)bridge_.start() : bridge_.stop();
  if (s.studyUntil != before.studyUntil) {
    // turning study mode on: the first time on Wayland the system asks; afterwards it opens by itself
    if (s.studyUntil && usePortal_ && s.keyControl != KeyControl::Denied) {
      if (s.keyControl == KeyControl::Ask) host_.tellCat(input(CatInput::Type::Say, 0, "posso fechar as abas com Ctrl+W? 🔑"));
      startPortal();
    }
    lastNag_ = -1e18;
    nextWatch_ = 0;
    // a new block (or turning it off) cancels a break that was about to start or still running
    if (s.studyUntil) breakStartsAt_.reset(), breakEndsAt_.reset();
  }
  if (before.breakUntil && !s.breakUntil && (breakEndsAt_ || breakStartsAt_)) {
    breakStartsAt_.reset();
    breakEndsAt_.reset();
    host_.tellCat(input(CatInput::Type::Break, 0));
  }
}

/** End of a timed block: a little dance with the day's score, then a coffee break */
void Study::endStudyBlock() {
  Settings next = host_.settings();
  const auto length = next.studyLength;
  next.studyUntil.reset();
  host_.update(next);
  if (!length) return;
  const int n = closedToday();
  host_.tellCat(input(CatInput::Type::Celebrate, 3200));
  host_.tellCat(input(CatInput::Type::Say, 0,
                      n > 0 ? "hoje: " + plural(n, "distração derrotada", "distrações derrotadas") + " 🏆" : "bloco concluído! 🏆"));
  pendingPause_ = *length >= 50 * 60000.0 ? 10 : 5;
  breakStartsAt_ = wallMs() + 3400;
}

/** Shows the mug for what is left of the break, then calls the user back */
void Study::startBreak() {
  breakStartsAt_.reset();
  breakEndsAt_.reset();
  const auto until = host_.settings().breakUntil;
  if (!until) return host_.tellCat(input(CatInput::Type::Break, 0));
  const double left = *until - wallMs();
  if (left <= 0) return backToStudy();
  host_.tellCat(input(CatInput::Type::Break, left));
  breakEndsAt_ = *until;
}

void Study::backToStudy() {
  breakEndsAt_.reset();
  Settings next = host_.settings();
  const auto length = next.studyLength;
  next.breakUntil.reset();
  next.studyUntil = length ? std::optional<double>(wallMs() + *length) : std::nullopt;
  host_.update(next);
  host_.tellCat(input(CatInput::Type::Break, 0));
  if (!length) return;
  host_.tellCat(input(CatInput::Type::Stern, 1400));
  host_.tellCat(input(CatInput::Type::Say, 0, "volta pro estudo! 📚"));
}

/** Without the extension: the app reads the browsers' open tabs itself */
void Study::watch() {
  const Settings& s = host_.settings();
  if (s.studyUntil && *s.studyUntil > 0 && wallMs() > *s.studyUntil) return endStudyBlock();
  if (s.privacy || host_.hackerBusy()) return;
  // the extension is installed: it closes the tab itself and starts the show through the bridge
  if (wallMs() - extensionSeen_ < EXTENSION_ACTS_MS) return;
  std::vector<BrowserSession> sessions;
  try { sessions = browserSessions(); } catch (...) { return; }
  // just pressed Ctrl+W: no show for a tab that is already gone, wait until the browser has written it down
  if (wallMs() - pressedAt_ < CLOSE_SETTLES_MS &&
      std::none_of(sessions.begin(), sessions.end(), [&](const BrowserSession& b) { return b.writtenAt > pressedAt_; }))
    return;
  std::vector<Target> found;
  for (const auto& session : sessions)
    for (const auto& url : session.urls)
      if (auto t = matchUrl(url, s.blockedSites); t && std::none_of(found.begin(), found.end(), [&](const Target& f) { return f.domain == t->domain; }))
        found.push_back(*t);
  if (found.empty()) return;
  const auto front = std::find_if(found.begin(), found.end(), [&](const Target& t) { return siteInFront(t); });
  // the cat only acts on the tab the person is looking at: tabs in the back are left alone
  // until they come to the front
  if (front == found.end()) return;
  const bool portalReady = usePortal_ && portal_.state() == KeyboardPortal::State::Ready;
  const bool canClose = closeTab_ || portalReady;
  // a site just came to the front and the cat can close it: act right away; otherwise only nag now and then
  const bool canActNow = !host_.catHasFocus() && canClose;
  if (!canActNow && wallMs() - lastNag_ < NAG_EVERY_MS) return;
  lastNag_ = wallMs();
  const Target site = *front;
  {
    double age = -1;
    for (const auto& b : sessions)
      if (b.front) { const auto t = matchUrl(*b.front, s.blockedSites); if (t && t->domain == site.domain) age = (wallMs() - b.writtenAt) / 1000; }
    trace(site.domain + ": na frente (sessao gravada ha " + std::to_string(static_cast<int>(age)) +
          " s; vale ate " + std::to_string(static_cast<int>(FRONT_FRESH_MS / 1000)) + " s), extensao=" + (closeTab_ ? "x11/win" : "nao") +
          ", portal=" + std::to_string(static_cast<int>(portal_.state())) + " (2=pronto), gato com foco=" + (host_.catHasFocus() ? "sim" : "nao"));
  }
  if (!canClose) {
    trace("  -> so bronca: nao tenho como apertar Ctrl+W");
    host_.hack(site, CloseMode::System, nullptr);
    return;
  }
  // Ctrl+W lands on whatever is in front: only with the blocked tab in front of a browser and the
  // keyboard not on the cat, checked again right before pressing
  if (!siteInFront(site) || host_.catHasFocus()) {
    trace("  -> nada: a aba saiu da frente, ou o teclado esta no gato");
    return;
  }
  trace("  -> show com Ctrl+W");
  host_.hack(site, CloseMode::Keyboard, [this, site] { pressCtrlW(site); });
}

std::optional<Target> Study::blockedInFront() const {
  std::vector<BrowserSession> sessions;
  try { sessions = browserSessions(); } catch (...) { return std::nullopt; }
  for (const auto& b : sessions) {
    if (!b.front || wallMs() - b.writtenAt >= FRONT_FRESH_MS) continue;
    if (auto t = matchUrl(*b.front, host_.settings().blockedSites)) return t;
  }
  return std::nullopt;
}

bool Study::siteInFront(const Target& site) const {
  const auto t = blockedInFront();
  return t && t->domain == site.domain;
}

void Study::pressCtrlW(const Target& planned) {
  // the user may have switched to another blocked tab during the show: that one goes instead
  const auto now = blockedInFront();
  if (!now || host_.catHasFocus()) { trace("  -> desisti na hora de apertar: nenhuma aba bloqueada na frente (ou a sessao ficou velha)"); return; }
  if (closeTab_) closeTab_(*now);
  else if (!portal_.closeTabInFront()) { trace("  -> o portal recusou o Ctrl+W (estado " + std::to_string(static_cast<int>(portal_.state())) + ")"); return; }
  pressedAt_ = wallMs();
  trace("  -> Ctrl+W enviado em " + now->domain + (now->domain != planned.domain ? " (no lugar de " + planned.domain + ")" : ""));
  countClosed();
}

double Study::tick(double) {
  bridge_.poll(wallMs());
  const double now = wallMs();
  if (now >= nextExtensionCheck_) {
    nextExtensionCheck_ = now + 15000;
    extensionWasConnected_ = extensionConnected();
  }
  // the system answered about the keyboard: keep its token, or remember the refusal
  if (usePortal_) {
    const auto st = portal_.state();
    if (st != portalSeen_) {
      portalSeen_ = st;
      Settings next = host_.settings();
      if (st == KeyboardPortal::State::Ready) {
        next.keyControl = KeyControl::Granted;
        next.keyToken = portal_.token();
        if (next.keyControl != host_.settings().keyControl || next.keyToken != host_.settings().keyToken) host_.update(next);
      } else if (st == KeyboardPortal::State::Refused) {
        next.keyControl = KeyControl::Denied;
        next.keyToken.clear();
        host_.update(next);
      }
    }
  }
  if (breakStartsAt_ && now >= *breakStartsAt_) {
    breakStartsAt_.reset();
    Settings next = host_.settings();
    next.breakUntil = now + pendingPause_ * 60000.0;
    const int pause = pendingPause_;
    host_.update(next);
    startBreak();
    host_.tellCat(input(CatInput::Type::Say, 0, "pausa de " + std::to_string(pause) + " min ☕"));
  }
  if (breakEndsAt_ && now >= *breakEndsAt_) {
    // -1: the app just opened during a break, show the mug for what is left of it
    if (pendingPause_ == -1) { pendingPause_ = 0; startBreak(); }
    else backToStudy();
  }
  if (host_.settings().studyUntil && now >= nextWatch_) {
    nextWatch_ = now + CHECK_EVERY_MS;
    watch();
  }
  // the bridge answers quickly while it listens; otherwise only the timers matter
  return bridge_.listening() ? 50 : 500;
}

void Study::openInstaller() {
  Settings s = host_.settings();
  if (!s.focusGuard) {
    s.focusGuard = true;
    host_.update(s);
  }
  bridge_.start();
  openWithSystem("http://127.0.0.1:" + std::to_string(FOCUS_BRIDGE_PORT) + "/instalar");
}

std::string Study::state() const {
  const Settings& s = host_.settings();
  std::string browsers = "[";
  const auto list = installedBrowsers();
  for (size_t i = 0; i < list.size(); i++) {
    const Browser& b = list[i];
    browsers += (i ? "," : "") + std::string("{\"id\":") + jsonQuote(b.id) + ",\"name\":" + jsonQuote(b.name) + ",\"page\":" + jsonQuote(b.page) +
                ",\"firefox\":" + (b.firefox ? "true" : "false") + "}";
  }
  browsers += "]";
  std::string sites = "[";
  for (size_t i = 0; i < s.blockedSites.size(); i++) {
    const Target t = targetOf(s.blockedSites[i]);
    sites += (i ? "," : "") + std::string("{\"domain\":") + jsonQuote(t.domain) + ",\"name\":" + jsonQuote(t.name) + "}";
  }
  sites += "]";
  const bool on = s.studyUntil.has_value() || s.breakUntil.has_value();
  return "{\"connected\":" + std::string(extensionConnected() ? "true" : "false") + ",\"folder\":" + jsonQuote(extensionDir(host_.assetDir)) +
         ",\"browsers\":" + browsers + ",\"sites\":" + sites + ",\"maxSites\":" + std::to_string(MAX_BLOCKED) +
         ",\"closed\":" + std::to_string(closedToday()) + ",\"study\":{\"on\":" + (on ? "true" : "false") + ",\"status\":" + jsonQuote(statusLine()) + "}}";
}

Reply Study::page(const std::string& method, const std::string& path, const std::string& body) {
  if (method == "GET") {
    if (path == "/instalar/estado") return {200, "application/json", state()};
    const auto file = pageFiles().find(path);
    if (file == pageFiles().end()) return {404, "text/plain", ""};
    const auto bytes = readFile(host_.assetDir + "/" + file->second.first);
    if (!bytes) return {404, "text/plain", ""};
    return {200, file->second.second, *bytes};
  }
  if (method != "POST") return {404, "text/plain", ""};
  if (path == "/instalar/abrir") {
    const std::string id = jsonString(body, "id");
    const auto list = installedBrowsers();
    const auto b = std::find_if(list.begin(), list.end(), [&](const Browser& x) { return x.id == id; });
    std::vector<std::string> run = b == list.end() ? std::vector<std::string>{} : b->run;
    if (b != list.end()) run.push_back(b->page);
    const bool ok = b != list.end() && spawnDetached(run);
    return {200, "application/json", std::string("{\"ok\":") + (ok ? "true" : "false") + "}"};
  }
  if (path == "/instalar/pasta") {
    const bool ok = openWithSystem(extensionDir(host_.assetDir));
    return {200, "application/json", std::string("{\"ok\":") + (ok ? "true" : "false") + "}"};
  }
  if (path == "/instalar/estudo") {
    const std::string m = jsonString(body, "minutes");
    if (m == "off") startStudy(-1);
    else if (m == "0" || m == "25" || m == "50") startStudy(std::stoi(m));
    else return {400, "text/plain", ""};
    return {200, "application/json", state()};
  }
  if (path == "/instalar/sites") {
    Settings next = host_.settings();
    auto& list = next.blockedSites;
    if (const std::string remove = jsonString(body, "remove"); !remove.empty()) {
      list.erase(std::remove(list.begin(), list.end(), remove), list.end());
      host_.update(next);
      return {200, "application/json", state()};
    }
    const auto domain = normalizeDomain(jsonString(body, "add"));
    std::string problem;
    if (!domain) problem = "Escreva só o endereço do site, como netflix.com.";
    else if (std::find(list.begin(), list.end(), *domain) != list.end()) problem = *domain + " já está na lista.";
    else if (list.size() >= MAX_BLOCKED) problem = "A lista vai até " + std::to_string(MAX_BLOCKED) + " sites.";
    if (!problem.empty()) {
      std::string st = state();
      return {200, "application/json", "{\"problem\":" + jsonQuote(problem) + "," + st.substr(1)};
    }
    list.push_back(*domain);
    host_.update(next);
    return {200, "application/json", state()};
  }
  return {404, "text/plain", ""};
}

}  // namespace gato
