/*
 * esc2html_demo: feed raw bytes (stdin or file argument) through the
 * esc2html converter and write a complete HTML page to stdout.
 *
 * The in-band marker "@@STDERR@@" makes the rest of that line (up to and
 * including the newline) be fed as a stderr chunk, as render.c does, via
 * esc2html_feed_stderr().
 *
 * Build: gcc -Wall -Wextra -g -o target/tests/esc2html_demo \
 *            tests/esc2html_demo.c src/esc2html.c
 */
#define _POSIX_C_SOURCE 200809L
#include "../src/esc2html.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STDERR_MARKER "@@STDERR@@"

static char *read_all(FILE *fp, size_t *len)
{
    size_t cap = 4096;
    size_t n = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    size_t got;
    while ((got = fread(buf + n, 1, cap - n, fp)) > 0) {
        n += got;
        if (n == cap) {
            cap *= 2;
            char *tmp = realloc(buf, cap);
            if (!tmp) { free(buf); return NULL; }
            buf = tmp;
        }
    }
    *len = n;
    return buf;
}

int main(int argc, char **argv)
{
    FILE *fp = stdin;
    if (argc > 1) {
        fp = fopen(argv[1], "rb");
        if (!fp) { perror(argv[1]); return 1; }
    }

    size_t len;
    char *data = read_all(fp, &len);
    if (!data) { fprintf(stderr, "out of memory\n"); return 1; }

    Esc2Html esc;
    esc2html_init(&esc);

    size_t mlen = strlen(STDERR_MARKER);
    size_t start = 0;
    for (size_t i = 0; i + mlen <= len; i++) {
        if (memcmp(data + i, STDERR_MARKER, mlen) != 0) continue;
        esc2html_feed(&esc, data + start, i - start);
        size_t from = i + mlen;
        size_t to = from;
        while (to < len && data[to] != '\n') to++;
        if (to < len) to++;                    /* include the newline */
        esc2html_feed_stderr(&esc, data + from, to - from);
        i = to - 1;
        start = to;
    }
    esc2html_feed(&esc, data + start, len - start);
    esc2html_flush(&esc);

    printf("<!doctype html>\n<meta charset=\"utf-8\">\n"
           "<body style=\"background:#282c34;color:#abb2bf\"><pre>");
    if (esc.buf) fwrite(esc.buf, 1, esc.len, stdout);
    printf("</pre>\n");

    esc2html_free(&esc);
    free(data);
    if (fp != stdin) fclose(fp);
    return 0;
}
