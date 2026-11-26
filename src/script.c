#define _POSIX_C_SOURCE 200809L

#include "script.h"
#include "duktape/duktape.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static duk_context *ctx = NULL;
static char *output_buf = NULL;
static size_t output_cap = 0;
static size_t output_len = 0;

static void append_output(const char *str)
{
    size_t slen = strlen(str);
    if (output_len + slen >= output_cap) {
        output_cap = (output_len + slen) * 2 + 128;
        output_buf = realloc(output_buf, output_cap);
    }
    memcpy(output_buf + output_len, str, slen);
    output_len += slen;
    output_buf[output_len] = '\0';
}

static duk_ret_t native_document_write(duk_context *ctx)
{
    const char *str = duk_safe_to_string(ctx, 0);
    append_output(str);
    return 0;
}

static duk_ret_t native_console_log(duk_context *ctx)
{
    const char *str = duk_safe_to_string(ctx, 0);
    append_output(str);
    append_output("\n");
    return 0;
}

void script_init(void)
{
    if (ctx) return;
    ctx = duk_create_heap_default();
    if (!ctx) return;

    /* Provide document.write */
    duk_push_global_object(ctx);
    duk_push_object(ctx);
    duk_push_c_function(ctx, native_document_write, 1);
    duk_put_prop_string(ctx, -2, "write");
    duk_put_prop_string(ctx, -2, "document");

    /* Provide console.log */
    duk_push_object(ctx);
    duk_push_c_function(ctx, native_console_log, 1);
    duk_put_prop_string(ctx, -2, "log");
    duk_put_prop_string(ctx, -2, "console");

    /* Provide window === globalThis */
    duk_push_global_object(ctx);
    duk_put_prop_string(ctx, -2, "window");
    duk_pop(ctx);
}

char *script_eval(const char *js)
{
    if (!ctx) return NULL;

    output_len = 0;
    output_buf = NULL;
    output_cap = 0;

    if (duk_peval_string(ctx, js) != 0) {
        const char *err = duk_safe_to_string(ctx, -1);
        append_output(err);
        append_output("\n");
        duk_pop(ctx);
    }

    return output_buf ? strdup(output_buf) : NULL;
}

void script_destroy(void)
{
    if (ctx) {
        duk_destroy_heap(ctx);
        ctx = NULL;
    }
    free(output_buf);
    output_buf = NULL;
    output_cap = 0;
    output_len = 0;
}
