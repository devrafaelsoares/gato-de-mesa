#include "hacker_terminal.hpp"

#include <algorithm>
#include <cmath>

namespace gato {

double HackerTerminal::play(const Target& site, CloseMode mode, std::function<void()> onClose, double now) {
  // a second site while the show runs: the same command "kills" it too
  if (now < busyUntil_) return std::max(0.0, busyUntil_ - now - 1500);
  const HackerShow show = hackerShow(hackerOs(), site, mode);
  busyUntil_ = now + show.endAt;
  events_.clear();

  CatInput stern{CatInput::Type::Stern};
  stern.ms = show.endAt + 400;
  host_.tellCat(stern);
  for (const auto& k : show.keys) {
    events_.push_back({now + k.at, [this, k] {
                         CatInput in{CatInput::Type::Key};
                         in.code = k.code;
                         in.label = k.label;
                         in.down = k.down;
                         host_.tellCat(in);
                       }});
  }
  events_.push_back({now + show.openAt, [this, show, now] {
                       // beside the cat, on the side with room, never off the screen
                       scale_ = host_.window.uiScale();
                       const Rect c = host_.cat();
                       const Rect work = host_.window.workArea({c.x + c.width / 2, c.y + c.height / 2});
                       const int w = TerminalView::width(scale_), h = TerminalView::height(scale_);
                       const double left = c.x - w - 8;
                       x_ = static_cast<int>(left >= work.x ? left : std::min(c.x + c.width + 8, work.x + work.width - w));
                       y_ = static_cast<int>(std::max(work.y, std::min(c.y + c.height - h - 20, work.y + work.height - h)));
                       show_ = show;
                       openedAt_ = now + show.openAt;
                     }});
  if (onClose) events_.push_back({now + show.closeTabAt, std::move(onClose)});
  events_.push_back({now + show.endAt, [this, site] {
                       show_.reset();
                       host_.window.hideOverlay();
                       CatInput in{CatInput::Type::Distraction};
                       in.site = site.id;
                       in.name = site.name;
                       host_.tellCat(in);
                     }});
  std::stable_sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) { return a.at < b.at; });
  return show.closeTabAt;
}

double HackerTerminal::tick(double now) {
  // what is due runs in order; an event may add none, but may end the show
  while (!events_.empty() && events_.front().at <= now) {
    const auto run = events_.front().run;
    events_.erase(events_.begin());
    run();
  }
  double wait = events_.empty() ? 1e9 : events_.front().at - now;
  if (show_) {
    view_.render(frame_, *show_, now - openedAt_, scale_);
    host_.window.showOverlay(frame_, x_, y_);
    wait = std::min(wait, 16.0);
  }
  return std::max(0.0, wait);
}

void HackerTerminal::stop() {
  events_.clear();
  show_.reset();
  host_.window.hideOverlay();
  busyUntil_ = 0;
}

}  // namespace gato
