#ifndef SCRIPT_H
#define SCRIPT_H

void script_init(void);
char *script_eval(const char *js);
void script_destroy(void);

#endif
