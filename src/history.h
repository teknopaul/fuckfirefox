#ifndef HISTORY_H
#define HISTORY_H

#define HISTORY_MAX 50

typedef struct {
    char *urls[HISTORY_MAX];
    int top;
    int count;
} History;

void history_init(History *h);
void history_push(History *h, const char *url);
char *history_pop(History *h);
char *history_peek(History *h);
int history_can_go_back(History *h);
void history_free(History *h);

#endif
