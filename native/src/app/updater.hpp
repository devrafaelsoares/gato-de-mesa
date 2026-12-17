#pragma once
// Background auto-updater for the native app (Windows via WinHTTP + Inno Setup,
// Linux via curl + tar + instalar.sh).
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../core/config.hpp"
#include "../core/version.hpp"

namespace gato {

enum class UpdateStatus { Idle, Checking, UpToDate, Available, Downloading, Installing, Error };

struct UpdateInfo {
  std::string currentVersion = GATO_VERSION;
  UpdateStatus status = UpdateStatus::Idle;
  std::string latestVersion;
  std::string releaseUrl;
  std::string downloadUrl;
  std::string assetName;
  uint64_t assetSize = 0;
  int progress = 0;
  std::string error;
};

struct ReleaseAsset {
  std::string name;
  std::string downloadUrl;
  uint64_t size = 0;
};

struct GitHubRelease {
  std::string tagName;
  std::string htmlUrl;
  std::vector<ReleaseAsset> assets;
};

/** Extracts tag_name, html_url, and assets from GitHub's /releases/latest JSON. */
std::optional<GitHubRelease> parseGitHubReleaseJson(const std::string& json);

class Updater {
 public:
  explicit Updater(AppConfig config);
  ~Updater();

  Updater(const Updater&) = delete;
  Updater& operator=(const Updater&) = delete;

  /** Called from the main loop; returns true when UpdateInfo changed since the last poll. */
  bool tick(double nowMs);

  UpdateInfo snapshot() const;
  /** Returns the new version string once when first discovered in the background. */
  std::optional<std::string> takeAvailableNotice();
  /** True once when the installer was launched and the app should exit cleanly on the main thread. */
  bool takeQuitRequested();

  void check(bool manual);
  void downloadAndInstall();
  void openReleasePage();

 private:
  void joinWorker();
  void runCheck(bool manual);
  void runDownloadAndInstall();
  void applyRelease(const GitHubRelease& rel, bool manual);
  void setState(const std::function<void(UpdateInfo&)>& fn);
  void failCheck(bool manual, const std::string& message, double checkedWallMs);
  void failInstall(const std::string& message);

  AppConfig config_;
  mutable std::mutex mu_;
  UpdateInfo info_;
  std::string etag_;
  std::optional<GitHubRelease> cachedRelease_;
  std::string notifiedVersion_;
  std::optional<std::string> pendingNotice_;
  bool dirty_ = false;
  bool busy_ = false;
  bool quitRequested_ = false;
  bool startupScheduled_ = false;
  double startMs_ = -1;
  double lastCheckedWallMs_ = 0;

  std::atomic<bool> stopRequested_{false};
  std::thread worker_;
};

}  // namespace gato
