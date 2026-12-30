#ifndef BOOKNOTES_PLATFORM_H
#define BOOKNOTES_PLATFORM_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct Lock Lock;

Lock *lock_create(void);
void lock_enter(Lock *lock);
void lock_leave(Lock *lock);

int thread_start(void (*work)(void *), void *data);
void pause_ms(int milliseconds);
int64_t now_ms(void);
int64_t now_seconds(void);
void random_bytes(uint8_t *data, size_t size);
void random_hex(char *text, size_t bytes);

char *text_copy(const char *text);
char *text_format(const char *format, ...);
char *text_url_encode(const char *text);
void text_url_decode(char *text);
void text_trim(char *text);
void text_limit(char *text, int characters);

FILE *file_open(const char *path, const char *mode);
int64_t file_size(const char *path);
int file_exists(const char *path);
int file_copy(const char *from, const char *to);
void file_remove(const char *path);
void folder_create(const char *path);
void folder_remove(const char *path);
int file_sha256(const char *path, char hex[65]);

#endif
