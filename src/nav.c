#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include "nav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <libgen.h>

static char basedir[4096] = {0};

void nav_set_basedir(const char *url)
{
    strncpy(basedir, url, sizeof(basedir) - 1);
    /* strip filename/query to get directory */
    char *q = strchr(basedir, '?');
    if (q) *q = '\0';
    char *f = strrchr(basedir, '/');
    if (f && f != basedir + 6) { /* keep at least scheme:// */
        if (strchr(f + 1, '.'))
            *f = '\0';
    }
}

static int has_scheme(const char *href)
{
    const char *c = href;
    while (*c && *c != ':' && *c != '/' && *c != '#')
        c++;
    return *c == ':';
}

char *nav_resolve_href(const char *href)
{
    if (!href || !*href) return NULL;

    /* absolute URL with scheme */
    if (has_scheme(href))
        return strdup(href);

    /* protocol-relative: //host/path */
    if (href[0] == '/' && href[1] == '/') {
        /* extract scheme from basedir */
        char *scheme = strdup(basedir);
        char *colon = strchr(scheme, ':');
        if (colon) colon[1] = '\0'; /* keep "http:" */
        char *result;
        if (asprintf(&result, "%s%s", scheme, href) < 0) {
            free(scheme);
            return NULL;
        }
        free(scheme);
        return result;
    }

    /* absolute path */
    if (href[0] == '/') {
        char *result;
        char scheme[16] = {0};
        char host[256] = {0};
        sscanf(basedir, "%15[^:]://%255[^/]", scheme, host);
        if (asprintf(&result, "%s://%s%s", scheme, host, href) < 0)
            return NULL;
        return result;
    }

    /* relative path — base is the current directory */
    size_t blen = strlen(basedir);
    char *base = strdup(basedir);
    /* ensure base ends with / */
    if (base[blen - 1] != '/') {
        base = realloc(base, blen + 2);
        strcat(base, "/");
        blen++;
    }

    size_t hlen = strlen(href);
    char *result = malloc(blen + hlen + 2);
    strcpy(result, base);

    /* handle .. and . */
    char *p = result + strlen(result);
    const char *h = href;
    while (*h) {
        if (*h == '.' && *(h+1) == '.' && (*(h+2) == '/' || *(h+2) == '\0')) {
            /* go up one level */
            if (p > result + 7) {
                p--;
                /* skip trailing slash if present */
                if (*p == '/') p--;
                /* find the previous directory separator */
                while (p > result + 7 && *p != '/') p--;
                /* terminate at the separator */
                if (p > result + 7) {
                    *(p + 1) = '\0';
                    p = result + strlen(result);
                }
            }
            h += 2;
            if (*h == '/') h++;
        } else if (*h == '.' && (*(h+1) == '/' || *(h+1) == '\0')) {
            h++;
            if (*h == '/') h++;
        } else {
            *p++ = *h++;
        }
    }
    *p = '\0';
    free(base);
    return result;
}

int nav_is_external(const char *url)
{
    /* Absolute http/https links are punted to real Firefox */
    return (strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0);
}

void nav_open_external(const char *url)
{
    pid_t pid = fork();
    if (pid == 0) {
        execlp("firefox", "firefox", url, NULL);
        _exit(1);
    } else if (pid > 0) {
        waitpid(pid, NULL, 0);
    }
}
