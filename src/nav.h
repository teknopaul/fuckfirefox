#ifndef NAV_H
#define NAV_H

void nav_set_basedir(const char *url);
char *nav_resolve_href(const char *href);
int nav_is_external(const char *href);
void nav_open_external(const char *url);

#endif
