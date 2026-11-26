#ifndef ESC2HTML_H
#define ESC2HTML_H

#include <stddef.h>

typedef struct {
    char *buf;
    size_t len;
    size_t cap;
    int state;
    char params[64];
    int param_len;
    int bad;        /* current CSI has params we don't handle: ignore it */
    int span_open;  /* a <span> is currently open */
    int error;      /* set if realloc failed; output may be truncated */
    int bold;
    int italic;
    int underline;
    int fg_color;
    int bg_color;
} Esc2Html;

void esc2html_init(Esc2Html *ctx);
void esc2html_feed(Esc2Html *ctx, const char *data, size_t len);
/* Feed a chunk read from stderr: rendered bold, with bold switched off afterwards.
 * Known limitation: stdout and stderr share one parser, so an escape sequence
 * split across a stdout/stderr chunk boundary is dropped. */
void esc2html_feed_stderr(Esc2Html *ctx, const char *data, size_t len);
void esc2html_flush(Esc2Html *ctx);
void esc2html_free(Esc2Html *ctx);

#endif
