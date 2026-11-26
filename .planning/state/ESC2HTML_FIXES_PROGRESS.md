# esc2html fixes — Progress

| Phase | Description | Status |
|-------|-------------|--------|
| 1 | Reproduce visually | complete |
| 2 | Failing regression tests | complete |
| 3 | Fix parser | complete |
| 4 | Fix render.c caller | complete |
| 5 | Visual verification | complete |

## Review notes

### Phase 1 — Reproduce visually

⚠ Open before.html in a browser and confirm each symptom reproduces before Phase 2

⚠ C1 as originally specified (ESC[2J, ESC[?25l) did not reproduce; I added ESC[1K and ESC[?1h variants which do

⚠ C2 '1;;3' already works; only the truecolor half reproduces

Files for review:
- `/home/teknopaul/bzr_workspace/fuckfirefox/tests/esc2html_demo.c`
- `/home/teknopaul/bzr_workspace/fuckfirefox/tests/esc2html_cases.sh`
- `/home/teknopaul/bzr_workspace/fuckfirefox/target/tests/esc2html_before.html`

### Phase 2 — Failing regression tests

⚠ Tests are expected to FAIL at this point; failing list should match the symptoms eyeballed in Phase 1

⚠ make test now depends on test-esc2html, so it fails until Phase 3 is done; make check is unaffected

Files for review:
- `/home/teknopaul/bzr_workspace/fuckfirefox/tests/test_esc2html.c`
- `/home/teknopaul/bzr_workspace/fuckfirefox/Makefile`

### Phase 3 — Fix parser

⚠ Struct in esc2html.h changed (bad, span_open, error) — Makefile has no header deps, so rm target/obj/*.o before rebuilding

⚠ Bright colour palette is a judgement call; eyeball it

⚠ ESC[1;;3m is now italic only (empty field = reset per ECMA-48); the Phase 2 test was changed to match

⚠ A sequence truncated at end of input is now dropped instead of echoed

Files for review:
- `/home/teknopaul/bzr_workspace/fuckfirefox/src/esc2html.c:99`
- `/home/teknopaul/bzr_workspace/fuckfirefox/src/esc2html.c:195`
- `/home/teknopaul/bzr_workspace/fuckfirefox/src/esc2html.h`

### Phase 4 — Fix render.c caller

⚠ stderr and stdout share one parser: an escape sequence split across a stdout/stderr chunk boundary is dropped (documented in esc2html.h)

⚠ Needs a manual run of the real app: ./target/fuckfirefox -F file://$PWD/demo/esc-bugs.html

⚠ Unrelated pre-existing warning at render.c:986 ('/*' within comment) left alone

Files for review:
- `/home/teknopaul/bzr_workspace/fuckfirefox/src/render.c:189`
- `/home/teknopaul/bzr_workspace/fuckfirefox/src/esc2html.c`
- `/home/teknopaul/bzr_workspace/fuckfirefox/tests/test_esc2html.c`

### Phase 5 — Visual verification

⚠ Human sign-off given: before/after compared in browser and in the running app

Files for review:
- `/home/teknopaul/bzr_workspace/fuckfirefox/target/tests/esc2html_before.html`
- `/home/teknopaul/bzr_workspace/fuckfirefox/target/tests/esc2html_after.html`
