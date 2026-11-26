#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include "render.h"
#include "esc2html.h"
#include "md-view.h"
#include <webkit2/webkit2.h>
#include <gtk/gtk.h>
#include <gio/gio.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <libgen.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <math.h>

struct BrowserWin {
    GtkWidget *window;
    GtkWidget *web_view;
    GtkWidget *status;
    char *current_url;
    char *home_url;
    int script_enabled;
    int enable_sandbox;
    int enable_web_security;
    int enable_cert_verification;
    int block_insecure_content;
    int no_save;
    char *basedir;
    char *save_at;
    pid_t script_pid;
    int disable_network;
    int enable_localhost;
    int enable_local_net;
    char **allowed_sites;
    int allowed_sites_count;
};

/* ── path resolution ────────────────────────────────────────────────── */

static void url_decode(char *s)
{
    char *r = s;
    while (*s) {
        if (*s == '%' && s[1] && s[2]) {
            char hex[3] = {s[1], s[2], 0};
            *r++ = (char)strtol(hex, NULL, 16);
            s += 3;
        } else {
            *r++ = *s++;
        }
    }
    *r = '\0';
}

static char *resolve_path(const char *relpath, BrowserWin *bw)
{
    if (relpath[0] == '/')
        return strdup(relpath);

    if (bw->basedir) {
        char *resolved;
        if (asprintf(&resolved, "%s/%s", bw->basedir, relpath) < 0)
            return NULL;
        return resolved;
    }

    const gchar *page = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(bw->web_view));
    if (page && g_str_has_prefix(page, "file://")) {
        char *dir = g_strdup(page + 7);
        char *p = strrchr(dir, '/');
        if (p) *p = '\0';
        char *resolved;
        if (asprintf(&resolved, "%s/%s", dir, relpath) < 0) resolved = NULL;
        free(dir);
        return resolved;
    }

    char *cwd = getcwd(NULL, 0);
    if (!cwd) return NULL;
    char *resolved;
    if (asprintf(&resolved, "%s/%s", cwd, relpath) < 0) { free(cwd); return NULL; }
    free(cwd);
    return resolved;
}

/* ── script:// scheme handler ───────────────────────────────────────── */

static void serve_error(WebKitURISchemeRequest *req, const char *msg)
{
    char *html = g_strdup_printf(
        "<html><body style='background:#1e1e1e;color:#e06c75;padding:2em;font-family:monospace'>"
        "<h2>script:// error</h2><pre>%s</pre></body></html>", msg);
    GInputStream *stream = g_memory_input_stream_new_from_data(html, -1, (GDestroyNotify)g_free);
    webkit_uri_scheme_request_finish(req, stream, -1, "text/html; charset=utf-8");
}

/* ── script context: incremental output via JS injection ─────────────── */

struct ScriptCtx {
    BrowserWin *bw;
    GIOChannel *out_ch;
    GIOChannel *err_ch;
    guint out_watch;
    guint err_watch;
    pid_t pid;
    Esc2Html esc;
    int out_done;
    int err_done;
};

static void escape_js_append(GString *out, const char *s, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '\\': g_string_append(out, "\\\\"); break;
        case '\'': g_string_append(out, "\\'"); break;
        case '\"': g_string_append(out, "\\\""); break;
        case '\n': g_string_append(out, "\\n"); break;
        case '\r': g_string_append(out, "\\r"); break;
        case '\t': g_string_append(out, "\\t"); break;
        default:
            if (c < 0x20) g_string_append_printf(out, "\\x%02x", c);
            else g_string_append_c(out, (char)c);
        }
    }
}

static void script_inject(struct ScriptCtx *ctx, size_t start)
{
    if (ctx->esc.len <= start) return;
    GString *js = g_string_new(
        "var o=document.getElementById('output');"
        "if(o)o.innerHTML+='");
    escape_js_append(js, ctx->esc.buf + start, ctx->esc.len - start);
    g_string_append(js, "';o.scrollTop=o.scrollHeight;");
    webkit_web_view_evaluate_javascript(WEBKIT_WEB_VIEW(ctx->bw->web_view),
        js->str, -1, NULL, NULL, NULL, NULL, NULL);
    g_string_free(js, TRUE);
}

static void script_finish(struct ScriptCtx *ctx)
{
    int wstatus;
    waitpid(ctx->pid, &wstatus, 0);
    ctx->bw->script_pid = 0;

    size_t old = ctx->esc.len;
    if (WIFEXITED(wstatus)) {
        int code = WEXITSTATUS(wstatus);
        char buf[128];
        int n = snprintf(buf, sizeof(buf),
            "\x1b[1m\x1b[%dmexit code: %d\x1b[0m",
            code == 0 ? 32 : 31, code);
        esc2html_feed(&ctx->esc, buf, (size_t)n);
    } else if (WIFSIGNALED(wstatus)) {
        char buf[128];
        int n = snprintf(buf, sizeof(buf),
            "\x1b[1m\x1b[31mkilled by signal %d\x1b[0m", WTERMSIG(wstatus));
        esc2html_feed(&ctx->esc, buf, (size_t)n);
    }
    esc2html_flush(&ctx->esc);
    script_inject(ctx, old);

    esc2html_free(&ctx->esc);
    g_io_channel_unref(ctx->out_ch);
    g_io_channel_unref(ctx->err_ch);
    g_free(ctx);
}

