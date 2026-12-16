---
title: On Wayland the native cat reads the real pointer from its own window and learns the mouse gain
author: Prodevrafaelsoares
date: 2026-12-16
branch: main
cost: { minutes: 88, tokens: 1519903 }
id: l-e4ef9588
scope: repo
status: active
src: agent
touches:
  - native/src/core/cat_brain.hpp
  - native/src/core/cat_brain.cpp
  - tools/export-sprites/page.ts
  - native/src/render/motion.hpp
  - native/src/render/cat_renderer.hpp
  - native/src/render/cat_renderer.cpp
  - native/src/core/focus.hpp
  - native/src/core/focus.cpp
  - native/src/app/system.hpp
  - native/src/app/system.cpp
---

## Decided
- The native app feeds every MotionNotify on the cat's own X window to `InputRelay::syncPointer(p, now, fresh=true)` (`native/src/app/cat_app.cpp` `pointerMove`). Under XWayland that is the only exact pointer position, and it is exactly where the cat hunts.
- `InputRelay` learns `gain_` (screen px per raw evdev count) from two fresh positions less than 400 ms apart and applies it to raw `REL_X/REL_Y`, so the estimate between exact readings stops drifting (`native/src/app/input_relay.cpp`).
- The native C++ app has no HTML engine, so the extension installer (and the blocked-site list and study controls) is a page served by the cat on `http://127.0.0.1:47613/instalar` (the port the extension already uses), opened in the default browser. Files live in `native/assets/web/`; routes in `native/src/app/study.cpp` (`Study::page`), HTTP in `native/src/app/focus_bridge.cpp`.
- Page routes answer only when Host is `127.0.0.1:47613` or `localhost:47613` (blocks DNS rebinding) and POSTs only with Origin from that same host (blocks other sites driving it). Extension routes keep the TS rule: extension origins only.
- `--instalar` opens the page; a second launch with it just opens the URL, since the running cat serves it. The Windows installer (`native/packaging/windows/gato-de-mesa.iss`) offers it on the last page.
- The right-click menu in the C++ version is a port of the TS settings panel (tabs Visual / Gato / Estudo, keycaps, coats, switches, site list), drawn by the app's own rasterizer into a second window beside the cat. The old drawn list menu (X11) and TrackPopupMenu (Windows) were removed, because the user wants the native look identical to the TS one, styling included.
- The panel logic lives once in shared code; each platform only shows the image and forwards pointer, wheel and key events. It opens beside the cat on the side with room, bottom-aligned, 330 px wide (src/main/menuWindow.ts), and grows with its tab up to the work area.
- The drowsy head nod keeps its own phase and adds dt/period each frame. Taking (clock % period) / period while the period shrinks with drowsiness made the phase jump every frame, and the whole cat shook as it got sleepy. Native was far worse because its clock counts from boot (huge numbers), but the TS version had the same bug.
- A paw turns along the leg's direction where the curve ends (control point to paw), not the straight shoulder-to-paw line, and the sock gradient is measured back along that direction; the old straight line left the paw crooked against a bowed arm.

## Tried and ruled out
- Trusting `XQueryPointer` polling alone: on Wayland it returns a stale position whenever the pointer is over a native Wayland window. Summing raw evdev counts without the compositor's acceleration drifted far off, so the pointer looked out of paw reach: the cat only watched (wide pupils, crouch: "fica grande") and never pounced.

## Watch out
- The brain logic (`noteDart`, `withinPawReach`) is a faithful port of `src/domain/cat.ts` and is correct; a hunt harness with a jinking pointer reaches stalk → wiggle → pounce. Look at the pointer position before touching the brain.
- Never name an enum value `None` in native code: Xlib defines `None` as a macro.
- Only files listed in `pageFiles()` are served from disk: no path from the request ever reaches the filesystem.
- Text uses glyph atlases exported from the browser (SPRITES=glyphs): any new label character must be in the exporter's char list, or it draws as nothing.
- Measurements come from static/panel.css at a 330 px window; a TS screenshot taken at another viewport width wraps hints differently, so compare at 330.
- On XWayland the pointer grab can fail; then the panel closes 3 s after the pointer leaves it (unless the site box has focus).

In the code: native/src/app/panel.cpp (SettingsPanel), native/src/app/cat_app.cpp (togglePanel/showPanel), native/src/platform/linux/x11_window.cpp (showPanel/handlePanel), native/src/platform/windows/main.cpp (panelProc), tools/export-sprites/main.cjs (exportGlyphs).
- Any other oscillation with a changing period needs the same accumulated phase.

In the code: CatRenderer::nod / nodPhase_ in native/src/render/cat_renderer.cpp, CatView.nod in src/renderer/catView.ts; foreleg() returns `end` in catView.ts and drawArm uses endTurn in cat_renderer.cpp.
