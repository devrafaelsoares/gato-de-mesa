#pragma once
// Port of src/domain/focus.ts: which sites study mode closes, and what the cat calls them.
#include <optional>
#include <string>
#include <vector>

namespace gato {

/** Sites the browser extension can report; the cat only ever shows these labels or the user's own domains */
bool isDistraction(const std::string& id);
/** "instagram" -> "Instagram"; "other" -> "Site" */
std::string distractionLabel(const std::string& id);

/** A site to close: which known site it is (or "other"), its domain, and the name the cat shows */
struct Target {
  std::string id, domain, name;
};

/** What study mode closes until the user changes the list; YouTube stays out, it is often where the class is */
const std::vector<std::string>& defaultBlocked();
constexpr size_t MAX_BLOCKED = 40;

/** "https://www.Netflix.com/browse" -> "netflix.com"; nullopt when it isn't a plain domain. Only [a-z0-9.-] ever comes out. */
std::optional<std::string> normalizeDomain(const std::string& input);
/** The target for a blocked domain: known sites keep their proper name, the others show their domain */
Target targetOf(const std::string& domain);
/** Which blocked site a tab's address belongs to, if any (web pages only) */
std::optional<Target> matchUrl(const std::string& url, const std::vector<std::string>& blocked);
/** For window titles: "Instagram", or "netflix" for netflix.com */
std::string windowName(const Target& t);
/** The extension's site id as a domain, for a target when no domain came with it */
std::string domainOf(const std::string& id);

}  // namespace gato