static gboolean on_script_io(GIOChannel *src, GIOCondition cond, gpointer data)
{
    (void)cond;
    struct ScriptCtx *ctx = data;
    gboolean is_err = (src == ctx->err_ch);

    char buf[4096];
    gsize n;
    GIOStatus status = g_io_channel_read_chars(src, buf, sizeof(buf), &n, NULL);

    if (status == G_IO_STATUS_NORMAL && n > 0) {
        size_t old = ctx->esc.len;
        if (is_err)
            esc2html_feed_stderr(&ctx->esc, buf, n);
        else
            esc2html_feed(&ctx->esc, buf, n);
        script_inject(ctx, old);
    }

    if (status == G_IO_STATUS_EOF || (status == G_IO_STATUS_NORMAL && n == 0)) {
        if (is_err) ctx->err_done = 1; else ctx->out_done = 1;
        if (is_err) ctx->err_watch = 0; else ctx->out_watch = 0;
        if (ctx->out_done && ctx->err_done)
            script_finish(ctx);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void on_script_scheme(WebKitURISchemeRequest *req, gpointer data)
{
    BrowserWin *bw = (BrowserWin *)data;
    const gchar *uri = webkit_uri_scheme_request_get_uri(req);
    const char *raw = uri + 9;
    while (*raw == '/') raw++;

    char *decoded = strdup(raw);
    if (!decoded) { serve_error(req, "out of memory"); return; }
    url_decode(decoded);

    char *sp = strchr(decoded, ' ');
    if (sp) *sp = '\0';

    char *script_path = decoded;
    char *resolved = resolve_path(script_path, bw);

    if (!resolved) {
        serve_error(req, "failed to resolve path");
        free(decoded);
        return;
    }

    if (!bw->script_enabled) {
        char *html = g_strdup_printf(
            "<html><body style='background:#1e1e1e;color:#d4d4d4;font-family:monospace;padding:2em'>"
            "<pre>Script: %s\n\nDisabled: pass --reallyfuckfirefox to enable script execution.</pre>"
            "</body></html>", resolved);
        GInputStream *s = g_memory_input_stream_new_from_data(html, -1, (GDestroyNotify)g_free);
        webkit_uri_scheme_request_finish(req, s, -1, "text/html; charset=utf-8");
        free(resolved);
        free(decoded);
        return;
    }

    if (access(resolved, X_OK) != 0) {
        char *err = g_strdup_printf("not found or not executable: %s", resolved);
        serve_error(req, err);
        g_free(err);
        free(resolved);
        free(decoded);
        return;
    }

    /* build argv from space-delimited args after script path */
    #define MAX_ARGS 256
    char *argv[MAX_ARGS];
    int ac = 0;
    argv[ac++] = resolved;
    if (sp) {
        char *a = sp + 1;
        while (*a && ac < MAX_ARGS - 1) {
            while (*a == ' ') a++;
            if (!*a) break;
            argv[ac++] = a;
            char *n = strchr(a, ' ');
            if (n) { *n = '\0'; a = n + 1; }
            else break;
        }
    }
    argv[ac] = NULL;

    int out_pipe[2], err_pipe[2];
    if (pipe(out_pipe) < 0 || pipe(err_pipe) < 0) {
        serve_error(req, "pipe failed");
        free(resolved);
        free(decoded);
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        serve_error(req, "fork failed");
        close(out_pipe[0]); close(out_pipe[1]);
        close(err_pipe[0]); close(err_pipe[1]);
        free(resolved);
        free(decoded);
        return;
    }

    if (pid == 0) {
        close(out_pipe[0]);
        close(err_pipe[0]);
        dup2(out_pipe[1], 1);
        dup2(err_pipe[1], 2);
        if (out_pipe[1] > 1) close(out_pipe[1]);
        if (err_pipe[1] > 2) close(err_pipe[1]);
        signal(SIGPIPE, SIG_DFL);
        execv(resolved, argv);
        _exit(127);
    }

    close(out_pipe[1]);
    close(err_pipe[1]);

    bw->script_pid = pid;

    struct ScriptCtx *ctx = g_new0(struct ScriptCtx, 1);
    ctx->bw = bw;
    ctx->pid = pid;
    esc2html_init(&ctx->esc);

    ctx->out_ch = g_io_channel_unix_new(out_pipe[0]);
    ctx->err_ch = g_io_channel_unix_new(err_pipe[0]);
    g_io_channel_set_encoding(ctx->out_ch, NULL, NULL);
    g_io_channel_set_encoding(ctx->err_ch, NULL, NULL);
    g_io_channel_set_buffered(ctx->out_ch, FALSE);
    g_io_channel_set_buffered(ctx->err_ch, FALSE);

    ctx->out_watch = g_io_add_watch(ctx->out_ch, G_IO_IN | G_IO_HUP,
                                     on_script_io, ctx);
    ctx->err_watch = g_io_add_watch(ctx->err_ch, G_IO_IN | G_IO_HUP,
                                     on_script_io, ctx);

    char *html = g_strdup(
        "<html><head><meta charset=\"utf-8\">"
        "<style>"
        "body{background:#1e1e1e;color:#d4d4d4;font-family:monospace;padding:16px;}"
        "#output{margin:0;white-space:pre-wrap;word-break:break-all;}"
        "</style></head><body><pre id=\"output\"></pre></body></html>");
    GInputStream *s = g_memory_input_stream_new_from_data(html, -1, (GDestroyNotify)g_free);
    webkit_uri_scheme_request_finish(req, s, -1, "text/html; charset=utf-8");

    free(resolved);
    free(decoded);
}

/* ── ffsave:// scheme: save files from JavaScript ──────────────────── */

static unsigned char base64_tbl[256];

static void base64_init(void)
{
    for (int i = 0; i < 256; i++) base64_tbl[i] = 64;
    for (char c = 'A'; c <= 'Z'; c++) base64_tbl[(unsigned char)c] = c - 'A';
    for (char c = 'a'; c <= 'z'; c++) base64_tbl[(unsigned char)c] = c - 'a' + 26;
    for (char c = '0'; c <= '9'; c++) base64_tbl[(unsigned char)c] = c - '0' + 52;
    base64_tbl[(unsigned char)'+'] = 62;
    base64_tbl[(unsigned char)'/'] = 63;
}

static char *base64_decode(const char *in, size_t *outlen)
{
    static int init = 0;
    if (!init) {
        base64_init();
        init = 1;
    }

    size_t len = strlen(in);
    if (len == 0) { *outlen = 0; return strdup(""); }
    size_t ocap = len / 4 * 3 + 4;
    char *out = malloc(ocap);
    size_t oi = 0;
    unsigned val = 0;
    int bits = -8;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)in[i];
        if (base64_tbl[c] == 64) continue;
        val = (val << 6) | base64_tbl[c];
        bits += 6;
        if (bits >= 0) {
            out[oi++] = (char)((val >> bits) & 0xFF);
            bits -= 8;
        }
    }
    *outlen = oi;
    out[oi] = '\0';
    return out;
}

