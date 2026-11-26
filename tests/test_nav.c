#include "nav.h"
#include "history.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

static void test_nav_resolve_relative(void)
{
    printf("test_nav_resolve_relative: ");
    nav_set_basedir("http://example.com/page.html");
    char *url = nav_resolve_href("other.html");
    if (!url || strcmp(url, "http://example.com/other.html") != 0) {
        printf("FAIL: got %s\n", url ? url : "null");
        free(url);
        failed++;
        return;
    }
    free(url);
    printf("PASS\n");
}

static void test_nav_resolve_absolute(void)
{
    printf("test_nav_resolve_absolute: ");
    nav_set_basedir("http://example.com/foo/");
    char *url = nav_resolve_href("/bar.html");
    if (!url || strcmp(url, "http://example.com/bar.html") != 0) {
        printf("FAIL: got %s\n", url ? url : "null");
        free(url);
        failed++;
        return;
    }
    free(url);
    printf("PASS\n");
}

static void test_nav_resolve_full_url(void)
{
    printf("test_nav_resolve_full_url: ");
    nav_set_basedir("http://example.com/");
    char *url = nav_resolve_href("https://other.com/page");
    if (!url || strcmp(url, "https://other.com/page") != 0) {
        printf("FAIL: got %s\n", url ? url : "null");
        free(url);
        failed++;
        return;
    }
    free(url);
    printf("PASS\n");
}

static void test_nav_resolve_parent(void)
{
    printf("test_nav_resolve_parent: ");
    nav_set_basedir("http://example.com/a/b/page.html");
    char *url = nav_resolve_href("../other.html");
    if (!url || strcmp(url, "http://example.com/a/other.html") != 0) {
        printf("FAIL: got %s\n", url ? url : "null");
        free(url);
        failed++;
        return;
    }
    free(url);
    printf("PASS\n");
}

static void test_history_push_pop(void)
{
    printf("test_history_push_pop: ");
    History h;
    history_init(&h);
    history_push(&h, "http://a.com");
    history_push(&h, "http://b.com");
    history_push(&h, "http://c.com");
    if (!history_can_go_back(&h)) { printf("FAIL (should have history)\n"); failed++; history_free(&h); return; }
    char *url = history_pop(&h);
    if (strcmp(url, "http://c.com") != 0) { printf("FAIL pop: %s\n", url); free(url); history_free(&h); failed++; return; }
    free(url);
    url = history_pop(&h);
    if (strcmp(url, "http://b.com") != 0) { printf("FAIL pop2: %s\n", url); free(url); history_free(&h); failed++; return; }
    free(url);
    url = history_pop(&h);
    if (strcmp(url, "http://a.com") != 0) { printf("FAIL pop3: %s\n", url); free(url); history_free(&h); failed++; return; }
    free(url);
    if (history_pop(&h) != NULL) { printf("FAIL (should be empty)\n"); history_free(&h); failed++; return; }
    printf("PASS\n");
    history_free(&h);
}

int main(void)
{
    test_nav_resolve_relative();
    test_nav_resolve_absolute();
    test_nav_resolve_full_url();
    test_nav_resolve_parent();
    test_history_push_pop();

    printf("\n%d tests failed\n", failed);
    return failed ? 1 : 0;
}
