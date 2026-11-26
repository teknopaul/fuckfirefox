#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include "fetch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netdb.h>
#include <openssl/ssl.h>
#include <openssl/err.h>

static SSL_CTX *ssl_ctx = NULL;
static char referer[4096] = {0};

void fetch_set_referer(const char *url)
{
    strncpy(referer, url, sizeof(referer) - 1);
}

static void ssl_init(void)
{
    if (ssl_ctx) return;
    SSL_load_error_strings();
    OpenSSL_add_all_algorithms();
    SSL_library_init();
    ssl_ctx = SSL_CTX_new(TLS_client_method());
    SSL_CTX_set_verify(ssl_ctx, SSL_VERIFY_NONE, NULL);
    SSL_CTX_set_security_level(ssl_ctx, 0);
    SSL_CTX_set_cipher_list(ssl_ctx, "ALL:COMPLEMENTOFALL:!eNULL");
    long options = SSL_CTX_get_options(ssl_ctx);
    options |= SSL_OP_ALLOW_UNSAFE_LEGACY_RENEGOTIATION;
    options &= ~SSL_OP_NO_SSLv2;
    options &= ~SSL_OP_NO_SSLv3;
    options &= ~SSL_OP_NO_TLSv1;
    options &= ~SSL_OP_NO_TLSv1_1;
    options &= ~SSL_OP_NO_TLSv1_2;
    options &= ~SSL_OP_NO_TLSv1_3;
    SSL_CTX_set_options(ssl_ctx, options);
    SSL_CTX_set_mode(ssl_ctx, SSL_MODE_AUTO_RETRY);
}