static char *resolve_to_abs(const char *path)
{
    if (path[0] == '/')
        return strdup(path);
    char *cwd = getcwd(NULL, 0);
    if (!cwd) return NULL;
    char *abs;
    if (asprintf(&abs, "%s/%s", cwd, path) < 0)
        abs = NULL;
    free(cwd);
    return abs;
}

static int is_save_allowed(const char *abspath, BrowserWin *bw)
{
    if (bw->no_save)
        return 0;

    const char *allowed = bw->save_at ? bw->save_at : bw->basedir;
    if (allowed) {
        size_t alen = strlen(allowed);
        if (strncmp(abspath, allowed, alen) != 0)
            return 0;
        if (abspath[alen] != '/' && abspath[alen] != '\0')
            return 0;
        return 1;
    }

    char *cwd = getcwd(NULL, 0);
    if (!cwd) return 0;
    size_t clen = strlen(cwd);
    int ok = (strncmp(abspath, cwd, clen) == 0 &&
              (abspath[clen] == '/' || abspath[clen] == '\0'));
    free(cwd);
    return ok;
}

static void on_ffsave_scheme(WebKitURISchemeRequest *req, gpointer data)
{
    BrowserWin *bw = (BrowserWin *)data;
    const gchar *uri = webkit_uri_scheme_request_get_uri(req);

    const char *raw = uri + 9;
    while (*raw == '/') raw++;

    char *q = strchr(raw, '?');
    if (!q) {
        char *html = g_strdup("<html><body style='background:#1e1e1e;color:#e06c75;padding:2em'>"
                              "<h2>ffsave: missing data</h2></body></html>");
        GInputStream *s = g_memory_input_stream_new_from_data(html, -1, (GDestroyNotify)g_free);
        webkit_uri_scheme_request_finish(req, s, -1, "text/html; charset=utf-8");
        return;
    }

    char *filepath = strndup(raw, (size_t)(q - raw));
    url_decode(filepath);

    char *b64data = strdup(q + 1);
    char *decoded_path = NULL;

    if (filepath[0] != '/') {
        const char *base = bw->basedir ? bw->basedir : ".";
        if (asprintf(&decoded_path, "%s/%s", base, filepath) < 0)
            decoded_path = NULL;
    } else {
        decoded_path = strdup(filepath);
    }

    if (!decoded_path) {
        serve_error(req, "ffsave: path resolution failed");
        free(filepath);
        free(b64data);
        return;
    }

    char *abs_path = resolve_to_abs(decoded_path);
    if (!abs_path) {
        serve_error(req, "ffsave: path resolution failed");
        free(decoded_path);
        free(filepath);
        free(b64data);
        return;
    }

    if (!is_save_allowed(abs_path, bw)) {
        char *err = g_strdup_printf("ffsave: saving to %s is not allowed", abs_path);
        serve_error(req, err);
        g_free(err);
        free(abs_path);
        free(decoded_path);
        free(filepath);
        free(b64data);
        return;
    }

    size_t datalen = 0;
    char *filedata = base64_decode(b64data, &datalen);
    if (!filedata) {
        serve_error(req, "ffsave: base64 decode failed");
        free(abs_path);
        free(decoded_path);
        free(filepath);
        free(b64data);
        return;
    }

    FILE *f = fopen(abs_path, "wb");
    if (!f) {
        char *err = g_strdup_printf("ffsave: cannot open %s for writing", abs_path);
        serve_error(req, err);
        g_free(err);
        free(filedata);
        free(abs_path);
        free(decoded_path);
        free(filepath);
        free(b64data);
        return;
    }

    size_t written = fwrite(filedata, 1, datalen, f);
    fclose(f);

    char *html;
    if (written == datalen) {
        html = g_strdup_printf(
            "<html><body style='background:#1e1e1e;color:#98c379;padding:2em'>"
            "<h2>ffsave: saved</h2><pre>%s (%zu bytes)</pre></body></html>",
            abs_path, written);
    } else {
        html = g_strdup_printf(
            "<html><body style='background:#1e1e1e;color:#e06c75;padding:2em'>"
            "<h2>ffsave: write error</h2><pre>wrote %zu of %zu bytes</pre></body></html>",
            written, datalen);
    }

    GInputStream *s = g_memory_input_stream_new_from_data(html, -1, (GDestroyNotify)g_free);
    webkit_uri_scheme_request_finish(req, s, -1, "text/html; charset=utf-8");

    free(filedata);
    free(abs_path);
    free(decoded_path);
    free(filepath);
    free(b64data);
}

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

