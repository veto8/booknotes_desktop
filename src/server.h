#ifndef BOOKNOTES_SERVER_H
#define BOOKNOTES_SERVER_H

int server_start(const char *reader_folder);
char *server_open(const char *book_path);
void server_close(void);
void server_command(const char *json);

#endif
