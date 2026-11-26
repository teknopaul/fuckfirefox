---
name: app-script
description: write simple local GUI applications as HTML pages for fuckfirefox that run local scripts, show their output and save data as JSON
allowed-tools: bash, read_file, write_file
---

Use this skill when the user wants a small GUI or admin tool: buttons and forms in HTML that run local
scripts, show the output and keep their data in JSON files. The app is a folder of plain files, no build step,
no server, opened with `fuckfirefox`.

## Start from the template

Never start from a blank page. Copy the template into the app folder and edit it:

```bash
mkdir -p myapp && cp -r templates/darkmode/. myapp/
chmod +x myapp/scripts/*.sh
fuckfirefox -F -b myapp index.html     # -F = --reallyfuckfirefox, required to run scripts
```

**Always launch with `-b <appfolder>`** (or `cd` into the app folder first). Relative paths resolve differently:

| Used for     | Relative path resolves against      |
|--------------|-------------------------------------|
| `saveFile()` | `--basedir`, else the **CWD**       |
| `script://`  | `--basedir`, else the page's folder |
| `fetch()`    | the page's folder                   |

Launched from elsewhere without `-b`, Save writes `data.json` into the CWD while Load reads it from the app
folder: save "works" but load finds nothing. `-b` makes all three agree. Tell the user the exact command to
use, never just `fuckfirefox myapp/index.html`.

The template (`templates/darkmode/index.html`) is a dark single page app:

- `<main>` is the app UI, replace the `APP UI GOES HERE` content.
- `<footer>` holds the output pane (`<pre id="output">`) docked at the bottom, with status and Clear button.
- `runScript(path, ...args)`, `saveJson(path, obj)`, `loadJson(path, fallback)`, `log(msg)` helpers are already written.
- `scripts/hello.sh` is an example script.

Keep the footer, the hidden `#runner` iframe and the helper functions. Rename the title, delete the demo
controls, add the real UI.

## Running scripts

The browser has a `script://` URL scheme. It forks the executable, streams stdout and stderr, converts ANSI
colour escapes to HTML and finishes with a line `exit code: N` (or `killed by signal N`).

Important mechanics, they are why the template is built as it is:

1. The browser injects output by appending to the element with `id="output"` **in the top level page**, and
   scrolls it. So the page needs `<pre id="output">` and it must be the scrolling element (`overflow:auto`).
2. The `script://` request itself returns a throwaway page. Load it in a **hidden iframe**, not by
   navigating, otherwise the app page is replaced. `runScript()` does this.
3. Output is only ever appended. Clear `#output` before each run (`runScript()` does).
4. Only one script runs at a time per window. Right click, Stop or Kill ends it.
5. There is no completion event. The template watches `#output` with a MutationObserver for the final
   `exit code: N` line, updates the status and calls `onScriptDone(code, text)` if the page defines it.

Calling it:

```html
<button onclick="runScript('scripts/backup.sh')">Backup</button>
<button onclick="runScript('scripts/deploy.sh', env.value, 'fast')">Deploy</button>
<script>
  function onScriptDone(code, text) { if (code === 0) loadData(); }
</script>
```

A plain link also works for fire and forget, but replaces the page with the output:
`<a href="script://scripts/backup.sh">Backup</a>`

### Script rules

- Must be executable (`chmod +x`) with a shebang. A non-executable script gives a `script:// error` page.
- Path is relative to the page's folder (or `--basedir`), or absolute.
- Arguments are split on spaces, so one argument cannot contain a space or quotes. Pass values through a JSON
  file when they are complex, see below. `runScript()` URL-encodes each argument so `#`, `?` and `&` are safe.
- Stdout and stderr are both shown, stdout is not available to JavaScript, it is only rendered. If the page
  needs a result, have the script write a file and read it with `loadJson()` in `onScriptDone`.
- Colours work: `echo -e "\e[32mok\e[0m"`. Output is HTML escaped, so `<` and `&` are safe.
- Scripts run as the user with no sandbox. For root use `pkexec bash -c '...'` inside the script.
- Make scripts print progress as they go, output streams live. Long scripts should `echo` often.
- Run from the page's folder cannot be assumed, `cd "$(dirname "$0")"` at the top of a script that uses relative files.

Write bash following the `poshcode` and `c-bash` skills if they are present.

## Saving and loading JSON

- Save: `saveFile(path, text)` is injected by the browser into every page. `saveJson('data.json', obj)` wraps it.
  It is synchronous, relative paths resolve against the basedir (or CWD), and saves outside it, or with
  `--no-save`, are refused (`saveFile` returns null / the file is not written).
  `--save-at DIR` moves the allowed area.
- Load: normal `fetch('data.json')`, local files work without CORS issues. Use `{cache:'no-store'}` so a
  file just written by a script is not served stale. Do not test `response.ok` (it is false for `file://`).
  `loadJson(path, fallback)` does this and returns the fallback when the file is missing.
- Load on startup so the UI shows saved state, save on explicit change or button.
- Scripts can read the same file with `jq` and write it back, then the page reloads it in `onScriptDone`.
  Page to script data flow: `saveJson('args.json', {...})` then `runScript('scripts/job.sh')`, the script reads `args.json`.

```js
// form -> JSON file -> script -> JSON result -> UI
saveJson('job.json', { target: target.value, dryRun: dry.checked });
runScript('scripts/job.sh');
function onScriptDone(code) {
  loadJson('result.json', {}).then(function (r) { summary.textContent = r.summary || ''; });
}
```

## Writing the app

- One `index.html`, inline CSS and JS, in the template style. Extra scripts go in `scripts/`, data in the app folder.
- Use the CSS variables in `:root` (`--bg`, `--fg`, `--accent`, `--ok`, `--warn`, `--err`) so the app stays dark mode
  and consistent. Do not hard code light colours.
- Prefer no external libraries. If one is really needed, `https://code.jquery.com/...` style CDN loads work,
  but local files are better since the app is for local use.
- `alert()` and `confirm()` work, use `confirm()` before destructive scripts.
- Use `log(msg)` to write status messages into the output pane from JavaScript.
- Do not add a web server, bundler or framework. If the app needs more than one page, link to other
  `.html` files in the same folder.

## Checklist before finishing

1. `chmod +x` every script, run each once from a shell to check it works standalone.
2. The page must open with `fuckfirefox -F index.html`. Without `-F` script buttons only show a "Disabled" message.
3. Mention to the user how to launch it (`fuckfirefox -F -b <folder> index.html`) and where the JSON data lives.
4. Do not edit `src/` or `templates/` while building a user app, copy the template instead.

## Known browser quirks

- `fetch()` of a local `file://` page reports `ok=false, status=0` even when it succeeds. Never gate on
  `response.ok`; just call `.json()` inside try/catch (a missing file throws or fails to parse). `loadJson()` does this.

- Lines written to stderr lose their first character in the pane (the bold prefix is cut short). For clean
  messages in scripts use `echo ... 1>&2` sparingly or print to stdout.
- A script's output page is never shown when using the iframe approach, so `script:// error` messages
  (missing file, not executable, or "Disabled: pass --reallyfuckfirefox") are not visible. The template
  detects no output after 3 seconds and prints a hint. If a button does nothing, check `-F`, the path and `chmod +x`.
- `saveFile()` returns a result page even on failure; `saveJson()` checks it and logs the real path or error.