/* ── status bar security colouring ──────────────────────────────────── */

static void update_status_security(BrowserWin *bw)
{
    GtkStyleContext *ctx = gtk_widget_get_style_context(bw->status);
    gtk_style_context_remove_class(ctx, "file");
    gtk_style_context_remove_class(ctx, "secure");
    gtk_style_context_remove_class(ctx, "insecure");

    const gchar *uri = webkit_web_view_get_uri(WEBKIT_WEB_VIEW(bw->web_view));
    if (!uri)
        return;

    if (g_str_has_prefix(uri, "file://")) {
        gtk_style_context_add_class(ctx, "file");
    } else if (g_str_has_prefix(uri, "https://")) {
        GTlsCertificate *cert;
        GTlsCertificateFlags errors;
        if (webkit_web_view_get_tls_info(WEBKIT_WEB_VIEW(bw->web_view), &cert, &errors)
            && errors == 0)
            gtk_style_context_add_class(ctx, "secure");
        else
            gtk_style_context_add_class(ctx, "insecure");
    }
}

static void update_status_text(BrowserWin *bw, const char *text)
{
    gtk_label_set_text(GTK_LABEL(bw->status), text ? text : "");
}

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

/* ── network access control ─────────────────────────────────────────── */

static char *site_to_host(const char *site)
{
    const char *p = site;
    const char *sep = strstr(p, "://");
    if (sep) p = sep + 3;
    const char *end = p;
    while (*end && *end != '/' && *end != '?' && *end != '#' && *end != ':')
        end++;
    if (end == p) return NULL;
    return strndup(p, (size_t)(end - p));
}

static int host_is_localhost(const char *host)
{
    return strcasecmp(host, "localhost") == 0 || strncmp(host, "127.", 4) == 0;
}

static int host_is_local_net(const char *host)
{
    if (strncmp(host, "10.", 3) == 0) return 1;
    if (strncmp(host, "192.168.", 8) == 0) return 1;
    if (strncmp(host, "172.", 4) == 0) {
        int second = atoi(host + 4);
        return second >= 16 && second <= 31;
    }
    return 0;
}

static int is_network_allowed(const char *url, BrowserWin *bw)
{
    if (!bw->disable_network) return 1;
    if (strncmp(url, "http://", 7) != 0 && strncmp(url, "https://", 8) != 0) return 1;

    char *host = site_to_host(url);
    if (!host) return 0;

    if (bw->enable_localhost && host_is_localhost(host)) { free(host); return 1; }
    if (bw->enable_local_net && host_is_local_net(host)) { free(host); return 1; }

    for (int i = 0; i < bw->allowed_sites_count; i++) {
        char *allowed = site_to_host(bw->allowed_sites[i]);
        if (!allowed) continue;
        size_t alen = strlen(allowed);
        size_t rlen = strlen(host);
        int match = (strcasecmp(host, allowed) == 0) ||
                    (rlen > alen + 1 &&
                     host[rlen - alen - 1] == '.' &&
                     strcasecmp(host + rlen - alen, allowed) == 0);
        free(allowed);
        if (match) { free(host); return 1; }
    }
    free(host);
    return 0;
}

/* ── auto-render .md files ────────────────────────────────────────── */

