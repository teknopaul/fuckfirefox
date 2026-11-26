#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include "md-view.h"
#include "md4c/md4c.h"
#include <webkit2/webkit2.h>
#include <gtk/gtk.h>
#include <gio/gio.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>

/* ── helpers ─────────────────────────────────────────────────────────── */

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

static char *resolve_path(const char *relpath, WebKitWebView *web_view)
{
    if (relpath[0] == '/')
        return strdup(relpath);

    const gchar *page = webkit_web_view_get_uri(web_view);
    if (page && g_str_has_prefix(page, "markdown://")) {
        const char *base = page + 11;
        while (*base == '/') base++;
        char *dir = strdup(base);
        char *p = strrchr(dir, '/');
        if (p) *p = '\0';
        char *resolved;
        if (asprintf(&resolved, "%s/%s", dir, relpath) < 0) resolved = NULL;
        free(dir);
        return resolved;
    }

    if (page && g_str_has_prefix(page, "file://")) {
        char *dir = strdup(page + 7);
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

/* ── HTML building ───────────────────────────────────────────────────── */

struct MdCtx {
    GString *html;
};

static void esc_html(GString *out, const MD_CHAR *text, MD_SIZE size)
{
    for (MD_SIZE i = 0; i < size; i++) {
        unsigned char c = (unsigned char)text[i];
        switch (c) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"': g_string_append(out, "&quot;"); break;
        default:  g_string_append_c(out, (char)c);
        }
    }
}

static void attr_escape(GString *out, const MD_CHAR *text, MD_SIZE size)
{
    for (MD_SIZE i = 0; i < size; i++) {
        unsigned char c = (unsigned char)text[i];
        switch (c) {
        case '&': g_string_append(out, "&amp;"); break;
        case '<': g_string_append(out, "&lt;"); break;
        case '>': g_string_append(out, "&gt;"); break;
        case '"': g_string_append(out, "&quot;"); break;
        case '\'': g_string_append(out, "&#39;"); break;
        default:  g_string_append_c(out, (char)c);
        }
    }
}

/* ── md4c callbacks ──────────────────────────────────────────────────── */

static int enter_block(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    struct MdCtx *ctx = (struct MdCtx *)userdata;
    switch (type) {
    case MD_BLOCK_DOC:      break;
    case MD_BLOCK_QUOTE:    g_string_append(ctx->html, "<blockquote>"); break;
    case MD_BLOCK_UL:       g_string_append(ctx->html, "<ul>"); break;
    case MD_BLOCK_OL: {
        MD_BLOCK_OL_DETAIL *d = (MD_BLOCK_OL_DETAIL *)detail;
        if (d->start != 1)
            g_string_append_printf(ctx->html, "<ol start=\"%u\">", d->start);
        else
            g_string_append(ctx->html, "<ol>");
        break;
    }
    case MD_BLOCK_LI:       g_string_append(ctx->html, "<li>"); break;
    case MD_BLOCK_HR:       g_string_append(ctx->html, "<hr>"); break;
    case MD_BLOCK_H: {
        MD_BLOCK_H_DETAIL *d = (MD_BLOCK_H_DETAIL *)detail;
        g_string_append_printf(ctx->html, "<h%u>", d->level);
        break;
    }
    case MD_BLOCK_CODE:     g_string_append(ctx->html, "<pre><code>"); break;
    case MD_BLOCK_HTML:     break;
    case MD_BLOCK_P:        g_string_append(ctx->html, "<p>"); break;
    case MD_BLOCK_TABLE:    g_string_append(ctx->html, "<table>"); break;
    case MD_BLOCK_THEAD:    g_string_append(ctx->html, "<thead>"); break;
    case MD_BLOCK_TBODY:    g_string_append(ctx->html, "<tbody>"); break;
    case MD_BLOCK_TR:       g_string_append(ctx->html, "<tr>"); break;
    case MD_BLOCK_TH: {
        MD_BLOCK_TD_DETAIL *d = (MD_BLOCK_TD_DETAIL *)detail;
        const char *align = d->align == MD_ALIGN_CENTER ? " center" :
                            d->align == MD_ALIGN_RIGHT ? " right" : "";
        g_string_append_printf(ctx->html, "<th align=\"%s\">", align + (*align ? 0 : 1));
        break;
    }
    case MD_BLOCK_TD: {
        MD_BLOCK_TD_DETAIL *d = (MD_BLOCK_TD_DETAIL *)detail;
        const char *align = d->align == MD_ALIGN_CENTER ? " center" :
                            d->align == MD_ALIGN_RIGHT ? " right" : "";
        g_string_append_printf(ctx->html, "<td align=\"%s\">", align + (*align ? 0 : 1));
        break;
    }
    }
    return 0;
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *userdata)
{
    (void)detail;
    struct MdCtx *ctx = (struct MdCtx *)userdata;
    switch (type) {
    case MD_BLOCK_DOC:      break;
    case MD_BLOCK_QUOTE:    g_string_append(ctx->html, "</blockquote>\n"); break;
    case MD_BLOCK_UL:       g_string_append(ctx->html, "</ul>\n"); break;
    case MD_BLOCK_OL:       g_string_append(ctx->html, "</ol>\n"); break;
    case MD_BLOCK_LI:       g_string_append(ctx->html, "</li>\n"); break;
    case MD_BLOCK_HR:       g_string_append(ctx->html, "\n"); break;
    case MD_BLOCK_H: {
        MD_BLOCK_H_DETAIL *d = (MD_BLOCK_H_DETAIL *)detail;
        g_string_append_printf(ctx->html, "</h%u>\n", d->level);
        break;
    }
    case MD_BLOCK_CODE:     g_string_append(ctx->html, "</code></pre>\n"); break;
    case MD_BLOCK_HTML:     break;
    case MD_BLOCK_P:        g_string_append(ctx->html, "</p>\n"); break;
    case MD_BLOCK_TABLE:    g_string_append(ctx->html, "</table>\n"); break;
    case MD_BLOCK_THEAD:    g_string_append(ctx->html, "</thead>\n"); break;
    case MD_BLOCK_TBODY:    g_string_append(ctx->html, "</tbody>\n"); break;
    case MD_BLOCK_TR:       g_string_append(ctx->html, "</tr>\n"); break;
    case MD_BLOCK_TH:       g_string_append(ctx->html, "</th>\n"); break;
    case MD_BLOCK_TD:       g_string_append(ctx->html, "</td>\n"); break;
    }
    return 0;
}

static int enter_span(MD_SPANTYPE type, void *detail, void *userdata)
{
    struct MdCtx *ctx = (struct MdCtx *)userdata;
    switch (type) {
    case MD_SPAN_EM:        g_string_append(ctx->html, "<em>"); break;
    case MD_SPAN_STRONG:    g_string_append(ctx->html, "<strong>"); break;
    case MD_SPAN_A: {
        MD_SPAN_A_DETAIL *d = (MD_SPAN_A_DETAIL *)detail;
        g_string_append(ctx->html, "<a href=\"");
        attr_escape(ctx->html, d->href.text, d->href.size);
        g_string_append(ctx->html, "\">");
        break;
    }
    case MD_SPAN_IMG: {
        MD_SPAN_IMG_DETAIL *d = (MD_SPAN_IMG_DETAIL *)detail;
        g_string_append(ctx->html, "<img src=\"");
        attr_escape(ctx->html, d->src.text, d->src.size);
        g_string_append(ctx->html, "\" alt=\"");
        break;
    }
    case MD_SPAN_CODE:      g_string_append(ctx->html, "<code>"); break;
    case MD_SPAN_DEL:       g_string_append(ctx->html, "<del>"); break;
    case MD_SPAN_U:         g_string_append(ctx->html, "<u>"); break;
    default: break;
    }
    return 0;
}

static int leave_span(MD_SPANTYPE type, void *detail, void *userdata)
{
    (void)detail;
    struct MdCtx *ctx = (struct MdCtx *)userdata;
    switch (type) {
    case MD_SPAN_EM:        g_string_append(ctx->html, "</em>"); break;
    case MD_SPAN_STRONG:    g_string_append(ctx->html, "</strong>"); break;
    case MD_SPAN_A:         g_string_append(ctx->html, "</a>"); break;
    case MD_SPAN_IMG:       g_string_append(ctx->html, "\">"); break;
    case MD_SPAN_CODE:      g_string_append(ctx->html, "</code>"); break;
    case MD_SPAN_DEL:       g_string_append(ctx->html, "</del>"); break;
    case MD_SPAN_U:         g_string_append(ctx->html, "</u>"); break;
    default: break;
    }
    return 0;
}

static int text_cb(MD_TEXTTYPE type, const MD_CHAR *text, MD_SIZE size, void *userdata)
{
    struct MdCtx *ctx = (struct MdCtx *)userdata;
    switch (type) {
    case MD_TEXT_NORMAL:
        esc_html(ctx->html, text, size);
        break;
    case MD_TEXT_NULLCHAR:
        g_string_append(ctx->html, "\xEF\xBF\xBD");
        break;
    case MD_TEXT_BR:
        g_string_append(ctx->html, "<br>\n");
        break;
    case MD_TEXT_SOFTBR:
        g_string_append_c(ctx->html, '\n');
        break;
    case MD_TEXT_ENTITY:
        g_string_append_len(ctx->html, text, size);
        break;
    case MD_TEXT_CODE:
        esc_html(ctx->html, text, size);
        break;
    case MD_TEXT_HTML:
        g_string_append_len(ctx->html, text, size);
        break;
    default:
        esc_html(ctx->html, text, size);
        break;
    }
    return 0;
}

/* ── Abricotine dark theme CSS ─────────────────────────────────────── */

static const char *ABRICOTINE_CSS =
    "body{"
    "  font-family:\"Lucida Grande\",\"Lucida Sans Unicode\",\"Lucida Sans\","
    "    \"DejaVu Sans\",\"Luxi Sans\",sans-serif;"
    "  color:#b0bcd0;background:#282C34;"
    "  max-width:900px;margin:0 auto;padding:24px;line-height:1.6;"
    "}"
    "h1,h2,h3,h4,h5,h6{"
    "  color:#b0bcd0;"
    "  font-family:\"Fira Code\",\"Lucida Sans\",\"Lucida Grande\",sans-serif;"
    "  font-weight:700;"
    "}"
    "h1{font-size:300%;border-bottom:1px solid #3b4452;padding-bottom:8px;}"
    "h2{font-size:220%;border-bottom:1px solid #3b4452;padding-bottom:6px;}"
    "h3{font-size:180%;}"
    "h4{font-size:150%;}"
    "h5{font-size:130%;}"
    "h6{font-size:110%;}"
    "a{color:#4187cd;text-decoration:underline;}"
    "a:visited{color:#6cb5d9;}"
    "code{"
    "  color:#e5c07b;background:#3E4451;"
    "  padding:2px 4px;border-radius:3px;"
    "  font-family:\"Fira Code\",\"Courier New\",Courier,\"Liberation Mono\",monospace;"
    "  font-size:0.9em;font-weight:bold;"
    "}"
    "pre{"
    "  background:#3E4451;padding:12px;border-radius:4px;overflow-x:auto;"
    "  font-family:\"Fira Code\",\"Courier New\",Courier,\"Liberation Mono\",monospace;"
    "}"
    "pre code{background:none;padding:0;font-size:1em;font-weight:normal;}"
    "blockquote{"
    "  color:#747d8c;border-left:4px solid #f60;"
    "  margin:0;padding:0 16px;"
    "}"
    "hr{border:none;border-top:1px solid #3b4452;margin:24px 0;}"
    "img{max-width:100%;}"
    "table{border-collapse:collapse;width:100%;margin:12px 0;}"
    "th,td{border:1px solid #3b4452;padding:6px 10px;text-align:left;}"
    "th{background:#21252B;font-weight:700;}"
    "ul,ol{padding-left:24px;}"
    "li{margin:4px 0;}"
    "p{margin:8px 0;}"
    ;

/* ── MIME type by extension ────────────────────────────────────────── */

static const char *mime_type(const char *path)
{
    const char *dot = strrchr(path, '.');
    if (!dot) return NULL;
    dot++;

    if (g_ascii_strcasecmp(dot, "png") == 0)  return "image/png";
    if (g_ascii_strcasecmp(dot, "jpg") == 0)  return "image/jpeg";
    if (g_ascii_strcasecmp(dot, "jpeg") == 0) return "image/jpeg";
    if (g_ascii_strcasecmp(dot, "gif") == 0)  return "image/gif";
    if (g_ascii_strcasecmp(dot, "svg") == 0)  return "image/svg+xml";
    if (g_ascii_strcasecmp(dot, "webp") == 0) return "image/webp";
    if (g_ascii_strcasecmp(dot, "ico") == 0)  return "image/x-icon";
    if (g_ascii_strcasecmp(dot, "css") == 0)  return "text/css";
    if (g_ascii_strcasecmp(dot, "js") == 0)   return "application/javascript";
    if (g_ascii_strcasecmp(dot, "woff") == 0) return "font/woff";
    if (g_ascii_strcasecmp(dot, "woff2") == 0) return "font/woff2";
    if (g_ascii_strcasecmp(dot, "ttf") == 0)  return "font/ttf";
    if (g_ascii_strcasecmp(dot, "otf") == 0)  return "font/otf";
    if (g_ascii_strcasecmp(dot, "mp4") == 0)  return "video/mp4";
    if (g_ascii_strcasecmp(dot, "webm") == 0) return "video/webm";
    if (g_ascii_strcasecmp(dot, "mp3") == 0)  return "audio/mpeg";
    if (g_ascii_strcasecmp(dot, "pdf") == 0)  return "application/pdf";
    if (g_ascii_strcasecmp(dot, "json") == 0) return "application/json";
    if (g_ascii_strcasecmp(dot, "html") == 0) return "text/html";
    if (g_ascii_strcasecmp(dot, "htm") == 0)  return "text/html";
    if (g_ascii_strcasecmp(dot, "xml") == 0)  return "application/xml";
    if (g_ascii_strcasecmp(dot, "txt") == 0)  return "text/plain";
    if (g_ascii_strcasecmp(dot, "md") == 0)   return "text/markdown";
    return NULL;
}

/* ── scheme handler ──────────────────────────────────────────────────── */

static void serve_error(WebKitURISchemeRequest *req, const char *msg)
{
    char *html = g_strdup_printf(
        "<html><body style='background:#fff;color:#c00;padding:2em;font-family:monospace'>"
        "<h2>markdown:// error</h2><pre>%s</pre></body></html>", msg);
    GInputStream *stream = g_memory_input_stream_new_from_data(html, -1, (GDestroyNotify)g_free);
    webkit_uri_scheme_request_finish(req, stream, -1, "text/html; charset=utf-8");
}

static void on_markdown_scheme(WebKitURISchemeRequest *req, gpointer data)
{
    WebKitWebView *web_view = (WebKitWebView *)data;
    const gchar *uri = webkit_uri_scheme_request_get_uri(req);

    const char *raw = uri + 11;

    char *decoded = strdup(raw);
    if (!decoded) { serve_error(req, "out of memory"); return; }
    url_decode(decoded);

    char *resolved = resolve_path(decoded, web_view);
    if (!resolved) {
        serve_error(req, "failed to resolve path");
        free(decoded);
        return;
    }

    FILE *f = fopen(resolved, "r");
    if (!f) {
        char *err = g_strdup_printf("file not found: %s", resolved);
        serve_error(req, err);
        g_free(err);
        free(resolved);
        free(decoded);
        return;
    }

    fseek(f, 0, SEEK_END);
    long fsize = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (fsize < 0) {
        serve_error(req, "failed to read file");
        fclose(f);
        free(resolved);
        free(decoded);
        return;
    }

    char *buf = (char *)g_malloc((size_t)fsize + 1);
    size_t nread = fread(buf, 1, (size_t)fsize, f);
    fclose(f);
    buf[nread] = '\0';

    /* serve non-markdown files as raw data */
    const char *dot = strrchr(resolved, '.');
    if (dot && g_ascii_strcasecmp(dot + 1, "md") != 0) {
        const char *mt = mime_type(resolved);
        if (!mt) mt = "application/octet-stream";
        GInputStream *stream = g_memory_input_stream_new_from_data(
            buf, (gssize)nread, (GDestroyNotify)g_free);
        webkit_uri_scheme_request_finish(req, stream, -1, mt);
        free(resolved);
        free(decoded);
        return;
    }

    /* parse markdown → HTML */
    struct MdCtx ctx;
    ctx.html = g_string_new("");

    MD_PARSER parser;
    memset(&parser, 0, sizeof(parser));
    parser.abi_version = 0;
    parser.flags = MD_FLAG_TABLES | MD_FLAG_STRIKETHROUGH
                 | MD_FLAG_TASKLISTS | MD_FLAG_PERMISSIVEAUTOLINKS;
    parser.enter_block = enter_block;
    parser.leave_block = leave_block;
    parser.enter_span = enter_span;
    parser.leave_span = leave_span;
    parser.text = text_cb;

    md_parse(buf, (MD_SIZE)nread, &parser, &ctx);

    /* wrap in themed page with base tag for relative URLs */
    char *dir = strdup(resolved);
    char *p = strrchr(dir, '/');
    if (p) *p = '\0';
    GString *page = g_string_new(
        "<html><head><meta charset=\"utf-8\"><base href=\"file://");
    g_string_append(page, dir);
    g_string_append(page, "/\"><style>");
    free(dir);
    g_string_append(page, ABRICOTINE_CSS);
    g_string_append(page, "</style></head><body>\n");
    g_string_append_len(page, ctx.html->str, ctx.html->len);
    g_string_append(page, "</body></html>");

    GInputStream *stream = g_memory_input_stream_new_from_data(
        g_string_free(page, FALSE), -1, (GDestroyNotify)g_free);

    webkit_uri_scheme_request_finish(req, stream, -1, "text/html; charset=utf-8");

    g_string_free(ctx.html, TRUE);
    g_free(buf);
    free(resolved);
    free(decoded);
}

/* ── public API ───────────────────────────────────────────────────────── */

void md_view_init(WebKitWebView *web_view, WebKitWebContext *ctx)
{
    webkit_web_context_register_uri_scheme(ctx, "markdown", on_markdown_scheme, web_view, NULL);
}
