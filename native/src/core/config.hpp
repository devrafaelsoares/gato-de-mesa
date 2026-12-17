#pragma once
// Centralized application configuration for the native app.
// Precedence: process env -> .env file -> compile-time defines -> safe defaults.
#include <string>

#ifndef GATO_UPDATE_API_URL
#define GATO_UPDATE_API_URL "https://api.github.com/repos/devrafaelsoares/gato-de-mesa/releases/latest"
#endif

#ifndef GATO_RELEASES_URL
#define GATO_RELEASES_URL "https://github.com/devrafaelsoares/gato-de-mesa/releases/latest"
#endif

#ifndef GATO_UPDATE_STARTUP_DELAY_MS
#define GATO_UPDATE_STARTUP_DELAY_MS 4500.0
#endif

#ifndef GATO_UPDATE_COOLDOWN_MS
#define GATO_UPDATE_COOLDOWN_MS 21600000.0
#endif

namespace gato {

struct AppConfig {
  std::string updateApiUrl = GATO_UPDATE_API_URL;
  std::string releasesUrl = GATO_RELEASES_URL;
  double updateStartupDelayMs = GATO_UPDATE_STARTUP_DELAY_MS;
  double updateCooldownMs = GATO_UPDATE_COOLDOWN_MS;
};

/** Loads configuration from environment variables and an optional .env file next to assetDir/cwd. */
AppConfig loadConfig(const std::string& assetDir = "");

}  // namespace gato
