#include "ini_settings_store.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <map>

#include "../core/focus.hpp"
#include <sstream>

namespace gato {
namespace {

const std::map<std::string, Size> SIZE_NAMES = {{"big", Size::Big}, {"small", Size::Small}, {"mini", Size::Mini}};

std::string sizeName(Size size) {
  for (const auto& [name, s] : SIZE_NAMES)
    if (s == size) return name;
  return "small";
}

std::string hex(uint32_t color) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "%06x", color & 0xffffff);
  return buf;
}

}  // namespace

Settings IniSettingsStore::load() {
  Settings s;
  std::ifstream in(std::filesystem::u8path(file_));
  std::string line;
  std::optional<int> x, y;
  std::optional<std::vector<std::string>> sites;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const auto eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    try {
      if (key == "skin") s.skinId = value;
      else if (key == "size" && SIZE_NAMES.count(value)) s.size = SIZE_NAMES.at(value);
      else if (key == "keyboardColor") s.keyboardColor = std::stoul(value, nullptr, 16);
      else if (key == "mouseColor") s.mouseColor = std::stoul(value, nullptr, 16);
      else if (key == "privacy") s.privacy = value == "1";
      else if (key == "greenScreen") s.greenScreen = value == "1";
      else if (key == "theme") s.theme = value == "christmas" ? ThemeChoice::Christmas : value == "none" ? ThemeChoice::Off : ThemeChoice::Auto;
      else if (key == "pointerGrab") s.pointerGrab = value == "1";
      else if (key == "blockedSites") {
        sites = std::vector<std::string>{};
        std::stringstream list(value);
        std::string d;
        // the file can be edited by hand: domains go into commands, so only clean ones are kept
        while (std::getline(list, d, ','))
          if (auto n = normalizeDomain(d); n && std::find(sites->begin(), sites->end(), *n) == sites->end() && sites->size() < MAX_BLOCKED)
            sites->push_back(*n);
      }
      else if (key == "focusGuard") s.focusGuard = value == "1";
      else if (key == "studyUntil") s.studyUntil = std::stod(value);
      else if (key == "studyLength") s.studyLength = std::stod(value);
      else if (key == "breakUntil") s.breakUntil = std::stod(value);
      else if (key == "closedDay") s.closedDay = value.substr(0, 10);
      else if (key == "closedCount") s.closedCount = std::max(0, std::stoi(value));
      else if (key == "keyControl") s.keyControl = value == "granted" ? KeyControl::Granted : value == "denied" ? KeyControl::Denied : KeyControl::Ask;
      else if (key == "keyToken" && value.size() < 256 && value.find_first_of("\r\n") == std::string::npos) s.keyToken = value;
      else if (key == "x") x = std::stoi(value);
      else if (key == "y") y = std::stoi(value);
    } catch (...) {
      // a damaged line keeps its default
    }
  }
  if (x && y) s.position = {{*x, *y}};
  s.blockedSites = sites.value_or(defaultBlocked());
  return s;
}

void IniSettingsStore::save(const Settings& s) {
  const auto path = std::filesystem::u8path(file_);
  std::error_code ec;
  std::filesystem::create_directories(path.parent_path(), ec);
  std::ostringstream out;
  out << "skin=" << s.skinId << "\nsize=" << sizeName(s.size) << "\nkeyboardColor=" << hex(s.keyboardColor)
      << "\nmouseColor=" << hex(s.mouseColor) << "\nprivacy=" << (s.privacy ? 1 : 0) << "\ngreenScreen=" << (s.greenScreen ? 1 : 0)
      << "\ntheme=" << (s.theme == ThemeChoice::Christmas ? "christmas" : s.theme == ThemeChoice::Off ? "none" : "auto")
      << "\npointerGrab=" << (s.pointerGrab ? 1 : 0) << "\nfocusGuard=" << (s.focusGuard ? 1 : 0) << "\nblockedSites=";
  for (size_t i = 0; i < s.blockedSites.size(); i++) out << (i ? "," : "") << s.blockedSites[i];
  out << "\nclosedDay=" << s.closedDay << "\nclosedCount=" << s.closedCount << "\n";
  out << "keyControl=" << (s.keyControl == KeyControl::Granted ? "granted" : s.keyControl == KeyControl::Denied ? "denied" : "ask") << "\n";
  if (!s.keyToken.empty()) out << "keyToken=" << s.keyToken << "\n";
  out.precision(17);
  if (s.studyUntil) out << "studyUntil=" << *s.studyUntil << "\n";
  if (s.studyLength) out << "studyLength=" << *s.studyLength << "\n";
  if (s.breakUntil) out << "breakUntil=" << *s.breakUntil << "\n";
  if (s.position) out << "x=" << s.position->first << "\ny=" << s.position->second << "\n";
  // write then rename: a crash mid-write never leaves a half file
  const auto tmp = path.string() + ".tmp";
  {
    std::ofstream f(std::filesystem::u8path(tmp), std::ios::trunc);
    f << out.str();
    f.flush();
    if (!f) return;
  }
  std::filesystem::rename(std::filesystem::u8path(tmp), path, ec);
}

}  // namespace gato
