#ifndef BOOKNOTES_PEER_H
#define BOOKNOTES_PEER_H

enum { PEER_OFF, PEER_STARTING, PEER_READY, PEER_NO_CONNECTION, PEER_FAILED };

void peer_prepare(void);
int peer_id(char hex[65]);
void peer_share(void);
char *peer_list(const char *friend_id, char **error);
int peer_fetch(const char *friend_id, const char *book_id, const char *path, void (*progress)(const char *, int), char **error);

#endif
