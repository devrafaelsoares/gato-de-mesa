#include "updater.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "system.hpp"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace gato {
namespace {

// ---------------------------------------------------------------- minimal JSON scanner

void skipWs(const std::string& s, size_t& i) {
  while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
}

bool parseJsonString(const std::string& s, size_t& i, std::string& out) {
  skipWs(s, i);
  if (i >= s.size() || s[i] != '"') return false;
  ++i;
  out.clear();
  while (i < s.size()) {
    char c = s[i++];
    if (c == '"') return true;
    if (c == '\\' && i < s.size()) {
      char e = s[i++];
      switch (e) {
        case '"': out.push_back('"'); break;
        case '\\': out.push_back('\\'); break;
        case '/': out.push_back('/'); break;
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        default: out.push_back(e); break;
      }
    } else {
      out.push_back(c);
    }
  }
  return false;
}

bool parseJsonUint(const std::string& s, size_t& i, uint64_t& out) {
  skipWs(s, i);
  if (i >= s.size() || s[i] < '0' || s[i] > '9') return false;
  uint64_t v = 0;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
    v = v * 10 + static_cast<uint64_t>(s[i++] - '0');
  }
  out = v;
  return true;
}

void skipJsonValue(const std::string& s, size_t& i) {
  skipWs(s, i);
  if (i >= s.size()) return;
  size_t start = i;
  if (s[i] == '"') {
    std::string tmp;
    parseJsonString(s, i, tmp);
    return;
  }
  if (s[i] == '{' || s[i] == '[') {
    char open = s[i];
    char close = open == '{' ? '}' : ']';
    int depth = 0;
    while (i < s.size()) {
      if (s[i] == '"') {
        std::string tmp;
        parseJsonString(s, i, tmp);
        continue;
      }
      if (s[i] == open) ++depth;
      else if (s[i] == close && --depth == 0) { ++i; break; }
      ++i;
    }
    return;
  }
  while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']') ++i;
  if (i == start) ++i;
}

std::vector<ReleaseAsset> parseAssetsArray(const std::string& s, size_t& i) {
  std::vector<ReleaseAsset> assets;
  skipWs(s, i);
  if (i >= s.size() || s[i] != '[') { skipJsonValue(s, i); return assets; }
  ++i;
  while (i < s.size()) {
    skipWs(s, i);
    if (i < s.size() && s[i] == ']') { ++i; break; }
    if (i < s.size() && s[i] == ',') { ++i; continue; }
    if (s[i] != '{') { skipJsonValue(s, i); continue; }
    ++i;
    ReleaseAsset a;
    while (i < s.size()) {
      skipWs(s, i);
      if (i < s.size() && s[i] == '}') { ++i; break; }
      if (i < s.size() && s[i] == ',') { ++i; continue; }
      std::string key;
      if (!parseJsonString(s, i, key)) { skipJsonValue(s, i); continue; }
      skipWs(s, i);
      if (i < s.size() && s[i] == ':') ++i;
      if (key == "name") parseJsonString(s, i, a.name);
      else if (key == "browser_download_url") parseJsonString(s, i, a.downloadUrl);
      else if (key == "size") parseJsonUint(s, i, a.size);
      else skipJsonValue(s, i);
    }
    if (!a.name.empty() && !a.downloadUrl.empty()) assets.push_back(std::move(a));
  }
  return assets;
}

std::string targetAssetName() {
#ifdef _WIN32
  return "GatoDeMesa-Setup.exe";
#else
  return "gato-de-mesa-linux-x64.tar.gz";
#endif
}

std::string stripV(const std::string& tag) {
  if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) return tag.substr(1);
  return tag;
}

// ---------------------------------------------------------------- HTTP & platform install

#ifdef _WIN32

struct HttpResult {
  int status = 0;
  std::string etag;
  std::string body;
  std::string error;
};

std::wstring toWide(const std::string& u8) {
  if (u8.empty()) return {};
  int n = MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), nullptr, 0);
  std::wstring out(n, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, u8.data(), static_cast<int>(u8.size()), out.data(), n);
  return out;
}

