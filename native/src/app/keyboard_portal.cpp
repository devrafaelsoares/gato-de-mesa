#include "keyboard_portal.hpp"

#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#ifndef _WIN32
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace gato {

#ifdef _WIN32

struct KeyboardPortal::Conn {};
KeyboardPortal::~KeyboardPortal() {}
bool KeyboardPortal::available() { return false; }
void KeyboardPortal::start(const std::string&) { state_ = State::Failed; }
std::string KeyboardPortal::token() const { return ""; }
bool KeyboardPortal::closeTabInFront() { return false; }
void KeyboardPortal::stop() {}
void KeyboardPortal::run(std::string) {}

#else

namespace {

constexpr const char* DEST = "org.freedesktop.portal.Desktop";
constexpr const char* PATH = "/org/freedesktop/portal/desktop";
constexpr const char* REMOTE = "org.freedesktop.portal.RemoteDesktop";
constexpr uint32_t KEYBOARD = 1, PERSIST_UNTIL_REVOKED = 2;
constexpr int KEY_LEFTCTRL = 29, KEY_W = 17;
enum : uint8_t { METHOD_CALL = 1, METHOD_RETURN = 2, ERROR = 3, SIGNAL = 4 };
enum : uint8_t { NO_REPLY_EXPECTED = 1 };

/** D-Bus marshalling, little endian; offsets count from the start of the body, which starts 8-aligned */
struct Writer {
  std::string b;
  void align(size_t n) { while (b.size() % n) b += '\0'; }
  void u8(uint8_t v) { b += static_cast<char>(v); }
  void u32(uint32_t v) {
    align(4);
    for (int i = 0; i < 4; i++) b += static_cast<char>((v >> (8 * i)) & 255);
  }
  void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
  void str(const std::string& s) { u32(static_cast<uint32_t>(s.size())); b += s; b += '\0'; }
  void sig(const std::string& s) { u8(static_cast<uint8_t>(s.size())); b += s; b += '\0'; }
  /** An array: returns where its length goes and where its elements start */
  std::pair<size_t, size_t> open(size_t elementAlign) {
    u32(0);
    const size_t at = b.size() - 4;
    align(elementAlign);
    return {at, b.size()};
  }
  void close(std::pair<size_t, size_t> a) {
    const uint32_t len = static_cast<uint32_t>(b.size() - a.second);
    for (int i = 0; i < 4; i++) b[a.first + i] = static_cast<char>((len >> (8 * i)) & 255);
  }
};

/** A dictionary a{sv} of strings and numbers, as the portal's options */
struct Dict {
  std::map<std::string, std::string> strings;
  std::map<std::string, uint32_t> numbers;
  void write(Writer& w) const {
    const auto a = w.open(8);
    for (const auto& [k, v] : strings) { w.align(8); w.str(k); w.sig("s"); w.str(v); }
    for (const auto& [k, v] : numbers) { w.align(8); w.str(k); w.sig("u"); w.u32(v); }
    w.close(a);
  }
};

struct Reader {
  const std::string& b;
  size_t at;
  bool ok = true;
  void align(size_t n) { while (at % n) at++; }
  bool need(size_t n) { if (at > b.size() || n > b.size() - at) ok = false; return ok; }
  uint8_t u8() { return need(1) ? static_cast<uint8_t>(b[at++]) : 0; }
  uint32_t u32() {
    align(4);
    if (!need(4)) return 0;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v |= static_cast<uint32_t>(static_cast<uint8_t>(b[at + i])) << (8 * i);
    at += 4;
    return v;
  }
  std::string str() {
    const uint32_t n = u32();
    if (!need(n + 1)) return "";
    std::string s = b.substr(at, n);
    at += n + 1;
    return s;
  }
  std::string sig() {
    const uint8_t n = u8();
    if (!need(n + 1u)) return "";
    std::string s = b.substr(at, n);
    at += n + 1;
    return s;
  }
  static size_t alignOf(char c) {
    switch (c) {
      case 'y': case 'g': case 'v': return 1;
      case 'n': case 'q': return 2;
      case 'x': case 't': case 'd': case '(': case '{': return 8;
      default: return 4;
    }
  }
  /** Skips one complete type at the front of `s`, returning what is left of the signature */
  std::string skip(const std::string& s) {
    if (s.empty() || !ok) return "";
    const char c = s[0];
    switch (c) {
      case 'y': u8(); return s.substr(1);
      case 'n': case 'q': align(2); at += 2; return s.substr(1);
      case 'b': case 'i': case 'u': case 'h': u32(); return s.substr(1);
      case 'x': case 't': case 'd': align(8); at += 8; return s.substr(1);
      case 's': case 'o': str(); return s.substr(1);
      case 'g': sig(); return s.substr(1);
      case 'v': { const std::string inner = sig(); skip(inner); return s.substr(1); }
      case 'a': {
        const uint32_t n = u32();
        align(alignOf(s.size() > 1 ? s[1] : 'y'));
        at += n;
        std::string rest = s.substr(1);
        return element(rest);
      }
      case '(': case '{': {
        align(8);
        std::string rest = s.substr(1);
        while (ok && !rest.empty() && rest[0] != ')' && rest[0] != '}') rest = skip(rest);
        return rest.empty() ? "" : rest.substr(1);
      }
      default: ok = false; return "";
    }
  }
  /** The signature after one element type, without reading anything */
  static std::string element(const std::string& s) {
    if (s.empty()) return "";
    if (s[0] == 'a') return element(s.substr(1));
    if (s[0] == '(' || s[0] == '{') {
      int depth = 0;
      for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '(' || s[i] == '{') depth++;
        if (s[i] == ')' || s[i] == '}') depth--;
        if (depth == 0) return s.substr(i + 1);
      }
      return "";
    }
    return s.substr(1);
  }
};

