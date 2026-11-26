#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE
#include "fetch.h"
#include "html_token.h"
#include "nav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int failed = 0;

static int has_scheme(const char *s)
{
    const char *p = s;
    while (*p && *p != ':' && *p != '/' && *p != '#') p++;
    return *p == ':';
}

static char *path_to_file_url(const char *path)
{
    if (path[0] == '/') {
        char *url;
        if (asprintf(&url, "file://%s", path) < 0) return NULL;
        return url;
    }
    char *cwd = getcwd(NULL, 0);
    if (!cwd) return NULL;
    char *url;
    if (asprintf(&url, "file://%s/%s", cwd, path) < 0) { free(cwd); return NULL; }
    free(cwd);
    return url;
}

static void test_file_path_http(void)
{
    printf("test_file_path_http: ");
    const char *start = "http://example.com";
    if (has_scheme(start)) {
        printf("PASS\n");
    } else {
        printf("FAIL (http not detected as scheme)\n");
        failed++;
    }
}

static void test_file_path_absolute(void)
{
    printf("test_file_path_absolute: ");
    FILE *f = fopen("/tmp/fff_path_test.html", "w");
    fprintf(f, "<html><body>PATH</body></html>");
    fclose(f);

    const char *start = "/tmp/fff_path_test.html";
    char *url = NULL;
    if (!has_scheme(start))
        url = path_to_file_url(start);
    if (!url) { printf("FAIL (url conversion)\n"); failed++; remove("/tmp/fff_path_test.html"); return; }
    
    FetchResult *res = fetch_url(url);
    if (!res || res->http_status != 200 || !res->body || !strstr(res->body, "PATH")) {
        printf("FAIL (fetch: status=%d body=%s)\n", res ? res->http_status : -1, res && res->body ? res->body : "null");
        failed++;
    } else {
        printf("PASS\n");
    }
    fetch_free(res);
    free(url);
    remove("/tmp/fff_path_test.html");
}

static void test_file_path_relative(void)
{
    printf("test_file_path_relative: ");
    FILE *f = fopen("fff_rel_test.html", "w");
    fprintf(f, "<html><body>REL</body></html>");
    fclose(f);

    const char *start = "fff_rel_test.html";
    char *url = NULL;
    if (!has_scheme(start))
        url = path_to_file_url(start);
    if (!url) { printf("FAIL (url conversion)\n"); failed++; remove("fff_rel_test.html"); return; }

    if (strncmp(url, "file://", 7) != 0 || !strstr(url, "/fff_rel_test.html")) {
        printf("FAIL (bad url: %s)\n", url);
        failed++;
        free(url);
        remove("fff_rel_test.html");
        return;
    }
    
    FetchResult *res = fetch_url(url);
    if (!res || res->http_status != 200 || !res->body || !strstr(res->body, "REL")) {
        printf("FAIL (fetch: status=%d body=%s)\n", res ? res->http_status : -1, res && res->body ? res->body : "null");
        failed++;
    } else {
        printf("PASS\n");
    }
    fetch_free(res);
    free(url);
    remove("fff_rel_test.html");
}

static void test_file_nav_resolve(void)
{
    printf("test_file_nav_resolve: ");
    /* set basedir to file:// URL */
    nav_set_basedir("file:///tmp/fff_dir/page.html");
    
    char *resolved = nav_resolve_href("other.html");
    if (!resolved) {
        printf("FAIL (nav_resolve NULL)\n");
        failed++;
        return;
    }
    if (strcmp(resolved, "file:///tmp/fff_dir/other.html") != 0) {
        printf("FAIL (got %s)\n", resolved);
        failed++;
    } else {
        printf("PASS\n");
    }
    free(resolved);
}

int main(void)
{
    test_file_path_http();
    test_file_path_absolute();
    test_file_path_relative();
    test_file_nav_resolve();
    
    printf("\n%d tests failed\n", failed);
    return failed ? 1 : 0;
}