static gboolean on_decide_policy(WebKitWebView *wv, WebKitPolicyDecision *dec,
                                 WebKitPolicyDecisionType type, gpointer data)
{
    BrowserWin *bw = (BrowserWin *)data;

    if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION)
        return FALSE;

    WebKitNavigationPolicyDecision *nav_dec = WEBKIT_NAVIGATION_POLICY_DECISION(dec);
    WebKitNavigationAction *act = webkit_navigation_policy_decision_get_navigation_action(nav_dec);
    WebKitURIRequest *req = webkit_navigation_action_get_request(act);
    const gchar *uri = webkit_uri_request_get_uri(req);

    if (!is_network_allowed(uri, bw)) {
        char *html = g_strdup_printf(
            "<html><body style='background:#1e1e1e;color:#e06c75;"
            "padding:2em;font-family:monospace'>"
            "<h2>network blocked</h2><pre>%s</pre>"
            "<p>Use --enable-website to allow this site.</p>"
            "</body></html>", uri);
        webkit_policy_decision_ignore(dec);
        webkit_web_view_load_html(wv, html, NULL);
        g_free(html);
        return TRUE;
    }

    if (!g_str_has_suffix(uri, ".md") && !g_str_has_suffix(uri, ".MD"))
        return FALSE;

    if (!g_str_has_prefix(uri, "file://"))
        return FALSE;

    /* redirect file://...md → markdown://...md */
    gchar *md_uri = g_strconcat("markdown://", uri + 7, NULL);
    webkit_policy_decision_ignore(dec);
    webkit_web_view_load_uri(wv, md_uri);
    g_free(md_uri);
    return TRUE;
}

static void on_load_changed(WebKitWebView *wv, WebKitLoadEvent ev, gpointer data)
{
    (void)wv;
    BrowserWin *bw = (BrowserWin *)data;
    if (ev == WEBKIT_LOAD_FINISHED) {
        update_status_security(bw);
        update_status_text(bw, webkit_web_view_get_uri(wv));
    }
}

static void on_mouse_target_changed(WebKitWebView *wv, WebKitHitTestResult *hit,
                                    guint mod, gpointer data)
{
    (void)wv; (void)mod;
    BrowserWin *bw = (BrowserWin *)data;
    const gchar *uri = webkit_hit_test_result_get_link_uri(hit);
    if (uri) {
        gtk_label_set_text(GTK_LABEL(bw->status), uri);
    } else {
        update_status_text(bw, webkit_web_view_get_uri(WEBKIT_WEB_VIEW(bw->web_view)));
    }
}

/* ── keyboard ───────────────────────────────────────────────────────── */

#define ZOOM_MIN 0.25
#define ZOOM_MAX 5.0

/* Backspace goes back unless an editable element has focus */
static const char BACKSPACE_BACK_JS[] =
    "addEventListener('keydown',function(e){"
    "if(e.key!=='Backspace'||e.defaultPrevented||e.ctrlKey||e.altKey||e.metaKey)return;"
    "var t=e.target;"
    "if(t&&(t.isContentEditable||/^(INPUT|TEXTAREA|SELECT)$/.test(t.tagName)))return;"
    "e.preventDefault();history.back();"
    "});";

/* Ctrl + scroll wheel zooms the page (text and images), like Firefox */
static gboolean on_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer data)
{
    (void)data;
    if (!(ev->state & GDK_CONTROL_MASK))
        return FALSE;

    gdouble dy;
    switch (ev->direction) {
    case GDK_SCROLL_UP:     dy = -1.0; break;
    case GDK_SCROLL_DOWN:   dy =  1.0; break;
    case GDK_SCROLL_SMOOTH: dy = ev->delta_y; break;
    default:                return FALSE;
    }
    if (dy == 0)
        return TRUE;

    WebKitWebView *wv = WEBKIT_WEB_VIEW(w);
    gdouble zoom = webkit_web_view_get_zoom_level(wv) * pow(1.1, -dy);
    webkit_web_view_set_zoom_level(wv, CLAMP(zoom, ZOOM_MIN, ZOOM_MAX));
    return TRUE;
}

static gboolean on_keypress(GtkWidget *w, GdkEventKey *ev, gpointer data)
{
    (void)w;
    BrowserWin *bw = (BrowserWin *)data;
    if (ev->keyval == GDK_KEY_F5) {
        webkit_web_view_reload(WEBKIT_WEB_VIEW(bw->web_view));
        return TRUE;
    }
    if (ev->keyval == GDK_KEY_0 && (ev->state & GDK_CONTROL_MASK)) {
        webkit_web_view_set_zoom_level(WEBKIT_WEB_VIEW(bw->web_view), 1.0);
        return TRUE;
    }
    /* Backspace-to-go-back is handled in the page (BACKSPACE_BACK_JS) so it
     * never steals the key from editable fields */
    return FALSE;
}

static gboolean on_delete(GtkWidget *w, GdkEvent *ev, gpointer data)
{
    (void)w; (void)ev; (void)data;
    gtk_main_quit();
    return FALSE;
}