struct Message {
  uint8_t type = 0;
  uint32_t serial = 0, replyTo = 0;
  std::string path, member, signature, body;
};

}  // namespace

struct KeyboardPortal::Conn {
  int fd = -1;
  uint32_t serial = 0;
  std::string unique, in;
  std::mutex write;
  ~Conn() { if (fd >= 0) close(fd); }

  bool connectBus() {
    std::string address = std::getenv("DBUS_SESSION_BUS_ADDRESS") ? std::getenv("DBUS_SESSION_BUS_ADDRESS") : "";
    sockaddr_un sa{};
    sa.sun_family = AF_UNIX;
    socklen_t len = sizeof(sa);
    auto value = [&](const std::string& key) -> std::optional<std::string> {
      const auto at = address.find(key + "=");
      if (at == std::string::npos) return std::nullopt;
      const auto end = address.find_first_of(",;", at);
      return address.substr(at + key.size() + 1, end == std::string::npos ? std::string::npos : end - at - key.size() - 1);
    };
    if (auto p = value("path")) {
      std::strncpy(sa.sun_path, p->c_str(), sizeof(sa.sun_path) - 1);
    } else if (auto a = value("abstract")) {
      sa.sun_path[0] = '\0';
      std::strncpy(sa.sun_path + 1, a->c_str(), sizeof(sa.sun_path) - 2);
      len = static_cast<socklen_t>(offsetof(sockaddr_un, sun_path) + 1 + a->size());
    } else {
      const char* runtime = std::getenv("XDG_RUNTIME_DIR");
      if (!runtime) return false;
      std::strncpy(sa.sun_path, (std::string(runtime) + "/bus").c_str(), sizeof(sa.sun_path) - 1);
    }
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0 || connect(fd, reinterpret_cast<sockaddr*>(&sa), len) != 0) return false;
    // SASL EXTERNAL: who we are is our uid, in hex of its decimal digits
    std::string uid = std::to_string(getuid()), hex;
    for (char c : uid) { char h[3]; std::snprintf(h, sizeof h, "%02x", static_cast<unsigned char>(c)); hex += h; }
    const std::string auth = std::string(1, '\0') + "AUTH EXTERNAL " + hex + "\r\n";
    if (!sendRaw(auth)) return false;
    std::string line;
    char ch;
    while (line.size() < 512 && recv(fd, &ch, 1, 0) == 1) {
      line += ch;
      if (line.size() >= 2 && line.compare(line.size() - 2, 2, "\r\n") == 0) break;
    }
    if (line.rfind("OK", 0) != 0 || !sendRaw("BEGIN\r\n")) return false;
    const uint32_t hello = call("/org/freedesktop/DBus", "org.freedesktop.DBus", "Hello", "", "", "org.freedesktop.DBus");
    auto reply = waitFor([&](const Message& m) { return (m.type == METHOD_RETURN || m.type == ERROR) && m.replyTo == hello; }, 5000);
    if (!reply || reply->type != METHOD_RETURN) return false;
    Reader r{reply->body, 0};
    unique = r.str();
    return !unique.empty();
  }

  bool sendRaw(const std::string& s) {
    std::lock_guard<std::mutex> lock(write);
    size_t done = 0;
    while (done < s.size()) {
      const ssize_t n = send(fd, s.data() + done, s.size() - done, MSG_NOSIGNAL);
      if (n <= 0) return false;
      done += static_cast<size_t>(n);
    }
    return true;
  }

  uint32_t call(const std::string& path, const std::string& iface, const std::string& member, const std::string& signature, const std::string& body,
                const std::string& dest = DEST, uint8_t flags = 0) {
    Writer h;
    h.u8('l');
    h.u8(METHOD_CALL);
    h.u8(flags);
    h.u8(1);
    h.u32(static_cast<uint32_t>(body.size()));
    const uint32_t id = ++serial;
    h.u32(id);
    const auto fields = h.open(8);
    auto field = [&](uint8_t code, const char* type, const std::string& v) {
      h.align(8);
      h.u8(code);
      h.sig(type);
      if (type[0] == 'g') h.sig(v);
      else h.str(v);
    };
    field(1, "o", path);
    field(2, "s", iface);
    field(3, "s", member);
    field(6, "s", dest);
    if (!signature.empty()) field(8, "g", signature);
    h.close(fields);
    h.align(8);
    return sendRaw(h.b + body) ? id : 0;
  }

  /** Reads messages until one matches, or the time runs out */
  std::optional<Message> waitFor(const std::function<bool(const Message&)>& match, int timeoutMs, const std::atomic<bool>* stop = nullptr) {
    int left = timeoutMs;
    while (left > 0 && !(stop && *stop)) {
      while (auto m = next())
        if (match(*m)) return m;
      pollfd p{fd, POLLIN, 0};
      const int slice = std::min(left, 200);
      const int r = poll(&p, 1, slice);
      left -= slice;
      if (r < 0) return std::nullopt;
      if (r == 0) continue;
      char buf[4096];
      const ssize_t n = recv(fd, buf, sizeof buf, 0);
      if (n <= 0) return std::nullopt;
      in.append(buf, static_cast<size_t>(n));
    }
    return std::nullopt;
  }

  /** One whole message from what has been read, if there is one */
  std::optional<Message> next() {
    if (in.size() < 16 || in[0] != 'l') return std::nullopt;
    Reader r{in, 4};
    const uint32_t bodyLen = r.u32();
    const uint32_t serialNo = r.u32();
    const uint32_t fieldsLen = r.u32();
    size_t bodyAt = 16 + fieldsLen;
    while (bodyAt % 8) bodyAt++;
    if (in.size() < bodyAt + bodyLen) return std::nullopt;
    Message m;
    m.type = static_cast<uint8_t>(in[1]);
    m.serial = serialNo;
    Reader f{in, 16};
    while (f.ok && f.at < 16 + fieldsLen) {
      f.align(8);
      const uint8_t code = f.u8();
      const std::string type = f.sig();
      if (type == "o" || type == "s") {
        const std::string v = f.str();
        if (code == 1) m.path = v;
        else if (code == 3) m.member = v;
      } else if (type == "g") {
        const std::string v = f.sig();
        if (code == 8) m.signature = v;
      } else if (type == "u") {
        const uint32_t v = f.u32();
        if (code == 5) m.replyTo = v;
      } else {
        f.skip(type);
      }
    }
    m.body = in.substr(bodyAt, bodyLen);
    in.erase(0, bodyAt + bodyLen);
    return m;
  }
};

