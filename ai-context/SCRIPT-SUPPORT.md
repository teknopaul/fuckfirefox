# `script://` + ANSI Rendering + Dark Mode — Design Spec

## Overview

Three tightly coupled features:

1. **`script://` URI scheme** — click a link like `<a href="script://./echo.sh">` and the browser executes the shell script and renders its output as HTML.
2. **ANSI escape → HTML** — the script's stdout is piped through a converter that turns `\e[31mred\e[0m` into `<span style="color:red">red</span>`, wrapped in `<pre>`.
3. **Dark mode** — default page background is dark (`#1e1e1e`), text is light (`#d4d4d4`), applied globally to all pages via injected user CSS.

---

## 1. `script://` URI Scheme Handler

### Registration

In `render.c` `browser_create()`, after creating the WebView:

```c
WebKitWebContext *ctx = webkit_web_view_get_context(WEBKIT_WEB_VIEW(bw->web_view));
webkit_web_context_register_uri_scheme(ctx, "script", on_script_scheme, bw, NULL);
```

### Callback

```c
static void on_script_scheme(WebKitURISchemeRequest *req, gpointer data)
```

Steps:

1. **Extract path** from `webkit_uri_scheme_request_get_uri(req)` — strip `script://` prefix.
2. **Resolve** — if path starts with `/`, use as absolute. Otherwise, resolve relative to the current page's directory (`webkit_web_view_get_uri()`, stripped to dirname).
3. **Access check** — `access(path, X_OK)` returns -1 → serve error page.
4. **Create response pipe** — `pipe(resp_pipe)` for streaming HTML to WebKit.
5. **Execute** — fork + exec the script. Separate pipes for stdout and stderr.
6. **Relay thread** — a thread writes to `resp_pipe[1]`:
   - Writes HTML header: `<html><head><style>...</style></head><body><pre>`
   - Reads from script's stdout (chunk by chunk), runs each chunk through the ANSI→HTML converter, writes the result
   - Reads from stderr pipe, interleaves with `\e[1m` ANSI bold prefix
   - On script EOF, appends exit code (bold red if non-zero)
   - Writes HTML footer: `</pre></body></html>`
   - Closes `resp_pipe[1]`
7. **Stream to WebKit** — call `webkit_uri_scheme_request_finish(req, g_unix_input_stream_new(resp_pipe[0], TRUE), -1, "text/html; charset=utf-8")`. WebKit reads the pipe in real-time — data shows up in the browser as the relay thread writes it.
8. **Timeout** — a `g_timeout_add()` or `alarm()` kills the script process if it runs >30s, causing the relay thread to EOF.

### Path resolution rules

Relative `script://` paths resolve against the **current page's file directory** (obtained via `webkit_web_view_get_uri()` at request time), not the browser's CWD.

| Link clicked              | Page URL                          | Resolved to             |
|---------------------------|-----------------------------------|-------------------------|
| `script://./echo.sh`      | `file:///home/user/test.html`     | `/home/user/echo.sh`    |
| `script://echo.sh`        | `file:///home/user/test.html`     | `/home/user/echo.sh`    |
| `script://./install.sh`   | `http://example.com/page.html`    | `$CWD/install.sh`       |
| `script:///tmp/test.sh`   | any                               | `/tmp/test.sh`          |
| `script://../foo.sh`      | `file:///home/user/sub/page.html` | `/home/user/foo.sh`     |
| `script://sub/bar.sh`     | `file:///home/user/test.html`     | `/home/user/sub/bar.sh` |

Resolution algorithm:

1. Strip `script://` prefix to get the path portion.
2. If path starts with `/` → absolute filesystem path, use as-is.
3. If page URI is a `file://` URL → extract its directory, resolve the relative path against it.
4. Otherwise (http, https, etc.) → resolve relative to CWD.

### Error page format

```html
<pre style="color:#f00">script:// error: file not found or not executable: /path/to/script</pre>
```

### Security

None. Script runs as the current user with full access. That's the point.

---

## 2. ANSI Escape Sequence → HTML Converter

### Module

New file: `src/esc2html.c` / `src/esc2html.h`

```c
// Allocates and returns a malloc'd string with ANSI escapes replaced by HTML spans.
// Caller must free() the result.
// Returns a full <pre>...</pre> block with inline styles.
char *esc2html(const char *raw, int dark_bg);
```

### Supported sequences

