#pragma once
// Port of src/infrastructure/browserTabs.ts: open tabs, read from the files browsers keep their session in,
// so the cat can see a distracting tab without any browser extension.
#include <optional>
#include <string>
#include <vector>

namespace gato {

/** What a browser has open: every tab's URL, and the one in front in its active window */
struct BrowserSession {
  std::vector<std::string> urls;
  std::optional<std::string> front;
  /** When the browser last wrote it, wall-clock ms */
  double writtenAt = 0;
};

/** Replays a Chromium "SNSS" session command log */
BrowserSession chromiumSession(const std::string& file);
/** Reads a Firefox recovery.jsonlz4 file */
BrowserSession firefoxSession(const std::string& file);
/** The sessions of the browsers found on this computer, written in the last day */
std::vector<BrowserSession> browserSessions();

}  // namespace gato
