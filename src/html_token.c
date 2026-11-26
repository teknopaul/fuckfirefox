#define _POSIX_C_SOURCE 200809L

#include "html_token.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void tokenizer_init(Tokenizer *tz, const char *html, size_t len)
{
    tz->html = html;
    tz->pos = 0;
    tz->len = len;
    tz->really_fuck = 0;
    tz->script_buf = NULL;
    tz->script_len = 0;
}

void tokenizer_set_really_fuck(Tokenizer *tz, int val)
{
    tz->really_fuck = val;
}

static int is_whitespace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static void skip_whitespace(Tokenizer *tz)
{
    while (tz->pos < tz->len && is_whitespace(tz->html[tz->pos]))
        tz->pos++;
}

static char peek(Tokenizer *tz)
{
    if (tz->pos >= tz->len) return '\0';
    return tz->html[tz->pos];
}

static char advance(Tokenizer *tz)
{
    if (tz->pos >= tz->len) return '\0';
    return tz->html[tz->pos++];
}

static int match(Tokenizer *tz, char c)
{
    if (peek(tz) == c) {
        advance(tz);
        return 1;
    }
    return 0;
}

static char *read_attr_value(Tokenizer *tz)
{
    skip_whitespace(tz);
    if (peek(tz) != '=') return NULL;
    advance(tz);
    skip_whitespace(tz);
    char quote = peek(tz);
    size_t cap = 128, len = 0;
    char *buf = malloc(cap);

    if (quote == '"' || quote == '\'') {
        advance(tz);
        while (tz->pos < tz->len) {
            char c = advance(tz);
            if (c == quote) break;
            buf[len++] = c;
            if (len >= cap - 1) {
                cap *= 2;
                buf = realloc(buf, cap);
            }
        }
    } else {
        /* unquoted */
        while (tz->pos < tz->len && !is_whitespace(peek(tz)) && peek(tz) != '>') {
            buf[len++] = advance(tz);
            if (len >= cap - 1) {
                cap *= 2;
                buf = realloc(buf, cap);
            }
        }
    }
    buf[len] = '\0';
    return buf;
}

static char *read_tag_name(Tokenizer *tz)
{
    size_t cap = 64, len = 0;
    char *buf = malloc(cap);
    while (tz->pos < tz->len && !is_whitespace(peek(tz)) && peek(tz) != '>' && peek(tz) != '/') {
        buf[len++] = tolower((unsigned char)advance(tz));
        if (len >= cap - 1) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
    }
    buf[len] = '\0';
    return buf;
}

