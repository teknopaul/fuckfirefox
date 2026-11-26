# fuckfirefox — Implementation Plan

## Overview

A deliberately insecure minimal web browser in C. Opens an HTML file or URL and
follows relative links against the first-opened file's directory as the base URI.
Absolute http/https links are punted to a real Firefox via `fork+exec firefox <url>`.
Every conventional browser security feature is explicitly disabled.

With `-F|--reallyfuckfirefox`, script tags are executed (via embedded Duktape JS
engine) and their output is rendered inline in the browser window, which gains a
back button at the top for navigation within the same session.

## Project layout

```
fuckfirefox/
  Makefile
  version
  src/
    main.c          — entry, CLI arg parsing, basedir init, -F flag
    fetch.c/.h      — HTTP/HTTPS GET with all security off
    html_token.c/.h — HTML tokenizer + link extraction
    render.c/.h     — GTK browser window (text, links, back button)
    nav.c/.h        — relative-link resolution against basedir
    script.c/.h     — Duktape JS execution for --reallyfuckfirefox
    history.c/.h    — back-button navigation stack
  target/
    obj/            — .o files
    fuckfirefox     — final binary
    *.deb           — package output
  tests/
    test_fetch.c
    test_html_token.c
    test_nav.c
  deploy/          — created by ../deb-template/new-deb.sh
```

## Phases

---

### Phase 1: Project scaffold + HTTP(S) fetcher with zero security

**Goal**: `make` builds a binary that accepts a URL, fetches it over HTTP/HTTPS with
all security checks disabled, and dumps the response body to stdout.

- `Makefile` — compiles C99 with gcc, links OpenSSL (`-lssl -lcrypto`). Objects to `target/obj/`, binary to `target/fuckfirefox`.
- `src/fetch.c` / `src/fetch.h` — HTTP/1.1 GET via raw sockets
- HTTPS via OpenSSL with:
  - `SSL_VERIFY_NONE` — accept any certificate
  - No hostname verification
  - Allow any protocol version (SSLv3 through TLSv1.3)
  - Disable cert revocation checks
  - Allow weak cipher suites
- No connection timeout limits
- Accept all Content-Types unconditionally
- `src/main.c` — minimal entry, calls `fetch_url(url)`, prints body

**Output**: `fuckfirefox/fuckfirefox` binary, `./fuckfirefox https://example.com`
prints raw HTML.

**Security features removed in this phase**:
- TLS cert validation
- Hostname verification
- Cipher suite restrictions
- Content-Type enforcement
- Connection timeouts

**Tests**: `make test` — fetch http, https, self-signed cert, bad hostname.

**After**: write `./ai-context/PROGRESS.md` with phase 1 status.

---

### Phase 2: HTML tokenizer + link extraction

**Goal**: Parse fetched HTML into tokens and extract `<a href="...">` links.

- `src/html_token.c` / `src/html_token.h` — linear HTML tokenizer
  - Tags (opening, closing, self-closing)
  - Attributes (name="value", name='value', name=unquoted)
  - Text nodes (decoded)
  - Comments skipped
- Extracts `href` values from `<a>` tags into a linked list
- `src/main.c` — now parses fetched HTML, prints all found links

**Output**: `fuckfirefox` fetches, tokenizes, dumps link list.

**Tests**: tokenize various HTML snippets, verify link extraction.

**After**: write `./ai-context/PROGRESS.md` with phase 2 status.

---

### Phase 3: Basedir-relative link resolution + navigation engine

**Goal**: The first opened file/URL's directory becomes the base URI. Relative links
resolve against it. Navigation stack for back-button support.

- `src/nav.c` / `src/nav.h`:
  - Record basedir from first argument (`argv[1]`)
  - `resolve_href(relative_href, basedir)` → absolute URL
  - **Absolute http/https links** → fork+exec `firefox <url>` (external browser)
  - **Relative links** → resolve against basedir, fetch internally
  - Cross-origin links allowed freely — no same-origin check
  - `file://` URIs resolved from basedir-mounted filesystem
- `src/history.c` / `src/history.h`:
  - Stack of visited URLs (push on nav, pop on back)
  - Max depth configurable (default 50)
- `src/main.c` — interactive loop: show page text, offer link menu

**Output**: Interactive terminal browser. Open page → pick link → fetch relative URL.
History stack tracks navigation.

**Security features removed in this phase**:
- Same-origin policy (cross-origin links followed without restriction)
- file:// protocol restrictions (any local file accessible)
- No navigation scope limits

**Tests**: relative link resolution, basedir persistence, cross-origin navigation,
history push/pop.

**After**: write `./ai-context/PROGRESS.md` with phase 3 status.

---

### Phase 4: GTK browser window with back button

**Goal**: Replace terminal menu with a GTK window showing rendered page text and
clickable links. Back button at the top of the window.

- `src/render.c` / `src/render.h`:
  - `GtkWindow` with a `GtkBox` layout
  - **Top**: `GtkButton` labeled "← Back" (disabled when history has only 1 entry)
  - **Center**: `GtkTextView` or `GtkLabel` showing stripped page text
  - **Bottom**: numbered link buttons or hyperlink labels
- Clicking a link → resolve against basedir; if absolute http/https → fork `firefox <url>`, else fetch internally → update text view → push to history
- Clicking "← Back" → pop history → re-fetch previous URL → update view
- **F5** key → re-fetch current URL (refresh)
- **Backspace** key → pop history (same as clicking "← Back")
- No URL displayed in window (remove location awareness)
- No "secure" indicator (padlock, color, etc.)
- All links styled identically — no distinction between http/https/file

**Output**: GTK window showing page text, clickable links navigate to new pages,
back button returns to previous page.

