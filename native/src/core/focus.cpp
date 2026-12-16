#include "focus.hpp"

#include <algorithm>
#include <cctype>

namespace gato {
namespace {

struct Known {
  const char* id;
  const char* label;
  std::vector<std::string> domains;
};

const std::vector<Known>& known() {
  static const std::vector<Known> k = {
      {"instagram", "Instagram", {"instagram.com"}}, {"tiktok", "TikTok", {"tiktok.com"}},
      {"facebook", "Facebook", {"facebook.com", "fb.com"}}, {"x", "X", {"x.com", "twitter.com"}},
      {"youtube", "YouTube", {"youtube.com", "youtu.be"}}, {"reddit", "Reddit", {"reddit.com"}},
  };
  return k;
}

bool endsWith(const std::string& s, const std::string& tail) {
  return s.size() >= tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0;
}
bool covers(const std::string& host, const std::string& domain) { return host == domain || endsWith(host, "." + domain); }

std::string lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

/** The host of an http(s) URL, lowercased, without credentials, port or a trailing dot; empty if it has none */
std::string hostOf(const std::string& url, std::string* scheme = nullptr) {
  const auto sep = url.find("://");
  if (sep == std::string::npos) return "";
  if (scheme) *scheme = lower(url.substr(0, sep));
  std::string rest = url.substr(sep + 3);
  rest = rest.substr(0, rest.find_first_of("/?#"));
  if (const auto at = rest.rfind('@'); at != std::string::npos) rest = rest.substr(at + 1);
  if (!rest.empty() && rest[0] == '[') return "";  // IPv6 literal: never a site on the list
  rest = rest.substr(0, rest.find(':'));
  return lower(rest);
}

/** ([a-z0-9-]+\.)+[a-z]{2,} */
bool plainDomain(const std::string& host) {
  if (host.empty() || host.size() > 80) return false;
  size_t start = 0, labels = 0;
  while (true) {
    const auto dot = host.find('.', start);
    const std::string label = host.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
    if (label.empty()) return false;
    if (dot == std::string::npos) {
      // the last label: letters only, two or more
      return labels > 0 && label.size() >= 2 && std::all_of(label.begin(), label.end(), [](char c) { return c >= 'a' && c <= 'z'; });
    }
    if (!std::all_of(label.begin(), label.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }))
      return false;
    labels++;
    start = dot + 1;
  }
}

}  // namespace

bool isDistraction(const std::string& id) {
  return id == "other" || std::any_of(known().begin(), known().end(), [&](const Known& k) { return id == k.id; });
}

std::string distractionLabel(const std::string& id) {
  for (const auto& k : known())
    if (id == k.id) return k.label;
  return "Site";
}

const std::vector<std::string>& defaultBlocked() {
  static const std::vector<std::string> d = {"instagram.com", "tiktok.com", "facebook.com", "x.com", "twitter.com", "reddit.com"};
  return d;
}

std::optional<std::string> normalizeDomain(const std::string& input) {
  std::string text = input;
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return std::nullopt;
  text = lower(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
  // no scheme: read it as a web address
  size_t letters = 0;
  while (letters < text.size() && text[letters] >= 'a' && text[letters] <= 'z') letters++;
  if (!(letters > 0 && text.compare(letters, 3, "://") == 0)) text = "https://" + text;
  std::string host = hostOf(text);
  if (host.rfind("www.", 0) == 0) host = host.substr(4);
  if (!host.empty() && host.back() == '.') host.pop_back();
  return plainDomain(host) ? std::optional<std::string>(host) : std::nullopt;
}

Target targetOf(const std::string& domain) {
  for (const auto& k : known())
    for (const auto& d : k.domains)
      if (covers(domain, d)) return {k.id, domain, k.label};
  return {"other", domain, domain};
}

std::optional<Target> matchUrl(const std::string& url, const std::vector<std::string>& blocked) {
  std::string scheme;
  std::string host = hostOf(url, &scheme);
  if (scheme != "http" && scheme != "https") return std::nullopt;
  if (host.rfind("www.", 0) == 0) host = host.substr(4);
  for (const auto& d : blocked)
    if (covers(host, d)) return targetOf(d);
  return std::nullopt;
}

std::string windowName(const Target& t) { return t.id == "other" ? t.domain.substr(0, t.domain.find('.')) : t.name; }

std::string domainOf(const std::string& id) {
  for (const auto& k : known())
    if (id == k.id) return k.domains.front();
  return "distracao";
}

}  // namespace gato