/* ── context menu ───────────────────────────────────────────────────── */

static void on_home_activated(GAction *action, GVariant *param, gpointer data)
{
    (void)action; (void)param;
    BrowserWin *bw = (BrowserWin *)data;
    if (bw->home_url)
        webkit_web_view_load_uri(WEBKIT_WEB_VIEW(bw->web_view), bw->home_url);
}

static void on_exit_activated(GAction *action, GVariant *param, gpointer data)
{
    (void)action; (void)param; (void)data;
    gtk_main_quit();
}

static void on_stop_activated(GAction *action, GVariant *param, gpointer data)
{
    (void)action; (void)param;
    BrowserWin *bw = (BrowserWin *)data;
    if (bw->script_pid > 0)
        kill(bw->script_pid, SIGTERM);
}

static void on_kill_activated(GAction *action, GVariant *param, gpointer data)
{
    (void)action; (void)param;
    BrowserWin *bw = (BrowserWin *)data;
    if (bw->script_pid > 0)
        kill(bw->script_pid, SIGKILL);
}

static gboolean on_about_link(GtkLabel *l, const gchar *uri, gpointer win)
{
    (void)l;
    GError *err = NULL;
    gtk_show_uri_on_window(GTK_WINDOW(win), uri, GDK_CURRENT_TIME, &err);
    if (err) { g_warning("open link: %s", err->message); g_error_free(err); }
    return TRUE;
}

static void on_about_activated(GAction *action, GVariant *param, gpointer data)
{
    (void)action; (void)param;
    BrowserWin *bw = (BrowserWin *)data;
    GtkWidget *dlg = gtk_dialog_new_with_buttons("About",
        GTK_WINDOW(bw->window), GTK_DIALOG_DESTROY_WITH_PARENT,
        "_Close", GTK_RESPONSE_CLOSE, NULL);

    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_set_border_width(GTK_CONTAINER(box), 24);
    gtk_box_set_spacing(GTK_BOX(box), 12);

    GtkWidget *icon = gtk_image_new_from_icon_name("applications-internet",
                                                    GTK_ICON_SIZE_DIALOG);
    gtk_box_pack_start(GTK_BOX(box), icon, FALSE, FALSE, 0);

    GtkWidget *label = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(label),
        "<span size='xx-large'><b>fuckfirefox</b></span>\n\n"
        "<a href='https://tp23.org'>tp23.org</a>\n\n"
        "<a href='https://teknopaul.org'>teknopaul.org</a>");
    gtk_box_pack_start(GTK_BOX(box), label, FALSE, FALSE, 0);

    gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), box);
    g_signal_connect(label, "activate-link", G_CALLBACK(on_about_link), bw->window);
    gtk_widget_show_all(dlg);
    g_signal_connect(dlg, "response", G_CALLBACK(gtk_widget_destroy), NULL);
}

static gboolean on_context_menu(WebKitWebView *wv, WebKitContextMenu *menu,
                                GdkEvent *event, WebKitHitTestResult *hit,
                                gpointer data)
{
    (void)wv; (void)event; (void)hit;
    BrowserWin *bw = (BrowserWin *)data;

    GSimpleAction *home_act = g_simple_action_new("home", NULL);
    g_signal_connect(home_act, "activate", G_CALLBACK(on_home_activated), bw);
    WebKitContextMenuItem *home_item = webkit_context_menu_item_new_from_gaction(
        G_ACTION(home_act), "🏡 Home", NULL);
    g_object_unref(home_act);
    webkit_context_menu_prepend(menu, webkit_context_menu_item_new_separator());
    webkit_context_menu_prepend(menu, home_item);

    if (bw->script_pid > 0) {
        GSimpleAction *stop_act = g_simple_action_new("stop", NULL);
        g_signal_connect(stop_act, "activate", G_CALLBACK(on_stop_activated), bw);
        WebKitContextMenuItem *stop_item = webkit_context_menu_item_new_from_gaction(
            G_ACTION(stop_act), "Stop", NULL);
        g_object_unref(stop_act);
        webkit_context_menu_append(menu, stop_item);

        GSimpleAction *kill_act = g_simple_action_new("kill", NULL);
        g_signal_connect(kill_act, "activate", G_CALLBACK(on_kill_activated), bw);
        WebKitContextMenuItem *kill_item = webkit_context_menu_item_new_from_gaction(
            G_ACTION(kill_act), "Kill", NULL);
        g_object_unref(kill_act);
        webkit_context_menu_append(menu, kill_item);

        webkit_context_menu_append(menu, webkit_context_menu_item_new_separator());
    }

    GSimpleAction *about_act = g_simple_action_new("about", NULL);
    g_signal_connect(about_act, "activate", G_CALLBACK(on_about_activated), bw);
    WebKitContextMenuItem *about_item = webkit_context_menu_item_new_from_gaction(
        G_ACTION(about_act), "About", NULL);
    g_object_unref(about_act);
    webkit_context_menu_append(menu, about_item);

    GSimpleAction *exit_act = g_simple_action_new("exit", NULL);
    g_signal_connect(exit_act, "activate", G_CALLBACK(on_exit_activated), bw);
    WebKitContextMenuItem *exit_item = webkit_context_menu_item_new_from_gaction(
        G_ACTION(exit_act), "Exit", NULL);
    g_object_unref(exit_act);
    webkit_context_menu_append(menu, webkit_context_menu_item_new_separator());
    webkit_context_menu_append(menu, exit_item);

    return FALSE;
}

