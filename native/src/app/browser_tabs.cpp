#include "browser_tabs.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>

#include "system.hpp"

namespace fs = std::filesystem;

namespace gato {
namespace {

// ---------- Chromium: replay the session command log ----------

constexpr int SET_TAB_WINDOW = 0, SET_TAB_INDEX_IN_WINDOW = 2, UPDATE_TAB_NAVIGATION = 6, SET_SELECTED_NAVIGATION_INDEX = 7,
              SET_SELECTED_TAB_IN_INDEX = 8, TAB_CLOSED = 16, WINDOW_CLOSED = 17, SET_ACTIVE_WINDOW = 20;

int32_t i32(const std::string& s, size_t at) {
  uint32_t v = 0;
  for (int k = 3; k >= 0; k--) v = (v << 8) | static_cast<unsigned char>(s[at + k]);
  return static_cast<int32_t>(v);
}

struct Tab {
  int window = -1;
  std::map<int, std::string> navs;
  std::optional<int> selected;
  int lastIndex = 0;
  int position = -1;
  long order = 0;  // when it was first seen: "the last tab" means the newest
};

// ---------- Firefox: LZ4 block inside "mozLz40", then a little JSON ----------

std::string lz4Block(const std::string& src, size_t from, size_t size) {
  std::string out(size, '\0');
  size_t i = from, o = 0;
  auto byte = [&]() -> unsigned { return i < src.size() ? static_cast<unsigned char>(src[i++]) : 0; };
  while (i < src.size()) {
    const unsigned token = byte();
    size_t lit = token >> 4;
    if (lit == 15) { unsigned b; do { b = byte(); lit += b; } while (b == 255 && i < src.size()); }
    if (i + lit > src.size() || o + lit > size) break;
    std::memcpy(&out[o], &src[i], lit);
    i += lit;
    o += lit;
    if (i >= src.size()) break;
    const size_t offset = byte() | (byte() << 8);
    size_t match = (token & 15) + 4;
    if ((token & 15) == 15) { unsigned b; do { b = byte(); match += b; } while (b == 255 && i < src.size()); }
    if (offset == 0 || offset > o || o + match > size) break;
    for (size_t k = 0; k < match; k++, o++) out[o] = out[o - offset];
  }
  out.resize(o);
  return out;
}

/** Just enough JSON: objects, arrays, strings, numbers and literals */
struct Json {
  enum class Kind { Null, Bool, Num, Str, Arr, Obj } kind = Kind::Null;
  double num = 0;
  std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;

  const Json* get(const std::string& key) const {
    for (const auto& [k, v] : obj)
      if (k == key) return &v;
    return nullptr;
  }
};

class JsonReader {
 public:
  explicit JsonReader(const std::string& s) : s_(s) {}
  std::optional<Json> read() {
    try { return value(0); } catch (...) { return std::nullopt; }
  }

 private:
  void ws() { while (at_ < s_.size() && std::strchr(" \t\r\n", s_[at_])) at_++; }
  char peek() { ws(); if (at_ >= s_.size()) throw 0; return s_[at_]; }
  Json value(int depth) {
    if (depth > 64) throw 0;
    Json j;
    const char c = peek();
    if (c == '{') {
      j.kind = Json::Kind::Obj;
      at_++;
      if (peek() == '}') { at_++; return j; }
      while (true) {
        if (peek() != '"') throw 0;
        std::string key = string();
        if (peek() != ':') throw 0;
        at_++;
        j.obj.emplace_back(std::move(key), value(depth + 1));
        const char n = peek();
        at_++;
        if (n == '}') return j;
        if (n != ',') throw 0;
      }
    }
    if (c == '[') {
      j.kind = Json::Kind::Arr;
      at_++;
      if (peek() == ']') { at_++; return j; }
      while (true) {
        j.arr.push_back(value(depth + 1));
        const char n = peek();
        at_++;
        if (n == ']') return j;
        if (n != ',') throw 0;
      }
    }
    if (c == '"') { j.kind = Json::Kind::Str; j.str = string(); return j; }
    if (s_.compare(at_, 4, "true") == 0) { at_ += 4; j.kind = Json::Kind::Bool; j.num = 1; return j; }
    if (s_.compare(at_, 5, "false") == 0) { at_ += 5; j.kind = Json::Kind::Bool; return j; }
    if (s_.compare(at_, 4, "null") == 0) { at_ += 4; return j; }
    size_t used = 0;
    j.num = std::stod(s_.substr(at_, 32), &used);
    if (!used) throw 0;
    at_ += used;
    j.kind = Json::Kind::Num;
    return j;
  }
  std::string string() {
    at_++;  // the opening quote
    std::string out;
    while (at_ < s_.size()) {
      const char c = s_[at_++];
      if (c == '"') return out;
      if (c != '\\') { out += c; continue; }
      if (at_ >= s_.size()) throw 0;
      const char e = s_[at_++];
      if (e == 'u') {
        if (at_ + 4 > s_.size()) throw 0;
        unsigned cp = std::stoul(s_.substr(at_, 4), nullptr, 16);
        at_ += 4;
        // URLs are ASCII; anything else only needs to stay valid UTF-8
        if (cp < 0x80) out += static_cast<char>(cp);
        else if (cp < 0x800) { out += static_cast<char>(0xc0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 63)); }
        else { out += static_cast<char>(0xe0 | (cp >> 12)); out += static_cast<char>(0x80 | ((cp >> 6) & 63)); out += static_cast<char>(0x80 | (cp & 63)); }
      } else {
        out += e == 'n' ? '\n' : e == 't' ? '\t' : e == 'r' ? '\r' : e == 'b' ? '\b' : e == 'f' ? '\f' : e;
      }
    }
    throw 0;
  }
  const std::string& s_;
  size_t at_ = 0;
};

/** Only a session written in the last day counts: older ones are browsers not running */
constexpr double FRESH_MS = 24 * 60 * 60 * 1000.0;

double mtimeMs(const fs::path& p) {
  std::error_code ec;
  const auto t = fs::last_write_time(p, ec);
  if (ec) return 0;
  // file clock to system clock, close enough for "written in the last day"
  const auto sys = std::chrono::system_clock::now() + (t - fs::file_time_type::clock::now());
  return static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(sys.time_since_epoch()).count());
}

