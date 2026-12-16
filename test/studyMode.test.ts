import assert from "node:assert/strict";
import { test } from "node:test";
import { appleScriptTabFilter, automationRefused, isBrowser, macCloseScript } from "../src/main/studyMode";

test("the macOS filter names the host, so x.com never takes netflix.com along", () => {
  const f = appleScriptTabFilter("x.com");
  assert.equal(f, '(URL contains "://x.com/" or URL contains ".x.com/")');
  // what AppleScript's "contains" would do with each URL
  const wouldClose = (url: string) => url.includes("://x.com/") || url.includes(".x.com/");
  assert.equal(wouldClose("https://x.com/home"), true);
  assert.equal(wouldClose("https://mobile.x.com/i/"), true);
  assert.equal(wouldClose("https://www.netflix.com/browse"), false);
  assert.equal(wouldClose("https://www.dropbox.com/"), false);
});

test("Ctrl+W only goes to a browser window", () => {
  for (const name of ["Google-chrome", "firefox", "Brave-browser", "msedge.exe", "Chromium", "vivaldi-stable"]) assert.equal(isBrowser(name), true, name);
  for (const name of ["konsole", "gnome-terminal-server", "Code", "libreoffice", "", "  "]) assert.equal(isBrowser(name), false, name);
});

test("macOS refusing control of the browser is told apart from other osascript errors", () => {
  assert.equal(automationRefused("execution error: Not authorized to send Apple events to Brave Browser. (-1743)"), true);
  assert.equal(automationRefused("execution error: Não tem autorização para enviar eventos Apple para o Google Chrome. (-1743)"), true);
  assert.equal(automationRefused("execution error: Google Chrome got an error: Executing JavaScript through AppleScript is turned off. (-1744)"), true);
  assert.equal(automationRefused("execution error: Can’t get every tab of window 1. (-1728)"), false);
  assert.equal(automationRefused(""), false);
});

test("the macOS script checks each tab's URL, window by window", () => {
  const script = macCloseScript("instagram.com").join("\n");
  assert.match(script, /repeat with w in windows\nrepeat with i from \(count tabs of w\) to 1 by -1\nset u to URL of tab i of w\n/);
  assert.match(script, /if u contains "\:\/\/instagram\.com\/" or u contains "\.instagram\.com\/" then close tab i of w/);
  assert.doesNotMatch(script, /every tab of every window whose/);
  // every block it opens is closed again (the one-line "if ... then close" needs no end if)
  for (const [open, close] of [["if application", "end if"], ["tell application", "end tell"], ["repeat with", "end repeat"]])
    assert.equal(script.split(open).length, script.split(close).length, open);
});
