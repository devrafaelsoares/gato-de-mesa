#pragma once
// Port of src/infrastructure/focusBridge.ts, plus the extension installer page the native app serves.
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace gato {

/** Fixed, documented port: the browser extension posts here */
constexpr int FOCUS_BRIDGE_PORT = 47613;

/** An HTTP answer */
struct Reply {
  int status = 200;
  std::string type = "application/json";
  std::string body;
};

/**
 * Tiny local endpoint on 127.0.0.1 only. The extension's routes accept only extension origins and a known
 * site id; the installer page's routes accept only the page itself (same host and origin, never another site).
 * Single threaded: the app calls poll() from its loop.
 */
class FocusBridge {
 public:
  struct Handlers {
    /** How many ms until the tab should close (the cat's show), or 0 for at once */
    std::function<int(const std::string& site, const std::string& domain)> distraction;
    /** The extension's "is study mode on?", which also tells the app the extension is there */
    std::function<bool()> studyOn;
    std::function<std::vector<std::string>()> blocked;
    /** The installer page: GET and POST under /instalar, already checked to come from the page itself */
    std::function<Reply(const std::string& method, const std::string& path, const std::string& body)> page;
  };

  explicit FocusBridge(Handlers handlers);
  ~FocusBridge();

  /** Starts listening; false when the port is taken (another copy of the app): the cat just doesn't listen */
  bool start();
  void stop();
  bool listening() const;
  /** Accepts and answers whatever is waiting; never blocks */
  void poll(double nowMs);

  /** Exposed for tests: answers one parsed request */
  Reply answer(const std::string& method, const std::string& path, const std::map<std::string, std::string>& headers, const std::string& body);

 private:
  struct Conn;
  Handlers on_;
  long long server_ = -1;
  std::vector<std::unique_ptr<Conn>> conns_;
};

/** A string value from a flat JSON object, or "" (enough for the small bodies posted here) */
std::string jsonString(const std::string& json, const std::string& key);
/** JSON-quoted text */
std::string jsonQuote(const std::string& text);

}  // namespace gato
