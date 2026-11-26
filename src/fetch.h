#ifndef FETCH_H
#define FETCH_H

#include <stddef.h>

typedef struct {
    char *body;
    size_t len;
    int http_status;
    char *location;
    char *content_type;
} FetchResult;

FetchResult *fetch_url(const char *url);
void fetch_free(FetchResult *res);
void fetch_set_referer(const char *url);

#endif
