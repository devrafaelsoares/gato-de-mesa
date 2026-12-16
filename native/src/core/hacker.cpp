#include "hacker.hpp"

#include <cctype>
#include <map>

#include "keyboard.hpp"

namespace gato {
namespace {

// Scan codes (Linux evdev numbering, as the rest of the app) for what the cat types
int codeOf(char ch) {
  static const std::map<char, int> codes = [] {
    std::map<char, int> m = {{' ', 57}, {'.', 52}, {'-', 12}, {'/', 89}, {'"', 41}, {'*', 55}, {'=', 13}, {'\n', 28}};
    const std::string digits = "1234567890", top = "qwertyuiop", home = "asdfghjkl", bottom = "zxcvbnm";
    for (size_t i = 0; i < digits.size(); i++) m[digits[i]] = 2 + static_cast<int>(i);
    for (size_t i = 0; i < top.size(); i++) m[top[i]] = 16 + static_cast<int>(i);
    for (size_t i = 0; i < home.size(); i++) m[home[i]] = 30 + static_cast<int>(i);
    for (size_t i = 0; i < bottom.size(); i++) m[bottom[i]] = 44 + static_cast<int>(i);
    return m;
  }();
  const auto it = codes.find(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  return it == codes.end() ? 52 : it->second;
}
constexpr int SUPER = 125, CTRL = 29, ALT = 56, R = 19, T = 20, SPACE = 57, ENTER = 28;

/** Typing rhythm: quick, with small irregular pauses so it reads as a hand, not a macro */
constexpr double RHYTHM[] = {52, 41, 63, 46, 74, 44, 56, 48, 86, 45};

}  // namespace

HackerOs hackerOs() {
#if defined(_WIN32)
  return HackerOs::Windows;
#elif defined(__APPLE__)
  return HackerOs::Mac;
#else
  return HackerOs::Linux;
#endif
}

HackerShow hackerShow(HackerOs os, const Target& target, CloseMode mode) {
  HackerShow show;
  show.os = os;
  double t = 0;
  auto tap = [&](int code, const std::string& label, double hold = 70) {
    show.keys.push_back({t, code, label, true});
    show.keys.push_back({t + hold, code, label, false});
  };
  // pressed one after the other and held, like fingers on a shortcut
  auto chord = [&](std::vector<int> codes) {
    for (size_t i = 0; i < codes.size(); i++) show.keys.push_back({t + i * 60.0, codes[i], labelForScanCode(codes[i]), true});
    const double up = t + codes.size() * 60.0 + 120;
    for (int c : codes) show.keys.push_back({up, c, labelForScanCode(c), false});
    t = up + 160;
  };
  auto type = [&](const std::string& text, bool onScreen) {
    for (size_t i = 0; i < text.size(); i++) {
      const char ch = text[i];
      tap(codeOf(ch), ch == ' ' ? "␣" : std::string(1, ch));
      if (onScreen) show.screen.push_back({ScreenStep::Kind::Char, t - show.openAt, std::string(1, ch)});
      t += RHYTHM[i % 10];
    }
  };

  // 1. open the terminal the way this system does it
  if (os == HackerOs::Windows) { chord({SUPER, R}); type("cmd", false); tap(ENTER, "↵"); t += 380; }
  else if (os == HackerOs::Mac) { chord({SUPER, SPACE}); type("terminal", false); tap(ENTER, "↵"); t += 420; }
  else { chord({CTRL, ALT, T}); t += 300; }
  show.openAt = t;

  // 2. the command, typed into the terminal
  const std::string command = os == HackerOs::Windows ? "taskkill /f /fi \"windowtitle eq " + windowName(target) + "*\"" : "pkill -f " + target.domain;
  t += 280;  // a beat to look at the prompt
  type(command, true);
  t += 260;
  tap(ENTER, "↵", 90);
  show.screen.push_back({ScreenStep::Kind::Enter, t - show.openAt, ""});
  const double enterAt = t;

  // 3. what the terminal answers: a scan, the verdict, a word to the human
  using Tone = ScreenStep::Tone;
  struct Reply { std::string text; Tone tone; double gap = 420; };
  const Reply scan{"› procurando abas do " + target.domain + "... 1 encontrada", Tone::Dim};
  const std::string& name = target.name;
  std::vector<Reply> replies;
  if (mode == CloseMode::Extension) replies = {scan, {"✔ aba do " + name + " fechada.", Tone::Ok}, {"› sem distração por aqui. bora estudar 🐾", Tone::Dim}};
  else if (mode == CloseMode::Keyboard)
    replies = {scan, {"› fechando em 1 segundo (Ctrl+W)...", Tone::Dim}, {"✔ aba do " + name + " fechada.", Tone::Ok, 1000}, {"› sem distração por aqui. bora estudar 🐾", Tone::Dim}};
  else if (mode == CloseMode::Front) replies = {scan, {"✖ a aba do " + name + " não está na frente.", Tone::Warn}, {"› abre ela que eu fecho, tô de olho 👀", Tone::Dim}};
  else replies = {scan, {"✖ o sistema não me deixa fechar daqui.", Tone::Warn}, {"› fecha você, que eu tô de olho 👀", Tone::Dim}};
  double at = t + 240;
  show.closeTabAt = enterAt + 120;
  for (size_t i = 0; i < replies.size(); i++) {
    at += i == 0 ? 0 : replies[i].gap;
    // with the keyboard, Ctrl+W goes right before the "closed" line
    if (mode == CloseMode::Keyboard && replies[i].tone == Tone::Ok) show.closeTabAt = at - 60;
    show.screen.push_back({ScreenStep::Kind::Out, at - show.openAt, replies[i].text, replies[i].tone});
  }
  show.endAt = at + 1700;

  show.title = os == HackerOs::Windows ? "C:\\WINDOWS\\system32\\cmd.exe" : os == HackerOs::Mac ? "gato — -zsh — 80×24" : "gato@mesa: ~";
  show.prompt = os == HackerOs::Windows ? "C:\\Users\\gato>" : os == HackerOs::Mac ? "gato@mesa ~ % " : "gato@mesa:~$ ";
  return show;
}

}  // namespace gato
