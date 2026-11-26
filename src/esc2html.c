#define _POSIX_C_SOURCE 200809L
#include "esc2html.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

/* parser states */
#define ST_TEXT        0
#define ST_ESC         1   /* after ESC */
#define ST_CSI         2   /* after ESC [ */
#define ST_ESC_INTER   3   /* after ESC and an intermediate byte, e.g. ESC ( */

/* fg_color / bg_color encoding */
#define COLOR_DEFAULT  (-1)
#define COLOR_RGB_FLAG 0x1000000   /* flag | 0xRRGGBB */

static int esc_reserve(Esc2Html *ctx, size_t extra)
{
    size_t need = ctx->len + extra + 1;
    if (need <= ctx->cap) return 0;
    size_t cap = need + (need >> 1) + 64;
    char *buf = realloc(ctx->buf, cap);
    if (!buf) {
        ctx->error = 1;
        return -1;
    }
    ctx->buf = buf;
    ctx->cap = cap;
    return 0;
}

static void esc_emit(Esc2Html *ctx, const char *s)
{
    size_t slen = strlen(s);
    if (esc_reserve(ctx, slen) < 0) return;
    memcpy(ctx->buf + ctx->len, s, slen);
    ctx->len += slen;
    ctx->buf[ctx->len] = '\0';
}

static void esc_emit_char(Esc2Html *ctx, char c)
{
    if (esc_reserve(ctx, 1) < 0) return;
    ctx->buf[ctx->len++] = c;
    ctx->buf[ctx->len] = '\0';
}


/* 256-colour ANSI → xterm-ish hex lookup (simplified cube) */
static const char *color_table[256] = {
    /* 0-15: standard + bright */
    "#000000","#cc0000","#4e9a06","#c4a000","#3465a4","#75507b","#06989a","#d3d7cf",
    "#555753","#ef2929","#8ae234","#fce94f","#729fcf","#ad7fa8","#34e2e2","#eeeeec",
    /* 16-231: 6×6×6 cube */
    "#000000","#00005f","#000087","#0000af","#0000d7","#0000ff",
    "#005f00","#005f5f","#005f87","#005faf","#005fd7","#005fff",
    "#008700","#00875f","#008787","#0087af","#0087d7","#0087ff",
    "#00af00","#00af5f","#00af87","#00afaf","#00afd7","#00afff",
    "#00d700","#00d75f","#00d787","#00d7af","#00d7d7","#00d7ff",
    "#00ff00","#00ff5f","#00ff87","#00ffaf","#00ffd7","#00ffff",
    "#5f0000","#5f005f","#5f0087","#5f00af","#5f00d7","#5f00ff",
    "#5f5f00","#5f5f5f","#5f5f87","#5f5faf","#5f5fd7","#5f5fff",
    "#5f8700","#5f875f","#5f8787","#5f87af","#5f87d7","#5f87ff",
    "#5faf00","#5faf5f","#5faf87","#5fafaf","#5fafd7","#5fafff",
    "#5fd700","#5fd75f","#5fd787","#5fd7af","#5fd7d7","#5fd7ff",
    "#5fff00","#5fff5f","#5fff87","#5fffaf","#5fffd7","#5fffff",
    "#870000","#87005f","#870087","#8700af","#8700d7","#8700ff",
    "#875f00","#875f5f","#875f87","#875faf","#875fd7","#875fff",
    "#878700","#87875f","#878787","#8787af","#8787d7","#8787ff",
    "#87af00","#87af5f","#87af87","#87afaf","#87afd7","#87afff",
    "#87d700","#87d75f","#87d787","#87d7af","#87d7d7","#87d7ff",
    "#87ff00","#87ff5f","#87ff87","#87ffaf","#87ffd7","#87ffff",
    "#af0000","#af005f","#af0087","#af00af","#af00d7","#af00ff",
    "#af5f00","#af5f5f","#af5f87","#af5faf","#af5fd7","#af5fff",
    "#af8700","#af875f","#af8787","#af87af","#af87d7","#af87ff",
    "#afaf00","#afaf5f","#afaf87","#afafaf","#afafd7","#afafff",
    "#afd700","#afd75f","#afd787","#afd7af","#afd7d7","#afd7ff",
    "#afff00","#afff5f","#afff87","#afffaf","#afffd7","#afffff",
    "#d70000","#d7005f","#d70087","#d700af","#d700d7","#d700ff",
    "#d75f00","#d75f5f","#d75f87","#d75faf","#d75fd7","#d75fff",
    "#d78700","#d7875f","#d78787","#d787af","#d787d7","#d787ff",
    "#d7af00","#d7af5f","#d7af87","#d7afaf","#d7afd7","#d7afff",
    "#d7d700","#d7d75f","#d7d787","#d7d7af","#d7d7d7","#d7d7ff",
    "#d7ff00","#d7ff5f","#d7ff87","#d7ffaf","#d7ffd7","#d7ffff",
    "#ff0000","#ff005f","#ff0087","#ff00af","#ff00d7","#ff00ff",
    "#ff5f00","#ff5f5f","#ff5f87","#ff5faf","#ff5fd7","#ff5fff",
    "#ff8700","#ff875f","#ff8787","#ff87af","#ff87d7","#ff87ff",
    "#ffaf00","#ffaf5f","#ffaf87","#ffafaf","#ffafd7","#ffafff",
    "#ffd700","#ffd75f","#ffd787","#ffd7af","#ffd7d7","#ffd7ff",
    "#ffff00","#ffff5f","#ffff87","#ffffaf","#ffffd7","#ffffff",
    /* 232-255: grayscale */
    "#080808","#121212","#1c1c1c","#262626","#303030","#3a3a3a",
    "#444444","#4e4e4e","#585858","#626262","#6c6c6c","#767676",
    "#808080","#8a8a8a","#949494","#9e9e9e","#a8a8a8","#b2b2b2",
    "#bcbcbc","#c6c6c6","#d0d0d0","#dadada","#e4e4e4","#eeeeee"
};

