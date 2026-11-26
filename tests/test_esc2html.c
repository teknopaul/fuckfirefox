#include "esc2html.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

/* Feed in chunks of `chunk` bytes (0 = all at once); returns malloc'd output. */
static char *convert(const char *in, size_t len, size_t chunk)
{
    Esc2Html ctx;
    esc2html_init(&ctx);
    if (chunk == 0) chunk = len ? len : 1;
    for (size_t i = 0; i < len; i += chunk) {
        size_t n = len - i < chunk ? len - i : chunk;
        esc2html_feed(&ctx, in + i, n);
    }
    esc2html_flush(&ctx);
    char *out = strdup(ctx.buf ? ctx.buf : "");
    esc2html_free(&ctx);
    return out;
}

static int count(const char *s, const char *needle)
{
    int n = 0;
    size_t nl = strlen(needle);
    for (; (s = strstr(s, needle)) != NULL; s += nl) n++;
    return n;
}

struct Case {
    const char *name;
    const char *input;
    const char *exact;       /* whole output must equal this, or NULL */
    const char *must[3];     /* substrings that must appear */
    const char *must_not[3]; /* substrings that must not appear */
};

static const struct Case cases[] = {
    { "bold_on_off", "\x1b[1mnginx\x1b[0m", NULL,
      { "font-weight:bold;\">nginx</span>" }, { 0 } },
    { "bare_reset", "\x1b[36mcyan\x1b[m plain", NULL,
      { "cyan</span> plain" }, { 0 } },
    { "charset_select", "a\x1b(Bb", "ab", { 0 }, { 0 } },
    { "tput_sgr0", "\x1b[1mnginx\x1b(B\x1b[m after", NULL,
      { "nginx</span> after" }, { "(B" } },
    { "utf8_passthrough", "\xe2\x80\xba text", NULL,
      { "\xe2\x80\xba text" }, { 0 } },
    { "chevron_case", "\x1b[1;36m\xe2\x80\xba \x1b(B\x1b[m text", NULL,
      { "\xe2\x80\xba </span> text" }, { "(B" } },
    { "non_sgr_csi", "a\x1b[2Jb\x1b[Kc\x1b[?25ld", "abcd", { 0 }, { 0 } },
    { "erase_line_not_bold", "x\x1b[1Ky", "xy", { 0 }, { "font-weight" } },
    { "private_mode_not_bold", "x\x1b[?1hy", "xy", { 0 }, { "font-weight" } },
    /* ECMA-48: an empty field is 0 (reset), so 1;;3 is bold, reset, italic */
    { "empty_param_field", "\x1b[1;;3mhi\x1b[0m", NULL,
      { "font-style:italic;\">hi</span>" }, { "font-weight" } },
    { "truecolor_fg", "\x1b[38;2;255;0;0mred\x1b[0m", NULL,
      { "color:#ff0000;\">red</span>" }, { "font-weight", "font-style" } },
    { "bright_differs", "\x1b[31ma\x1b[0m\x1b[91mb\x1b[0m", NULL,
      { 0 }, { 0 } },   /* checked specially in test_bright_differs() */
};

static void run_case(const struct Case *c)
{
    printf("%s: ", c->name);
    size_t len = strlen(c->input);
    char *whole = convert(c->input, len, 0);
    char *bytes = convert(c->input, len, 1);
    const char *err = NULL;

    if (c->exact && strcmp(whole, c->exact) != 0)
        err = "output != expected";
    for (int i = 0; !err && i < 3 && c->must[i]; i++)
        if (!strstr(whole, c->must[i])) err = "missing expected text";
    for (int i = 0; !err && i < 3 && c->must_not[i]; i++)
        if (strstr(whole, c->must_not[i])) err = "contains forbidden text";
    if (!err && strchr(whole, 0x1b)) err = "raw ESC in output";
    if (!err && count(whole, "<span") != count(whole, "</span>"))
        err = "unbalanced span tags";
    if (!err && strcmp(whole, bytes) != 0) err = "1-byte chunking differs";

    if (err) {
        printf("FAIL (%s)\n  got: %s\n", err, whole);
        failed++;
    } else {
        printf("PASS\n");
    }
    free(whole);
    free(bytes);
}

static void test_bright_differs(void)
{
    printf("bright_differs: ");
    const char *in_normal = "\x1b[31ma";
    const char *in_bright = "\x1b[91ma";
    char *normal = convert(in_normal, strlen(in_normal), 0);
    char *bright = convert(in_bright, strlen(in_bright), 0);
    char *p = strstr(normal, "color:");
    char *q = strstr(bright, "color:");
    if (!p || !q || strncmp(p, q, 14) == 0 /* "color:#rrggbb" */) {
        printf("FAIL (normal: %s bright: %s)\n", normal, bright);
        failed++;
    } else {
        printf("PASS\n");
    }
    free(normal);
    free(bright);
}

static void test_stderr_chunk(void)
{
    printf("stderr_chunk: ");
    Esc2Html ctx;
    esc2html_init(&ctx);
    esc2html_feed(&ctx, "out1\n", 5);
    esc2html_feed_stderr(&ctx, "nginx\n", 6);
    esc2html_feed(&ctx, "out2\n", 5);
    esc2html_flush(&ctx);

    const char *err = NULL;
    if (!strstr(ctx.buf, "font-weight:bold;\">nginx\n</span>out2")) err = "stderr not bold or not reset";
    else if (strstr(ctx.buf, "ginx") != strstr(ctx.buf, "nginx") + 1) err = "first byte lost";
    else if (count(ctx.buf, "<span") != count(ctx.buf, "</span>")) err = "unbalanced span tags";
    if (err) {
        printf("FAIL (%s)\n  got: %s\n", err, ctx.buf);
        failed++;
    } else {
        printf("PASS\n");
    }
    esc2html_free(&ctx);
}

int main(void)
{
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        if (strcmp(cases[i].name, "bright_differs") == 0) continue;
        run_case(&cases[i]);
    }
    test_bright_differs();
    test_stderr_chunk();

    if (failed) printf("%d test(s) FAILED\n", failed);
    return failed ? 1 : 0;
}
