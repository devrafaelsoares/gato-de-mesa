#pragma once
// Small things the app asks of the operating system: starting programs, opening folders,
// finding browsers. Port of src/main/browsers.ts.
#include <optional>
#include <string>
#include <vector>

namespace gato {

/** Wall-clock milliseconds since 1970: for times that are saved and survive a restart */
double wallMs();
/** Today as YYYY-MM-DD in local time */
std::string today();

/** A browser on this computer, and how to open its extensions page */
struct Browser {
  std::string id, name;
  /** The page where an unpacked extension is loaded */
  std::string page;
  /** Firefox loads the manifest file, temporarily; the others load the folder */
  bool firefox = false;
  /** Program and arguments that open a URL in it */
  std::vector<std::string> run;
};

/** The browsers installed here, the ones that can run the extension */
std::vector<Browser> installedBrowsers();
/** Starts a program without waiting for it; false when it could not be started */
bool spawnDetached(const std::vector<std::string>& args);
/** Opens a folder in the file manager, or a web address in the default browser */
bool openWithSystem(const std::string& target);
/** Text into the clipboard is done by the page itself; this finds the extension folder next to the program */
std::string extensionDir(const std::string& assetDir);
/** Whole file, or nullopt */
std::optional<std::string> readFile(const std::string& path);
std::string env(const char* name);
std::string homeDir();
bool exists(const std::string& path);

}  // namespace gato
