#include "focus_bridge.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>

#include "../core/focus.hpp"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using socklen_t = int;
#define CLOSESOCK closesocket
constexpr int SEND_FLAGS = 0;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSESOCK close
constexpr int SEND_FLAGS = MSG_NOSIGNAL;  // a closed tab never kills the cat with SIGPIPE
#endif

namespace gato {
namespace {

constexpr size_t MAX_BODY = 2048, MAX_HEAD = 8192;
constexpr double CONN_TIMEOUT_MS = 4000;

bool nonBlocking(long long fd) {
#ifdef _WIN32
  u_long on = 1;
  return ioctlsocket(static_cast<SOCKET>(fd), FIONBIO, &on) == 0;
#else
  const int flags = fcntl(static_cast<int>(fd), F_GETFL, 0);
  return flags >= 0 && fcntl(static_cast<int>(fd), F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

bool wouldBlock() {
#ifdef _WIN32
  return WSAGetLastError() == WSAEWOULDBLOCK;
#else
  return errno == EAGAIN || errno == EWOULDBLOCK;
#endif
}

constexpr const char* EXTENSION_ID = "cogdacoicpidgfbanmmamignnbbndlce";

std::string lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

/** The app's own extension: Chromium browsers get its fixed id (from the "key" in extension/manifest.json);
 *  Firefox gives every install a random uuid, so there any extension origin is accepted. Port of focusBridge.ts */
bool extensionOrigin(const std::string& origin) {
  const std::string o = lower(origin);
  if (o == std::string("chrome-extension://") + EXTENSION_ID) return true;
  const std::string moz = "moz-extension://";
  if (o.rfind(moz, 0) != 0 || o.size() == moz.size()) return false;
  return std::all_of(o.begin() + moz.size(), o.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) || c == '-'; });
}

/** The page is ours only when the browser reached it as 127.0.0.1 or localhost on our port (no DNS rebinding) */
bool ownHost(const std::string& host) {
  const std::string port = ":" + std::to_string(FOCUS_BRIDGE_PORT);
  return host == "127.0.0.1" + port || host == "localhost" + port;
}
bool ownOrigin(const std::string& origin) { return ownHost(origin.rfind("http://", 0) == 0 ? origin.substr(7) : ""); }

const char* reason(int status) {
  switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 413: return "Payload Too Large";
    default: return "Error";
  }
}

}  // namespace

std::string jsonQuote(const std::string& text) {
  std::string out = "\"";
  for (unsigned char c : text) {
    if (c == '"' || c == '\\') { out += '\\'; out += static_cast<char>(c); }
    else if (c == '\n') out += "\\n";
    else if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
    else if (c == '<') out += "\\u003c";  // never closes a <script> it is pasted into
    else out += static_cast<char>(c);
  }
  return out + "\"";
}

std::string jsonString(const std::string& json, const std::string& key) {
  const std::string quoted = "\"" + key + "\"";
  size_t at = json.find(quoted);
  if (at == std::string::npos) return "";
  at = json.find_first_not_of(" \t\r\n", at + quoted.size());
  if (at == std::string::npos || json[at] != ':') return "";
  at = json.find_first_not_of(" \t\r\n", at + 1);
  if (at == std::string::npos || json[at] != '"') return "";
  std::string out;
  for (size_t i = at + 1; i < json.size(); i++) {
    const char c = json[i];
    if (c == '"') return out;
    if (c == '\\' && i + 1 < json.size()) {
      const char e = json[++i];
      out += e == 'n' ? '\n' : e == 't' ? '\t' : e;
    } else {
      out += c;
    }
  }
  return "";
}

struct FocusBridge::Conn {
  long long fd;
  double since;
  std::string in, out;
  size_t sent = 0;
  bool answered = false;
};

FocusBridge::FocusBridge(Handlers handlers) : on_(std::move(handlers)) {
#ifdef _WIN32
  WSADATA data;
  WSAStartup(MAKEWORD(2, 2), &data);
#endif
}

FocusBridge::~FocusBridge() {
  stop();
#ifdef _WIN32
  WSACleanup();
#endif
}

bool FocusBridge::listening() const { return server_ >= 0; }

bool FocusBridge::start() {
  if (server_ >= 0) return true;
  const auto fd = static_cast<long long>(socket(AF_INET, SOCK_STREAM, 0));
  if (fd < 0) return false;
#ifndef _WIN32
  const int yes = 1;
  setsockopt(static_cast<int>(fd), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
#endif
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(FOCUS_BRIDGE_PORT);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // 127.0.0.1 only: nothing on the network can reach it
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0 || listen(fd, 8) != 0 || !nonBlocking(fd)) {
    CLOSESOCK(fd);
    return false;
  }
  server_ = fd;
  return true;
}

void FocusBridge::stop() {
  for (auto& c : conns_) CLOSESOCK(c->fd);
  conns_.clear();
  if (server_ >= 0) CLOSESOCK(server_);
  server_ = -1;
}

