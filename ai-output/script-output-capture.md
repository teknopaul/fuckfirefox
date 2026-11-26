# Adding `window.runScript()` (capture script output in page JS) to fuckfirefox

Instructions for an agent applying this change to another copy of fuckfirefox. All changes are in **one file: `src/render.c`**.
No new files, no `Makefile` / `main.c` / CLI changes. Verified to build with `make` (only pre-existing warnings).

## Why

`script://` navigates to a new page and streams output into `<pre id=output>`; page JavaScript cannot read what a script printed.
This change adds `window.runScript(path, argsArray)` which synchronously runs an executable and returns
`{code, stdout, stderr}` to JS. It follows the existing `ffsave://` + `window.saveFile` pattern.

## Behaviour spec

- JS: `var r = runScript('bin/tool.sh', ['arg 1', "it's", 'multi\nline', '']);` -> `r = {code:int, stdout:string, stderr:string}`.
- Only works when scripts are enabled (`-F` / `bw->script_enabled`); otherwise `{code:-1, stdout:"", stderr:"ffrun: disabled, ..."}`.
- Path is resolved with the existing `resolve_path()` (absolute as-is; relative to `--basedir`, else page dir, else cwd). Must be `X_OK`.
- Arguments are NOT split on spaces: each is UTF-8 -> base64, comma-joined in the URL query (`ffrun://<path>?<b64>,<b64>`). Max 256 args.
- Child: stdin = /dev/null, stdout and stderr captured via pipes, read with `poll()` until EOF.
  60 s timeout and 64 MB total-output cap -> child is SIGKILLed and a note is appended to stderr.
- `code` = exit status, or `128+signal` if killed by a signal, `-1` for handler-level failures (fork failure, not executable, disabled).
- Output is made valid UTF-8 (`g_utf8_make_valid`) and JSON-escaped.
- The handler blocks the GTK main loop while the child runs (acceptable; synchronous XHR blocks the page anyway).
- Existing `script://` and `ffsave://` behaviour is unchanged **except** the injection timing in step 4.

## Edits to `src/render.c`

Prerequisites already present in the file: `url_decode()`, `resolve_path()`, `base64_decode()` (defined in the ffsave section,
so the new block must come AFTER it), `BrowserWin` with `script_enabled`, and GLib/WebKit/`<fcntl.h>`/`<sys/wait.h>`/`<signal.h>`/`<errno.h>` includes.

### 1. Include

Add after `#include <signal.h>`:

```c
#include <poll.h>
```

### 2. Add the ffrun handler

Insert the following block immediately **before** the `/* ── status bar security colouring ... */` section
(i.e. after `on_ffsave_scheme()` ends):

