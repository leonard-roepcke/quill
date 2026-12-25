# Quill

Native, low-latency PDF annotation and handwritten notes for Omarchy. Built with C++20, Qt Quick and MuPDF.

- Open a PDF and write on it with pen, highlighter, stroke eraser and lasso. The original is never modified.
- Start a notebook with blank, lined, grid or dotted pages and add pages as you go.
- Everything autosaves beside the document: `foo.pdf` keeps its ink in `foo.pdf.quill`, notebooks are `name.quill`
  (a new notebook asks where to save it, starting in `~/Documents/Quill`).
- `Ctrl+E` exports `foo.annotated.pdf` with the original pages kept as vectors and the ink drawn on top.
- The pen's eraser end always erases; fingers scroll and pinch-zoom, never draw.
- Tabs: each document opens in its own tab; open tabs come back on the next start.

## Shortcuts

| Key | Action |
| --- | --- |
| `P` / `H` / `E` / `L` | Pen, highlighter, eraser, lasso |
| `1` – `5` | Pick a color |
| `Ctrl+Z` | Undo |
| `Ctrl+Shift+Z` / `Ctrl+Y` | Redo |
| `Delete` | Delete the lasso selection |
| `Ctrl+=` / `Ctrl+-` | Zoom in and out |
| `Ctrl+0` | Fit width |
| `Ctrl+O` | Open a PDF or notebook |
| `Ctrl+N` / `Ctrl+T` | New tab |
| `Ctrl+W` | Close tab (middle-click works too) |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` / `Ctrl+1` – `9` | Switch tab |
| `Ctrl+E` | Export PDF |
| `?` | Show all shortcuts |
| `Q` / `Ctrl+Q` | Quit |

## Command line

```sh
quill open lecture.pdf
quill export lecture.pdf -o out.pdf --json
quill info lecture.pdf --json
quill skill install
```

Headless commands need no display, exit 0 or 1 and print errors on stderr.

## Build

```sh
bin/build     # build/quill
bin/test      # Qt Test suites, offscreen
bin/install   # makepkg -fsi, adds Quill to the app launcher

bin/setup-android     # Qt for Android, NDK and MuPDF, once
bin/build-android     # build/quill-arm64-v8a.apk
bin/install-android   # onto the connected tablet, USB debugging on
```

Needs `qt6-base`, `qt6-declarative`, `qt6-wayland` and `libmupdf`. Set `QUILL_LATENCY=1` to log input-to-frame latency.

## License

MIT. The theme, translator and portal file picker follow Omacut and Monologue by David Heinemeier Hansson (MIT).