std::string toUtf8(const std::wstring& w) {
  if (w.empty()) return {};
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string out(n, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
  return out;
}

struct WinHttpHandle {
  HINTERNET h = nullptr;
  ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
  operator HINTERNET() const { return h; }
};

HttpResult winHttpGet(const std::string& url, const std::string& userAgent, const std::string& ifNoneMatch,
                      const std::string* saveToPath, uint64_t expectedSize,
                      const std::function<void(int)>& onProgress, const std::atomic<bool>& stopRequested) {
  HttpResult res;
  std::wstring wurl = toWide(url);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t host[256]{};
  wchar_t path[2048]{};
  uc.lpszHostName = host;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath = path;
  uc.dwUrlPathLength = 2048;
  if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc)) {
    res.error = "URL inválida";
    return res;
  }

  WinHttpHandle session{WinHttpOpen(toWide(userAgent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
  if (!session) { res.error = "Falha ao iniciar rede"; return res; }
  WinHttpSetTimeouts(session, 10000, 10000, 15000, 60000);

  WinHttpHandle conn{WinHttpConnect(session, host, uc.nPort, 0)};
  if (!conn) { res.error = "Falha ao conectar"; return res; }

  DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  WinHttpHandle req{WinHttpOpenRequest(conn, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                       WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
  if (!req) { res.error = "Falha na requisição"; return res; }

  DWORD redir = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
  WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &redir, sizeof(redir));

  std::wstring headers = L"Accept: application/vnd.github+json\r\n";
  if (!ifNoneMatch.empty()) headers += L"If-None-Match: " + toWide(ifNoneMatch) + L"\r\n";

  if (!WinHttpSendRequest(req, headers.c_str(), static_cast<DWORD>(headers.size()),
                          WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
      !WinHttpReceiveResponse(req, nullptr)) {
    res.error = "Sem resposta do servidor";
    return res;
  }

  DWORD status = 0, statusSize = sizeof(status);
  WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
  res.status = static_cast<int>(status);

  wchar_t etagBuf[256]{};
  DWORD etagSize = sizeof(etagBuf);
  if (WinHttpQueryHeaders(req, WINHTTP_QUERY_ETAG, WINHTTP_HEADER_NAME_BY_INDEX,
                          etagBuf, &etagSize, WINHTTP_NO_HEADER_INDEX)) {
    res.etag = toUtf8(etagBuf);
  }

  if (res.status == 304) return res;
  if (res.status < 200 || res.status >= 300) {
    res.error = "Servidor respondeu " + std::to_string(res.status);
    return res;
  }

  uint64_t total = expectedSize;
  wchar_t lenBuf[64]{};
  DWORD lenSize = sizeof(lenBuf);
  if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                          lenBuf, &lenSize, WINHTTP_NO_HEADER_INDEX)) {
    uint64_t cl = _wcstoui64(lenBuf, nullptr, 10);
    if (cl > 0) total = cl;
  }

  std::ofstream outFile;
  if (saveToPath) {
    outFile.open(*saveToPath, std::ios::binary | std::ios::trunc);
    if (!outFile) { res.error = "Não foi possível gravar arquivo temporário"; return res; }
  }

  char buf[32768];
  uint64_t received = 0;
  int lastPct = -1;
  while (!stopRequested.load()) {
    DWORD avail = 0;
    if (!WinHttpQueryDataAvailable(req, &avail)) { res.error = "Erro ao ler dados"; break; }
    if (avail == 0) break;
    while (avail > 0 && !stopRequested.load()) {
      DWORD toRead = std::min<DWORD>(avail, sizeof(buf));
      DWORD readBytes = 0;
      if (!WinHttpReadData(req, buf, toRead, &readBytes) || readBytes == 0) {
        avail = 0;
        break;
      }
      if (saveToPath) outFile.write(buf, readBytes);
      else res.body.append(buf, readBytes);
      received += readBytes;
      avail -= readBytes;
      if (onProgress && total > 0) {
        int pct = static_cast<int>(std::min<uint64_t>(100, (received * 100) / total));
        if (pct != lastPct) { lastPct = pct; onProgress(pct); }
      }
    }
  }
  if (saveToPath) outFile.close();
  if (stopRequested.load() && res.error.empty()) res.error = "Cancelado";
  return res;
}

#else

struct HttpResult {
  int status = 0;
  std::string etag;
  std::string body;
  std::string error;
};

int runProcess(const std::vector<std::string>& args, std::string* stdoutOut) {
  int pipefd[2] = {-1, -1};
  if (stdoutOut && pipe(pipefd) != 0) return -1;

  pid_t pid = fork();
  if (pid < 0) {
    if (stdoutOut) { close(pipefd[0]); close(pipefd[1]); }
    return -1;
  }
  if (pid == 0) {
    if (stdoutOut) {
      close(pipefd[0]);
      dup2(pipefd[1], STDOUT_FILENO);
      close(pipefd[1]);
    }
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) { dup2(devnull, STDERR_FILENO); close(devnull); }
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    execvp(argv[0], argv.data());
    _exit(127);
  }
  if (stdoutOut) {
    close(pipefd[1]);
    char buf[4096];
    ssize_t n;
    while ((n = read(pipefd[0], buf, sizeof(buf))) > 0) stdoutOut->append(buf, static_cast<size_t>(n));
    close(pipefd[0]);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

HttpResult curlGetApi(const std::string& url, const std::string& userAgent, const std::string& ifNoneMatch) {
  HttpResult res;
  std::string hdrPath = "/tmp/gato-upd-hdr-" + std::to_string(getpid()) + ".txt";
  std::vector<std::string> args = {
    "curl", "-sS", "-L", "--max-time", "15",
    "-D", hdrPath,
    "-H", "Accept: application/vnd.github+json",
    "-H", "User-Agent: " + userAgent,
  };
  if (!ifNoneMatch.empty()) {
    args.push_back("-H");
    args.push_back("If-None-Match: " + ifNoneMatch);
  }
  args.push_back(url);

  int rc = runProcess(args, &res.body);
  if (auto hdrs = readFile(hdrPath)) {
    std::istringstream iss(*hdrs);
    std::string line;
    while (std::getline(iss, line)) {
      if (line.rfind("HTTP/", 0) == 0) {
        std::istringstream ls(line);
        std::string proto;
        int code = 0;
        ls >> proto >> code;
        if (code > 0) res.status = code;
      } else {
        std::string lower = line;
        for (char& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (lower.rfind("etag:", 0) == 0) {
          std::string val = line.substr(5);
          while (!val.empty() && (val.front() == ' ' || val.front() == '\t')) val.erase(val.begin());
          while (!val.empty() && (val.back() == '\r' || val.back() == '\n' || val.back() == ' ')) val.pop_back();
          res.etag = val;
        }
      }
    }
  }
  unlink(hdrPath.c_str());

  if (rc == 127) { res.error = "curl não encontrado"; return res; }
  if (rc != 0 && res.status == 0) { res.error = "Sem resposta do servidor"; return res; }
  if (res.status != 304 && (res.status < 200 || res.status >= 300)) {
    res.error = "Servidor respondeu " + std::to_string(res.status);
  }
  return res;
}

bool curlDownloadFile(const std::string& url, const std::string& userAgent, const std::string& destPath,
                      uint64_t expectedSize, const std::function<void(int)>& onProgress,
                      const std::atomic<bool>& stopRequested, std::string& errOut) {
  pid_t pid = fork();
  if (pid < 0) { errOut = "Falha ao iniciar download"; return false; }
  if (pid == 0) {
    int devnull = open("/dev/null", O_WRONLY);
    if (devnull >= 0) { dup2(devnull, STDOUT_FILENO); dup2(devnull, STDERR_FILENO); close(devnull); }
    std::string uaHeader = "User-Agent: " + userAgent;
    const char* argv[] = {"curl", "-fL", "-sS", "--max-time", "180", "-H", uaHeader.c_str(), "-o", destPath.c_str(), url.c_str(), nullptr};
    execvp("curl", const_cast<char* const*>(argv));
    _exit(127);
  }

  int status = 0;
  int lastPct = -1;
  bool killed = false;
  int killTicks = 0;
  while (true) {
    if (stopRequested.load()) {
      if (!killed) {
        killed = true;
        kill(pid, SIGTERM);
      } else if (++killTicks >= 7) {
        kill(pid, SIGKILL);
      }
    }
    pid_t w = waitpid(pid, &status, WNOHANG);
    if (w == pid) break;
    if (w < 0 && errno != EINTR) break;
    if (expectedSize > 0 && onProgress) {
      struct stat st{};
      if (stat(destPath.c_str(), &st) == 0 && st.st_size >= 0) {
        int pct = static_cast<int>(std::min<uint64_t>(100, (static_cast<uint64_t>(st.st_size) * 100) / expectedSize));
        if (pct != lastPct) { lastPct = pct; onProgress(pct); }
      }
    }
    usleep(80000);
  }
  if (killed) { errOut = "Cancelado"; return false; }

  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    errOut = code == 127 ? "curl não encontrado" : "Download falhou";
    return false;
  }
  return true;
}

#endif

}  // namespace

std::optional<GitHubRelease> parseGitHubReleaseJson(const std::string& json) {
  size_t i = 0;
  skipWs(json, i);
  if (i >= json.size() || json[i] != '{') return std::nullopt;
  ++i;
  GitHubRelease rel;
  while (i < json.size()) {
    skipWs(json, i);
    if (i < json.size() && json[i] == '}') break;
    if (i < json.size() && json[i] == ',') { ++i; continue; }
    std::string key;
    if (!parseJsonString(json, i, key)) { skipJsonValue(json, i); continue; }
    skipWs(json, i);
    if (i < json.size() && json[i] == ':') ++i;
    if (key == "tag_name") parseJsonString(json, i, rel.tagName);
    else if (key == "html_url") parseJsonString(json, i, rel.htmlUrl);
    else if (key == "assets") rel.assets = parseAssetsArray(json, i);
    else skipJsonValue(json, i);
  }
  if (rel.tagName.empty()) return std::nullopt;
  return rel;
}

Updater::Updater(AppConfig config) : config_(std::move(config)) {}

Updater::~Updater() {
  stopRequested_.store(true);
  joinWorker();
}

void Updater::joinWorker() {
  if (worker_.joinable()) worker_.join();
}

UpdateInfo Updater::snapshot() const {
  std::lock_guard<std::mutex> lock(mu_);
  return info_;
}

std::optional<std::string> Updater::takeAvailableNotice() {
  std::lock_guard<std::mutex> lock(mu_);
  auto out = std::move(pendingNotice_);
  pendingNotice_.reset();
  return out;
}

bool Updater::takeQuitRequested() {
  std::lock_guard<std::mutex> lock(mu_);
  bool q = quitRequested_;
  quitRequested_ = false;
  return q;
}

bool Updater::tick(double nowMs) {
  if (!startupScheduled_) {
    if (startMs_ < 0) startMs_ = nowMs;
    if (nowMs - startMs_ >= config_.updateStartupDelayMs) {
      startupScheduled_ = true;
      check(false);
    }
  }
  std::lock_guard<std::mutex> lock(mu_);
  bool wasDirty = dirty_;
  dirty_ = false;
  return wasDirty;
}

void Updater::setState(const std::function<void(UpdateInfo&)>& fn) {
  std::lock_guard<std::mutex> lock(mu_);
  fn(info_);
  dirty_ = true;
}

void Updater::failCheck(bool manual, const std::string& message, double checkedWallMs) {
  setState([&](UpdateInfo& i) {
    i.status = manual ? UpdateStatus::Error : UpdateStatus::Idle;
    i.error = manual ? message : "";
    lastCheckedWallMs_ = checkedWallMs;
    busy_ = false;
  });
}

void Updater::failInstall(const std::string& message) {
  setState([&](UpdateInfo& i) {
    i.status = UpdateStatus::Error;
    i.progress = 0;
    i.error = message;
    busy_ = false;
  });
}

void Updater::check(bool manual) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (busy_ || stopRequested_.load()) return;
    double nowW = wallMs();
    if (!manual && lastCheckedWallMs_ > 0 && nowW - lastCheckedWallMs_ < config_.updateCooldownMs) return;
    busy_ = true;
    info_.status = UpdateStatus::Checking;
    info_.error.clear();
    dirty_ = true;
  }
  joinWorker();
  worker_ = std::thread([this, manual] { runCheck(manual); });
}

