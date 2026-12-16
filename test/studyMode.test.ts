import assert from "node:assert/strict";
import { test } from "node:test";
import { appleScriptTabFilter, isBrowser } from "../src/main/studyMode";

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
