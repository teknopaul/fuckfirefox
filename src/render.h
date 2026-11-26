#ifndef RENDER_H
#define RENDER_H

typedef struct BrowserWin BrowserWin;

typedef struct {
    int script_enabled;
    int enable_sandbox;
    int enable_web_security;
    int enable_cert_verification;
    int block_insecure_content;
    int no_save;
    const char *basedir;
    char *save_at;
    int disable_network;
    int enable_localhost;
    int enable_local_net;
    char **allowed_sites;
    int allowed_sites_count;
} BrowserOptions;

BrowserWin *browser_create(const char *start_url, BrowserOptions *opts);
void browser_run(BrowserWin *bw);
void browser_destroy(BrowserWin *bw);

#endif
