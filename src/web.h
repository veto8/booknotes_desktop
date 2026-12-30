#ifndef BOOKNOTES_WEB_H
#define BOOKNOTES_WEB_H

void web_prepare(void);
char *web_text(const char *url, char **error);
int web_download(const char *url, const char *path, char **error);

#endif
