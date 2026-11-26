# Plan: esc2html rendering bugs

Fix the ANSI escape → HTML converter (`src/esc2html.c`) and its caller (`src/render.c`).
Each phase is small enough for one Sonnet context window. Phase 1 is reproduction only:
**no source changes until the human has eyeballed the broken output.**

## Reported symptoms

| # | Input (ESC = 0x1b)                                  | Observed                                | Expected                     |
|---|-----------------------------------------------------|-----------------------------------------|------------------------------|
| A | stderr line `nginx` (script writes to stderr)       | `ginx` in bold                          | `nginx` in bold              |
| B | `ESC[1;36m> ESC(B ESC[m text` (`>` is a UTF-8 char) | `>[](B text`, rest of output stays cyan | `>` cyan bold, ` text` plain |

## Root causes (already diagnosed — verify in Phase 1, don't re-derive)

1. **`src/render.c:189`** — `esc2html_feed(&ctx->esc, "\x1b[1m", 3);` The literal is 4 bytes;
   length 3 drops the `m`. The parser is left in CSI state with params `1`, and the first byte of
   stderr output (`n`, 0x6E, a valid CSI final byte) terminates the sequence and is swallowed.
   Also: bold is never reset after the stderr chunk, so later stdout is bold too.
2. **`esc_apply_csi` (`esc2html.c:99`)** — `ESC[m` has an empty parameter list, which means
   `0` (reset). The `while (*p)` loop never runs, `changed` stays 0 and the function returns
   without resetting. Colour "sticks". Same for empty fields (`1;;3`).
3. **State 1 (`esc2html.c:213`)** — only `ESC [` is recognised. `ESC ( B` (charset select, emitted
   by `tput sgr0`) prints a raw ESC, `(`, then a literal `B`. Other two-byte escapes are echoed too.
4. Secondary: `final` byte is ignored, so non-`m` CSI ( `ESC[2J`, `ESC[K` ) with params is treated as SGR; 
   private/intermediate param bytes (`? < > :`) are silently dropped so `ESC[?25h`
   parses as `25`; `38;2;r;g;b` truecolor is mis-parsed; a `</span>` is emitted before any
   `<span>` is opened and again in `flush` (unbalanced tags); `realloc` is unchecked; bright
   colours 1–7 are identical to normal ones.

## Conventions

- Follow the project's C style (see `poshcode` skill) and match surrounding code.
- Tests are plain C programs in `tests/` (see `tests/test_html_token.c`: `static int failed`,
  `printf("name: PASS/FAIL")`, non-zero exit on failure). The Makefile has no test target yet.
- Do not touch `src/duktape`, `src/md4c`.

---

## Phase 1 — Reproduce visually (no source changes)

Goal: confirm every symptom in a browser, and produce a fixture that later phases reuse.

1. Create `tests/esc2html_demo.c`: a small standalone program that links only `src/esc2html.c`.
   It reads raw bytes from stdin (or a file argument), runs them through
   `esc2html_init/feed/flush`, and writes a complete HTML page to stdout:
   `<!doctype html><meta charset=utf-8><body style="background:#282c34;color:#abb2bf"><pre>` + output +
   `</pre>`. UTF-8 bytes must pass through untouched.
2. Create `tests/esc2html_cases.sh` (bash) that prints the problem inputs with `printf`, one labelled
   section per case, separated by plain-text headings (`=== case A: ... ===`). Cases:
   - A1: `printf '\033[1m'` fed in 3-byte form is a C-level issue, so reproduce it at C level: add a
     flag/mode to the demo (`--stderr-prefix`) that does exactly what `render.c:189` does
     ( `feed("\x1b[1m", 3)` then the data `nginx\n` ). Then a control line `plain after`.
   - A2: correct `ESC[1m` + `nginx` + `ESC[0m` (control — should already work).
   - B1: `ESC[1;36m` + `> ` (use a real UTF-8 char, e.g. `›` U+203A) + `ESC(B` + `ESC[m` + ` text` + control line.
   - B2: `ESC[36mcyan ESC[m plain` (bare reset, no charset select).
   - B3: `ESC(B` alone in a line of text.
   - B4: `tput bold; echo nginx; tput sgr0; echo after` output captured verbatim (use `tput` with
     `TERM=xterm-256color`).
   - C1: `ESC[2J`, `ESC[K`, `ESC[?25l` embedded in text (secondary bugs).
   - C2: `ESC[38;2;255;0;0m red ESC[0m`, `ESC[1;;3m`.
   - C3: bright colours `ESC[31m` vs `ESC[91m` side by side.