/* ── public API ─────────────────────────────────────────────────────── */

BrowserWin *browser_create(const char *start_url, BrowserOptions *opts)
{
    int argc = 1;
    char *argv[] = { "fuckfirefox", NULL };
    char **argvp = argv;
    gtk_init(&argc, &argvp);

    BrowserWin *bw = calloc(1, sizeof(BrowserWin));
    bw->current_url = strdup(start_url);
    bw->home_url = strdup(start_url);
    bw->script_enabled = opts ? opts->script_enabled : 0;
    bw->enable_sandbox = opts ? opts->enable_sandbox : 0;
    bw->enable_web_security = opts ? opts->enable_web_security : 0;
    bw->enable_cert_verification = opts ? opts->enable_cert_verification : 0;
    bw->block_insecure_content = opts ? opts->block_insecure_content : 0;
    bw->no_save = opts ? opts->no_save : 0;
    if (opts && opts->basedir)
        bw->basedir = strdup(opts->basedir);
    if (opts && opts->save_at)
        bw->save_at = strdup(opts->save_at);
    bw->disable_network = opts ? opts->disable_network : 0;
    bw->enable_localhost = opts ? opts->enable_localhost : 0;
    bw->enable_local_net = opts ? opts->enable_local_net : 0;
    if (opts && opts->allowed_sites_count > 0) {
        bw->allowed_sites = malloc((size_t)opts->allowed_sites_count * sizeof(char *));
        if (bw->allowed_sites) {
            for (int i = 0; i < opts->allowed_sites_count; i++)
                bw->allowed_sites[i] = strdup(opts->allowed_sites[i]);
            bw->allowed_sites_count = opts->allowed_sites_count;
        }
    }

    signal(SIGPIPE, SIG_IGN);

    bw->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    /* title bar: fox + the base URL the app was started with */
    gchar *win_title = g_strdup_printf("🦊 %s", bw->home_url);
    gtk_window_set_title(GTK_WINDOW(bw->window), win_title);
    g_free(win_title);
    gtk_window_set_default_size(GTK_WINDOW(bw->window), 1024, 768);
    gtk_window_set_position(GTK_WINDOW(bw->window), GTK_WIN_POS_CENTER);
    gtk_window_set_icon_name(GTK_WINDOW(bw->window), "fuckfirefox");
    g_signal_connect(bw->window, "delete-event", G_CALLBACK(on_delete), bw);
    g_signal_connect(bw->window, "key-press-event", G_CALLBACK(on_keypress), bw);

    /* WebKit settings — all security disabled by default */
    WebKitSettings *settings = webkit_settings_new();
    webkit_settings_set_enable_javascript(settings, TRUE);
    webkit_settings_set_disable_web_security(settings, !bw->enable_web_security);
    webkit_settings_set_allow_file_access_from_file_urls(settings, !bw->enable_web_security);
    webkit_settings_set_allow_universal_access_from_file_urls(settings, !bw->enable_web_security);
    webkit_settings_set_javascript_can_access_clipboard(settings, TRUE);
    webkit_settings_set_javascript_can_open_windows_automatically(settings, TRUE);
    webkit_settings_set_allow_modal_dialogs(settings, TRUE);
    webkit_settings_set_enable_media(settings, TRUE);
    webkit_settings_set_enable_developer_extras(settings, TRUE);

    /* layout: web view + status bar */
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_container_add(GTK_CONTAINER(bw->window), box);

    bw->web_view = webkit_web_view_new_with_settings(settings);
    WebKitUserContentManager *ucm =
        webkit_web_view_get_user_content_manager(WEBKIT_WEB_VIEW(bw->web_view));
    WebKitUserScript *us = webkit_user_script_new(BACKSPACE_BACK_JS,
        WEBKIT_USER_CONTENT_INJECT_TOP_FRAME, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START,
        NULL, NULL);
    webkit_user_content_manager_add_script(ucm, us);
    webkit_user_script_unref(us);
    gtk_box_pack_start(GTK_BOX(box), bw->web_view, TRUE, TRUE, 0);

    bw->status = gtk_label_new("");
    gtk_widget_set_name(bw->status, "statusbar");
    gtk_label_set_xalign(GTK_LABEL(bw->status), 0.0);
    gtk_widget_set_halign(bw->status, GTK_ALIGN_FILL);
    gtk_label_set_ellipsize(GTK_LABEL(bw->status), PANGO_ELLIPSIZE_MIDDLE);
    gtk_box_pack_end(GTK_BOX(box), bw->status, FALSE, FALSE, 0);

    /* status bar CSS */
    GtkCssProvider *css = gtk_css_provider_new();
    GError *css_err = NULL;
    gtk_css_provider_load_from_data(css,
        "#statusbar {"
        "  padding: 1px 6px;"
        "  font-size: 12px;"
        "  background-color: #333;"
        "  color: #ccc;"
        "}"
        "#statusbar.file {"
        "  background-color: #d4edda;"
        "  color: #155724;"
        "}"
        "#statusbar.secure {"
        "  background-color: #c3e6cb;"
        "  color: #155724;"
        "}"
        "#statusbar.insecure {"
        "  background-color: #fff3cd;"
        "  color: #856404;"
        "}", -1, &css_err);
    if (css_err) {
        g_warning("statusbar CSS: %s", css_err->message);
        g_error_free(css_err);
    }
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);

    /* dark mode is applied per-page by the script:// handler only */

    /* mouse-target-changed shows link URI in status bar */
    g_signal_connect(bw->web_view, "mouse-target-changed",
                     G_CALLBACK(on_mouse_target_changed), bw);

    /* Ctrl + scroll wheel zooms the page */
    g_signal_connect(bw->web_view, "scroll-event",
                     G_CALLBACK(on_scroll), bw);

    /* update status bar colours on page load */
    g_signal_connect(bw->web_view, "load-changed",
                     G_CALLBACK(on_load_changed), bw);

    /* intercept file://*.md → markdown:// */
    g_signal_connect(bw->web_view, "decide-policy",
                     G_CALLBACK(on_decide_policy), bw);

    /* register scheme handlers */
    WebKitWebContext *ctx = webkit_web_view_get_context(WEBKIT_WEB_VIEW(bw->web_view));
    webkit_web_context_register_uri_scheme(ctx, "script", on_script_scheme, bw, NULL);
    webkit_web_context_register_uri_scheme(ctx, "ffsave", on_ffsave_scheme, bw, NULL);
    webkit_web_context_register_uri_scheme(ctx, "ffrun", on_ffrun_scheme, bw, NULL);
    install_bridge_script(WEBKIT_WEB_VIEW(bw->web_view));
    md_view_init(WEBKIT_WEB_VIEW(bw->web_view), ctx);

    /* TLS policy: ignore by default, fail if verification enabled */
    WebKitWebsiteDataManager *mgr2 = webkit_web_context_get_website_data_manager(ctx);
    webkit_website_data_manager_set_tls_errors_policy(mgr2,
        bw->enable_cert_verification
            ? WEBKIT_TLS_ERRORS_POLICY_FAIL
            : WEBKIT_TLS_ERRORS_POLICY_IGNORE);

    /* proxy-based subresource blocking when --disable-network is set */
    if (bw->disable_network) {
        /* build ignore_hosts: exact + wildcard per allowed site, plus IP ranges */
        int cap = bw->allowed_sites_count * 2 + 8;
        const gchar **ih = calloc((size_t)cap, sizeof(gchar *));
        int n = 0;
        for (int i = 0; i < bw->allowed_sites_count; i++) {
            char *host = site_to_host(bw->allowed_sites[i]);
            if (!host) continue;
            char *wc = NULL;
            if (asprintf(&wc, "*.%s", host) < 0) { free(host); continue; }
            ih[n++] = host;
            ih[n++] = wc;
        }
        if (bw->enable_localhost) {
            ih[n++] = strdup("localhost");
            ih[n++] = strdup("127.0.0.0/8");
        }
        if (bw->enable_local_net) {
            ih[n++] = strdup("10.0.0.0/8");
            ih[n++] = strdup("172.16.0.0/12");
            ih[n++] = strdup("192.168.0.0/16");
        }
        ih[n] = NULL;
        WebKitNetworkProxySettings *ps = webkit_network_proxy_settings_new(
            "http://127.0.0.1:0", (const gchar * const *)ih);
        webkit_website_data_manager_set_network_proxy_settings(mgr2,
            WEBKIT_NETWORK_PROXY_MODE_CUSTOM, ps);
        webkit_network_proxy_settings_free(ps);
        for (int i = 0; i < n; i++) free((char *)ih[i]);
        free(ih);
    }

    /* right-click context menu */
    g_signal_connect(bw->web_view, "context-menu",
                     G_CALLBACK(on_context_menu), bw);

    gtk_widget_show_all(bw->window);

    /* show initial URL in status bar */
    update_status_text(bw, start_url);

    return bw;
}

void browser_run(BrowserWin *bw)
{
    webkit_web_view_load_uri(WEBKIT_WEB_VIEW(bw->web_view), bw->current_url);
    gtk_main();
}

void browser_destroy(BrowserWin *bw)
{
    free(bw->current_url);
    free(bw->home_url);
    free(bw->basedir);
    free(bw->save_at);
    if (bw->allowed_sites) {
        for (int i = 0; i < bw->allowed_sites_count; i++)
            free(bw->allowed_sites[i]);
        free(bw->allowed_sites);
    }
    if (bw->window)
        gtk_widget_destroy(bw->window);
    free(bw);
}