static const char *std_color(int idx) {
    switch (idx) {
        case 0: return "#000000"; case 1: return "#e06c75";
        case 2: return "#98c379"; case 3: return "#d19a66";
        case 4: return "#61afef"; case 5: return "#c678dd";
        case 6: return "#56b6c2"; case 7: return "#abb2bf";
        default: return NULL;
    }
}

static const char *bright_color(int idx) {
    switch (idx) {
        case 0: return "#7f848e"; case 1: return "#ff7b86";
        case 2: return "#b5e890"; case 3: return "#f0b87a";
        case 4: return "#7ec3ff"; case 5: return "#e08bff";
        case 6: return "#6fd4e0"; case 7: return "#ffffff";
        default: return NULL;
    }
}

/*
 * Map an fg_color/bg_color value to a CSS colour, or NULL for the default.
 * Encoding: -1 default, 0..255 palette, -2..-9 standard, -102..-109 bright,
 * COLOR_RGB_FLAG|0xRRGGBB truecolor.  buf is used for the truecolor case.
 */
static const char *color_css(int v, char *buf, size_t size)
{
    if (v >= COLOR_RGB_FLAG) {
        snprintf(buf, size, "#%06x", (unsigned)(v & 0xffffff));
        return buf;
    }
    if (v >= 0 && v < 256) return color_table[v];
    if (v <= -2 && v >= -9) return std_color(-(v + 2));
    if (v <= -102 && v >= -109) return bright_color(-(v + 102));
    return NULL;
}

static void esc_close_span(Esc2Html *ctx)
{
    if (!ctx->span_open) return;
    esc_emit(ctx, "</span>");
    ctx->span_open = 0;
}

#define SGR_MAX_VALS 32

/* Parse "1;;3" style params: an empty list or empty field means 0. */
static int esc_parse_params(const char *p, int *vals)
{
    int n = 0;
    for (;;) {
        long v = 0;
        while (*p >= '0' && *p <= '9') {
            v = v * 10 + (*p - '0');
            if (v > 100000) v = 100000;
            p++;
        }
        if (n < SGR_MAX_VALS) vals[n++] = (int)v;
        if (*p != ';') break;
        p++;
    }
    return n;
}

/* Handle 38/48: returns the number of extra values consumed. */
static int esc_extended_color(const int *vals, int n, int i, int *out)
{
    if (i + 1 >= n) return n - i - 1;
    if (vals[i + 1] == 5 && i + 2 < n) {
        if (vals[i + 2] >= 0 && vals[i + 2] < 256) *out = vals[i + 2];
        return 2;
    }
    if (vals[i + 1] == 2 && i + 4 < n) {
        int r = vals[i + 2], g = vals[i + 3], b = vals[i + 4];
        if (r < 256 && g < 256 && b < 256)
            *out = COLOR_RGB_FLAG | (r << 16) | (g << 8) | b;
        return 4;
    }
    return n - i - 1;   /* unknown sub-mode: skip the rest */
}

