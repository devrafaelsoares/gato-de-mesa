#include "study.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include "browser_tabs.hpp"
#include "system.hpp"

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
/** The extension closes the tab while the cat swats at it */
constexpr int SWAT_CLOSE_MS = 900;

CatInput input(CatInput::Type type, double ms = 0, std::string label = "") {
  CatInput in{type};
  in.ms = ms;
  in.label = std::move(label);
  return in;
}

std::string plural(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }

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
            const Settings& s = host_.settings();
            CatInput in{CatInput::Type::Distraction};
            in.site = target.id;
            in.name = target.name;
            host_.tellCat(in);
            if (s.privacy) return 0;
            countClosed();
            return SWAT_CLOSE_MS;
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
  // a break was running when the app closed
  breakStartsAt_.reset();
  if (host_.settings().breakUntil) breakEndsAt_ = wallMs() + 1500, pendingPause_ = -1;
}

void Study::stop() { bridge_.stop(); }

std::function<void(const Target&)> Study::tabCloser() {
#ifdef _WIN32
  return [](const Target& site) {
    // the window whose title names the site comes forward, then Ctrl+W. Only clean domains ever reach the command
    spawnDetached({"powershell.exe", "-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden", "-Command",
                   "$w = New-Object -ComObject WScript.Shell; if ($w.AppActivate('" + windowName(site) +
                       "')) { Start-Sleep -Milliseconds 250; $w.SendKeys('^w') }"});
  };
#else
  // Wayland: apps may not touch other apps' windows, so no
  if (env("XDG_SESSION_TYPE") == "x11" && (exists("/usr/bin/xdotool") || exists("/usr/local/bin/xdotool"))) {
    return [](const Target& site) {
      spawnDetached({"xdotool", "search", "--onlyvisible", "--name", windowName(site), "windowactivate", "--sync", "key", "--clearmodifiers", "ctrl+w"});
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

void Study::scold(const Target& site, bool closing) {
  if (closing) {
    CatInput in{CatInput::Type::Distraction};
    in.site = site.id;
    in.name = site.name;
    host_.tellCat(in);
    return;
  }
  // nothing on this system may close it: a stern look, and the user is asked to
  host_.tellCat(input(CatInput::Type::Stern, 1400));
  host_.tellCat(input(CatInput::Type::Say, 0, "fecha o " + windowName(site) + ", que eu tô de olho 👀"));
}

/** Without the extension: the app reads the browsers' open tabs itself */
void Study::watch() {
  const Settings& s = host_.settings();
  if (s.studyUntil && *s.studyUntil > 0 && wallMs() > *s.studyUntil) return endStudyBlock();
  if (s.privacy || closeAt_) return;
  // the extension is installed: it closes the tab itself and starts the show through the bridge
  if (wallMs() - extensionSeen_ < EXTENSION_ACTS_MS) return;
  std::vector<BrowserSession> sessions;
  try { sessions = browserSessions(); } catch (...) { return; }
  std::vector<Target> found;
  for (const auto& session : sessions)
    for (const auto& url : session.urls)
      if (auto t = matchUrl(url, s.blockedSites); t && std::none_of(found.begin(), found.end(), [&](const Target& f) { return f.domain == t->domain; }))
        found.push_back(*t);
  if (found.empty()) return;
  auto inFront = [&](const Target& site) {
    return std::any_of(sessions.begin(), sessions.end(), [&](const BrowserSession& b) {
      if (!b.front || wallMs() - b.writtenAt >= FRONT_FRESH_MS) return false;
      const auto t = matchUrl(*b.front, s.blockedSites);
      return t && t->domain == site.domain;
    });
  };
  const auto front = std::find_if(found.begin(), found.end(), inFront);
  // a site just came to the front and the cat can close it: act right away; otherwise only nag now and then
  const bool canActNow = front != found.end() && closeTab_;
  if (!canActNow && wallMs() - lastNag_ < NAG_EVERY_MS) return;
  lastNag_ = wallMs();
  const Target site = front != found.end() ? *front : found.front();
  if (closeTab_) {
    scold(site, true);
    closeAt_ = {{wallMs() + SWAT_CLOSE_MS, site}};
    return;
  }
  scold(site, false);
}

double Study::tick(double) {
  bridge_.poll(wallMs());
  const double now = wallMs();
  if (now >= nextExtensionCheck_) {
    nextExtensionCheck_ = now + 15000;
    extensionWasConnected_ = extensionConnected();
  }
  if (closeAt_ && now >= closeAt_->first) {
    const Target site = closeAt_->second;
    closeAt_.reset();
    if (closeTab_) closeTab_(site);
    countClosed();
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