static Token make_token(Tokenizer *tz)
{
    Token t;
    memset(&t, 0, sizeof(t));

    if (tz->pos >= tz->len) {
        t.type = TOKEN_EOF;
        return t;
    }

    if (peek(tz) == '<') {
        advance(tz);

        if (match(tz, '/')) {
            /* closing tag */
            t.tag_name = read_tag_name(tz);
            t.type = TOKEN_TAG_CLOSE;
            skip_whitespace(tz);
            match(tz, '>');
            return t;
        }

        if (match(tz, '!')) {
            if (tz->pos + 2 < tz->len && tz->html[tz->pos] == '-' && tz->html[tz->pos+1] == '-') {
                /* comment */
                tz->pos += 2;
                const char *end = strstr(tz->html + tz->pos, "-->");
                if (end) {
                    tz->pos = (end - tz->html) + 3;
                }
                t.type = TOKEN_COMMENT;
                return t;
            }
            /* unknown <!...>, skip to > */
            while (tz->pos < tz->len && peek(tz) != '>') advance(tz);
            match(tz, '>');
            t.type = TOKEN_COMMENT;
            return t;
        }

        if (match(tz, '?')) {
            /* processing instruction */
            while (tz->pos < tz->len && peek(tz) != '>') advance(tz);
            match(tz, '>');
            t.type = TOKEN_COMMENT;
            return t;
        }

        /* opening or self-closing tag */
        t.tag_name = read_tag_name(tz);

        /* check if it's a script tag when --reallyfuckfirefox is on */
        if (tz->really_fuck && strcmp(t.tag_name, "script") == 0) {
            /* read attributes until > */
            while (tz->pos < tz->len && peek(tz) != '>') {
                if (peek(tz) == '/') {
                    advance(tz);
                    if (match(tz, '>')) {
                        t.type = TOKEN_TAG_SELF_CLOSE;
                        return t;
                    }
                    continue;
                }
                advance(tz); /* skip char */
            }
            match(tz, '>');

            /* slurp script content */
            const char *end = strstr(tz->html + tz->pos, "</script>");
            if (end) {
                size_t slen = end - (tz->html + tz->pos);
                free(tz->script_buf);
                tz->script_buf = malloc(slen + 1);
                memcpy(tz->script_buf, tz->html + tz->pos, slen);
                tz->script_buf[slen] = '\0';
                tz->script_len = slen;
                tz->pos = (end - tz->html) + 9; /* skip </script> */
            }
            t.type = TOKEN_SCRIPT;
            t.text = strdup(tz->script_buf);
            return t;
        }

        /* parse attributes */
        int max_attrs = 16;
        t.attr_names = malloc(max_attrs * sizeof(char*));
        t.attr_values = malloc(max_attrs * sizeof(char*));
        t.attr_count = 0;

        while (tz->pos < tz->len && peek(tz) != '>' && peek(tz) != '/') {
            skip_whitespace(tz);
            if (peek(tz) == '>' || peek(tz) == '/') break;

            /* attribute name */
            size_t aname_cap = 64, aname_len = 0;
            char *aname = malloc(aname_cap);
            while (tz->pos < tz->len && !is_whitespace(peek(tz)) && peek(tz) != '=' && peek(tz) != '>' && peek(tz) != '/') {
                aname[aname_len++] = tolower((unsigned char)advance(tz));
                if (aname_len >= aname_cap - 1) {
                    aname_cap *= 2;
                    aname = realloc(aname, aname_cap);
                }
            }
            aname[aname_len] = '\0';

            if (aname_len == 0) {
                free(aname);
                break;
            }

            t.attr_names[t.attr_count] = aname;
            t.attr_values[t.attr_count] = read_attr_value(tz);
            t.attr_count++;

            if (t.attr_count >= max_attrs) {
                max_attrs *= 2;
                t.attr_names = realloc(t.attr_names, max_attrs * sizeof(char*));
                t.attr_values = realloc(t.attr_values, max_attrs * sizeof(char*));
            }
        }

        if (match(tz, '/')) {
            match(tz, '>');
            t.type = TOKEN_TAG_SELF_CLOSE;
        } else {
            match(tz, '>');
            t.type = TOKEN_TAG_OPEN;
        }
        return t;
    }

    /* text node */
    size_t cap = 256, len = 0;
    char *buf = malloc(cap);
    while (tz->pos < tz->len && peek(tz) != '<') {
        char c = advance(tz);
        if (c == '&') {
            /* decode simple entities */
            char entity[16] = {0};
            int ei = 0;
            entity[ei++] = '&';
            while (tz->pos < tz->len && ei < 14 && peek(tz) != ';' && peek(tz) != '<') {
                entity[ei++] = advance(tz);
            }
            if (peek(tz) == ';') {
                entity[ei++] = advance(tz);
                entity[ei] = '\0';
                if (strcmp(entity, "&amp;") == 0) buf[len++] = '&';
                else if (strcmp(entity, "&lt;") == 0) buf[len++] = '<';
                else if (strcmp(entity, "&gt;") == 0) buf[len++] = '>';
                else if (strcmp(entity, "&quot;") == 0) buf[len++] = '"';
                else if (strcmp(entity, "&apos;") == 0) buf[len++] = '\'';
                else if (entity[1] == '#') {
                    int code = atoi(entity + 2);
                    if (code > 0 && code < 128) buf[len++] = (char)code;
                } else {
                    /* keep entity as-is */
                    for (int i = 0; entity[i]; i++) buf[len++] = entity[i];
                }
            } else {
                buf[len++] = c;
            }
        } else {
            buf[len++] = c;
        }
        if (len >= cap - 1) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
    }
    buf[len] = '\0';
    t.type = TOKEN_TEXT;
    t.text = buf;
    return t;
}

Token tokenizer_next(Tokenizer *tz)
{
    return make_token(tz);
}

void token_free(Token *t)
{
    if (!t) return;
    free(t->tag_name);
    free(t->text);
    if (t->attr_names) {
        for (int i = 0; i < t->attr_count; i++) {
            free(t->attr_names[i]);
            free(t->attr_values[i]);
        }
        free(t->attr_names);
        free(t->attr_values);
    }
}

Link *extract_links(const char *html, size_t len)
{
    Tokenizer tz;
    tokenizer_init(&tz, html, len);
    Link *head = NULL, *tail = NULL;

    while (1) {
        Token t = tokenizer_next(&tz);
        if (t.type == TOKEN_EOF) {
            token_free(&t);
            break;
        }
        if (t.type == TOKEN_TAG_OPEN || t.type == TOKEN_TAG_SELF_CLOSE) {
            if (t.tag_name && strcmp(t.tag_name, "a") == 0) {
                for (int i = 0; i < t.attr_count; i++) {
                    if (t.attr_names[i] && strcmp(t.attr_names[i], "href") == 0 && t.attr_values[i]) {
                        Link *lnk = calloc(1, sizeof(Link));
                        lnk->href = strdup(t.attr_values[i]);
                        if (tail) tail->next = lnk;
                        else head = lnk;
                        tail = lnk;
                    }
                }
            }
        }
        token_free(&t);
    }
    return head;
}

void links_free(Link *links)
{
    while (links) {
        Link *next = links->next;
        free(links->href);
        free(links);
        links = next;
    }
}
