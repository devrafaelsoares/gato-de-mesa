#include "panel.hpp"

#include <algorithm>
#include <cmath>

#include "../core/catalog.hpp"
#include "../core/focus.hpp"

namespace gato {
namespace {

// static/panel.css (cozy kawaii stationery theme)
constexpr uint32_t MAT = 0xf7f0e4, MAT_DEEP = 0xfffdf8, CAP = 0xfffdf8, CAP_SIDE = 0xdccab3, INK = 0x4d382b, TEXT = 0x4d382b,
                   MUTED = 0x8c7666, GLOW = 0xf59b42, GLOW_SIDE = 0xcc7420, CAP_HOVER = 0xfef5da, TOGGLE_HOVER = 0xfff7e6,
                   SWITCH_OFF = 0xede3d3, SWITCH_ON = 0xf49386, OK = 0x46682f, PROBLEM = 0xb4473a, PLACEHOLDER = 0xa69585;
/** The window has 6px of room around the panel for its shadow; the panel is 318 wide with 14px padding */
constexpr double BODY = 6, PANEL_W = 318, PAD = 14, PAD_BOTTOM = 12, RADIUS = 20;
constexpr double LEFT = BODY + PAD, WIDTH = PANEL_W - 2 * PAD;  // content: x 20, 290 wide
constexpr double CAP_H = 34, LINE = 1.4;
const Ease SWITCH_EASE{0.3, 1.4, 0.5, 1};

uint32_t P(uint32_t rgb, double a = 1) { return premul(rgb, a); }

std::string hex(uint32_t c) {
  char b[8];
  std::snprintf(b, sizeof b, "%06x", c & 0xffffff);
  return b;
}

/** Drops the last code point of a UTF-8 string before `at`, returning the new position */
size_t prevChar(const std::string& s, size_t at) {
  if (at == 0) return 0;
  do at--; while (at > 0 && (static_cast<unsigned char>(s[at]) & 0xc0) == 0x80);
  return at;
}
size_t nextChar(const std::string& s, size_t at) {
  if (at >= s.size()) return s.size();
  do at++; while (at < s.size() && (static_cast<unsigned char>(s[at]) & 0xc0) == 0x80);
  return at;
}

}  // namespace

/** One layout (and, with an image, drawing) pass */
struct SettingsPanel::Ctx {
  Image* img = nullptr;  // null: measure only
  double now = 0;
  double scale = 1;
  /** Inside the scrolling pane: shifted by the scroll, clipped to the pane */
  bool inPane = false;
  double shift = 0;
  double clipTop = -1e9, clipBottom = 1e9;
  Mask clip;