3. Build with `gcc -Wall -Wextra -g -o target/tests/esc2html_demo tests/esc2html_demo.c src/esc2html.c`
   (create `target/tests` if needed). Generate `target/tests/esc2html_before.html`.
4. Also render a "ground truth" for comparison: run the same bytes through `cat` in a real terminal
   (human does this) or through `aha`/`ansi2html` if installed (don't install anything).
5. Do **not** edit `esc2html.c` or `render.c`.

**Human eyeball checkpoint (blocking):** open `target/tests/esc2html_before.html` in a browser
(and, for the stderr case, run the real app against a script that writes `nginx` to stderr and
confirm `ginx` appears). Confirm each of A, B1–B4, C1–C3 shows the bug described. Note any case that
does NOT reproduce — that changes the diagnosis; stop and tell the human.

```sh
geany-progress done 1 -r tests/esc2html_demo.c -r tests/esc2html_cases.sh -r target/tests/esc2html_before.html -w "Open before.html in a browser and confirm each symptom reproduces before Phase 2"
```

## Phase 2 — Automated regression tests (expected to FAIL)

Goal: turn the confirmed cases into assertions that fail now and pass after the fix.

1. Create `tests/test_esc2html.c` in the style of `tests/test_html_token.c`. Helper
   `static char *convert(const char *in, size_t len)` runs init/feed/flush and returns a copy of `buf`;
   a second helper feeds in arbitrary chunk sizes (1 byte at a time) to test split sequences.
2. Assertions (compare against exact expected HTML substrings, or structural checks —
   balanced `<span>`/`</span>`, no byte 0x1b in output, no literal `(B`):
   - bold on/off: `ESC[1mnginx ESC[0m` contains `nginx` inside a bold span.
   - bare reset `ESC[m` returns to unstyled (text after has no open styled span).
   - `ESC(B` is consumed; output has no `(B` and no 0x1b.
   - UTF-8 passthrough: bytes of `›` are unchanged.
   - non-SGR CSI ( `ESC[2J`, `ESC[K`, `ESC[?25l` ) produces no output and no style change.
   - `ESC[1;;3m` → bold+italic. `ESC[38;2;255;0;0m` → `color:#ff0000` and no stray styles.
   - split-chunk: every case above gives identical output at 1-byte chunking.
   - tag balance: count of `<span` equals count of `</span>` for every case.
3. Add `test-esc2html` target to `Makefile` building `target/tests/test_esc2html` from
   `tests/test_esc2html.c src/esc2html.c` and running it; hook it into the existing `test:` target
   without breaking `make check`. (Makefile `test` currently only echoes; keep that line.)
4. Run it. Record which assertions fail; they should match the Phase 1 findings. Do not fix yet.

```sh
geany-progress done 2 -r tests/test_esc2html.c -r Makefile -w "Tests are expected to FAIL at this point; failing list should match the symptoms eyeballed in Phase 1"
```

## Phase 3 — Fix the parser (`src/esc2html.c`)

Goal: all Phase 2 assertions pass except the stderr/render.c ones (Phase 4).

1. State machine: add a state for ESC + intermediate (`( ) * + - . /` then one final byte) that
   discards both bytes; for other single-byte escapes (`ESC =`, `ESC >`, `ESC 7`, `ESC 8`, …) discard
   them instead of echoing ESC.
2. CSI state: accept parameter bytes `0x30–0x3F` (including `? < > :`) and intermediates `0x20–0x2F`;
   terminate on `0x40–0x7E`. Remember if the sequence is private (`?`, `<`, `=`, `>`). Apply SGR only
   when final is `m` and not private; otherwise discard. Guard against param overflow (currently
   silently truncated at 62 — keep but don't mis-parse).
3. `esc_apply_csi`: parse fields explicitly, treating an empty field/empty list as `0`. Add `39`/`49`
   (default fg/bg) and `38;2;r;g;b` / `48;2;r;g;b` (store as packed value, e.g. an extra
   `fg_rgb`/`bg_rgb` field plus flag — update `esc2html.h` struct). Skip unknown subcommands
   without consuming following params wrongly.
4. Span handling: track whether a span is currently open (`ctx->span_open`). On style change close
   it only if open; open a new one only if style non-empty. `esc2html_flush` closes only if open.
5. Check `realloc` results (on failure, drop output and set an error state; don't crash).
6. Bright colours: give 90–97 / 100–107 distinct, brighter values (reuse `color_table[8..15]` or
   a documented palette) so C3 shows a visible difference.
7. Run `make test-esc2html`; iterate until green. Run `make check` to confirm the app still builds.

```sh
geany-progress done 3 -r src/esc2html.c:99 -r src/esc2html.c:195 -r src/esc2html.h -w "Struct in esc2html.h changed (span_open, rgb fields) — render.c embeds Esc2Html by value, so a full rebuild is needed" -w "Bright colour palette is a judgement call; eyeball it"
```

## Phase 4 — Fix the caller (`src/render.c`) and add stderr styling properly

Goal: stderr text renders correctly and does not leak bold into later stdout.

1. `src/render.c:189`: replace the hard-coded `3` with `strlen`/`sizeof - 1` (or a macro) so the
   whole `ESC[1m` is fed. Prefer a small helper `feed_str(ctx, "...")` to prevent this class of bug.
2. After feeding the stderr chunk, feed `ESC[22m` (bold off) so stdout following it isn't bold.
   Note interleaving: if the stderr chunk ends mid-escape sequence the reset would corrupt it —
   so keep per-stream parser state if feasible, or document the limitation. Check how
   `ctx->esc` is shared between `out_ch` and `err_ch` and choose the minimal safe approach
   (separate `Esc2Html` for stderr that appends into the same buffer is the likely answer; if it
   is a big change, stop and flag it to the human rather than expanding scope).
3. Add a test in `tests/test_esc2html.c` (or a new `tests/test_render_stderr.c` if render.c
   cannot be linked without GTK — in that case test only the helper, and say so).
4. `make check`.

```sh
geany-progress done 4 -r src/render.c:189 -w "stderr chunks may still split ESC sequences across reads; see note in code" -w "Needs a manual run of the real app with a script writing to stderr"
```

## Phase 5 — Visual verification (human)

1. Rebuild the demo and generate `target/tests/esc2html_after.html` using the Phase 1 cases script.
2. Human opens `before.html` and `after.html` side by side. Checklist:
   - A: `nginx` complete, bold; following line not bold.
   - B1–B4: `›` cyan and nothing like `(B` or `[]`; text after reset is default colour.
   - C1: no stray characters from `ESC[2J/K/?25l`.
   - C2: truecolour red renders; `1;;3` gives bold italic.
   - C3: bright and normal colours visibly differ.
3. Run the real app (`make && ./target/fuckfirefox <url>`) on a page that executes a script writing
   to stdout, stderr and `tput` sequences, e.g. one of the pages under `demo/` or `systemd-ui/`.
4. Do not commit; leave that to the human.

```sh
geany-progress done 5 -r target/tests/esc2html_before.html -r target/tests/esc2html_after.html -w "Human sign-off needed: compare before/after in browser and in the running app"
```
