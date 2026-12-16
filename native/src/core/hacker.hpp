#pragma once
// The "hacker" show: the cat opens a terminal with the shortcut of the user's system and types a
// command that "kills" the distracting tab. Theatre: the terminal is a window drawn by the app and
// nothing is ever run. Port of src/domain/hacker.ts.
#include <string>
#include <vector>

#include "focus.hpp"

namespace gato {

enum class HackerOs { Windows, Mac, Linux };
HackerOs hackerOs();

/** A key the cat presses: its scan code and the label that pops up */
struct ShowKey { double at; int code; std::string label; bool down; };

/** What the terminal window shows, at a time relative to the window opening */
struct ScreenStep {
  enum class Kind { Char, Enter, Out } kind;
  double at;
  std::string text;  // the character, or the line
  enum class Tone { Ok, Dim, Warn } tone = Tone::Dim;
};

/**
 * How the tab gets closed, which changes what the terminal says:
 * Extension: the browser extension closes it at the Enter;
 * Keyboard: the cat presses Ctrl+W (with the user's permission), after a one-second warning;
 * Front: it could, but the tab isn't the one in front, so it asks for it;
 * System: nothing on this system may close it, so it asks the user to.
 */
enum class CloseMode { Extension, Keyboard, Front, System };

struct HackerShow {
  HackerOs os;
  std::string title, prompt;
  /** Keys for the cat, from the start of the show */
  std::vector<ShowKey> keys;
  /** When the terminal window appears */
  double openAt = 0;
  /** Steps for the terminal, from the moment it appears */
  std::vector<ScreenStep> screen;
  /** When the command "runs": the tab closes then */
  double closeTabAt = 0;
  /** When the terminal goes away and the cat scolds */
  double endAt = 0;
};

HackerShow hackerShow(HackerOs os, const Target& target, CloseMode mode = CloseMode::Extension);

}  // namespace gato