  Mat m() const { return Mat::scale(scale) * Mat::translate(0, -shift); }
  void fill(const Path& p, uint32_t color, const Shader* shader = nullptr) const {
    if (img) gato::fill(*img, p.transformed(m()), color, inPane ? &clip : nullptr, shader);
  }
};

SettingsPanel::SettingsPanel(std::string assetDir) : assetDir_(std::move(assetDir)) {}

void SettingsPanel::open(PanelModel model, PanelHandlers handlers, double scale) {
  model_ = std::move(model);
  on_ = std::move(handlers);
  scale_ = scale;
  open_ = true;
  // a new menu starts on its first tab, like a new menu window in the TS version
  tab_ = Tab::Visual;
  scroll_ = 0;
  listScroll_ = 0;
  hover_.clear();
  pressed_.clear();
  focused_.clear();
  problem_.clear();
  anims_.clear();
  dirty_ = true;
  Ctx c;
  c.scale = scale_;
  layout(c);
}

void SettingsPanel::setModel(PanelModel model) {
  model_ = std::move(model);
  dirty_ = true;
}

void SettingsPanel::close() {
  if (!open_) return;
  open_ = false;
  focused_.clear();
}

int SettingsPanel::width() const { return static_cast<int>(std::ceil((PANEL_W + 2 * BODY) * scale_)); }

int SettingsPanel::height() const {
  const double h = std::max(160.0, std::min(contentHeight_, maxHeight_ / scale_));
  return static_cast<int>(std::ceil(h * scale_));
}

bool SettingsPanel::dirty(double nowMs) const {
  if (dirty_) return true;
  for (const auto& [id, a] : anims_)
    if (a.moving(nowMs)) return true;
  // the caret blinks
  return !focused_.empty() && static_cast<long>((nowMs - caretAt_) / 530) != caretPhase_;
}

double SettingsPanel::wait(double nowMs) const {
  for (const auto& [id, a] : anims_)
    if (a.moving(nowMs)) return 16;
  if (!focused_.empty()) return 530 - std::fmod(nowMs - caretAt_, 530);
  return 1e9;
}

// ---------------------------------------------------------------- text

const Font& SettingsPanel::font(int weight, int px) const {
  const bool big = scale_ >= 1.5;
  const std::string name = "glyphs-panel-" + std::to_string(weight) + "-" + std::to_string(px) + (big ? "-2x" : "");
  auto& f = fonts_[name];
  if (!f) {
    f = std::make_unique<Font>();
    f->load(assetDir_, name);
  }
  return *f;
}

double SettingsPanel::measure(int weight, int px, const std::string& s) const {
  return font(weight, px).measure(s) / (scale_ >= 1.5 ? 2 : 1);
}

void SettingsPanel::text(Image& img, int weight, int px, double x, double top, double lineHeight, const std::string& s, uint32_t rgb,
                         double alpha) const {
  // the baseline of a line box, as browsers place it for these fonts
  const double baseline = top + (lineHeight - 1.17 * px) / 2 + 0.93 * px;
  const double atlas = scale_ >= 1.5 ? 2 : 1;
  font(weight, px).draw(img, s, x * scale_, baseline * scale_, P(rgb, alpha), scale_ / atlas);
}

std::vector<std::string> SettingsPanel::wrap(int weight, int px, const std::string& s, double width) const {
  std::vector<std::string> lines;
  std::string line, word;
  auto flush = [&] {
    if (word.empty()) return;
    const std::string next = line.empty() ? word : line + " " + word;
    if (!line.empty() && measure(weight, px, next) > width) {
      lines.push_back(line);
      line = word;
    } else {
      line = next;
    }
    word.clear();
  };
  for (char ch : s) {
    if (ch == ' ') flush();
    else word += ch;
  }
  flush();
  if (!line.empty()) lines.push_back(line);
  return lines;
}

// ---------------------------------------------------------------- pieces

void SettingsPanel::cap(Ctx& c, const std::string& id, double x, double y, double w, double h, const std::string& label, bool selected,
                        std::function<void()> click) {
  hits_.push_back({id, x, y - c.shift, w, h, std::move(click)});
  // pressed keys sink and glow; the press eases like the CSS transition (90 ms ease-out)
  auto& sink = anims_[id];
  sink.go(selected || pressed_ == id ? 2 : 0, c.now, 90, EASE_OUT);
  const double dy = sink.value(c.now);
  const double side = 3 - dy;
  const uint32_t top = selected ? GLOW : hover_ == id ? CAP_HOVER : CAP;
  const double r = h / 2;
  c.fill(Path().roundRect(x, y + dy + side, w, h, r), P(selected ? GLOW_SIDE : CAP_SIDE));
  c.fill(Path().roundRect(x, y + dy, w, h, r), P(top));
  if (c.img) {
    const double tw = measure(600, 14, label);
    if (c.inPane && (y + dy - c.shift + h < c.clipTop || y + dy - c.shift > c.clipBottom)) return;
    text(*c.img, 600, 14, x + (w - tw) / 2, y + dy - c.shift + (h - 14 * LINE) / 2, 14 * LINE, label, selected ? 0xfffdf8 : INK);
  }
}

double SettingsPanel::heading(Ctx& c, double y, const std::string& title, const std::string& pick) {
  if (c.img && y - c.shift > c.clipTop - 20 && y - c.shift < c.clipBottom) {
    text(*c.img, 600, 13, LEFT, y - c.shift, 13 * LINE, title, MUTED);
    if (!pick.empty()) text(*c.img, 600, 13, LEFT + measure(600, 13, title + " ") + 4, y - c.shift, 13 * LINE, pick, TEXT);
  }
  return y + 13 * LINE + 7;
}

double SettingsPanel::hint(Ctx& c, double y, const std::string& s, uint32_t rgb) {
  y += 6;
  for (const auto& line : wrap(400, 12, s, WIDTH)) {
    if (c.img && y - c.shift > c.clipTop - 20 && y - c.shift < c.clipBottom) text(*c.img, 400, 12, LEFT, y - c.shift, 12 * LINE, line, rgb);
    y += 12 * LINE;
  }
  return y;
}

double SettingsPanel::caps(Ctx& c, double y, const std::string& group, const std::vector<std::pair<std::string, std::string>>& options,
                           const std::string& value, std::function<void(const std::string&)> pick) {
  // flex-wrap rows; each cap grows by an equal share of what is left in its row
  std::vector<std::vector<std::pair<size_t, double>>> rows(1);
  double used = 0;
  for (size_t i = 0; i < options.size(); i++) {
    const double w = measure(600, 14, options[i].second) + 24;
    if (!rows.back().empty() && used + 8 + w > WIDTH) { rows.emplace_back(); used = 0; }
    used += (rows.back().empty() ? 0 : 8) + w;
    rows.back().push_back({i, w});
  }
  for (const auto& row : rows) {
    double natural = 0;
    for (const auto& [i, w] : row) natural += w;
    const double extra = (WIDTH - natural - 8 * (row.size() - 1)) / row.size();
    double x = LEFT;
    for (const auto& [i, w] : row) {
      const auto& [v, name] = options[i];
      cap(c, group + "-" + v, x, y, w + extra, CAP_H, name, v == value, [pick, v = v] { pick(v); });
      x += w + extra + 8;
    }
    y += CAP_H + 8;
  }
  return y - 8;
}

double SettingsPanel::toggle(Ctx& c, double y, const std::string& id, bool on, const std::string& title, const std::string& hintText,
                             std::function<void()> flip) {
  y += 10;
  const auto lines = wrap(400, 12, hintText, WIDTH - 24 - 12 - 38);
  const double h = 20 + 14 * LINE + 2 + lines.size() * 12 * LINE;
  hits_.push_back({id, LEFT, y - c.shift, WIDTH, h, std::move(flip)});
  c.fill(Path().roundRect(LEFT, y, WIDTH, h, 10), P(hover_ == id ? TOGGLE_HOVER : MAT_DEEP));
  auto& bg = anims_[id + "-bg"];
  bg.go(on ? 1 : 0, c.now, 150, EASE);
  auto& knob = anims_[id + "-knob"];
  knob.go(on ? 1 : 0, c.now, 160, SWITCH_EASE);
  const double sx = LEFT + WIDTH - 12 - 38, sy = y + (h - 22) / 2;
  c.fill(Path().roundRect(sx, sy, 38, 22, 11), mixColor(P(SWITCH_OFF), P(SWITCH_ON), std::clamp(bg.value(c.now), 0.0, 1.0)));
  const double kx = sx + 3 + 16 * knob.value(c.now);
  c.fill(Path().ellipse(kx + 8, sy + 11, 8, 8), P(CAP));
  if (c.img) {
    double ty = y + 10 - c.shift;
    text(*c.img, 600, 14, LEFT + 12, ty, 14 * LINE, title, TEXT);
    ty += 14 * LINE + 2;
    for (const auto& line : lines) {
      text(*c.img, 400, 12, LEFT + 12, ty, 12 * LINE, line, MUTED);
      ty += 12 * LINE;
    }
  }
  return y + h;
}

double SettingsPanel::extensionCard(Ctx& c, double y) {
  y += 10;
  const bool on = model_.extensionConnected;
  const std::string title = on ? "Extensão conectada ✓" : "Extensão do navegador";
  const std::string hintText = on ? "Ela fecha as abas da lista no navegador." : "Com ela o gato fecha as abas sozinho, sem pedir nada ao sistema.";
  const double button = on ? 0 : measure(600, 14, "Instalar") + 24;
  const auto lines = wrap(400, 12, hintText, WIDTH - 24 - (on ? 0 : button + 12));
  const double h = std::max(20 + 14 * LINE + 2 + lines.size() * 12 * LINE, 20 + CAP_H + 3);
  c.fill(Path().roundRect(LEFT, y, WIDTH, h, 10), P(MAT_DEEP));
  if (!on) cap(c, "install", LEFT + WIDTH - 12 - button, y + (h - CAP_H - 3) / 2, button, CAP_H, "Instalar", false, [this] { if (on_.installer) on_.installer(); });
  if (c.img) {
    double ty = y + (h - (14 * LINE + 2 + lines.size() * 12 * LINE)) / 2 - c.shift;
    text(*c.img, 600, 14, LEFT + 12, ty, 14 * LINE, title, on ? OK : TEXT);
    ty += 14 * LINE + 2;
    for (const auto& line : lines) {
      text(*c.img, 400, 12, LEFT + 12, ty, 12 * LINE, line, MUTED);
      ty += 12 * LINE;
    }
  }
  return y + h;
}

// ---------------------------------------------------------------- tabs

double SettingsPanel::header(Ctx& c) {
  const double y = BODY + PAD;
  const double w = (WIDTH - 16) / 3;
  const std::pair<Tab, const char*> tabs[] = {{Tab::Visual, "Visual"}, {Tab::Gato, "Gato"}, {Tab::Estudo, "Estudo"}};
  for (int i = 0; i < 3; i++) {
    const Tab t = tabs[i].first;
    cap(c, std::string("tab-") + tabs[i].second, LEFT + i * (w + 8), y, w, CAP_H, tabs[i].second, tab_ == t, [this, t] {
      if (tab_ != t) { tab_ = t; scroll_ = 0; focused_.clear(); }
    });
  }
  // the line under the tabs
  c.fill(Path().rect(BODY + PAD, y + CAP_H + 12, WIDTH, 1), P(MAT_DEEP));
  return y + CAP_H + 12 + 1;
}

double SettingsPanel::visual(Ctx& c, double y) {
  const Settings& s = model_.settings;
  const auto& skins = presetSkins();
  const Skin& current = resolveSkin(s);
  y = heading(c, y + 14, "Pelagem", current.name);
  // coats: the fur and belly in a round swatch split at 160deg, the accent as a thin rim
  const int cols = static_cast<int>((WIDTH + 8) / (34 + 8));
  const double cell = (WIDTH - 8 * (cols - 1)) / cols;
  for (size_t i = 0; i < skins.size(); i++) {
    const Skin& k = skins[i];
    const double x = LEFT + (i % cols) * (cell + 8), top = y + (i / cols) * (cell + 8);
    const std::string id = "coat-" + k.id;
    const bool on = k.id == current.id;
    hits_.push_back({id, x, top - c.shift, cell, cell, [this, kid = k.id] { change([kid](Settings& st) { st.skinId = kid; }); }});
    auto& grow = anims_[id];
    grow.go(hover_ == id ? 1.08 : 1, c.now, 120, EASE_OUT);
    const double r = cell / 2 * grow.value(c.now), cx = x + cell / 2, cy = top + cell / 2;
    if (on) {
      c.fill(Path().ellipse(cx, cy, cell / 2 + 5, cell / 2 + 5), P(GLOW));
      c.fill(Path().ellipse(cx, cy, cell / 2 + 3, cell / 2 + 3), P(MAT));
    } else {
      c.fill(Path().ellipse(cx, cy + 2, r, r), P(MAT_DEEP));
    }
    if (c.img) {
      // linear-gradient(160deg, body 0 55%, belly 55% 100%)
      const double dx = std::sin(160 * 3.14159265358979 / 180), dy = -std::cos(160 * 3.14159265358979 / 180);
      const double len = 2 * r * (std::abs(dx) + std::abs(dy));
      const Mat inv = c.m().inverse();
      const uint32_t a = P(k.body), b = P(k.belly);
      const double px = 1 / c.scale;
      const Shader split = [=](double sx, double sy) {
        const Pt u = inv.apply({sx, sy});
        const double t = ((u.x - cx) * dx + (u.y - cy) * dy) / len + 0.5;
        return mixColor(a, b, std::clamp((t - 0.55) / (px / len) + 0.5, 0.0, 1.0));
      };
      c.fill(Path().ellipse(cx, cy, r, r), 0, &split);
    }
    c.fill(Path().ellipse(cx, cy, r, r).ellipse(cx, cy, r - 2, r - 2, true), P(k.accent, 0.7));
  }
  y += ((skins.size() + cols - 1) / cols) * (cell + 8) - 8;

  y = heading(c, y + 14, "Tema");
  y = caps(c, y, "theme", {{"auto", "Automático"}, {"christmas", "Natal"}, {"none", "Nenhum"}},
           s.theme == ThemeChoice::Auto ? "auto" : s.theme == ThemeChoice::Christmas ? "christmas" : "none", [this](const std::string& v) {
             change([v](Settings& st) { st.theme = v == "auto" ? ThemeChoice::Auto : v == "christmas" ? ThemeChoice::Christmas : ThemeChoice::Off; });
           });
  if (s.theme == ThemeChoice::Auto) y = hint(c, y, "Natal liga sozinho em dezembro.");

  y = heading(c, y + 14, "Tamanho");
  std::vector<std::pair<std::string, std::string>> sizeOptions;
  std::string currentSize;
  for (const auto& info : sizes()) {
    const std::string v = std::to_string(static_cast<int>(info.size));
    sizeOptions.push_back({v, info.name});
    if (info.size == s.size) currentSize = v;
  }
  y = caps(c, y, "size", sizeOptions, currentSize, [this](const std::string& v) {
    change([v](Settings& st) { st.size = static_cast<Size>(std::stoi(v)); });
  });

  for (bool keyboard : {true, false}) {
    const uint32_t value = keyboard ? s.keyboardColor : s.mouseColor;
    std::string pick;
    for (const auto& d : deskColors())
      if (d.value == value) pick = d.name;
    y = heading(c, y + 14, keyboard ? "Cor do teclado" : "Cor do mouse", pick);
    double x = LEFT;
    for (const auto& d : deskColors()) {
      const std::string id = std::string(keyboard ? "kb-" : "mouse-") + hex(d.value);
      hits_.push_back({id, x, y - c.shift, 26, 26, [this, keyboard, v = d.value] {
                         change([keyboard, v](Settings& st) { (keyboard ? st.keyboardColor : st.mouseColor) = v; });
                       }});
      const double cx = x + 13, cy = y + 13;
      if (d.value == value) {
        c.fill(Path().ellipse(cx, cy, 18, 18), P(GLOW));
        c.fill(Path().ellipse(cx, cy, 16, 16), P(MAT));
      } else {
        c.fill(Path().ellipse(cx, cy + 2, 13, 13), P(MAT_DEEP));
      }
      c.fill(Path().ellipse(cx, cy, 13, 13), P(d.value));
      x += 26 + 10;
    }
    y += 26;
  }
  return y;
}

double SettingsPanel::cat(Ctx& c, double y) {
  const Settings& s = model_.settings;
  y = toggle(c, y + 4, "flip-privacy", s.privacy, "Modo privado", "Ele fecha os olhos e não mostra as teclas que você aperta.",
             [this] { change([](Settings& st) { st.privacy = !st.privacy; }); });
  y = toggle(c, y, "flip-pointerGrab", s.pointerGrab, "Prender o ponteiro", "Quando pega o cursor, segura por 3 segundos. Qualquer tecla solta.",
             [this] { change([](Settings& st) { st.pointerGrab = !st.pointerGrab; }); });
  y = toggle(c, y, "flip-greenScreen", s.greenScreen, "Fundo verde", "Para recortar o gato em lives e gravações.",
             [this] { change([](Settings& st) { st.greenScreen = !st.greenScreen; }); });
  y = toggle(c, y, "flip-focusGuard", s.focusGuard, "Conversar com a extensão",
             "Com a extensão instalada no navegador, ela fecha as abas e o gato faz o show.",
             [this] { change([](Settings& st) { st.focusGuard = !st.focusGuard; }); });
  y = extensionCard(c, y);
  // the devices in use
  y += 14;
  const auto& d = model_.devices;
  const std::string lines[2] = {"Teclado: " + (d.keyboard.name.empty() ? std::string("ainda não usado") : d.keyboard.name),
                                std::string(d.pointer.touchpad ? "Touchpad" : "Mouse") + ": " +
                                    (d.pointer.name.empty() ? std::string("ainda não usado") : d.pointer.name)};
  for (const auto& line : lines) {
    for (const auto& part : wrap(400, 12, line, WIDTH - 4)) {
      if (c.img) text(*c.img, 400, 12, LEFT + 2, y - c.shift, 12 * LINE, part, MUTED);
      y += 12 * LINE;
    }
  }
  return y;
}

double SettingsPanel::study(Ctx& c, double y) {
  const Settings& s = model_.settings;
  const bool on = s.studyUntil.has_value() || s.breakUntil.has_value();
  // the status: a glowing edge while it runs
  y += 14;
  const double h = 24 + 16 * LINE + 2 + 13 * LINE;
  c.fill(Path().roundRect(LEFT, y, WIDTH, h, 10), P(MAT_DEEP));
  if (c.img) {
    // border-left: 4px, inside the rounded box
    const Mat inv = c.m().inverse();
    const double left = LEFT + 4;
    Mask edge = [inv, left, &c](double px, double py) {
      const float inside = c.inPane ? c.clip(px, py) : 1.f;
      return inv.apply({px, py}).x < left ? inside : 0.f;
    };
    gato::fill(*c.img, Path().roundRect(LEFT, y, WIDTH, h, 10).transformed(c.m()), P(on ? GLOW : SWITCH_OFF), &edge);
    text(*c.img, 700, 16, LEFT + 18, y + 12 - c.shift, 16 * LINE, model_.studyStatus, on ? OK : TEXT);
    const int n = model_.closedToday;
    text(*c.img, 400, 13, LEFT + 18, y + 12 + 16 * LINE + 2 - c.shift, 13 * LINE,
         n == 0 ? "Nenhuma distração fechada hoje" : n == 1 ? "1 distração fechada hoje" : std::to_string(n) + " distrações fechadas hoje", MUTED);
  }
  y += h;

  y = heading(c, y + 14, on ? "Recomeçar" : "Começar");
  y = caps(c, y, "study", {{"25", "25 min"}, {"50", "50 min"}, {"0", "Sem tempo"}}, "", [this](const std::string& v) {
    if (on_.study) on_.study(std::stoi(v));
  });
  y = hint(c, y, "25 e 50 minutos terminam com uma pausa de 5 ou 10.");
  if (on) {
    y += 12;
    const double bh = 18 + 14 * LINE;
    const std::string id = "study-off";
    hits_.push_back({id, LEFT, y - c.shift, WIDTH, bh, [this] { if (on_.study) on_.study(-1); }});
    if (hover_ == id) c.fill(Path().roundRect(LEFT, y, WIDTH, bh, 10), P(MAT_DEEP));
    c.fill(Path().roundRect(LEFT, y, WIDTH, bh, 10).roundRect(LEFT + 1, y + 1, WIDTH - 2, bh - 2, 9, true), P(SWITCH_OFF));
    if (c.img) {
      const std::string label = "Desligar o modo estudo";
      text(*c.img, 400, 14, LEFT + (WIDTH - measure(400, 14, label)) / 2, y + 9 - c.shift, 14 * LINE, label, TEXT);
    }
    y += bh;
  }
  y = extensionCard(c, y);
  y = sites(c, y);
  if (model_.keyControlAvailable)
    y = toggle(c, y + 4, "flip-keyControl", s.keyControl == KeyControl::Granted, "Fechar abas com Ctrl+W",
               "Sem a extensão: o gato aperta Ctrl+W quando um site da lista está na frente. O sistema pede permissão.",
               [this] { if (on_.keyControl) on_.keyControl(); });
  return y;
}

/** The sites study mode closes: each one removable, and a box to add more */
double SettingsPanel::sites(Ctx& c, double y) {
  const auto& list = model_.settings.blockedSites;
  y = heading(c, y + 14, "Sites que ele fecha");
  if (list.empty()) {
    y = hint(c, y - 6, "Nenhum site na lista: no modo estudo ele não fecha nada.");
  } else {
    const double row = 14 + 26;
    double h = row * list.size() + (list.size() - 1);
    const double boxH = std::min(h, 180.0);
    listMax_ = h - boxH;
    listScroll_ = std::clamp(listScroll_, 0.0, listMax_);
    if (c.img) {
      listTop_ = y - c.shift;
      listBottom_ = y - c.shift + boxH;
    }
    c.fill(Path().roundRect(LEFT, y, WIDTH, boxH, 10), P(MAT_DEEP));
    // the rows, scrolled inside the box and clipped to it
    Ctx in = c;
    in.inPane = true;
    in.shift = c.shift + listScroll_;
    in.clipTop = std::max(c.clipTop, y - c.shift);
    in.clipBottom = std::min(c.clipBottom, y - c.shift + boxH);
    const double ct = in.clipTop * c.scale, cb = in.clipBottom * c.scale;
    in.clip = [ct, cb](double, double py) { return static_cast<float>(std::clamp(std::min(py - ct, cb - py) + 0.5, 0.0, 1.0)); };
    for (size_t i = 0; i < list.size(); i++) {
      const double top = y + i * (row + 1);
      const double seen = top - in.shift;
      if (seen + row < in.clipTop || seen > in.clipBottom) continue;
      if (i > 0) in.fill(Path().rect(LEFT, top - 1, WIDTH, 1), P(MAT));
      const Target t = targetOf(list[i]);
      std::string lower = t.name;
      for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      const bool plain = t.id == "other" || lower == list[i].substr(0, list[i].find('.'));
      const std::string label = plain ? list[i] : t.name;
      const std::string id = "remove-" + list[i];
      const double bx = LEFT + WIDTH - 8 - 26 - (listMax_ > 0 ? 6 : 0), by = top + 7;
      const double hitTop = std::max(by - in.shift, in.clipTop), hitBottom = std::min(by - in.shift + 26, in.clipBottom);
      if (hitBottom > hitTop)
        hits_.push_back({id, bx, hitTop, 26, hitBottom - hitTop, [this, d = list[i]] {
                           change([d](Settings& st) { st.blockedSites.erase(std::remove(st.blockedSites.begin(), st.blockedSites.end(), d), st.blockedSites.end()); });
                         }});
      if (hover_ == id) in.fill(Path().ellipse(bx + 13, by + 13, 13, 13), P(MAT));
      if (in.img) {
        Image layer;
        layer.resize(in.img->w, in.img->h);
        const double ty = by + (26 - 14 * LINE) / 2 - in.shift;
        text(layer, 600, 14, LEFT + 12, ty, 14 * LINE, label, TEXT);
        if (!plain) text(layer, 400, 14, LEFT + 12 + measure(600, 14, label) + 6, ty, 14 * LINE, list[i], MUTED);
        const double xw = measure(400, 18, "×");
        text(layer, 400, 18, bx + 13 - xw / 2, by + (26 - 18 * LINE) / 2 - in.shift, 18 * LINE, "×", hover_ == id ? TEXT : MUTED);
        blit(*in.img, layer, Mat(), 1.f, &in.clip);
      }
    }
    if (listMax_ > 0) {
      // a thin scrollbar inside the box
      const double thumb = std::max(24.0, boxH * boxH / h);
      const double at = y + 2 + (boxH - 4 - thumb) * listScroll_ / listMax_;
      c.fill(Path().roundRect(LEFT + WIDTH - 8, at, 6, thumb, 3), P(SWITCH_OFF));
    }
    h = boxH;
    y += h;
  }

  // the box to add one more
  y += 8;
  const bool full = list.size() >= MAX_BLOCKED;
  const double addW = measure(600, 14, "Adicionar") + 24;
  const double boxW = WIDTH - 8 - addW, boxH = 14 + 14 * LINE + 2;
  const bool focus = focused_ == "site-input";
  hits_.push_back({"site-input", LEFT, y - c.shift, boxW, boxH, [this] {
                     focused_ = "site-input";
                     caret_ = draft_.size();
                   }});
  const double alpha = full ? 0.5 : 1;
  if (focus) c.fill(Path().roundRect(LEFT - 3, y - 3, boxW + 6, boxH + 6, 10).roundRect(LEFT - 1, y - 1, boxW + 2, boxH + 2, 8, true), P(GLOW));
  c.fill(Path().roundRect(LEFT, y, boxW, boxH, 8), P(focus ? MAT_DEEP : SWITCH_OFF, alpha));
  c.fill(Path().roundRect(LEFT + 1, y + 1, boxW - 2, boxH - 2, 7), P(MAT_DEEP, alpha));
  if (c.img) {
    const double tx = LEFT + 11, ty = y + 8 - c.shift;
    // the text scrolls left so the caret stays in view
    const double caretX = measure(400, 14, draft_.substr(0, caret_));
    const double room = boxW - 22, offset = std::max(0.0, caretX - room);
    if (draft_.empty()) {
      text(*c.img, 400, 14, tx, ty, 14 * LINE, "ex.: youtube.com", PLACEHOLDER, alpha);
    } else {
      // clipped to the inside of the box
      const Mat inv = c.m().inverse();
      const double l = LEFT + 1, r = LEFT + boxW - 1;
      Image layer;
      layer.resize(c.img->w, c.img->h);
      text(layer, 400, 14, tx - offset, ty, 14 * LINE, draft_, TEXT);
      const Mask inside = [inv, l, r, &c](double px, double py) {
        const double ux = inv.apply({px, py}).x;
        return ux >= l && ux <= r ? (c.inPane ? c.clip(px, py) : 1.f) : 0.f;
      };
      blit(*c.img, layer, Mat(), 1.f, &inside);
    }
    if (focus && std::fmod(c.now - caretAt_, 1060) < 530)
      c.fill(Path().rect(tx - offset + caretX, y + 8, 1.2, 14 * LINE), P(TEXT));
  }
  if (!full) cap(c, "site-add", LEFT + boxW + 8, y, addW, boxH - 3, "Adicionar", false, [this] { addSite(); });
  else cap(c, "site-add-off", LEFT + boxW + 8, y, addW, boxH - 3, "Adicionar", false, nullptr);
  y += boxH;
  return problem_.empty() ? hint(c, y, full ? "A lista vai até " + std::to_string(MAX_BLOCKED) + " sites." : "Vale para o endereço e todas as páginas dele, como m.youtube.com.")
                          : hint(c, y, problem_, PROBLEM);
}

// The updater card at the bottom. Only fonts the panel ships are used (400: 12, 13; 600: 13, 14):
// a missing one draws nothing and measures 0, which squeezed the button into a dot.
namespace {
constexpr double CARD_PAD = 12, CARD_BTN_H = 30;
std::string updaterError(const UpdateInfo& u) { return u.error.empty() ? "Não foi possível verificar a atualização." : u.error; }
}  // namespace

double SettingsPanel::footerUpdaterHeight() const {
  const UpdateInfo& u = model_.update;
  switch (u.status) {
    case UpdateStatus::Available: return 60 + 8;
    case UpdateStatus::Downloading: return 50 + 8;
    case UpdateStatus::Error: {
      const double lines = static_cast<double>(std::max<size_t>(1, wrap(400, 12, updaterError(u), WIDTH - 2 * CARD_PAD).size()));
      return 10 + lines * 12 * LINE + 6 + 22 + 8 + 8;
    }
    default: return 38 + 8;
  }
}

double SettingsPanel::footer(Ctx& c, double y) {
  y += 14;
  c.fill(Path().rect(LEFT, y, WIDTH, 1), P(MAT_DEEP));
  y += 11;

  const UpdateInfo& u = model_.update;
  const double boxH = footerUpdaterHeight() - 8;
  auto cardBox = [&](uint32_t border, uint32_t bg, double bgAlpha = 1.0) {
    c.fill(Path().roundRect(LEFT, y, WIDTH, boxH, 12), P(border));
    c.fill(Path().roundRect(LEFT + 1.5, y + 1.5, WIDTH - 3, boxH - 3, 10.5), P(bg, bgAlpha));
  };
  // a small text button with a soft pill on hover, right-aligned or after another one
  auto link = [&](const std::string& id, double x, double top, const std::string& label, std::function<void()> click) {
    const double w = measure(600, 13, label) + 16, h = 22;
    hits_.push_back({id, x, top, w, h, std::move(click)});
    if (hover_ == id) c.fill(Path().roundRect(x, top, w, h, h / 2), P(CAP_HOVER));
    if (c.img) text(*c.img, 600, 13, x + 8, top, h, label, INK);
    return w;
  };
  const double right = LEFT + WIDTH - CARD_PAD;

  if (u.status == UpdateStatus::Available && !u.latestVersion.empty()) {
    cardBox(0xc1d4af, 0xeef4e6);
    const double btnW = measure(600, 14, "Atualizar") + 28;
    // the cap's 3 px side sits under it: centre the key and its side together
    cap(c, "update-install", right - btnW, y + (boxH - CARD_BTN_H - 3) / 2, btnW, CARD_BTN_H, "Atualizar", false,
        [this] { if (on_.installUpdate) on_.installUpdate(); });
    if (c.img) {
      const double top = y + (boxH - (14 + 12) * LINE) / 2;
      text(*c.img, 600, 14, LEFT + CARD_PAD, top, 14 * LINE, "Nova versão v" + u.latestVersion, OK);
      text(*c.img, 400, 12, LEFT + CARD_PAD, top + 14 * LINE, 12 * LINE, "Você está na v" + u.currentVersion, MUTED);
    }
  } else if (u.status == UpdateStatus::Downloading) {
    cardBox(0xe6dccb, 0xfffdf8, 0.85);
    const int pct = std::clamp(u.progress, 0, 100);
    if (c.img) {
      const std::string pctStr = std::to_string(pct) + "%";
      text(*c.img, 400, 13, LEFT + CARD_PAD, y + 9, 13 * LINE, "Baixando a v" + u.latestVersion + "...", MUTED);
      text(*c.img, 600, 13, right - measure(600, 13, pctStr), y + 9, 13 * LINE, pctStr, INK);
      const double barW = WIDTH - 2 * CARD_PAD;
      c.fill(Path().roundRect(LEFT + CARD_PAD, y + 34, barW, 6, 3), P(0xede3d3));
      if (pct > 0) c.fill(Path().roundRect(LEFT + CARD_PAD, y + 34, std::max(6.0, barW * pct / 100.0), 6, 3), P(OK));
    }
  } else if (u.status == UpdateStatus::Error) {
    cardBox(0xebbfb7, 0xfceae6);
    double top = y + 10;
    for (const auto& line : wrap(400, 12, updaterError(u), WIDTH - 2 * CARD_PAD)) {
      if (c.img) text(*c.img, 400, 12, LEFT + CARD_PAD, top, 12 * LINE, line, PROBLEM);
      top += 12 * LINE;
    }
    top += 6;
    const double w = link("update-retry", LEFT + CARD_PAD - 8, top, "Tentar de novo", [this] { if (on_.checkUpdate) on_.checkUpdate(); });
    link("update-site", LEFT + CARD_PAD - 8 + w + 4, top, "Abrir site", [this] { if (on_.openRelease) on_.openRelease(); });
  } else {
    cardBox(0xe6dccb, 0xfffdf8, 0.85);
    std::string msg;
    if (u.status == UpdateStatus::Checking) msg = "Procurando atualização...";
    else if (u.status == UpdateStatus::Installing) msg = "Instalando a v" + u.latestVersion + "...";
    else if (u.status == UpdateStatus::UpToDate) msg = "Tudo atualizado · v" + u.currentVersion;
    else msg = "Versão " + u.currentVersion;
    if (c.img) text(*c.img, 400, 13, LEFT + CARD_PAD, y + (boxH - 13 * LINE) / 2, 13 * LINE, msg, MUTED);
    if (u.status != UpdateStatus::Checking && u.status != UpdateStatus::Installing) {
      const std::string label = "Verificar";
      const double w = measure(600, 13, label) + 16;
      link("update-check", right + 8 - w, y + (boxH - 22) / 2, label, [this] { if (on_.checkUpdate) on_.checkUpdate(); });
    }
  }
  y += boxH + 8;

  const double h = 16 + 14 * LINE;
  const std::string id = "quit";
  hits_.push_back({id, LEFT, y, WIDTH, h, [this] { if (on_.quit) on_.quit(); }});
  if (hover_ == id) c.fill(Path().roundRect(LEFT, y, WIDTH, h, 8), P(MAT_DEEP));
  if (c.img) {
    const std::string label = "Sair do Gato de Mesa";
    text(*c.img, 400, 14, LEFT + (WIDTH - measure(400, 14, label)) / 2, y + 8, 14 * LINE, label, hover_ == id ? PROBLEM : MUTED);
  }
  return y + h;
}

// ---------------------------------------------------------------- the whole panel

double SettingsPanel::layout(Ctx& c) {
  hits_.clear();
  // the pane, measured first, so its height and the scroll are known before drawing
  Ctx measureOnly = c;
  measureOnly.img = nullptr;
  std::vector<Hit> keep;
  const double top = BODY + PAD + CAP_H + 12 + 1;
  const double paneEnd = tab_ == Tab::Visual ? visual(measureOnly, top) : tab_ == Tab::Gato ? cat(measureOnly, top) : study(measureOnly, top);
  hits_.clear();
  paneContent_ = paneEnd + 4 - top;
  const double footerH = 14 + 11 + footerUpdaterHeight() + 16 + 14 * LINE;
  contentHeight_ = top + paneContent_ + footerH + PAD_BOTTOM + BODY;
  const double visible = std::max(160.0, std::min(contentHeight_, maxHeight_ / scale_)) - (top + footerH + PAD_BOTTOM + BODY);
  scroll_ = std::clamp(scroll_, 0.0, std::max(0.0, paneContent_ - visible));
  paneTop_ = top;
  paneBottom_ = top + visible;
  return visible;
}

void SettingsPanel::render(Image& out, double nowMs) {
  Ctx c;
  c.now = nowMs;
  c.scale = scale_;
  const double visible = layout(c);
  (void)visible;
  const int w = width(), h = height();
  if (out.w != w || out.h != h) out.resize(w, h);
  out.clear(0);
  c.img = &out;
  const double H = h / scale_;
  const double panelH = H - 2 * BODY;

  // a soft shadow in the margin around the panel, then the mat
  for (int i = 4; i >= 1; i--)
    fill(out, Path().roundRect(BODY - i * 1.2, BODY + 3 - i * 0.6, PANEL_W + i * 2.4, panelH + i * 1.5, RADIUS + i).transformed(Mat::scale(scale_)),
         P(0x4d382b, 0.06));
  // the mat is gingham paper with a warm glow in two corners, as in static/panel.css (.panel background)
  {
    const double sc = scale_, right = BODY + PANEL_W, bottom = BODY + panelH;
    const Shader paper = [sc, right, bottom](double px, double py) {
      const double x = px / sc, y = py / sc;
      auto ch = [](uint32_t rgb, int s) { return static_cast<double>((rgb >> s) & 0xff); };
      double r = ch(MAT, 16), g = ch(MAT, 8), b = ch(MAT, 0);
      auto over = [&](uint32_t rgb, double a) {
        r += (ch(rgb, 16) - r) * a;
        g += (ch(rgb, 8) - g) * a;
        b += (ch(rgb, 0) - b) * a;
      };
      // 24px tiles: the top half and the left half of each tile, a tan check where they cross
      const double tx = std::fmod(x - BODY, 24), ty = std::fmod(y - BODY, 24);
      if (ty < 12) over(0xdccab3, 0.18);
      if (tx < 12) over(0xdccab3, 0.18);
      // radial-gradient(<w> <h> at corner, color 0%, transparent 70%)
      auto glow = [&](double cx, double cy, double rw, double rh, uint32_t rgb) {
        const double d = std::hypot((x - cx) / rw, (y - cy) / rh);
        if (d < 0.7) over(rgb, 0.14 * (1 - d / 0.7));
      };
      glow(BODY, bottom, 220, 140, 0xf49386);
      glow(right, BODY, 240, 140, 0xf59b42);
      const auto u8 = [](double v) { return static_cast<uint32_t>(std::clamp(std::lround(v), 0L, 255L)); };
      return 0xff000000u | u8(r) << 16 | u8(g) << 8 | u8(b);
    };
    fill(out, Path().roundRect(BODY, BODY, PANEL_W, panelH, RADIUS).transformed(Mat::scale(scale_)), P(MAT), nullptr, &paper);
  }

  // the pane first, scrolled and clipped; header and footer are drawn over its edges
  c.inPane = true;
  c.shift = scroll_;
  c.clipTop = paneTop_;
  c.clipBottom = paneBottom_;
  const double t = paneTop_ * scale_, b = paneBottom_ * scale_;
  c.clip = [t, b](double, double y) { return static_cast<float>(std::clamp(std::min(y - t, b - y) + 0.5, 0.0, 1.0)); };
  if (tab_ == Tab::Visual) visual(c, paneTop_);
  else if (tab_ == Tab::Gato) cat(c, paneTop_);
  else study(c, paneTop_);
  // pane hits outside the visible part don't count
  hits_.erase(std::remove_if(hits_.begin(), hits_.end(), [&](const Hit& hit) { return hit.y + hit.h < paneTop_ || hit.y > paneBottom_; }), hits_.end());
  c.inPane = false;
  c.shift = 0;
  if (paneContent_ > paneBottom_ - paneTop_ + 0.5) {
    // a thin scrollbar, as in the TS pane
    const double track = paneBottom_ - paneTop_, thumb = std::max(24.0, track * track / paneContent_);
    const double at = paneTop_ + (track - thumb) * scroll_ / std::max(1.0, paneContent_ - track);
    fill(out, Path().roundRect(BODY + PANEL_W - 8, at, 4, thumb, 2).transformed(Mat::scale(scale_)), P(SWITCH_OFF));
  }

  header(c);
  footer(c, paneBottom_);
  dirty_ = false;
  caretPhase_ = static_cast<long>((nowMs - caretAt_) / 530);
}

// ---------------------------------------------------------------- input

const SettingsPanel::Hit* SettingsPanel::hitAt(double x, double y) const {
  x /= scale_;
  y /= scale_;
  for (auto it = hits_.rbegin(); it != hits_.rend(); ++it)
    if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) return &*it;
  return nullptr;
}