static int connect_tcp(const char *host, int port)
{
    struct addrinfo hints, *res, *rp;
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int err = getaddrinfo(host, port_str, &hints, &res);
    if (err) return -1;
    int fd = -1;
    for (rp = res; rp; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static char *build_request(const char *host, const char *path)
{
    size_t len = strlen(host) + strlen(path) + 256;
    if (referer[0]) len += strlen(referer) + 16;
    char *req = malloc(len);
    if (referer[0]) {
        snprintf(req, len,
            "GET %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "Connection: close\r\n"
            "User-Agent: fuckfirefox/0.1\r\n"
            "Accept: */*\r\n"
            "Referer: %s\r\n"
            "\r\n", path, host, referer);
    } else {
        snprintf(req, len,
            "GET %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "Connection: close\r\n"
            "User-Agent: fuckfirefox/0.1\r\n"
            "Accept: */*\r\n"
            "\r\n", path, host);
    }
    return req;
}

static char *recv_all(int fd, size_t *out_len)
{
    size_t cap = 65536;
    size_t len = 0;
    char *buf = malloc(cap);
    if (!buf) return NULL;
    ssize_t n;
    while ((n = read(fd, buf + len, cap - len - 1)) > 0) {
        len += n;
        if (len >= cap - 1) {
            cap *= 2;
            char *nb = realloc(buf, cap);
            if (!nb) { free(buf); return NULL; }
            buf = nb;
        }
    }
    buf[len] = '\0';
    if (out_len) *out_len = len;
    return buf;
}

static int parse_status_line(const char *resp, int *status, char **location, char **content_type)
{
    if (strncmp(resp, "HTTP/", 5) != 0) return -1;
    const char *sp1 = strchr(resp, ' ');
    if (!sp1) return -1;
    *status = atoi(sp1 + 1);
    const char *headers_end = strstr(resp, "\r\n\r\n");
    if (!headers_end) return -1;
    const char *line = resp;
    while (line < headers_end) {
        const char *nl = strstr(line, "\r\n");
        if (!nl) break;
        size_t llen = nl - line;
        if (location && llen > 10 && strncasecmp(line, "Location:", 9) == 0) {
            const char *val = line + 9;
            while (*val == ' ') val++;
            *location = strndup(val, nl - val);
        }
        if (content_type && llen > 14 && strncasecmp(line, "Content-Type:", 13) == 0) {
            const char *val = line + 13;
            while (*val == ' ') val++;
            *content_type = strndup(val, nl - val);
        }
        line = nl + 2;
    }
    return 0;
}

static char *get_body(const char *resp, size_t *body_len)
{
    const char *hdrs_end = strstr(resp, "\r\n\r\n");
    if (!hdrs_end) { *body_len = 0; return NULL; }
    const char *body = hdrs_end + 4;
    size_t blen = strlen(body);
    *body_len = blen;
    char *copy = malloc(blen + 1);
    if (!copy) return NULL;
    memcpy(copy, body, blen);
    copy[blen] = '\0';
    return copy;
}

static FetchResult *fetch_http(const char *host, int port, const char *path)
{
    FetchResult *res = calloc(1, sizeof(FetchResult));
    if (!res) return NULL;
    int fd = connect_tcp(host, port);
    if (fd < 0) {
        res->http_status = -1;
        return res;
    }
    char *req = build_request(host, path);
    if (!req) { close(fd); res->http_status = -1; return res; }
    write(fd, req, strlen(req));
    free(req);
    size_t raw_len;
    char *raw = recv_all(fd, &raw_len);
    close(fd);
    if (!raw) { res->http_status = -1; return res; }
    int status = 0;
    char *location = NULL, *content_type = NULL;
    if (parse_status_line(raw, &status, &location, &content_type) < 0) {
        free(raw);
        res->http_status = -1;
        return res;
    }
    res->http_status = status;
    res->location = location;
    res->content_type = content_type;
    res->body = get_body(raw, &res->len);
    free(raw);
    return res;
}

static FetchResult *fetch_https(const char *host, int port, const char *path)
{
    FetchResult *res = calloc(1, sizeof(FetchResult));
    if (!res) return NULL;
    ssl_init();
    int fd = connect_tcp(host, port);
    if (fd < 0) {
        res->http_status = -1;
        return res;
    }
    SSL *ssl = SSL_new(ssl_ctx);
    if (!ssl) { close(fd); res->http_status = -1; return res; }
    SSL_set_fd(ssl, fd);
    SSL_set_tlsext_host_name(ssl, host);
    if (SSL_connect(ssl) <= 0) {
        SSL_free(ssl);
        close(fd);
        res->http_status = -1;
        return res;
    }
    char *req = build_request(host, path);
    if (!req) { SSL_free(ssl); close(fd); res->http_status = -1; return res; }
    SSL_write(ssl, req, strlen(req));
    free(req);
    size_t cap = 65536, len = 0;
    char *raw = malloc(cap);
    if (!raw) { SSL_free(ssl); close(fd); res->http_status = -1; return res; }
    ssize_t n;
    while ((n = SSL_read(ssl, raw + len, cap - len - 1)) > 0) {
        len += n;
        if (len >= cap - 1) {
            cap *= 2;
            char *nb = realloc(raw, cap);
            if (!nb) { free(raw); SSL_free(ssl); close(fd); res->http_status = -1; return res; }
            raw = nb;
        }
    }
    raw[len] = '\0';
    SSL_free(ssl);
    close(fd);
    int status = 0;
    char *location = NULL, *content_type = NULL;
    if (parse_status_line(raw, &status, &location, &content_type) < 0) {
        free(raw);
        res->http_status = -1;
        return res;
    }
    res->http_status = status;
    res->location = location;
    res->content_type = content_type;
    res->body = get_body(raw, &res->len);
    free(raw);
    return res;
}

static int parse_url(const char *url, char *scheme, int schemelen,
                     char *host, int hostlen, char *path, int pathlen)
{
    const char *p = url;
    int i;

    /* extract scheme */
    for (i = 0; i < schemelen - 1 && *p && *p != ':'; i++)
        scheme[i] = *p++;
    scheme[i] = '\0';
    if (*p != ':') return -1;
    p++;
    if (*p != '/' || *(p+1) != '/') return -1;
    p += 2;

    /* file:// special: no host, path follows */
    if (strcasecmp(scheme, "file") == 0) {
        host[0] = '\0';
        strncpy(path, p, pathlen - 1);
        path[pathlen - 1] = '\0';
        return 0;
    }

    /* extract host */
    for (i = 0; i < hostlen - 1 && *p && *p != '/' && *p != ':'; i++)
        host[i] = *p++;
    host[i] = '\0';

    /* optional port */
    if (*p == ':') {
        p++;
        while (*p >= '0' && *p <= '9') p++;
    }

    /* rest is path */
    if (*p == '/') {
        strncpy(path, p, pathlen - 1);
        path[pathlen - 1] = '\0';
    } else {
        strcpy(path, "/");
    }

    return 0;
}

FetchResult *fetch_url(const char *url)
{
    int redirect_limit = 20;

    while (redirect_limit-- > 0) {
        char scheme[16] = {0};
        char host[256] = {0};
        char path[4096] = {0};
        int port = 80;

        if (parse_url(url, scheme, sizeof(scheme), host, sizeof(host), path, sizeof(path)) < 0) {
            FetchResult *res = calloc(1, sizeof(FetchResult));
            if (!res) return NULL;
            res->http_status = -1;
            return res;
        }

        FetchResult *res = NULL;

        if (strcasecmp(scheme, "https") == 0) {
            port = 443;
            char *colon = strchr(host, ':');
            if (colon) { *colon = '\0'; port = atoi(colon + 1); }
            res = fetch_https(host, port, path);
        } else if (strcasecmp(scheme, "http") == 0) {
            char *colon = strchr(host, ':');
            if (colon) { *colon = '\0'; port = atoi(colon + 1); }
            res = fetch_http(host, port, path);
        } else if (strcasecmp(scheme, "file") == 0) {
            res = calloc(1, sizeof(FetchResult));
            if (!res) return NULL;
            FILE *f = fopen(path, "rb");
            if (!f) { res->http_status = -1; return res; }
            fseek(f, 0, SEEK_END);
            long flen = ftell(f);
            rewind(f);
            res->body = malloc(flen + 1);
            if (!res->body) { fclose(f); res->http_status = -1; return res; }
            fread(res->body, 1, flen, f);
            res->body[flen] = '\0';
            res->len = flen;
            res->http_status = 200;
            fclose(f);
            return res;
        } else {
            res = calloc(1, sizeof(FetchResult));
            if (res) res->http_status = -1;
            return res;
        }

        if (!res) return NULL;

        /* Follow all redirects automatically — any scheme combination */
        if (res->http_status >= 300 && res->http_status < 400 && res->location) {
            char *new_url = res->location;
            res->location = NULL;
            fetch_free(res);
            url = new_url;
            /* update referer for redirect chain */
            strncpy(referer, url, sizeof(referer) - 1);
            free((char *)new_url);
            continue;
        }

        return res;
    }

    FetchResult *res = calloc(1, sizeof(FetchResult));
    if (res) res->http_status = -1;
    return res;
}

void fetch_free(FetchResult *res)
{
    if (!res) return;
    free(res->body);
    free(res->location);
    free(res->content_type);
    free(res);
}
