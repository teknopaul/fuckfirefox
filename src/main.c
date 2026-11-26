#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include "render.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int has_scheme(const char *s)
{
    const char *p = s;
    while (*p && *p != ':' && *p != '/' && *p != '#')
        p++;
    return *p == ':';
}

static char *resolve_basedir(const char *basedir)
{
    if (basedir[0] == '/')
        return strdup(basedir);
    char *cwd = getcwd(NULL, 0);
    if (!cwd) return NULL;
    char *abs;
    if (asprintf(&abs, "%s/%s", cwd, basedir) < 0) {
        free(cwd);
        return NULL;
    }
    free(cwd);
    return abs;
}

static char *path_to_file_url(const char *path, const char *basedir)
{
    if (path[0] == '/') {
        char *url;
        if (asprintf(&url, "file://%s", path) < 0)
            return NULL;
        return url;
    }
    const char *dir = basedir ? basedir : ".";
    char *full;
    if (asprintf(&full, "%s/%s", dir, path) < 0)
        return NULL;
    char *cwd = getcwd(NULL, 0);
    if (!cwd) { free(full); return NULL; }
    char *url;
    if (full[0] == '/') {
        url = malloc(strlen(full) + 8);
        if (url) sprintf(url, "file://%s", full);
    } else {
        url = NULL;
        if (asprintf(&url, "file://%s/%s", cwd, full) < 0)
            url = NULL;
    }
    free(cwd);
    free(full);
    return url;
}

static void print_usage(const char *prog)
{
    fprintf(stderr,
        "Usage: %s [OPTIONS] <url>\n"
        "\n"
        "Options:\n"
        "  -F, --reallyfuckfirefox              enable script execution (default: off)\n"
        "  -b, --basedir DIR                    base directory for script:// and URL resolution\n"
        "  --no-save                            disable local file saving from JavaScript\n"
        "  --save-at DIR                        allow saving files in DIR (overrides basedir)\n"
        "  --enable-web-security                enable same-origin policy (default: off)\n"
        "  --enable-certificate-verification    enable TLS certificate verification (default: off)\n"
        "  --block-insecure-content             block mixed content (default: off)\n"
        "  --disable-network                    block all HTTP/HTTPS access (local files only)\n"
        "  -w, --enable-website URL             allow a specific site when --disable-network is set\n"
        "                                       (subdomains included; may be repeated)\n"
        "  --enable-localhost                   allow 127.x.x.x and localhost\n"
        "  --enable-local-net                   allow RFC 1918 ranges (10.x, 172.16-31.x, 192.168.x)\n"
        "\n"
        "All security features are DISABLED by default.\n"
        "Use --enable-* flags to selectively enable security features.\n",
        prog);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        print_usage(argv[0]);
        return 1;
    }

    const char *start_url = NULL;
    char *basedir_abs = NULL;
    char **allowed_sites = NULL;
    int allowed_sites_count = 0;

    BrowserOptions opts;
    memset(&opts, 0, sizeof(opts));

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-F") == 0 || strcmp(argv[i], "--reallyfuckfirefox") == 0) {
            opts.script_enabled = 1;
        } else if (strcmp(argv[i], "-b") == 0 || strcmp(argv[i], "--basedir") == 0) {
            if (i + 1 < argc) {
                basedir_abs = resolve_basedir(argv[++i]);
                if (!basedir_abs) {
                    fprintf(stderr, "failed to resolve basedir\n");
                    free(allowed_sites);
                    return 1;
                }
            } else {
                fprintf(stderr, "--basedir requires an argument\n");
                free(allowed_sites);
                return 1;
            }
        } else if (strcmp(argv[i], "--no-save") == 0) {
            opts.no_save = 1;
        } else if (strcmp(argv[i], "--save-at") == 0) {
            if (i + 1 < argc) {
                opts.save_at = resolve_basedir(argv[++i]);
                if (!opts.save_at) {
                    fprintf(stderr, "failed to resolve save-at directory\n");
                    free(basedir_abs);
                    free(allowed_sites);
                    return 1;
                }
            } else {
                fprintf(stderr, "--save-at requires an argument\n");
                free(basedir_abs);
                free(allowed_sites);
                return 1;
            }
        } else if (strcmp(argv[i], "--enable-web-security") == 0) {
            opts.enable_web_security = 1;
        } else if (strcmp(argv[i], "--enable-certificate-verification") == 0) {
            opts.enable_cert_verification = 1;
        } else if (strcmp(argv[i], "--block-insecure-content") == 0) {
            opts.block_insecure_content = 1;
        } else if (strcmp(argv[i], "--disable-network") == 0) {
            opts.disable_network = 1;
        } else if (strcmp(argv[i], "--enable-localhost") == 0) {
            opts.enable_localhost = 1;
        } else if (strcmp(argv[i], "--enable-local-net") == 0) {
            opts.enable_local_net = 1;
        } else if (strcmp(argv[i], "-w") == 0 || strcmp(argv[i], "--enable-website") == 0) {
            if (i + 1 < argc) {
                char **tmp = realloc(allowed_sites,
                                     (size_t)(allowed_sites_count + 1) * sizeof(char *));
                if (!tmp) {
                    fprintf(stderr, "out of memory\n");
                    free(allowed_sites);
                    free(basedir_abs);
                    free(opts.save_at);
                    return 1;
                }
                allowed_sites = tmp;
                allowed_sites[allowed_sites_count++] = argv[++i];
            } else {
                fprintf(stderr, "--enable-website requires an argument\n");
                free(allowed_sites);
                free(basedir_abs);
                free(opts.save_at);
                return 1;
            }
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            free(basedir_abs);
            free(opts.save_at);
            free(allowed_sites);
            return 0;
        } else if (!start_url) {
            start_url = argv[i];
        }
    }

    opts.allowed_sites = allowed_sites;
    opts.allowed_sites_count = allowed_sites_count;

    if (!start_url) {
        print_usage(argv[0]);
        free(basedir_abs);
        free(opts.save_at);
        free(allowed_sites);
        return 1;
    }

    opts.basedir = basedir_abs;

    char *allocated_url = NULL;
    if (!has_scheme(start_url)) {
        allocated_url = path_to_file_url(start_url, basedir_abs);
        if (!allocated_url) {
            fprintf(stderr, "failed to resolve path\n");
            free(basedir_abs);
            free(opts.save_at);
            free(allowed_sites);
            return 1;
        }
        start_url = allocated_url;
    }

    BrowserWin *bw = browser_create(start_url, &opts);
    free(allocated_url);
    free(basedir_abs);
    free(opts.save_at);
    free(allowed_sites);
    browser_run(bw);
    browser_destroy(bw);

    return 0;
}
