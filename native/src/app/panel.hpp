#pragma once
// The cat's settings panel, drawn by the app itself: the same desk mat, keycaps, coats,
// switches and tabs as src/ui/panel.ts + static/panel.css. Platforms only show the image
// it draws and pass pointer and keyboard events in. Units are CSS pixels times scale().
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../core/types.hpp"
#include "../render/assets.hpp"
#include "../render/canvas.hpp"
#include "../render/motion.hpp"
#include "updater.hpp"

namespace gato {

struct PanelModel {
  Settings settings;
  Devices devices;
  std::string studyStatus;
  int closedToday = 0;
  bool extensionConnected = false;
  /** Wayland: the switch for pressing Ctrl+W through the system */
  bool keyControlAvailable = false;
  UpdateInfo update;
};

struct PanelHandlers {
  std::function<void(const Settings&)> update;
  /** 25, 50, 0 (no time) or -1 (off) */
  std::function<void(int)> study;
  std::function<void()> installer;
  std::function<void()> quit;
  /** Esc, or a pick that ends the panel */
  std::function<void()> close;
  std::function<void()> keyControl;
  std::function<void()> checkUpdate;
  std::function<void()> installUpdate;
  std::function<void()> openRelease;
};

enum class PanelKey { Escape, Enter, Backspace, Delete, Left, Right, Home, End, Tab };

class SettingsPanel {
 public:
  explicit SettingsPanel(std::string assetDir);

  void open(PanelModel model, PanelHandlers handlers, double scale);
  /** New settings or status while it is open: repaint, keeping the tab and what was typed */
  void setModel(PanelModel model);
  bool isOpen() const { return open_; }
  void close();

  /** The window it needs, in device pixels; the height follows the tab, up to maxHeight */
  int width() const;
  int height() const;
  void setMaxHeight(int devicePx) { maxHeight_ = devicePx; }
  double scale() const { return scale_; }

  /** Something changed since the last render (hover, a click, an animation) */
  bool dirty(double nowMs) const;
  void render(Image& out, double nowMs);
  /** How long until it needs another render on its own (an easing, the caret's blink) */
  double wait(double nowMs) const;

  void pointerMove(double x, double y);
  void pointerLeave();
  void pointerDown(double x, double y, double nowMs);
  void pointerUp(double x, double y, double nowMs);
  void wheel(int direction);
  /** Typed text (UTF-8), for the site box */
  void text(const std::string& utf8, double nowMs);
  void key(PanelKey key, double nowMs);
  /** Whether keys should come here (the site box has focus) */
  bool wantsKeyboard() const { return focused_ == "site-input"; }

 private:
  enum class Tab { Visual, Gato, Estudo };
  struct Hit {
    std::string id;
    double x, y, w, h;
    std::function<void()> click;
  };
  struct Ctx;

  const Font& font(int weight, int px) const;
  double measure(int weight, int px, const std::string& text) const;
  void text(Image& img, int weight, int px, double x, double top, double lineHeight, const std::string& s, uint32_t rgb, double alpha = 1) const;
  std::vector<std::string> wrap(int weight, int px, const std::string& s, double width) const;

  double layout(Ctx& c);
  double header(Ctx& c);
  double footerUpdaterHeight() const;
  double footer(Ctx& c, double y);
  double visual(Ctx& c, double y);
  double cat(Ctx& c, double y);
  double study(Ctx& c, double y);
  double heading(Ctx& c, double y, const std::string& title, const std::string& pick = "");
  double caps(Ctx& c, double y, const std::string& group, const std::vector<std::pair<std::string, std::string>>& options, const std::string& value,
              std::function<void(const std::string&)> pick);
  double hint(Ctx& c, double y, const std::string& s, uint32_t rgb = 0xa3adbb);
  double toggle(Ctx& c, double y, const std::string& id, bool on, const std::string& title, const std::string& hint, std::function<void()> flip);
  double extensionCard(Ctx& c, double y);
  double sites(Ctx& c, double y);
  void cap(Ctx& c, const std::string& id, double x, double y, double w, double h, const std::string& label, bool selected, std::function<void()> click);

  void change(const std::function<void(Settings&)>& edit);
  void addSite();
  const Hit* hitAt(double x, double y) const;

  std::string assetDir_;
  mutable std::map<std::string, std::unique_ptr<Font>> fonts_;
  PanelModel model_;
  PanelHandlers on_;
  bool open_ = false;
  double scale_ = 1;
  int maxHeight_ = 100000;
  Tab tab_ = Tab::Visual;

  // what the last layout produced
  std::vector<Hit> hits_;
  double contentHeight_ = 300, paneTop_ = 0, paneBottom_ = 0, paneContent_ = 0;
  double scroll_ = 0;
  /** The site list scrolls on its own past 180px, like .sites { max-height: 180px } */
  double listScroll_ = 0, listMax_ = 0, listTop_ = 0, listBottom_ = 0;
  double pointerX_ = -1, pointerY_ = -1;

  std::string hover_, pressed_, focused_;
  std::string draft_, problem_;
  size_t caret_ = 0;
  double caretAt_ = 0;
  long caretPhase_ = -1;
  bool dirty_ = true;
  /** Switch knobs and pressed caps ease like the CSS transitions */
  std::map<std::string, Transition> anims_;
};

}  // namespace gato
