#define _POSIX_C_SOURCE 200809L
#include "esc2html.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static void esc_emit(Esc2Html *ctx, const char *s)
{
    size_t slen = strlen(s);
    size_t need = ctx->len + slen + 1;
    if (need > ctx->cap) {
        ctx->cap = need + (need >> 1) + 64;
        ctx->buf = realloc(ctx->buf, ctx->cap);
    }
    memcpy(ctx->buf + ctx->len, s, slen);
    ctx->len += slen;
    ctx->buf[ctx->len] = '\0';
}

static void esc_emit_char(Esc2Html *ctx, char c)
{
    if (ctx->len + 2 > ctx->cap) {
        ctx->cap = ctx->cap ? ctx->cap + (ctx->cap >> 1) + 64 : 256;
        ctx->buf = realloc(ctx->buf, ctx->cap);
    }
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
        case 0: return "#7f7f7f"; case 1: return "#e06c75";
        case 2: return "#98c379"; case 3: return "#d19a66";
        case 4: return "#61afef"; case 5: return "#c678dd";
        case 6: return "#56b6c2"; case 7: return "#ffffff";
        default: return NULL;
    }
}

static void esc_apply_csi(Esc2Html *ctx, char final)
{
    (void)final;
    char *p = ctx->params;
    int changed = 0;

    while (*p) {
        while (*p == ';') p++;
        if (!*p) break;

        char *end;
        long val = strtol(p, &end, 10);
        if (end == p) break;
        p = end;

        if (val == 0) {
            ctx->bold = 0; ctx->italic = 0; ctx->underline = 0;
            ctx->fg_color = -1; ctx->bg_color = -1;
            changed = 1;
        } else if (val == 1) { ctx->bold = 1; changed = 1; }
        else if (val == 3) { ctx->italic = 1; changed = 1; }
        else if (val == 4) { ctx->underline = 1; changed = 1; }
        else if (val == 22) { ctx->bold = 0; changed = 1; }
        else if (val == 23) { ctx->italic = 0; changed = 1; }
        else if (val == 24) { ctx->underline = 0; changed = 1; }
        else if (val == 38) {
            if (*p == ';') p++;
            if (*p == '5' && *(p+1) == ';') {
                p += 2;
                ctx->fg_color = (int)strtol(p, &end, 10);
                p = end;
                changed = 1;
            }
        } else if (val == 48) {
            if (*p == ';') p++;
            if (*p == '5' && *(p+1) == ';') {
                p += 2;
                ctx->bg_color = (int)strtol(p, &end, 10);
                p = end;
                changed = 1;
            }
        } else if (val >= 30 && val <= 37) {
            ctx->fg_color = -(val - 30) - 2;  /* negative encodes standard: -2..-9 */
            changed = 1;
        } else if (val >= 40 && val <= 47) {
            ctx->bg_color = -(val - 40) - 2;
            changed = 1;
        } else if (val >= 90 && val <= 97) {
            ctx->fg_color = -(val - 90) - 102;  /* -102..-109 */
            changed = 1;
        } else if (val >= 100 && val <= 107) {
            ctx->bg_color = -(val - 100) - 112;
            changed = 1;
        }
    }

    if (!changed) return;

    /* Build style string */
    char style[256];
    int pos = 0;
    if (ctx->bold) pos += snprintf(style + pos, sizeof(style) - pos, "font-weight:bold;");
    if (ctx->italic) pos += snprintf(style + pos, sizeof(style) - pos, "font-style:italic;");
    if (ctx->underline) pos += snprintf(style + pos, sizeof(style) - pos, "text-decoration:underline;");
    if (ctx->fg_color != -1) {
        int v = ctx->fg_color;
        const char *hex = NULL;
        if (v >= 0 && v < 256) hex = color_table[v];
        else if (v < 0 && v >= -9) hex = std_color(-(v + 2));
        else if (v < -100) { int idx = -(v + 102); if (idx >= 0 && idx <= 7) hex = bright_color(idx); }
        if (hex) pos += snprintf(style + pos, sizeof(style) - pos, "color:%s;", hex);
    }
    if (ctx->bg_color != -1) {
        int v = ctx->bg_color;
        const char *hex = NULL;
        if (v >= 0 && v < 256) hex = color_table[v];
        else if (v < 0 && v >= -9) hex = std_color(-(v + 2));
        else if (v < -100) { int idx = -(v + 112); if (idx >= 0 && idx <= 7) hex = bright_color(idx); }
        if (hex) pos += snprintf(style + pos, sizeof(style) - pos, "background-color:%s;", hex);
    }

    esc_emit(ctx, "</span>");
    if (pos > 0) {
        char open[320];
        snprintf(open, sizeof(open), "<span style=\"%s\">", style);
        esc_emit(ctx, open);
    }
}

void esc2html_init(Esc2Html *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->fg_color = -1;
    ctx->bg_color = -1;
}

void esc2html_feed(Esc2Html *ctx, const char *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)data[i];
        switch (ctx->state) {
        case 0:
            if (c == 0x1b) {
                ctx->state = 1;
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
        case 1:
            if (c == '[') {
                ctx->state = 2;
                ctx->param_len = 0;
                ctx->params[0] = '\0';
            } else {
                esc_emit_char(ctx, 0x1b);
                esc_emit_char(ctx, (char)c);
                ctx->state = 0;
            }
            break;
        case 2:
            if (c >= 0x40 && c <= 0x7E) {
                ctx->params[ctx->param_len] = '\0';
                esc_apply_csi(ctx, (char)c);
                ctx->state = 0;
            } else if ((c >= '0' && c <= '9') || c == ';') {
                if (ctx->param_len < 62) {
                    ctx->params[ctx->param_len++] = (char)c;
                    ctx->params[ctx->param_len] = '\0';
                }
            }
            break;
        }
    }
}

void esc2html_flush(Esc2Html *ctx)
{
    if (ctx->state == 1) {
        esc_emit_char(ctx, 0x1b);
        ctx->state = 0;
    } else if (ctx->state == 2) {
        esc_emit(ctx, "\x1b[");
        esc_emit(ctx, ctx->params);
        ctx->state = 0;
    }
    esc_emit(ctx, "</span>");
}

void esc2html_free(Esc2Html *ctx)
{
    free(ctx->buf);
    ctx->buf = NULL;
    ctx->len = 0;
    ctx->cap = 0;
}