```c
/* ── ffrun:// scheme: run a script from JavaScript, return JSON ─────── */

#define FFRUN_MAX_ARGS    256
#define FFRUN_MAX_OUTPUT  (64 * 1024 * 1024)
#define FFRUN_TIMEOUT_MS  60000

static void ffrun_json_escape(GString *out, const char *s)
{
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        switch (*p) {
        case '"':  g_string_append(out, "\\\""); break;
        case '\\': g_string_append(out, "\\\\"); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (*p < 0x20) g_string_append_printf(out, "\\u%04x", *p);
            else g_string_append_c(out, (char)*p);
        }
    }
}

static void ffrun_append_field(GString *json, const char *key, GString *raw)
{
    char *valid = g_utf8_make_valid(raw->str, (gssize)raw->len);
    g_string_append_printf(json, "\"%s\":\"", key);
    ffrun_json_escape(json, valid);
    g_string_append_c(json, '"');
    g_free(valid);
}

static void ffrun_finish(WebKitURISchemeRequest *req, const char *json_text)
{
    GInputStream *s = g_memory_input_stream_new_from_data(g_strdup(json_text), -1, (GDestroyNotify)g_free);
    webkit_uri_scheme_request_finish(req, s, -1, "application/json; charset=utf-8");
}

static void ffrun_fail(WebKitURISchemeRequest *req, const char *msg)
{
    GString *json = g_string_new("{\"code\":-1,\"stdout\":\"\",\"stderr\":\"");
    ffrun_json_escape(json, msg);
    g_string_append(json, "\"}");
    ffrun_finish(req, json->str);
    g_string_free(json, TRUE);
}

/* reads both pipes to EOF, kills the child on timeout or oversize output; returns wait status */
static int ffrun_collect(pid_t pid, int out_fd, int err_fd, GString *out, GString *err)
{
    struct pollfd fds[2] = { { out_fd, POLLIN, 0 }, { err_fd, POLLIN, 0 } };
    gint64 deadline = g_get_monotonic_time() + (gint64)FFRUN_TIMEOUT_MS * 1000;
    char buf[8192];
    int open_fds = 2;
    int killed = 0;

    while (open_fds > 0) {
        gint64 left = (deadline - g_get_monotonic_time()) / 1000;
        if (left <= 0) {
            kill(pid, SIGKILL);
            killed = 1;
            g_string_append(err, "\nffrun: timed out");
            break;
        }
        int pr = poll(fds, 2, (int)left);
        if (pr < 0 && errno == EINTR) continue;
        if (pr < 0) break;
        for (int i = 0; i < 2; i++) {
            if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            ssize_t n = read(fds[i].fd, buf, sizeof(buf));
            if (n > 0) {
                g_string_append_len(i == 0 ? out : err, buf, n);
            } else if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
                fds[i].fd = -1;
                open_fds--;
            }
        }
        if (out->len + err->len > FFRUN_MAX_OUTPUT) {
            kill(pid, SIGKILL);
            killed = 1;
            g_string_append(err, "\nffrun: output limit exceeded");
            break;
        }
    }

    int wstatus = 0;
    if (killed) kill(pid, SIGKILL);
    waitpid(pid, &wstatus, 0);
    return wstatus;
}

/* uri: ffrun://<path>?<b64 arg>,<b64 arg>,...  (no '?' or empty query = no args) */
static void on_ffrun_scheme(WebKitURISchemeRequest *req, gpointer data)
{
    BrowserWin *bw = (BrowserWin *)data;
    const gchar *uri = webkit_uri_scheme_request_get_uri(req);

    if (!bw->script_enabled) {
        ffrun_fail(req, "ffrun: disabled, pass --reallyfuckfirefox (-F) to enable script execution");
        return;
    }

    char *path = strdup(uri + 8);
    char *q = strchr(path, '?');
    char *argstr = NULL;
    if (q) {
        *q = '\0';
        argstr = q + 1;
    }
    url_decode(path);

    char *resolved = resolve_path(path, bw);
    if (!resolved) {
        ffrun_fail(req, "ffrun: path resolution failed");
        free(path);
        return;
    }
    if (access(resolved, X_OK) != 0) {
        char *msg = g_strdup_printf("ffrun: not found or not executable: %s", resolved);
        ffrun_fail(req, msg);
        g_free(msg);
        free(resolved);
        free(path);
        return;
    }

    char *argv[FFRUN_MAX_ARGS + 2];
    int ac = 0;
    argv[ac++] = resolved;
    if (argstr && *argstr) {
        char **parts = g_strsplit(argstr, ",", FFRUN_MAX_ARGS);
        for (int i = 0; parts[i] && ac <= FFRUN_MAX_ARGS; i++) {
            size_t len = 0;
            argv[ac++] = base64_decode(parts[i], &len);
        }
        g_strfreev(parts);
    }
    argv[ac] = NULL;

    int out_pipe[2], err_pipe[2];
    pid_t pid = -1;
    if (pipe(out_pipe) == 0 && pipe(err_pipe) == 0) {
        pid = fork();
    }

    if (pid == 0) {
        dup2(out_pipe[1], 1);
        dup2(err_pipe[1], 2);
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) dup2(devnull, 0);
        signal(SIGPIPE, SIG_DFL);
        execv(resolved, argv);
        _exit(127);
    }

    if (pid < 0) {
        ffrun_fail(req, "ffrun: pipe or fork failed");
    } else {
        close(out_pipe[1]);
        close(err_pipe[1]);
        GString *out = g_string_new(NULL);
        GString *err = g_string_new(NULL);
        int wstatus = ffrun_collect(pid, out_pipe[0], err_pipe[0], out, err);
        close(out_pipe[0]);
        close(err_pipe[0]);

        int code = WIFEXITED(wstatus) ? WEXITSTATUS(wstatus) : 128 + (WIFSIGNALED(wstatus) ? WTERMSIG(wstatus) : 0);
        GString *json = g_string_new(NULL);
        g_string_append_printf(json, "{\"code\":%d,", code);
        ffrun_append_field(json, "stdout", out);
        g_string_append_c(json, ',');
        ffrun_append_field(json, "stderr", err);
        g_string_append_c(json, '}');
        ffrun_finish(req, json->str);
        g_string_free(json, TRUE);
        g_string_free(out, TRUE);
        g_string_free(err, TRUE);
    }

    for (int i = 1; i < ac; i++) free(argv[i]);
    free(resolved);
    free(path);
}

```

