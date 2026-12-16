# quill: spec

Native note-taking / PDF annotation app for Omarchy (Hyprland, Wayland) on a ThinkPad X13 Yoga
(Wacom AES pen with pressure + eraser end, touchscreen, 1920x1080@60Hz, scale 1.25).
Top priority: zero perceived ink lag. Everything else is secondary.

## Stack
- C++20, Qt 6.12 Quick (QML for chrome only), qmake6, single binary. Follow the omarchy-app skill
  (`~/.claude/skills/omarchy-app/SKILL.md` + `templates.md`): Theme, Translator, portal file picker, PKGBUILD,
  bin/build, bin/test, bin/install.
- PDF: libmupdf (`pkg-config mupdf`, C API `mupdf/fitz.h`, `mupdf/pdf.h`) for rendering AND export.
  Do not use QtPdf (qt6-webengine version mismatch) or poppler.

## Features (v1)
- Import PDF (portal picker, or `quill open file.pdf`). Original is never modified.
- New blank notebook: page templates blank / lined / grid / dotted (A4 portrait), saved where the user picks in a save dialog. Add page after current page.
- Tools: pen (pressure-sensitive width), highlighter (semi-transparent, drawn under pen ink, flat width),
  stroke eraser (removes whole strokes it touches), lasso (select strokes, drag to move, Delete to remove).
  Pen's hardware eraser end always erases. Touch (finger) scrolls/pinch-zooms, never draws (palm rejection).
  Mouse draws too (for testing).
- Colors: 5 presets (black, blue, red, green + accent?) + 3 width presets per tool.
- Undo/redo (Ctrl+Z / Ctrl+Shift+Z), unlimited per session.
- Zoom (Ctrl+wheel, pinch), smooth vertical scroll of continuous pages.
- Storage: sidecar. Document `foo.pdf` -> `foo.pdf.quill` (JSON or compact binary, versioned) next to it,
  holding strokes per page + inserted blank pages. Blank notebooks are `name.quill` with no PDF.
  Autosave (debounced ~1s after last change, atomic write+rename) — no "save" needed.
- Export: `Ctrl+E` writes `foo.annotated.pdf`: original PDF pages kept vector (text stays selectable),
  strokes added as vector paths (page content or ink annotations with appearance), blank pages appended
  where inserted. CLI: `quill export file.pdf[.quill] [-o out.pdf] [--json]` headless.
- Library-less: opening via launcher shows a small start screen: Open PDF / New notebook / recent files.

## Latency architecture (mandatory)
- Tablet/mouse input captured in C++ (event filter on QQuickWindow or the canvas QQuickItem), never via
  QML handlers. Use all points incl. coalesced history; QTabletEvent pressure.
- Live stroke rendered with incremental geometry (QSGGeometryNode, append only new segments; no
  full re-tessellation per event). Committed strokes cached per page (geometry nodes or a texture) and not
  rebuilt while drawing.
- PDF pages rasterized by mupdf on worker threads (one fz_context clone per thread) at current zoom*dpr,
  shown as textures; low-res placeholder during zoom; never block the GUI/render thread.
- Request window update immediately on each input event; QSG threaded render loop, vsync.
- Measure: debug env `QUILL_LATENCY=1` logs input-event-to-frame-swapped time.

## Code style (from user's AGENTS.md; overrides skill where they conflict)
- NO comments in code at all.
- Max 4 nesting levels, early returns. No single-character names except `i` index. Short functions.
- Functions pure from caller's view; in-place mutators get `_inplace` suffix and return void.
- C++: read-only args `const T&`; transforms take T by value, return T. No non-const ref out params.
  No owning raw pointers (unique_ptr / make_unique). std::vector for big data.
- Commits: Conventional Commits (`feat:`, `fix:`, `test:`...), ending with
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Every bug found gets a cheap automated Qt Test regression test.