std::vector<fs::path> dirs(const fs::path& base) {
  std::vector<fs::path> out;
  std::error_code ec;
  for (fs::directory_iterator it(base, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_directory(ec)) out.push_back(it->path());
  return out;
}

}  // namespace

BrowserSession chromiumSession(const std::string& file) {
  if (file.size() < 8 || file.compare(0, 4, "SNSS") != 0) return {};
  std::map<int, int> selectedIndex;
  int activeWindow = -1;
  std::map<int, Tab> tabs;
  long seen = 0;
  auto tab = [&](int id) -> Tab& {
    auto it = tabs.find(id);
    if (it == tabs.end()) it = tabs.emplace(id, Tab{-1, {}, std::nullopt, 0, -1, seen++}).first;
    return it->second;
  };
  size_t at = 8;
  while (at + 3 <= file.size()) {
    const size_t size = static_cast<unsigned char>(file[at]) | (static_cast<unsigned char>(file[at + 1]) << 8);
    if (size < 1 || at + 2 + size > file.size()) break;
    const int id = static_cast<unsigned char>(file[at + 2]);
    const size_t body = at + 3, len = size - 1;
    at += 2 + size;
    if (id == SET_TAB_WINDOW && len >= 8) tab(i32(file, body + 4)).window = i32(file, body);
    else if (id == SET_SELECTED_NAVIGATION_INDEX && len >= 8) tab(i32(file, body)).selected = i32(file, body + 4);
    else if (id == SET_TAB_INDEX_IN_WINDOW && len >= 8) tab(i32(file, body)).position = i32(file, body + 4);
    else if (id == SET_SELECTED_TAB_IN_INDEX && len >= 8) selectedIndex[i32(file, body)] = i32(file, body + 4);
    else if (id == SET_ACTIVE_WINDOW && len >= 4) activeWindow = i32(file, body);
    else if (id == TAB_CLOSED && len >= 4) tabs.erase(i32(file, body));
    else if (id == WINDOW_CLOSED && len >= 4) {
      const int w = i32(file, body);
      for (auto it = tabs.begin(); it != tabs.end();) it = it->second.window == w ? tabs.erase(it) : std::next(it);
    } else if (id == UPDATE_TAB_NAVIGATION && len >= 16) {
      // a pickle: payload size, tab id, navigation index, then the URL as length + bytes
      const int tabId = i32(file, body + 4), index = i32(file, body + 8), urlLen = i32(file, body + 12);
      if (urlLen > 0 && 16 + static_cast<size_t>(urlLen) <= len) {
        Tab& t = tab(tabId);
        t.navs[index] = file.substr(body + 16, static_cast<size_t>(urlLen));
        t.lastIndex = index;
      }
    }
  }
  auto current = [](const Tab& t) -> std::optional<std::string> {
    auto it = t.navs.find(t.selected.value_or(t.lastIndex));
    if (it == t.navs.end()) it = t.navs.find(t.lastIndex);
    if (it == t.navs.end()) return std::nullopt;
    return it->second;
  };
  BrowserSession s;
  const Tab* newest = nullptr;
  for (const auto& [id, t] : tabs) {
    if (auto url = current(t)) s.urls.push_back(*url);
    if (!newest || t.order > newest->order) newest = &t;
  }
  const int window = activeWindow != -1 ? activeWindow : newest ? newest->window : -1;
  const auto sel = selectedIndex.find(window);
  for (const auto& [id, t] : tabs)
    if (t.window == window && sel != selectedIndex.end() && t.position == sel->second) {
      s.front = current(t);
      break;
    }
  return s;
}