> Bug to avoid: `argstr` points *into* `path` (it is `q + 1` after `*q = '\0'`). `path` must therefore be freed only at the
> very end of the function (as above), never right after `resolve_path()`. Freeing early garbles the arguments.

### 3. Register the scheme

In `browser_create()`, directly after the line registering `ffsave`:

```c
    webkit_web_context_register_uri_scheme(ctx, "ffrun", on_ffrun_scheme, bw, NULL);
    install_bridge_script(WEBKIT_WEB_VIEW(bw->web_view));
```

(`install_bridge_script` is defined in step 4.)

### 4. Inject the JS bridge at document start (replaces `inject_save_file`)

The existing code defines `window.saveFile` by calling `webkit_web_view_evaluate_javascript()` from `inject_save_file()` on
`WEBKIT_LOAD_FINISHED`. That is too late for page scripts that run while the page loads (they would see `runScript` undefined),
so replace the whole function with a user script injected at document start.

**Delete** `static void inject_save_file(BrowserWin *bw)` entirely, and **delete its call** `inject_save_file(bw);` in `on_load_changed()`
(keep the other calls in that block). In the same place the function used to be, add:

```c
static const char *bridge_js =
        "window.saveFile=function(p,d){"
        "var b=btoa(unescape(encodeURIComponent(d)));"
        "var x=new XMLHttpRequest();"
        "x.open('GET','ffsave://'+p+'?'+b,false);"
        "x.send();"
        "return x.status===200?x.responseText:null;"
        "};"
        "window.runScript=function(p,a){"
        "var u=function(s){return btoa(unescape(encodeURIComponent(s)));};"
        "var q=(a||[]).map(function(s){return u(String(s));}).join(',');"
        "var x=new XMLHttpRequest();"
        "x.open('GET','ffrun://'+encodeURI(p)+'?'+q,false);"
        "x.send();"
        "return JSON.parse(x.responseText);"
        "}";

static void install_bridge_script(WebKitWebView *wv)
{
    WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(wv);
    WebKitUserScript *us = webkit_user_script_new(bridge_js, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME,
                                                  WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
    webkit_user_content_manager_add_script(ucm, us);
    webkit_user_script_unref(us);
}
```

If the target's `saveFile` JS differs from the above, keep the target's version and just append the `runScript` definition.
Side effect (intended): `saveFile` is now also available to scripts that run during page load.

## Build and test

```sh
make
```

Create `demo/echo-args.sh` (`chmod +x`):

```bash
#!/bin/bash
for a in "$@"
do
    echo "arg:[$a]"
done
echo "to stderr" >&2
exit 3
```

Create `demo/runscript-test.html`:

```html
<!DOCTYPE html>
<html lang="en"><head><meta charset="UTF-8"><title>runScript() Test</title>
<style>body{background:#1e1e1e;color:#d4d4d4;padding:2em}pre{background:#2d2d2d;padding:1em}.ok{color:#98c379}.err{color:#e06c75}</style>
</head><body><h1>runScript() Test</h1><pre id="out">running...</pre>
<script>
var out = document.getElementById('out');
if (typeof runScript === 'undefined') {
  out.className = 'err'; out.textContent = 'runScript() is not available';
} else {
  var args = ['plain', 'with space', "it's \"quoted\"", 'multi\nline', 'tab\there', 'héllo ✓', ''];
  var r = runScript('demo/echo-args.sh', args);
  var expected = args.map(function (a) { return 'arg:[' + a + ']'; }).join('\n') + '\n';
  var pass = r.code === 3 && r.stdout === expected && r.stderr === 'to stderr\n';
  out.className = pass ? 'ok' : 'err';
  out.textContent = (pass ? 'PASS' : 'FAIL') + '\n' + JSON.stringify(r, null, 2);
}
</script></body></html>
```

Run (the page path is resolved relative to `-b`, so use `-b .` from the project root):

```sh
./target/fuckfirefox -F -b . demo/runscript-test.html     # expect green PASS
./target/fuckfirefox    -b . demo/runscript-test.html     # expect red FAIL with "ffrun: disabled, pass --reallyfuckfirefox (-F)..."
```

Headless check: `xvfb-run -a -s "-screen 0 1000x700x24" bash -c './target/fuckfirefox -F -b . demo/runscript-test.html & sleep 8; import -window root /tmp/ff.png; kill %1'`
and look at the screenshot.

## follow-ups

document `ffrun`/`runScript` in the man page and README; a fixed 256-arg limit and 60 s timeout are hard-coded
  (`FFRUN_MAX_ARGS`, `FFRUN_TIMEOUT_MS`, `FFRUN_MAX_OUTPUT` at the top of the block).
