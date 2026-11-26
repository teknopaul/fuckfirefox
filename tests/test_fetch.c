#define _POSIX_C_SOURCE 200809L
#include "fetch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed = 0;

static void test_fetch_http(void)
{
    printf("test_fetch_http: ");
    FetchResult *res = fetch_url("http://example.com");
    if (!res || res->http_status != 200) {
        printf("FAIL (status=%d)\n", res ? res->http_status : -1);
        failed++;
        fetch_free(res);
        return;
    }
    if (!res->body || strlen(res->body) < 50) {
        printf("FAIL (body too short)\n");
        failed++;
        fetch_free(res);
        return;
    }
    if (!res->content_type || strncmp(res->content_type, "text/html", 9) != 0) {
        printf("WARN (content-type=%s)\n", res->content_type ? res->content_type : "null");
    }
    printf("PASS\n");
    fetch_free(res);
}

static void test_fetch_https(void)
{
    printf("test_fetch_https: ");
    FetchResult *res = fetch_url("https://example.com");
    if (!res || res->http_status != 200) {
        printf("FAIL (status=%d, SSL verification bypass works)\n", res ? res->http_status : -1);
        failed++;
        fetch_free(res);
        return;
    }
    if (!res->body || strlen(res->body) < 50) {
        printf("FAIL (body too short)\n");
        failed++;
        fetch_free(res);
        return;
    }
    printf("PASS\n");
    fetch_free(res);
}

static void test_fetch_file(void)
{
    printf("test_fetch_file: ");
    FILE *f = fopen("/tmp/test_fff.html", "w");
    fprintf(f, "<html><body>test</body></html>");
    fclose(f);

    FetchResult *res = fetch_url("file:///tmp/test_fff.html");
    if (!res || res->http_status != 200) {
        printf("FAIL (status=%d)\n", res ? res->http_status : -1);
        failed++;
        fetch_free(res);
        return;
    }
    if (!res->body || strstr(res->body, "test") == NULL) {
        printf("FAIL (body mismatch)\n");
        failed++;
        fetch_free(res);
        return;
    }
    printf("PASS\n");
    fetch_free(res);
    remove("/tmp/test_fff.html");
}

static void test_fetch_bad_host(void)
{
    printf("test_fetch_bad_host: ");
    FetchResult *res = fetch_url("http://nonexistent.invalid.example");
    if (!res || res->http_status >= 0) {
        printf("FAIL (should fail)\n");
        failed++;
        fetch_free(res);
        return;
    }
    printf("PASS\n");
    fetch_free(res);
}

int main(void)
{
    test_fetch_http();
    test_fetch_https();
    test_fetch_file();
    test_fetch_bad_host();

    printf("\n%d tests failed\n", failed);
    return failed ? 1 : 0;
}