| Sequence         | Action                                      |
|------------------|---------------------------------------------|
| `\e[0m`          | Reset all attributes (close open spans)     |
| `\e[1m`          | Bold — `font-weight: bold`                  |
| `\e[3m`          | Italic — `font-style: italic`               |
| `\e[4m`          | Underline — `text-decoration: underline`     |
| `\e[30m`–`\e[37m` | Standard foreground colors (see map below) |
| `\e[38;5;Nm`     | 256-color foreground — map to `#XXXXXX`      |
| `\e[40m`–`\e[47m` | Standard background colors                  |
| `\e[48;5;Nm`     | 256-color background                        |
| `\e[90m`–`\e[97m` | Bright foreground colors                    |
| `\e[100m`–`\e[107m` | Bright background colors                  |
| `\e[A`–`\e[B`    | Cursor movement — ignore (not applicable)    |
| `\e[K`           | Line clearing — ignore                      |
| `\e[?NNNNh` / `\e[?NNNNl` — ignore                     |

All unsupported sequences silently stripped.

### Color map (dark-background-friendly)

Standard 8:
```
30/40  black       → #000000 (or skip for default)
31/41  red         → #e06c75
32/42  green       → #98c379
33/43  yellow      → #d19a66
34/44  blue        → #61afef
35/45  magenta     → #c678dd
36/46  cyan        → #56b6c2
37/47  white/gray  → #abb2bf
```

Bright (90–97 / 100–107): same hues +40% lightness.

### Implementation approach

State-machine parser:
- State `TEXT`: emit characters verbatim until `\e` (`\x1b`)
- State `ESC`: saw `\e`, expect `[`
- State `CSI`: accumulate parameters until final byte (`0x40–0x7E`)
- On final byte: parse params, emit opening `<span style="...">` or `</span>` for reset
- Track current attributes to close only what was opened

Output is a flat string of `<span>` tags, no nesting issues since each reset closes everything.

### Edge cases
- `\e[m` (no params after `[`) → treat as reset
- `\e[0;31;42m` (multiple params) → apply all
- `\e[38;5;200m` → 256-color fg, index 200
- Empty output from script → empty `<pre></pre>`
- Very long output → no size limit (browser handles it)
- Binary output → no special handling (user asked for it)

---

## 3. Dark Mode

### Global dark CSS

In `browser_create()`, after creating the WebView, inject a user stylesheet via `WebKitUserContentManager`:

```c
GtkStyleContext *ctx = gtk_widget_get_style_context(bw->window);
GdkRGBA bg;
gtk_style_context_get_background_color(ctx, GTK_STATE_FLAG_NORMAL, &bg);
// Read GTK theme bg; if dark enough, inject; otherwise still inject.
```

Simpler: always inject, respect `prefers-color-scheme` via CSS:

```css
:root {
    color-scheme: dark;
}
body {
    background-color: #1e1e1e !important;
    color: #d4d4d4 !important;
}
a { color: #61afef !important; }
a:visited { color: #c678dd !important; }
```

Injected as `WEBKIT_USER_STYLE_LEVEL_USER` (or `WEBKIT_USER_STYLE_LEVEL_AUTHOR`) so it applies to all pages.

### WebKit background color

Also set WebView background color to match:

```c
GdkRGBA dark_bg = { 0.12, 0.12, 0.12, 1.0 };  // #1e1e1e
webkit_web_view_set_background_color(WEBKIT_WEB_VIEW(bw->web_view), &dark_bg);
```

This prevents white flash before CSS loads.

### script:// pages

The HTML returned by the `script://` handler includes its own `<style>` block with the same dark palette, ensuring consistency even if global CSS injection fails.

---

## File changes

| File                | Action       |
|---------------------|--------------|
| `src/render.c`      | Add scheme handler, dark mode CSS, bg color |
| `src/render.h`      | (no change needed) |
| `src/esc2html.c`    | **New** — ANSI→HTML converter |
| `src/esc2html.h`    | **New** — `esc2html()` declaration |
| `src/main.c`        | Revert `--script` addition, no new flags needed |
| `Makefile`          | Add `src/esc2html.c` |
| `ai-context/PROGRESS.md` | Update after implementation |

---

## Usage flow

```sh
# Create a script
cat > echo.sh << 'EOF'
#!/bin/bash
echo -e "\e[32mHello from script\e[0m"
echo "args: $@"
EOF
chmod +x echo.sh

# Create an HTML page that links to it
cat > test.html << 'EOF'
<a href="script://./echo.sh">run echo.sh</a>
EOF

# Open in fuckfirefox
./target/fuckfirefox test.html
# Click the link → script runs → green text appears
```

---

## Open questions

1. **Timeout**: 30s hard limit? Configurable? None?
2. **Stderr**: Merge into stdout or show separately?
3. **Arguments**: Should `script://./echo.sh?arg1&arg2` pass query string as args?
4. **Output caching**: Re-run on every click, or cache the output?
5. **Dark mode toggle**: Keyboard shortcut to toggle on/off?
