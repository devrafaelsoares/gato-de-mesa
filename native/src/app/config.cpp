#include "../core/config.hpp"

#include <cstdlib>
#include <map>
#include <sstream>

#include "system.hpp"

namespace gato {
namespace {

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
  return s.substr(a, b - a);
}

void parseDotEnvInto(const std::string& content, std::map<std::string, std::string>& out) {
  std::istringstream iss(content);
  std::string raw;
  while (std::getline(iss, raw)) {
    std::string line = trim(raw);
    if (line.empty() || line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos || eq == 0) continue;
    std::string key = trim(line.substr(0, eq));
    std::string val = trim(line.substr(eq + 1));
    if (val.size() >= 2 && ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
      val = val.substr(1, val.size() - 2);
    }
    if (!key.empty()) out[key] = val;
  }
}

bool isValidHttpUrl(const std::string& u) {
  return u.rfind("https://", 0) == 0 || u.rfind("http://", 0) == 0;
}

double parseNonNegDouble(const std::string& raw, double fallback) {
  if (raw.empty()) return fallback;
  char* end = nullptr;
  double v = std::strtod(raw.c_str(), &end);
  if (end == raw.c_str() || *end != '\0' || v < 0) return fallback;
  return v;
}

}  // namespace

AppConfig loadConfig(const std::string& assetDir) {
  AppConfig cfg;
  std::map<std::string, std::string> fileEnv;

  if (auto content = readFile(".env")) parseDotEnvInto(*content, fileEnv);
  if (!assetDir.empty()) {
    if (auto content = readFile(assetDir + "/../.env")) parseDotEnvInto(*content, fileEnv);
  }

  auto get = [&](const char* key) -> std::string {
    if (const char* env = std::getenv(key)) return env;
    auto it = fileEnv.find(key);
    return it != fileEnv.end() ? it->second : "";
  };

  if (auto u = get("GATO_UPDATE_API_URL"); isValidHttpUrl(u)) cfg.updateApiUrl = u;
  if (auto u = get("GATO_RELEASES_URL"); isValidHttpUrl(u)) cfg.releasesUrl = u;
  cfg.updateStartupDelayMs = parseNonNegDouble(get("GATO_UPDATE_STARTUP_DELAY_MS"), cfg.updateStartupDelayMs);
  cfg.updateCooldownMs = parseNonNegDouble(get("GATO_UPDATE_COOLDOWN_MS"), cfg.updateCooldownMs);
  return cfg;
}

}  // namespace gato