void SettingsPanel::pointerMove(double x, double y) {
  pointerX_ = x;
  pointerY_ = y;
  const Hit* hit = hitAt(x, y);
  const std::string id = hit && hit->click ? hit->id : "";
  if (id != hover_) {
    hover_ = id;
    dirty_ = true;
  }
}

void SettingsPanel::pointerLeave() {
  if (hover_.empty() && pressed_.empty()) return;
  hover_.clear();
  pressed_.clear();
  dirty_ = true;
}

void SettingsPanel::pointerDown(double x, double y, double nowMs) {
  const Hit* hit = hitAt(x, y);
  pressed_ = hit && hit->click ? hit->id : "";
  // clicking anywhere but the box takes the focus away from it
  if (!hit || hit->id != "site-input") focused_.clear();
  caretAt_ = nowMs;
  dirty_ = true;
}

void SettingsPanel::pointerUp(double x, double y, double nowMs) {
  const Hit* hit = hitAt(x, y);
  const std::string was = pressed_;
  pressed_.clear();
  dirty_ = true;
  caretAt_ = nowMs;
  if (!hit || hit->id != was || !hit->click) return;
  const auto run = hit->click;  // a pick may change the model and rebuild the hits
  run();
  dirty_ = true;
}

void SettingsPanel::wheel(int direction) {
  const double y = pointerY_ / scale_;
  if (tab_ == Tab::Estudo && listMax_ > 0 && y >= listTop_ && y <= listBottom_) {
    listScroll_ = std::clamp(listScroll_ + direction * 40, 0.0, listMax_);
    dirty_ = true;
    return;
  }
  scroll_ += direction * 40;
  dirty_ = true;
}

