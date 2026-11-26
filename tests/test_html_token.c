#include "html_token.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

static void test_links_simple(void)
{
    printf("test_links_simple: ");
    const char *html = "<html><body><a href=\"page1.html\">link1</a><a href='page2.html'>link2</a></body></html>";
    Link *links = extract_links(html, strlen(html));
    if (!links) { printf("FAIL (no links)\n"); failed++; return; }
    if (strcmp(links->href, "page1.html") != 0) { printf("FAIL (first link: %s)\n", links->href); failed++; links_free(links); return; }
    if (!links->next || strcmp(links->next->href, "page2.html") != 0) { printf("FAIL (second link)\n"); failed++; links_free(links); return; }
    if (links->next->next) { printf("FAIL (extra links)\n"); failed++; links_free(links); return; }
    printf("PASS\n");
    links_free(links);
}

static void test_links_no_href(void)
{
    printf("test_links_no_href: ");
    const char *html = "<a name=\"anchor\">text</a><a href=\"link.html\">link</a>";
    Link *links = extract_links(html, strlen(html));
    if (!links) { printf("FAIL (no links)\n"); failed++; return; }
    if (strcmp(links->href, "link.html") != 0) { printf("FAIL: %s\n", links->href); failed++; links_free(links); return; }
    printf("PASS\n");
    links_free(links);
}

static void test_links_relative(void)
{
    printf("test_links_relative: ");
    const char *html = "<a href=/abs/path>abs</a><a href=unquoted>unq</a>";
    Link *links = extract_links(html, strlen(html));
    if (!links) { printf("FAIL (no links)\n"); failed++; return; }
    if (strcmp(links->href, "/abs/path") != 0) { printf("FAIL first: %s\n", links->href); failed++; links_free(links); return; }
    if (!links->next || strcmp(links->next->href, "unquoted") != 0) { printf("FAIL second: %s\n", links->next ? links->next->href : "null"); failed++; links_free(links); return; }
    printf("PASS\n");
    links_free(links);
}

static void test_tokenizer_text(void)
{
    printf("test_tokenizer_text: ");
    const char *html = "hello <b>world</b>";
    Tokenizer tz;
    tokenizer_init(&tz, html, strlen(html));
    Token t = tokenizer_next(&tz);
    if (t.type != TOKEN_TEXT || strcmp(t.text, "hello ") != 0) {
        printf("FAIL first token\n");
        token_free(&t);
        failed++;
        return;
    }
    token_free(&t);
    t = tokenizer_next(&tz);
    if (t.type != TOKEN_TAG_OPEN || strcmp(t.tag_name, "b") != 0) {
        printf("FAIL second token\n");
        token_free(&t);
        failed++;
        return;
    }
    token_free(&t);
    printf("PASS\n");
}

static void test_tokenizer_self_closing(void)
{
    printf("test_tokenizer_self_closing: ");
    const char *html = "<br/><hr/>";
    Tokenizer tz;
    tokenizer_init(&tz, html, strlen(html));
    Token t = tokenizer_next(&tz);
    if (t.type != TOKEN_TAG_SELF_CLOSE || strcmp(t.tag_name, "br") != 0) {
        printf("FAIL br tag\n");
        token_free(&t);
        failed++;
        return;
    }
    token_free(&t);
    t = tokenizer_next(&tz);
    if (t.type != TOKEN_TAG_SELF_CLOSE || strcmp(t.tag_name, "hr") != 0) {
        printf("FAIL hr tag\n");
        token_free(&t);
        failed++;
        return;
    }
    token_free(&t);
    printf("PASS\n");
}

int main(void)
{
    test_links_simple();
    test_links_no_href();
    test_links_relative();
    test_tokenizer_text();
    test_tokenizer_self_closing();

    printf("\n%d tests failed\n", failed);
    return failed ? 1 : 0;
}