void Updater::runCheck(bool manual) {
  std::string ua = std::string("GatoDeMesa/") + GATO_VERSION;
  std::string etagCopy;
  {
    std::lock_guard<std::mutex> lock(mu_);
    etagCopy = etag_;
  }

#ifdef _WIN32
  HttpResult res = winHttpGet(config_.updateApiUrl, ua, etagCopy, nullptr, 0, nullptr, stopRequested_);
#else
  HttpResult res = curlGetApi(config_.updateApiUrl, ua, etagCopy);
#endif
  if (stopRequested_.load()) return;

  double nowW = wallMs();
  if (res.status == 304) {
    std::optional<GitHubRelease> cached;
    {
      std::lock_guard<std::mutex> lock(mu_);
      cached = cachedRelease_;
      lastCheckedWallMs_ = nowW;
    }
    if (cached) {
      applyRelease(*cached, manual);
      std::lock_guard<std::mutex> lock(mu_);
      busy_ = false;
      return;
    }
  }

  if (!res.error.empty()) return failCheck(manual, "Não foi possível verificar (" + res.error + ").", nowW);

  auto rel = parseGitHubReleaseJson(res.body);
  if (!rel) return failCheck(manual, "Resposta de versão inválida.", nowW);
  if (rel->htmlUrl.empty()) rel->htmlUrl = config_.releasesUrl;

  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!res.etag.empty()) etag_ = res.etag;
    cachedRelease_ = rel;
    lastCheckedWallMs_ = nowW;
  }
  applyRelease(*rel, manual);
  std::lock_guard<std::mutex> lock(mu_);
  busy_ = false;
}

