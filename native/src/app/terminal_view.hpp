#pragma once
// The terminal the cat "hacks" from, drawn by the app: the look of static/terminal.css (Ubuntu's
// terminal, cmd.exe or macOS Terminal) and the typing of src/renderer/terminal.ts.
#include <map>
#include <memory>
#include <string>

#include "../core/hacker.hpp"
#include "../render/assets.hpp"
#include "../render/canvas.hpp"

namespace gato {

class TerminalView {
 public:
  explicit TerminalView(std::string assetDir) : assetDir_(std::move(assetDir)) {}
  /** The window size in device pixels (560 x 230 CSS pixels) */
  static int width(double scale) { return static_cast<int>(560 * scale + 0.5); }
  static int height(double scale) { return static_cast<int>(230 * scale + 0.5); }
  /** Draws the show as it is `since` ms after the window opened */
  void render(Image& out, const HackerShow& show, double since, double scale) const;

 private:
  const Font& font(const std::string& name, double scale) const;
  std::string assetDir_;
  mutable std::map<std::string, std::unique_ptr<Font>> fonts_;
};

}  // namespace gato
