#include "terminal_view.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "../render/motion.hpp"

namespace gato {
namespace {

struct Palette { uint32_t bg, fg, bar, barFg, prompt, ok, dim; };
constexpr uint32_t WARN = 0xff6b6b;

Palette palette(HackerOs os) {
  switch (os) {
    case HackerOs::Windows: return {0x0c0c0c, 0xcccccc, 0x1f1f1f, 0xe6e6e6, 0xcccccc, 0x13a10e, 0x767676};
    case HackerOs::Mac: return {0x1e1e1e, 0xe6e6e6, 0x2d2d2d, 0xb9b9b9, 0xe6e6e6, 0x5ad25a, 0x8a8a8a};
    default: return {0x300a24, 0xeeeeec, 0x2b2b2b, 0xdddddd, 0x8ae234, 0x8ae234, 0xa28aa0};
  }
}

/** The code points of a UTF-8 string, each as its own UTF-8 piece */
std::vector<std::string> chars(const std::string& s) {
  std::vector<std::string> out;
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    const size_t n = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    out.push_back(s.substr(i, n));
    i += n;
  }
  return out;
}

// static/terminal.css: 10px around the window, a 34px title bar, 12/14px of padding, 14px text on 21px lines
constexpr double BODY = 10, W = 540, H = 210, BAR = 34, PAD_Y = 12, PAD_X = 14, FONT = 14, LINE = 21;
const Ease OPEN_EASE{0.2, 1.2, 0.4, 1};

}  // namespace

const Font& TerminalView::font(const std::string& name, double scale) const {
  const std::string file = name + (scale >= 1.5 ? "-2x" : "");
  auto& f = fonts_[file];
  if (!f) {
    f = std::make_unique<Font>();
    f->load(assetDir_, file);
  }
  return *f;
}