BrowserSession firefoxSession(const std::string& file) {
  if (file.size() < 12 || file.compare(0, 8, std::string("mozLz40\0", 8)) != 0) return {};
  const size_t size = i32(file, 8);
  if (size > 256u * 1024 * 1024) return {};
  const std::string text = lz4Block(file, 12, size);
  const auto json = JsonReader(text).read();
  if (!json) return {};
  auto urlOf = [](const Json& t) -> std::optional<std::string> {
    const Json* entries = t.get("entries");
    if (!entries || entries->arr.empty()) return std::nullopt;
    const Json* index = t.get("index");
    const long i = (index ? static_cast<long>(index->num) : static_cast<long>(entries->arr.size())) - 1;
    if (i < 0 || i >= static_cast<long>(entries->arr.size())) return std::nullopt;
    const Json* url = entries->arr[i].get("url");
    if (!url || url->kind != Json::Kind::Str) return std::nullopt;
    return url->str;
  };
  BrowserSession s;
  const Json* windows = json->get("windows");
  if (!windows) return s;
  for (const auto& w : windows->arr)
    if (const Json* tabs = w.get("tabs"))
      for (const auto& t : tabs->arr)
        if (auto url = urlOf(t)) s.urls.push_back(*url);
  const Json* selectedWindow = json->get("selectedWindow");
  const long wi = (selectedWindow ? static_cast<long>(selectedWindow->num) : 1) - 1;
  if (wi >= 0 && wi < static_cast<long>(windows->arr.size())) {
    const Json& w = windows->arr[wi];
    const Json* selected = w.get("selected");
    const Json* tabs = w.get("tabs");
    const long ti = (selected ? static_cast<long>(selected->num) : 1) - 1;
    if (tabs && ti >= 0 && ti < static_cast<long>(tabs->arr.size())) s.front = urlOf(tabs->arr[ti]);
  }
  return s;
}

namespace {
/** Parsed sessions by file: one is read again only once the browser rewrote it (they can be several MB) */
std::optional<BrowserSession> cachedSession(const fs::path& file, double mtime, BrowserSession (*parse)(const std::string&)) {
  static std::map<std::string, std::pair<double, BrowserSession>> parsed;
  const std::string key = file.u8string();
  if (auto it = parsed.find(key); it != parsed.end() && it->second.first == mtime) return it->second.second;
  auto bytes = readFile(key);
  if (!bytes) return std::nullopt;
  BrowserSession s = parse(*bytes);
  if (parsed.size() >= 16) parsed.clear();
  parsed[key] = {mtime, s};
  return s;
}
}  // namespace

std::vector<BrowserSession> browserSessions() {
#ifdef _WIN32
  const std::vector<std::string> chromium = {"AppData/Local/Google/Chrome/User Data", "AppData/Local/BraveSoftware/Brave-Browser/User Data",
                                             "AppData/Local/Microsoft/Edge/User Data", "AppData/Local/Chromium/User Data", "AppData/Local/Vivaldi/User Data"};
  const std::vector<std::string> firefox = {"AppData/Roaming/Mozilla/Firefox/Profiles"};
#else
  const std::vector<std::string> chromium = {".config/google-chrome", ".config/chromium", ".config/BraveSoftware/Brave-Browser", ".config/microsoft-edge",
                                             ".config/vivaldi", ".config/opera", ".var/app/com.brave.Browser/config/BraveSoftware/Brave-Browser",
                                             ".var/app/com.google.Chrome/config/google-chrome", ".var/app/org.chromium.Chromium/config/chromium",
                                             ".var/app/com.microsoft.Edge/config/microsoft-edge"};
  const std::vector<std::string> firefox = {".mozilla/firefox", ".var/app/org.mozilla.firefox/.mozilla/firefox", "snap/firefox/common/.mozilla/firefox"};
#endif
  const fs::path home = fs::u8path(homeDir());
  const double now = wallMs();
  std::vector<BrowserSession> found;
  for (const auto& rel : chromium) {
    for (const auto& profile : dirs(home / fs::u8path(rel))) {
      const fs::path sessions = profile / "Sessions";
      std::error_code ec;
      if (!fs::exists(sessions, ec)) continue;
      fs::path newest;
      double newestAt = 0;
      for (fs::directory_iterator it(sessions, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().filename().string().rfind("Session_", 0) != 0) continue;
        const double m = mtimeMs(it->path());
        if (m > newestAt) { newestAt = m; newest = it->path(); }
      }
      if (newest.empty() || now - newestAt >= FRESH_MS) continue;
      if (auto s = cachedSession(newest, newestAt, chromiumSession)) {
        s->writtenAt = newestAt;
        found.push_back(std::move(*s));
      }
    }
  }
  for (const auto& rel : firefox) {
    for (const auto& profile : dirs(home / fs::u8path(rel))) {
      const fs::path file = profile / "sessionstore-backups" / "recovery.jsonlz4";
      const double m = mtimeMs(file);
      if (!m || now - m >= FRESH_MS) continue;
      if (auto s = cachedSession(file, m, firefoxSession)) {
        s->writtenAt = m;
        found.push_back(std::move(*s));
      }
    }
  }
  return found;
}

}  // namespace gato
