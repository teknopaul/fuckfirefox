#define _POSIX_C_SOURCE 200809L

#include "history.h"
#include <stdlib.h>
#include <string.h>

void history_init(History *h)
{
    h->top = -1;
    h->count = 0;
    memset(h->urls, 0, sizeof(h->urls));
}

void history_push(History *h, const char *url)
{
    if (h->top >= 0 && strcmp(h->urls[h->top], url) == 0)
        return;
    if (h->count >= HISTORY_MAX) {
        free(h->urls[0]);
        for (int i = 1; i < HISTORY_MAX; i++)
            h->urls[i - 1] = h->urls[i];
        h->top = HISTORY_MAX - 2;
        h->count--;
    }
    h->top++;
    h->urls[h->top] = strdup(url);
    h->count++;
    /* clear forward entries */
    for (int i = h->top + 1; i < HISTORY_MAX; i++) {
        free(h->urls[i]);
        h->urls[i] = NULL;
    }
}

char *history_pop(History *h)
{
    if (h->top < 0) return NULL;
    char *url = h->urls[h->top];
    h->urls[h->top] = NULL;
    h->top--;
    h->count--;
    return url;
}

char *history_peek(History *h)
{
    if (h->top < 0) return NULL;
    return h->urls[h->top];
}

int history_can_go_back(History *h)
{
    return h->top > 0;
}

void history_free(History *h)
{
    for (int i = 0; i < HISTORY_MAX; i++) {
        free(h->urls[i]);
        h->urls[i] = NULL;
    }
    h->top = -1;
    h->count = 0;
}