namespace {

/** The portal's Response: 0 and its results, 1 when the user said no, 2 otherwise */
struct Response {
  uint32_t code = 2;
  std::map<std::string, std::string> strings;
  std::map<std::string, uint32_t> numbers;
};

Response parseResponse(const std::string& body) {
  Response out;
  Reader r{body, 0};
  out.code = r.u32();
  const uint32_t len = r.u32();
  r.align(8);
  const size_t end = r.at + len;
  while (r.ok && r.at < end) {
    r.align(8);
    const std::string key = r.str();
    const std::string type = r.sig();
    if (type == "s" || type == "o") out.strings[key] = r.str();
    else if (type == "u") out.numbers[key] = r.u32();
    else r.skip(type);
  }
  return out;
}

}  // namespace

bool KeyboardPortal::available() {
  const char* type = std::getenv("XDG_SESSION_TYPE");
  return type && std::string(type) == "wayland";
}

KeyboardPortal::~KeyboardPortal() { stop(); }

void KeyboardPortal::start(const std::string& restoreToken) {
  const State s = state_.load();
  if (s == State::Starting || s == State::Ready) return;
  if (thread_.joinable()) thread_.join();
  stopping_ = false;
  state_ = State::Starting;
  thread_ = std::thread([this, restoreToken] { run(restoreToken); });
}

std::string KeyboardPortal::token() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return token_;
}