void FocusBridge::poll(double nowMs) {
  if (server_ < 0) return;
  for (int i = 0; i < 8; i++) {
    const auto fd = static_cast<long long>(accept(server_, nullptr, nullptr));
    if (fd < 0) break;
    nonBlocking(fd);
    conns_.push_back(std::make_unique<Conn>(Conn{fd, nowMs, {}, {}, 0, false}));
  }
  for (auto it = conns_.begin(); it != conns_.end();) {
    Conn& c = **it;
    bool done = nowMs - c.since > CONN_TIMEOUT_MS;
    if (!c.answered && !done) {
      char buf[4096];
      while (true) {
        const auto n = recv(c.fd, buf, sizeof buf, 0);
        if (n > 0) { c.in.append(buf, static_cast<size_t>(n)); if (c.in.size() > MAX_HEAD + MAX_BODY) break; continue; }
        if (n == 0 || !wouldBlock()) done = true;
        break;
      }
      const auto headEnd = c.in.find("\r\n\r\n");
      if (headEnd != std::string::npos || c.in.size() > MAX_HEAD + MAX_BODY) {
        Reply r;
        std::string method, path;
        std::map<std::string, std::string> headers;
        size_t length = 0;
        bool complete = true;
        if (headEnd == std::string::npos) {
          r = {413, "text/plain", ""};
        } else {
          const std::string head = c.in.substr(0, headEnd);
          const auto lineEnd = head.find("\r\n");
          const std::string first = head.substr(0, lineEnd);
          const auto sp1 = first.find(' '), sp2 = first.find(' ', sp1 + 1);
          method = first.substr(0, sp1);
          path = sp1 == std::string::npos ? "" : first.substr(sp1 + 1, sp2 - sp1 - 1);
          for (size_t at = lineEnd; at != std::string::npos && at < head.size();) {
            const auto next = head.find("\r\n", at + 2);
            const std::string line = head.substr(at + 2, next == std::string::npos ? std::string::npos : next - at - 2);
            const auto colon = line.find(':');
            if (colon != std::string::npos) {
              std::string value = line.substr(colon + 1);
              value.erase(0, value.find_first_not_of(' '));
              headers[lower(line.substr(0, colon))] = value;
            }
            at = next;
          }
          try { length = headers.count("content-length") ? std::stoul(headers["content-length"]) : 0; } catch (...) { length = MAX_BODY + 1; }
          if (length > MAX_BODY) r = {413, "text/plain", ""};
          else if (c.in.size() < headEnd + 4 + length) complete = false;
          else r = answer(method, path, headers, c.in.substr(headEnd + 4, length));
        }
        if (complete) {
          std::string extra;
          const std::string origin = headers.count("origin") ? headers["origin"] : "";
          if (extensionOrigin(origin)) extra = "Access-Control-Allow-Origin: " + origin + "\r\nVary: Origin\r\n";
          if (method == "OPTIONS" && r.status == 204)
            extra += "Access-Control-Allow-Methods: GET, POST\r\nAccess-Control-Allow-Headers: Content-Type\r\n";
          c.out = "HTTP/1.1 " + std::to_string(r.status) + " " + reason(r.status) + "\r\nContent-Type: " + r.type +
                  "\r\nContent-Length: " + std::to_string(r.body.size()) +
                  "\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n" + extra + "\r\n" + r.body;
          c.answered = true;
        }
      }
    }
    if (c.answered && !done) {
      while (c.sent < c.out.size()) {
        const auto n = send(c.fd, c.out.data() + c.sent, static_cast<int>(c.out.size() - c.sent), SEND_FLAGS);
        if (n > 0) { c.sent += static_cast<size_t>(n); continue; }
        if (!wouldBlock()) done = true;
        break;
      }
      if (c.sent >= c.out.size()) done = true;
    }
    if (done) {
      CLOSESOCK(c.fd);
      it = conns_.erase(it);
    } else {
      ++it;
    }
  }
}

Reply FocusBridge::answer(const std::string& method, const std::string& path, const std::map<std::string, std::string>& headers,
                          const std::string& body) {
  auto header = [&](const char* name) {
    const auto it = headers.find(name);
    return it == headers.end() ? std::string() : it->second;
  };
  const std::string origin = header("origin");

  // the installer page: only when the browser came to 127.0.0.1/localhost on our port, and posts only from the page itself
  if (path == "/instalar" || path.rfind("/instalar/", 0) == 0 || path == "/") {
    if (!ownHost(header("host"))) return {403, "text/plain", ""};
    if (method != "GET" && !ownOrigin(origin)) return {403, "text/plain", ""};
    if (path == "/") return {200, "text/html; charset=utf-8", "<!doctype html><meta http-equiv=refresh content=\"0; url=/instalar\">"};
    return on_.page ? on_.page(method, path, body) : Reply{404, "text/plain", ""};
  }

  if (!extensionOrigin(origin)) return {403, "text/plain", ""};
  if (method == "OPTIONS") return {204, "text/plain", ""};
  if (method == "GET" && path == "/study") {
    // the extension follows the app's list while the app's study mode is on
    std::string sites = "[";
    const auto list = on_.blocked ? on_.blocked() : std::vector<std::string>{};
    for (size_t i = 0; i < list.size(); i++) sites += (i ? "," : "") + jsonQuote(list[i]);
    sites += "]";
    return {200, "application/json", std::string("{\"on\":") + (on_.studyOn && on_.studyOn() ? "true" : "false") + ",\"sites\":" + sites + "}"};
  }
  if (method != "POST" || path != "/distraction") return {404, "text/plain", ""};
  const std::string site = jsonString(body, "site");
  if (!isDistraction(site)) return {400, "text/plain", ""};
  const std::string domain = jsonString(body, "domain").substr(0, 100);
  const int closeIn = std::clamp(on_.distraction ? on_.distraction(site, domain) : 0, 0, 15000);
  return {200, "application/json", "{\"closeIn\":" + std::to_string(closeIn) + "}"};
}

}  // namespace gato