void Updater::applyRelease(const GitHubRelease& rel, bool manual) {
  std::string latest = stripV(rel.tagName);
  if (!isNewerVersion(rel.tagName, GATO_VERSION)) {
    setState([&](UpdateInfo& i) {
      i.status = UpdateStatus::UpToDate;
      i.latestVersion = latest;
      i.releaseUrl = rel.htmlUrl;
      i.downloadUrl.clear();
      i.assetName.clear();
      i.assetSize = 0;
      i.progress = 0;
      i.error.clear();
    });
    return;
  }

  std::string want = targetAssetName();
  const ReleaseAsset* found = nullptr;
  for (const auto& a : rel.assets) {
    if (a.name == want) { found = &a; break; }
  }

  setState([&](UpdateInfo& i) {
    i.status = UpdateStatus::Available;
    i.latestVersion = latest;
    i.releaseUrl = rel.htmlUrl;
    i.downloadUrl = found ? found->downloadUrl : "";
    i.assetName = found ? found->name : "";
    i.assetSize = found ? found->size : 0;
    i.progress = 0;
    i.error.clear();
    if (!manual && notifiedVersion_ != latest) {
      notifiedVersion_ = latest;
      pendingNotice_ = "Versão v" + latest + " disponível!";
    }
  });
}

void Updater::downloadAndInstall() {
  std::string url, assetName, releaseUrl;
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (busy_) return;
    url = info_.downloadUrl;
    assetName = info_.assetName;
    releaseUrl = info_.releaseUrl;
    if (url.empty() || assetName.empty()) {
      openWithSystem(releaseUrl.empty() ? config_.releasesUrl : releaseUrl);
      return;
    }
    busy_ = true;
    info_.status = UpdateStatus::Downloading;
    info_.progress = 0;
    info_.error.clear();
    dirty_ = true;
  }
  joinWorker();
  worker_ = std::thread([this] { runDownloadAndInstall(); });
}

