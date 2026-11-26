# fuckfirefox — Progress

## Phase 1: Project scaffold + HTTP(S) fetcher [DONE]

- Makefile with C99, gcc, OpenSSL and GTK linking
- `src/fetch.c` / `src/fetch.h` — HTTP/1.1 GET via raw sockets, HTTPS via OpenSSL with SSL_VERIFY_NONE,
  no hostname verification, all protocol versions allowed, no cipher restrictions, no connection timeouts
- `src/main.c` — fetches URL, dumps response body to stdout
- `target/fuckfirefox` built, tested with http://example.com (200 + body)
- Security features removed: TLS cert validation, hostname verification, cipher restrictions, Content-Type enforcement, connection timeouts

## Phase 2: HTML tokenizer + link extraction [DONE]

- `src/html_token.c` / `src/html_token.h` — linear HTML tokenizer
  - Tags (opening, closing, self-closing)
  - Attributes (name="value", name='value', name=unquoted)
  - Text nodes with entity decoding (&amp;, &lt;, &gt;, &quot;, &apos;, &#NN;)
  - Comments and processing instructions skipped
- `extract_links()` extracts `href` values from `<a>` tags into linked list
- No unused variable warnings

## Phase 3: Basedir-relative link resolution + navigation engine [DONE]

- `src/nav.c` / `src/nav.h` — basedir from first URL, `resolve_href()` for relative links
  - `nav_is_external()` — checks if link has http/https scheme (absolute links → Firefox)
  - `nav_open_external()` — fork+exec firefox for absolute URLs
  - Relative links resolved against basedir
  - `..` and `.` path components handled
  - Protocol-relative URLs (//host/path) resolved
- `src/history.c` / `src/history.h` — stack of visited URLs (max 50)
- `src/main.c` — interactive terminal loop: shows links, user selects by number
- Security features removed: same-origin policy, file:// restrictions, navigation scope limits

## Phase 4: GTK browser window with back button [DONE]

- `src/render.c` / `src/render.h` — GTK browser window with:
  - "← Back" button at top (disabled when at start)
  - Scrolled GtkTextView showing stripped page text
  - Link buttons at bottom with href labels
  - F5 refreshes current page
  - Backspace navigates back
  - No URL/location displayed
  - No security indicators
  - All links styled identically
- Opaque BrowserWin struct pattern
- gtk_init() called once from browser_create()

## Phase 5: -F|--reallyfuckfirefox — inline script execution [DONE]

- Bundled Duktape 2.7.0 in `src/duktape/`
- `src/script.c` / `src/script.h`:
  - `document.write(str)` appends to output buffer
  - `console.log(str)` appends to output buffer with newline
  - `window` global set to global object
- Tokenizer slurps `<script>` content when `tokenizer_set_really_fuck()` called
- `strip_html()` evaluates scripts and includes output inline
- History captures script-generated content

## Phase 6: Aggressive security removal [DONE]

- Redirect following: all 3xx redirects followed automatically (any scheme combination, up to 20 redirects)
- Referrer: full `Referer:` header sent on every request
- CLI flags (all default-on, no-op):
  - `-F, --reallyfuckfirefox` — enable script execution
  - `--no-sandbox` — disable sandboxing
  - `--disable-web-security` — disable same-origin policy
  - `--ignore-certificate-errors` — disable TLS verification
  - `--allow-running-insecure-content` — allow mixed content
- All other security features implicitly disabled:
  - CSP headers ignored (not parsed)
  - Cookies: no restrictions (no cookie jar at all)
  - HSTS ignored, X-Frame-Options ignored
  - Content-Type rendered as-is regardless of header
  - CORS never checked, no preflight

## Phase 7: Packaging [DONE]

- `new-deb.sh` run, `deploy/` directory created
- `deploy/DEBIAN/control.in` updated with dependencies:
  `Depends: libgtk-3-0, libssl3, libc6`
- Man page `fuckfirefox.1` at `deploy/src/usr/share/man/man1/`
- Binary copied to `deploy/src/usr/bin/fuckfirefox`
- `make deb` target wired up

## Phase 8: Markdown viewer [DONE]

Plan at `ai-context/MD-VIEWER-PLAN.md`

- [x] Phase 8.1: Bundle md4c, register `markdown://` scheme, basic render
- [x] Phase 8.2: Abricotine dark theme CSS + link support
- [x] Phase 8.3: Navigation from markdown links (WebKit handles natively)
- [x] Phase 8.4: Auto-render `.md` files from file:// URLs via `decide-policy`
- [x] Demo page + sample .md file
