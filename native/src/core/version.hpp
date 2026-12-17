#pragma once
// App version and semver comparison, shared by the native app and updater.
#include <optional>
#include <string>
#include <tuple>

#ifndef GATO_VERSION
#define GATO_VERSION "0.1.0"
#endif

namespace gato {

struct Semver {
  int major = 0;
  int minor = 0;
  int patch = 0;
};

inline std::optional<Semver> parseSemver(const std::string& raw) {
  size_t i = 0;
  while (i < raw.size() && (raw[i] == ' ' || raw[i] == '\t')) ++i;
  if (i < raw.size() && (raw[i] == 'v' || raw[i] == 'V')) ++i;

  int parts[3] = {0, 0, 0};
  for (int p = 0; p < 3; ++p) {
    if (i >= raw.size() || raw[i] < '0' || raw[i] > '9') return std::nullopt;
    long val = 0;
    while (i < raw.size() && raw[i] >= '0' && raw[i] <= '9') {
      val = val * 10 + (raw[i] - '0');
      if (val > 1000000) return std::nullopt;
      ++i;
    }
    parts[p] = static_cast<int>(val);
    if (p < 2) {
      if (i >= raw.size() || raw[i] != '.') return std::nullopt;
      ++i;
    }
  }
  if (i < raw.size() && raw[i] != '-' && raw[i] != '+' && raw[i] != ' ' && raw[i] != '\t') {
    return std::nullopt;
  }
  return Semver{parts[0], parts[1], parts[2]};
}

inline bool isNewerVersion(const std::string& remote, const std::string& current) {
  auto r = parseSemver(remote);
  auto c = parseSemver(current);
  if (!r || !c) return false;
  return std::tie(r->major, r->minor, r->patch) > std::tie(c->major, c->minor, c->patch);
}

}  // namespace gato