void TerminalView::render(Image& out, const HackerShow& show, double since, double scale) const {
  const int w = width(scale), h = height(scale);
  if (out.w != w || out.h != h) out.resize(w, h);
  out.clear(0);
  const Palette p = palette(show.os);
  const double atlas = scale >= 1.5 ? 2 : 1;
  const double radius = show.os == HackerOs::Windows ? 8 : 10;

  Image win;
  win.resize(w, h);
  const Mat m = Mat::scale(scale);
  auto fillAt = [&](const Path& path, uint32_t color) { fill(win, path.transformed(m), color); };
  // a soft shadow below, inside the margin the window has
  for (int i = 3; i >= 1; i--) fillAt(Path().roundRect(BODY - i, BODY + 4 - i * 0.5, W + 2 * i, H + i, radius + i), premul(0, 0.09));
  fillAt(Path().roundRect(BODY - 1, BODY - 1, W + 2, H + 2, radius + 1), premul(0xffffff, 0.08));
  fillAt(Path().roundRect(BODY, BODY, W, H, radius), premul(p.bg));
  // the title bar: the window's own top corners, square below
  {
    Path bar;
    bar.roundRect(BODY, BODY, W, BAR + radius, radius);
    Image layer;
    layer.resize(w, h);
    fill(layer, bar.transformed(m), premul(p.bar));
    const double cut = (BODY + BAR) * scale;
    const Mask above = [cut](double, double y) { return static_cast<float>(std::clamp(cut - y + 0.5, 0.0, 1.0)); };
    blit(win, layer, Mat(), 1.f, &above);
  }
  // title, lights or window buttons
  const Font& title = font(show.os == HackerOs::Linux ? "glyphs-title-600-12" : "glyphs-title-400-12", scale);
  const double titleW = title.measure(show.title) / atlas;
  const double barMid = BODY + BAR / 2, titleBase = barMid + 4.4;
  double tx = BODY + (W - titleW) / 2;
  if (show.os == HackerOs::Mac) {
    const uint32_t lights[3] = {0xff5f57, 0xfebc2e, 0x28c840};
    for (int i = 0; i < 3; i++) fillAt(Path().ellipse(BODY + 12 + 6 + i * 20, barMid, 6, 6), premul(lights[i]));
    tx = BODY + 12 + 52 + 10 + (W - 24 - 52 - 10 - 52 - titleW) / 2;
  } else if (show.os == HackerOs::Windows) {
    tx = BODY + 12;
  }
  if (show.os != HackerOs::Mac) {
    const Font& ui = font("glyphs-title-400-12", scale);
    const char* ctrls[3] = {"—", "☐", "✕"};
    for (int i = 0; i < 3; i++) {
      const double cx = BODY + W - 12 - 30 * (3 - i) - 8 * (2 - i) + 15;
      ui.draw(win, ctrls[i], (cx - ui.measure(ctrls[i]) / atlas / 2) * scale, titleBase * scale, premul(p.barFg, 0.8), scale / atlas);
    }
    if (show.os == HackerOs::Linux) tx = BODY + 12 + (W - 24 - 3 * 30 - 2 * 8 - 10 - titleW) / 2;
  }
  title.draw(win, show.title, tx * scale, titleBase * scale, premul(p.barFg), scale / atlas);

  // the screen: what has been typed and answered by now
  struct Run { std::string text; uint32_t color; };
  std::vector<Run> runs;
  if (show.os == HackerOs::Windows) runs.push_back({"Microsoft Windows\n\n", p.dim});
  runs.push_back({show.prompt, p.prompt});
  std::string command;
  bool cursor = true, typing = false;
  for (const auto& step : show.screen) {
    if (step.at > since) break;
    if (step.kind == ScreenStep::Kind::Char) {
      command += step.text;
      typing = true;
    } else if (step.kind == ScreenStep::Kind::Enter) {
      runs.push_back({command + "\n", p.fg});
      command.clear();
      typing = false;
      cursor = false;
    } else {
      const uint32_t c = step.tone == ScreenStep::Tone::Ok ? p.ok : step.tone == ScreenStep::Tone::Warn ? WARN : p.dim;
      runs.push_back({step.text + "\n", c});
      cursor = true;
    }
  }
  if (!command.empty()) runs.push_back({command, p.fg});
  const Font& mono = font("glyphs-mono-14", scale);
  const double left = BODY + PAD_X, right = BODY + W - PAD_X;
  double x = left, y = BODY + BAR + PAD_Y;
  const double baseline = (LINE - 1.17 * FONT) / 2 + 0.93 * FONT;
  for (const auto& run : runs) {
    for (const auto& ch : chars(run.text)) {
      if (ch == "\n") { x = left; y += LINE; continue; }
      const double adv = mono.measure(ch) / atlas;
      if (x + adv > right) { x = left; y += LINE; }  // break-all
      mono.draw(win, ch, x * scale, (y + baseline) * scale, premul(run.color), scale / atlas);
      x += adv;
    }
  }
  // the block cursor blinks, and stays on while typing
  if (cursor && (typing || std::fmod(since, 1000) < 500)) {
    const double cw = 0.6 * FONT, ch = 1.15 * FONT;
    if (x + cw > right) { x = left; y += LINE; }
    fillAt(Path().rect(x, y + baseline + 0.2 * FONT - ch, cw, ch), premul(p.fg));
  }

  // it pops in, and drops away at the end
  const double leaveAt = show.endAt - show.openAt - 220;
  double opacity = 1, dy = 0, s = 1;
  if (since < 220) {
    const double k = OPEN_EASE(std::clamp(since / 220, 0.0, 1.0));
    opacity = std::clamp(k, 0.0, 1.0), dy = 14 * (1 - k), s = 0.94 + 0.06 * k;
  } else if (since >= leaveAt) {
    const double k = EASE_IN(std::clamp((since - leaveAt) / 200, 0.0, 1.0));
    opacity = 1 - k, dy = 10 * k, s = 1 - 0.04 * k;
  }
  const double ox = (BODY + W * 0.8) * scale, oy = (BODY + H) * scale;
  const Mat pose = Mat::translate(0, dy * scale) * Mat::around(ox, oy, Mat::scale(s));
  blit(out, win, pose, static_cast<float>(opacity));
}

}  // namespace gato
