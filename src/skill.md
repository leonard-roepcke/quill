---
name: quill
description: Inspect and export quill PDF annotations and handwritten notebooks from the command line. Use when asked to export annotated PDFs or read what a .quill file contains.
---

# quill

quill stores annotations for `foo.pdf` in `foo.pdf.quill` beside it and notebooks as `name.quill`.
Never edit these files by hand; use the commands below. Each exits 0 or 1 and prints errors on stderr.

- `quill info <file> --json`: page count, stroke count, per-page template and size.
- `quill export <file> [-o out.pdf] --json`: writes `foo.annotated.pdf` (or `name.pdf` for notebooks)
  with the original pages kept as vectors and the ink added on top.
- `quill open <file>`: opens the editor for the user.