void SettingsPanel::text(const std::string& utf8, double nowMs) {
  if (focused_ != "site-input") return;
  // addresses only: letters, digits and the punctuation a URL may carry
  std::string keep;
  for (char ch : utf8)
    if (static_cast<unsigned char>(ch) > 32 && static_cast<unsigned char>(ch) < 127) keep += ch;
  if (keep.empty() || draft_.size() + keep.size() > 200) return;
  draft_.insert(caret_, keep);
  caret_ += keep.size();
  problem_.clear();
  caretAt_ = nowMs;
  dirty_ = true;
}

void SettingsPanel::key(PanelKey k, double nowMs) {
  caretAt_ = nowMs;
  dirty_ = true;
  if (k == PanelKey::Escape) {
    if (on_.close) on_.close();
    return;
  }
  if (focused_ != "site-input") return;
  switch (k) {
    case PanelKey::Enter: addSite(); break;
    case PanelKey::Backspace:
      if (caret_ > 0) { const size_t at = prevChar(draft_, caret_); draft_.erase(at, caret_ - at); caret_ = at; problem_.clear(); }
      break;
    case PanelKey::Delete:
      if (caret_ < draft_.size()) draft_.erase(caret_, nextChar(draft_, caret_) - caret_);
      break;
    case PanelKey::Left: caret_ = prevChar(draft_, caret_); break;
    case PanelKey::Right: caret_ = nextChar(draft_, caret_); break;
    case PanelKey::Home: caret_ = 0; break;
    case PanelKey::End: caret_ = draft_.size(); break;
    default: break;
  }
}

void SettingsPanel::change(const std::function<void(Settings&)>& edit) {
  Settings next = model_.settings;
  edit(next);
  model_.settings = next;
  dirty_ = true;
  if (on_.update) on_.update(next);
}

void SettingsPanel::addSite() {
  const auto& list = model_.settings.blockedSites;
  const auto domain = normalizeDomain(draft_);
  if (!domain) problem_ = "Escreva só o endereço do site, como netflix.com.";
  else if (std::find(list.begin(), list.end(), *domain) != list.end()) problem_ = *domain + " já está na lista.";
  else if (list.size() >= MAX_BLOCKED) problem_ = "A lista vai até " + std::to_string(MAX_BLOCKED) + " sites.";
  dirty_ = true;
  if (!problem_.empty()) return;
  draft_.clear();
  caret_ = 0;
  change([d = *domain](Settings& st) { st.blockedSites.push_back(d); });
}

}  // namespace gato
