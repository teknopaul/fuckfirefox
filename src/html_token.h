#ifndef HTML_TOKEN_H
#define HTML_TOKEN_H

#include <stddef.h>

typedef enum {
    TOKEN_TAG_OPEN,
    TOKEN_TAG_CLOSE,
    TOKEN_TAG_SELF_CLOSE,
    TOKEN_TEXT,
    TOKEN_SCRIPT,
    TOKEN_COMMENT,
    TOKEN_EOF
} TokenType;

typedef struct {
    TokenType type;
    char *tag_name;
    char **attr_names;
    char **attr_values;
    int attr_count;
    char *text;
} Token;

typedef struct Link {
    char *href;
    struct Link *next;
} Link;

typedef struct {
    const char *html;
    size_t pos;
    size_t len;
    int really_fuck;
    char *script_buf;
    size_t script_len;
} Tokenizer;

void tokenizer_init(Tokenizer *tz, const char *html, size_t len);
void tokenizer_set_really_fuck(Tokenizer *tz, int val);
Token tokenizer_next(Tokenizer *tz);
void token_free(Token *t);
Link *extract_links(const char *html, size_t len);
void links_free(Link *links);

#endif