/* Apply an SGR ("...m") sequence whose params are in ctx->params. */
static void esc_apply_sgr(Esc2Html *ctx)
{
    int vals[SGR_MAX_VALS];
    int n = esc_parse_params(ctx->params, vals);
    int changed = 0;

    for (int i = 0; i < n; i++) {
        int val = vals[i];

        if (val == 0) {
            ctx->bold = 0; ctx->italic = 0; ctx->underline = 0;
            ctx->fg_color = COLOR_DEFAULT; ctx->bg_color = COLOR_DEFAULT;
            changed = 1;
        } else if (val == 1) { ctx->bold = 1; changed = 1; }
        else if (val == 3) { ctx->italic = 1; changed = 1; }
        else if (val == 4) { ctx->underline = 1; changed = 1; }
        else if (val == 22) { ctx->bold = 0; changed = 1; }
        else if (val == 23) { ctx->italic = 0; changed = 1; }
        else if (val == 24) { ctx->underline = 0; changed = 1; }
        else if (val == 39) { ctx->fg_color = COLOR_DEFAULT; changed = 1; }
        else if (val == 49) { ctx->bg_color = COLOR_DEFAULT; changed = 1; }
        else if (val == 38) {
            i += esc_extended_color(vals, n, i, &ctx->fg_color);
            changed = 1;
        } else if (val == 48) {
            i += esc_extended_color(vals, n, i, &ctx->bg_color);
            changed = 1;
        } else if (val >= 30 && val <= 37) {
            ctx->fg_color = -(val - 30) - 2;  /* standard: -2..-9 */
            changed = 1;
        } else if (val >= 40 && val <= 47) {
            ctx->bg_color = -(val - 40) - 2;
            changed = 1;
        } else if (val >= 90 && val <= 97) {
            ctx->fg_color = -(val - 90) - 102;  /* bright: -102..-109 */
            changed = 1;
        } else if (val >= 100 && val <= 107) {
            ctx->bg_color = -(val - 100) - 102;
            changed = 1;
        }
    }

    if (!changed) return;

    /* Build style string */
    char style[256];
    char tmp[16];
    int pos = 0;
    if (ctx->bold) pos += snprintf(style + pos, sizeof(style) - pos, "font-weight:bold;");
    if (ctx->italic) pos += snprintf(style + pos, sizeof(style) - pos, "font-style:italic;");
    if (ctx->underline) pos += snprintf(style + pos, sizeof(style) - pos, "text-decoration:underline;");
    const char *fg = color_css(ctx->fg_color, tmp, sizeof(tmp));
    if (fg) pos += snprintf(style + pos, sizeof(style) - pos, "color:%s;", fg);
    char tmp2[16];
    const char *bg = color_css(ctx->bg_color, tmp2, sizeof(tmp2));
    if (bg) pos += snprintf(style + pos, sizeof(style) - pos, "background-color:%s;", bg);

    esc_close_span(ctx);
    if (pos > 0) {
        char open[320];
        snprintf(open, sizeof(open), "<span style=\"%s\">", style);
        esc_emit(ctx, open);
        ctx->span_open = 1;
    }
}

void esc2html_init(Esc2Html *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->fg_color = COLOR_DEFAULT;
    ctx->bg_color = COLOR_DEFAULT;
}

void esc2html_feed(Esc2Html *ctx, const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)data[i];
        switch (ctx->state) {
        case ST_TEXT:
            if (c == 0x1b) {
                ctx->state = ST_ESC;
            } else if (c == '<') {
                esc_emit(ctx, "&lt;");
            } else if (c == '>') {
                esc_emit(ctx, "&gt;");
            } else if (c == '&') {
                esc_emit(ctx, "&amp;");
            } else {
                esc_emit_char(ctx, (char)c);
            }
            break;
        case ST_ESC:
            if (c == '[') {
                ctx->state = ST_CSI;
                ctx->param_len = 0;
                ctx->params[0] = '\0';
                ctx->bad = 0;
            } else if (c >= 0x20 && c <= 0x2f) {
                ctx->state = ST_ESC_INTER;        /* e.g. ESC ( B */
            } else if (c >= 0x30 && c <= 0x7e) {
                ctx->state = ST_TEXT;             /* two-byte escape: discard */
            } else if (c != 0x1b) {
                ctx->state = ST_TEXT;             /* not an escape: reprocess as text */
                i--;
            }
            break;
        case ST_ESC_INTER:
            if (c >= 0x30 && c <= 0x7e) {
                ctx->state = ST_TEXT;             /* final byte: discard */
            } else if (c < 0x20 || c > 0x2f) {
                ctx->state = ST_TEXT;             /* malformed: reprocess as text */
                i--;
            }
            break;
        case ST_CSI:
            if (c >= 0x40 && c <= 0x7e) {
                ctx->params[ctx->param_len] = '\0';
                if (!ctx->bad && c == 'm') esc_apply_sgr(ctx);
                ctx->state = ST_TEXT;
            } else if (c >= 0x20 && c <= 0x3f) {
                /* Only plain SGR params are kept; private (? < = >),
                 * intermediate and colon forms mark the sequence as ignored. */
                if (((c >= '0' && c <= '9') || c == ';') && ctx->param_len < 62) {
                    ctx->params[ctx->param_len++] = (char)c;
                    ctx->params[ctx->param_len] = '\0';
                } else {
                    ctx->bad = 1;
                }
            } else if (c == 0x1b) {
                ctx->state = ST_ESC;              /* aborted, new escape starts */
            } else {
                ctx->state = ST_TEXT;             /* aborted: reprocess as text */
                i--;
            }
            break;
        }
    }
}

void esc2html_feed_stderr(Esc2Html *ctx, const char *data, size_t len)
{
    static const char bold_on[] = "\x1b[1m";
    static const char bold_off[] = "\x1b[22m";

    esc2html_feed(ctx, bold_on, sizeof(bold_on) - 1);
    esc2html_feed(ctx, data, len);
    esc2html_feed(ctx, bold_off, sizeof(bold_off) - 1);
}

void esc2html_flush(Esc2Html *ctx)
{
    /* A sequence cut off at the end of input is dropped, not echoed. */
    ctx->state = ST_TEXT;
    esc_close_span(ctx);
}

void esc2html_free(Esc2Html *ctx)
{
    free(ctx->buf);
    ctx->buf = NULL;
    ctx->len = 0;
    ctx->cap = 0;
}