void KeyboardPortal::run(std::string restoreToken) {
  auto conn = std::make_shared<Conn>();
  if (!conn->connectBus()) { state_ = State::Failed; return; }
  static int counter = 0;
  const std::string sender = [&] {
    std::string s = conn->unique.substr(1);
    for (auto& c : s) if (c == '.') c = '_';
    return s;
  }();
  // each request answers on a Request object whose path we know in advance; listen there first
  auto request = [&](const std::string& member, const std::string& signature, const std::function<void(Writer&, const std::string&)>& body) -> std::optional<Response> {
    const std::string handle = "pedido_" + std::to_string(getpid()) + "_" + std::to_string(++counter);
    const std::string path = std::string(PATH) + "/request/" + sender + "/" + handle;
    Writer rule;
    rule.str("type='signal',interface='org.freedesktop.portal.Request',member='Response',path='" + path + "'");
    conn->call("/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch", "s", rule.b, "org.freedesktop.DBus");
    Writer w;
    body(w, handle);
    const uint32_t id = conn->call(PATH, REMOTE, member, signature, w.b);
    if (!id) return std::nullopt;
    // a refused call answers right away with an error; otherwise the Response comes when the user decides
    auto m = conn->waitFor([&](const Message& msg) {
      return (msg.type == ERROR && msg.replyTo == id) || (msg.type == SIGNAL && msg.member == "Response" && msg.path == path);
    }, 120000, &stopping_);
    if (!m || m->type == ERROR) return std::nullopt;
    return parseResponse(m->body);
  };

  const std::string sessionToken = "gato_" + std::to_string(getpid()) + "_" + std::to_string(++counter);
  auto created = request("CreateSession", "a{sv}", [&](Writer& w, const std::string& h) {
    Dict d;
    d.strings = {{"handle_token", h}, {"session_handle_token", sessionToken}};
    d.write(w);
  });
  if (!created || created->code != 0 || created->strings["session_handle"].empty()) { state_ = created && created->code == 1 ? State::Refused : State::Failed; return; }
  const std::string session = created->strings["session_handle"];

  auto selected = request("SelectDevices", "oa{sv}", [&](Writer& w, const std::string& h) {
    w.str(session);
    Dict d;
    d.strings["handle_token"] = h;
    if (!restoreToken.empty()) d.strings["restore_token"] = restoreToken;
    d.numbers = {{"types", KEYBOARD}, {"persist_mode", PERSIST_UNTIL_REVOKED}};
    d.write(w);
  });
  if (!selected || selected->code != 0) { state_ = selected && selected->code == 1 ? State::Refused : State::Failed; return; }

  auto started = request("Start", "osa{sv}", [&](Writer& w, const std::string& h) {
    w.str(session);
    w.str("");
    Dict d;
    d.strings["handle_token"] = h;
    d.write(w);
  });
  if (!started || started->code != 0) { state_ = started && started->code == 1 ? State::Refused : State::Failed; return; }
  if (!(started->numbers["devices"] & KEYBOARD)) { state_ = State::Refused; return; }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    conn_ = conn;
    session_ = session;
    token_ = started->strings.count("restore_token") ? started->strings["restore_token"] : restoreToken;
  }
  state_ = State::Ready;
  // keep reading (and dropping) what the bus sends, so its buffer never fills
  while (!stopping_) conn->waitFor([](const Message&) { return false; }, 1000, &stopping_);
}

bool KeyboardPortal::closeTabInFront() {
  std::shared_ptr<Conn> conn;
  std::string session;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    conn = conn_;
    session = session_;
  }
  if (state_ != State::Ready || !conn) return false;
  auto key = [&](int code, uint32_t pressed) {
    Writer w;
    w.str(session);
    Dict{}.write(w);
    w.i32(code);
    w.u32(pressed);
    return conn->call(PATH, REMOTE, "NotifyKeyboardKeycode", "oa{sv}iu", w.b, DEST, NO_REPLY_EXPECTED) != 0;
  };
  return key(KEY_LEFTCTRL, 1) && key(KEY_W, 1) && key(KEY_W, 0) && key(KEY_LEFTCTRL, 0);
}

void KeyboardPortal::stop() {
  stopping_ = true;
  std::shared_ptr<Conn> conn;
  std::string session;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    conn = conn_;
    session = session_;
    conn_.reset();
    session_.clear();
  }
  if (conn && !session.empty()) conn->call(session, "org.freedesktop.portal.Session", "Close", "", "", DEST, NO_REPLY_EXPECTED);
  if (thread_.joinable()) thread_.join();
  if (state_ == State::Ready || state_ == State::Starting) state_ = State::Off;
}

#endif

}  // namespace gato