**Security features removed**:
- URL/location display (user can't see where they are)
- Security indicator suppression
- Protocol distinction hidden from user

**Tests**: manual — open local HTML with links, verify click navigation and back.

**After**: write `./ai-context/PROGRESS.md` with phase 4 status.

---

### Phase 5: `-F|--reallyfuckfirefox` — inline script execution

**Goal**: When `-F` or `--reallyfuckfirefox` is passed, `<script>` tag content is
executed and its output rendered inline in the browser. The back button remains
at top and works across script-generated pages.

- `src/script.c` / `src/script.h`:
  - Embed **Duktape** (duktape.org) — small, MIT-licensed JS engine in C
  - `script_eval(const char *js, char **output)` — evaluate JS, capture stdout/doc
  - Provide minimal browser API: `document.write(str)` appends to output buffer
  - Provide `console.log(str)` appends to output buffer
- `src/html_token.c` — when `--reallyfuckfirefox` active:
  - On `<script>` tag, slurp content until `</script>`
  - Pass to `script_eval()`
  - Insert evaluated output into the rendered page content
- `src/render.c` — update rendered view with script output inline
- History stack captures script-generated content so back button works
- **No JS security**: no sandbox, no origin checks, `eval()` allowed,
  no timeout on infinite loops, full access to all globals

**Output**: `./fuckfirefox -F https://example.com` runs page scripts and shows output.
`./fuckfirefox --reallyfuckfirefox file:///tmp/test.html` same for local files.

**Security features removed**:
- JS sandboxing (full system access from Duktape)
- No execution timeout
- No CSP blocking of inline scripts
- No `eval()` restrictions

**Dependencies**: add `duktape` to build (bundled single-file `duktape.c`/`duktape.h`).

**Tests**: script execution, `document.write` output capture, back button after
script-generated pages.

**After**: write `./ai-context/PROGRESS.md` with phase 5 status.

---

### Phase 6: Aggressive security removal — the "fuck" features

**Goal**: Systematically disable every remaining browser security boundary.

Feature-by-feature removals:

- **Mixed content**: HTTPS page loading HTTP sub-resources → no blocking
- **Cookies**: Accept all cookies, no HttpOnly enforcement, no Secure flag check,
  no path/domain restrictions, no expiry enforcement, no SameSite
- **CSP**: Ignore `Content-Security-Policy` headers entirely (don't even parse them)
- **Referrer**: Send full `Referer:` header on every request, including
  cross-origin, protocol downgrades, and file→http transitions
- **Content-Type**: Render any response as HTML regardless of Content-Type header
- **Redirects**: Follow all redirects automatically — http→file, file→https,
  any scheme combination — no redirect restriction
- **HSTS**: Ignore `Strict-Transport-Security` headers
- **Iframes/embeds**: Remove any iframe sandboxing (no sandbox attribute enforcement)
- **Form actions**: Allow form submissions to any URL, any method, any scheme
- **CORS headers**: Ignore `Access-Control-Allow-Origin` — never send preflight
- **X-Frame-Options**: Ignore entirely
- **Feature-Policy/Permissions-Policy**: Ignore entirely
- **Clear-Site-Data**: Ignore

**CLI flags** (all default-on for maximum insecurity):

```
-F, --reallyfuckfirefox   enable script execution + back button
  all of these should be by default
```

**Output**: `fuckfirefox` with every security knob disabled by default.

**Tests**: verify each security feature is explicitly bypassed/ignored.

**After**: write `./ai-context/PROGRESS.md` with phase 6 status.

---

### Phase 7: Packaging using `../deb-template/`

**Goal**: Proper packaging that integrates with the existing deb template.

- Run `../deb-template/new-deb.sh fuckfirefox $PWD "FuckFirefox browser - all security features removed"`:
  - Creates `deploy/DEBIAN/control.in` (from template)
  - Creates `deploy/build-deb.sh` (from `build-deb.sh.in`)
  - Creates `version` file
- Edit `deploy/DEBIAN/control.in` to add real dependencies:
  ```  
  Depends: libgtk-3-0, libssl3, libc6
  ```
- `src/` layout compatible with `build-deb.sh` (which copies `src/*` into the deb):
  - `src/usr/bin/fuckfirefox` — the binary
  - `src/usr/share/man/man1/fuckfirefox.1` — man page
  - `src/etc/fuckfirefox.conf` — optional default config
- **Man page** `fuckfirefox.1` documenting:
  - NAME, SYNOPSIS, DESCRIPTION
  - All CLI flags (`-F`, `--no-sandbox`, etc.)
  - Key bindings (F5 refresh, Backspace back)
  - Basedir behavior
  - FILES (config, history)
  - BUGS / SECURITY (acknowledging deliberate insecurity)
- `Makefile` targets:
  ```makefile
  deb: $(TARGET)
  	../deb-template/new-deb.sh fuckfirefox $(PWD) "FuckFirefox browser"
  	cp $(TARGET) deploy/src/usr/bin/
  	sudo deploy/build-deb.sh
  ```
- Wire up `make deb` to produce `target/fuckfirefox-0.1-1.x86_64.deb`

**Output**: `target/fuckfirefox-*.deb` built via the template system.

**After**: write `./ai-context/PROGRESS.md` with phase 7 status.

---

## PROGRESS.md workflow

After each phase, write status to `./ai-context/PROGRESS.md`:

```bash
cat > ai-context/PROGRESS.md << 'EOF'
# fuckfirefox — Progress

## Phase N: [name] [DONE]

- what was built
- what security features were removed
- any issues encountered
EOF
```

This allows `/clear` between phases and a fresh context to resume from PROGRESS.md.
