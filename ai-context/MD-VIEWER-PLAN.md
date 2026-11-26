# Markdown Viewer — Implementation Plan

## Goal

Add a built-in Markdown viewer to fuckfirefox that renders `.md` files as styled HTML with clickable links, matching the Abricotine dark theme
(dark background `#282C34`, light text `#b0bcd0`, blue links `#4187cd`, bold pink code `#cc1e5c`, orange accent `#f60`).

## Architecture

Register a `markdown://` URI scheme handler. When a page links to `markdown://./doc.md`, the handler:
1. Reads the `.md` file from the filesystem
2. Parses it to HTML using `md4c` (embedded C library)
3. Wraps the HTML in an Abricotine-themed page template
4. Returns it to WebKit for rendering

Clickable links inside the rendered markdown use normal `<a href="...">` tags and navigate via WebKit's built-in link handling.

---

## Phase 1 — Bundle md4c + `markdown://` scheme handler

### Files changed
| File            | Action                                     |
|-----------------|--------------------------------------------|
| `src/md4c/`     | **New** — embed md4c (src + header)        |
| `src/render.c`  | Register `markdown://` scheme              |
| `src/md-view.c` | **New** — scheme handler + render pipeline |
| `src/md-view.h` | **New** — public API                       |
| `Makefile`      | Add `src/md-view.c src/md4c/md4c.c`        |

### Details

**md4c** is ~3500 lines of C, MIT-licensed, no dependencies. Single source + single header. Embed in `src/md4c/`.

**`markdown://` scheme handler** in `md-view.c`:
```c
void md_view_init(BrowserWin *bw, WebKitWebContext *ctx);
```

Steps:
1. Extract file path from `markdown://` URI (same pattern as `script://` — strip prefix, resolve relative to basedir/page dir)
2. `fopen()` and `fread()` the `.md` file
3. Call `md4c` to parse → HTML
4. Wrap in Abricotine-themed HTML page
5. Call `webkit_uri_scheme_request_finish()` with the HTML

### Link support

md4c emits `<a href="...">` for markdown links. WebKit handles clicks natively — no extra work needed. Relative links in the markdown resolve against the `markdown://` URL's basedir.

---

## Phase 2 — Abricotine dark theme CSS (done)

### Render template

The HTML output uses an inline `<style>` block matching the Abricotine dark theme:

| Element | Style |
|---------|-------|
| body background | `#282C34` |
| body text | `#b0bcd0` |
| font-family | `"Fira Code", Monaco, monospace` for code |
| font-family body | `"Lucida Grande", sans-serif` |
| h1–h6 | `#b0bcd0`, sizes 300% → 110%, border `#3b4452` |
| `a` | `#4187cd`, visited `#6cb5d9` |
| `code`, `pre` | `color: #3d2249; background: #eee` |
| `blockquote` | `color: #75787b; border-left: 4px solid #f60` |
| `hr` | `color: #75787b` |
| `img` | `max-width: 100%` |
| `table` | bordered, alternating rows |

### CSS is inlined in the scheme handler response (no external file needed)

---

## Phase 3 — Navigation from markdown links

### What works automatically

- `<a href="markdown://./other.md">` links in the rendered HTML trigger the handler again
- `<a href="http://example.com">` opens in system Firefox (via existing `on_decide_policy`)
- `<a href="file:///path">` loads the file normally

### What needs wiring

- WebKit's `decide-policy` signal already handles navigation. No changes needed for basic functionality.
- Optional: add a "render .md files directly when loaded" feature (phase 4)

---

## Phase 4 — Auto-render `.md` files (done)

When WebKit loads a `file://` URL ending in `.md`, intercept via `decide-policy` signal and route through the markdown handler instead of downloading raw.
This makes `fuckfirefox README.md` work out of the box.

Implementation: `on_decide_policy` callback in `render.c` checks if URI ends in `.md` and has `file://` prefix → ignores original navigation, loads `markdown://` equivalent.

---

## Dependency

**md4c**: `git submodule add https://github.com/mity/md4c.git src/md4c` or download release tarball and extract `md4c.h` + `md4c.c` into `src/md4c/`.

md4c renders to CommonMark-compliant HTML. The parser callback receives parsed blocks/spans and we emit HTML into a `GString`.

---

## Files summary

```
src/md4c/md4c.h        — md4c parser header (vendored)
src/md4c/md4c.c        — md4c parser implementation (vendored)
src/md-view.h          — md_view_init() declaration
src/md-view.c          — scheme handler, md→html renderer, theme CSS
src/render.c           — register scheme, call md_view_init()
Makefile               — add obj files
```

## Test page

`demo/markdown-test.html` — page with links to `.md` files via `markdown://` scheme, plus a sample `.md` file at `demo/sample.md`.