void Updater::runDownloadAndInstall() {
  UpdateInfo snap = snapshot();
  std::string ua = std::string("GatoDeMesa/") + GATO_VERSION;
  auto onProgress = [this](int pct) {
    setState([pct](UpdateInfo& i) {
      i.status = UpdateStatus::Downloading;
      i.progress = pct;
    });
  };

#ifdef _WIN32
  wchar_t tmpBuf[MAX_PATH]{};
  GetTempPathW(MAX_PATH, tmpBuf);
  std::string dir = toUtf8(tmpBuf) + "gato-de-mesa-update";
  CreateDirectoryA(dir.c_str(), nullptr);
  std::string destPath = dir + "\\" + snap.assetName;

  HttpResult res = winHttpGet(snap.downloadUrl, ua, "", &destPath, snap.assetSize, onProgress, stopRequested_);
  if (stopRequested_.load()) {
    DeleteFileA(destPath.c_str());
    return;
  }
  if (!res.error.empty()) {
    DeleteFileA(destPath.c_str());
    return failInstall("Falha ao baixar: " + res.error);
  }

  // Verify non-empty PE binary ("MZ") and expected size
  std::ifstream checkFile(destPath, std::ios::binary | std::ios::ate);
  uint64_t actualSize = checkFile ? static_cast<uint64_t>(checkFile.tellg()) : 0;
  char magic[2]{};
  if (checkFile) { checkFile.seekg(0); checkFile.read(magic, 2); }
  checkFile.close();
  if (actualSize == 0 || (snap.assetSize > 0 && actualSize != snap.assetSize) || magic[0] != 'M' || magic[1] != 'Z') {
    DeleteFileA(destPath.c_str());
    return failInstall("Arquivo baixado inválido ou incompleto.");
  }

  setState([](UpdateInfo& i) {
    i.status = UpdateStatus::Installing;
    i.progress = 100;
  });

  std::wstring wDest = toWide(destPath);
  std::wstring wArgs = L"/SILENT /CLOSEAPPLICATIONS /RESTARTAPPLICATIONS";
  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.lpVerb = L"open";
  sei.lpFile = wDest.c_str();
  sei.lpParameters = wArgs.c_str();
  sei.nShow = SW_SHOWNORMAL;
  if (!ShellExecuteExW(&sei)) {
    return failInstall("Não foi possível abrir o instalador.");
  }
  setState([this](UpdateInfo&) {
    quitRequested_ = true;
    busy_ = false;
  });

#else
  std::string tmpDir = "/tmp/gato-de-mesa-update-" + std::to_string(getpid());
  mkdir(tmpDir.c_str(), 0700);
  std::string destPath = tmpDir + "/" + snap.assetName;
  std::string err;
  auto cleanupTmp = [&]() { runProcess({"rm", "-rf", tmpDir}, nullptr); };

  if (!curlDownloadFile(snap.downloadUrl, ua, destPath, snap.assetSize, onProgress, stopRequested_, err)) {
    cleanupTmp();
    if (!stopRequested_.load()) failInstall("Falha ao baixar: " + err);
    return;
  }

  struct stat st{};
  if (stat(destPath.c_str(), &st) != 0 || st.st_size <= 0 ||
      (snap.assetSize > 0 && static_cast<uint64_t>(st.st_size) != snap.assetSize)) {
    cleanupTmp();
    return failInstall("Arquivo baixado incompleto.");
  }

  setState([](UpdateInfo& i) {
    i.status = UpdateStatus::Installing;
    i.progress = 100;
  });

  std::string extractDir = tmpDir + "/extract";
  mkdir(extractDir.c_str(), 0700);
  if (runProcess({"tar", "-xzf", destPath, "-C", extractDir}, nullptr) != 0) {
    cleanupTmp();
    return failInstall("Falha ao extrair a atualização.");
  }

  std::string installer = extractDir + "/gato-de-mesa/instalar.sh";
  if (!exists(installer)) installer = extractDir + "/instalar.sh";
  if (!exists(installer)) {
    cleanupTmp();
    return failInstall("Instalador não encontrado no pacote.");
  }

  const std::string envPrefix = env("PREFIX");
  std::string prefix = envPrefix.empty() ? (homeDir() + "/.local") : envPrefix;
  std::string binPath = prefix + "/bin/gato-de-mesa";
  // the braces matter: without them "a && b & c" runs the install in the background
  // and the cleanup at once, deleting the installer before it starts
  if (!spawnDetached({"sh", "-c",
                      "sleep 0.35; sh \"$1\" >/dev/null 2>&1 && { nohup \"$2\" >/dev/null 2>&1 & }; rm -rf \"$3\"",
                      "_", installer, binPath, tmpDir})) {
    cleanupTmp();
    return failInstall("Não foi possível iniciar o instalador.");
  }
  setState([this](UpdateInfo&) {
    quitRequested_ = true;
    busy_ = false;
  });
#endif
}

void Updater::openReleasePage() {
  UpdateInfo snap = snapshot();
  openWithSystem(snap.releaseUrl.empty() ? config_.releasesUrl : snap.releaseUrl);
}

}  // namespace gato
