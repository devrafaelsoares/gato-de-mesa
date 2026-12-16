---
title: Study mode presses Ctrl+W only into a browser that has the blocked tab in front
author: Prodevrafaelsoares
date: 2026-12-16
branch: fix/bracos-e-cochilo
cost: { minutes: 32, tokens: 558032 }
id: l-185ba90f
scope: repo
status: active
src: agent
touches:
  - native/src/render/cat_renderer.cpp
  - native/src/render/cat_renderer.hpp
  - src/renderer/catView.ts
  - extension/manifest.json
  - src/main/studyMode.ts
  - src/main/main.ts
  - native/src/app/study.cpp
  - native/src/app/focus_bridge.cpp
  - src/infrastructure/focusBridge.ts
  - static/cat.css
---

## Decided
- Without the extension, Ctrl+W is sent only when the blocked tab is the one in front (fresh browser session file) and the foreground window is a browser (X11 window class via `xdotool getactivewindow getwindowclassname`; Windows foreground process name). It is checked again right before pressing. Searching a window by title was dropped: xdotool's --name is a regex and the title "X" (x.com) matched terminals and editors, so Ctrl+W could close someone's work; AppActivate also stole focus.
- macOS AppleScript closes tabs whose URL contains "://domain/" or ".domain/": a bare `contains "x.com"` also closed netflix.com and dropbox.com.
- The focus bridge accepts only the app's own Chromium extension id, pinned by the public "key" in extension/manifest.json (id cogdacoicpidgfbanmmamignnbbndlce). Firefox gives each install a random moz-extension uuid, so any moz-extension origin is still accepted there. The private key was not kept: unpacked loading only needs the public key.
- A saved position off every monitor is ignored (the cat has no taskbar button, so it could not be reached); a second launch calls the running cat back to the pointer's monitor (Electron second-instance, SIGUSR1 to the pid in the lock file on Linux, WM_APP+1 on Windows).
- The stern/indignant face draws a slanted upper lid inside each eye (low by the nose, high at the outer corner) that drops in with an overshoot, keeps the eyes round with small pupils, and shows a pout. The user found the old look (white bar brows over eyes squashed to 60%) unconvincing.
- Grooming (licking a paw) happens at random, every 25 to 70 s, only after 6 s of quiet and before drowsiness starts; any input stops it. It must stay out of hunts, petting, stern, celebrating and breaks.
- After the cat presses Ctrl+W, the study watch skips until a browser session file is written after the press (8 s at most). Brave/Chromium write the closed tab to the session a few seconds late; until then the tab just closed still reads as open and in front, and the cat started a second show for a tab that was gone, then gave up when it came time to press.
- Right before pressing, the cat closes whatever blocked site is in front now, not only the one the show was for: with two blocked tabs open, the user often switches between them during the show.

## Watch out
- Tests run as `npm test`: esbuild bundles test/*.test.ts (src imports have no extensions, so Node cannot load the .ts directly) and `node --test` runs them.
- npm's install-script policy skips electron's postinstall: after upgrading electron run `node node_modules/electron/install.js` or the binary is missing.

In the code: src/main/studyMode.ts (tabCloser, isBrowser, appleScriptTabFilter), src/main/main.ts (StudyWatcher handler, onScreen, second-instance), native/src/app/study.cpp (tabCloser, siteInFront), native/src/app/focus_bridge.cpp and src/infrastructure/focusBridge.ts (EXTENSION_ID).
- The scolding rule squashes the eye (scaleY .58); stern must reset it (`transform: none` in CSS, ey = 1 in C++), because scolding always implies stern.

In the code: static/cat.css `.angry-lid`, src/renderer/catView.ts `angryLid()`, native/src/render/cat_renderer.cpp `drawEye` (angry_), src/domain/cat.ts and native/src/core/cat_brain.cpp GROOM_* constants.
- A front tab only counts if its session file was written in the last 30 s, so Ctrl+W on Wayland never lands in another app. Sitting on a blocked page without touching the browser makes the session stale: then the cat only plays the show.
- Each decision is written to ~/.cache/gato-de-mesa/estudo.log (Linux), which is how this was found.

In the code: src/main/main.ts `pressCtrlW`, `blockedInFront`, CLOSE_SETTLES_MS; native/src/app/study.cpp `Study::pressCtrlW`, `blockedInFront`, `trace`.

## Tried and ruled out
- Brow sprites over squashed eyes: read as a glitch, not anger. The brow-l/brow-r sprites were dropped from the exporter.
- Re-checking only the planned site before pressing: with two blocked tabs it gave up whenever the other one came to the front ("ele meio que buga").
