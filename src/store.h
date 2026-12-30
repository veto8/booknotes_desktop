#ifndef BOOKNOTES_STORE_H
#define BOOKNOTES_STORE_H

#include <stdint.h>

typedef struct {
    int count;
    int columns;
    char **cells;
} Rows;

int store_open(const char *path);
int store_run(const char *sql, const char *types, ...);
int store_query(Rows *rows, const char *sql, const char *types, ...);
char *store_text(const char *sql, const char *types, ...);
const char *store_error(void);

const char *rows_text(const Rows *rows, int row, int column);
void rows_free(Rows *rows);

char *setting_get(const char *key, const char *missing);
void setting_set(const char *key, const char *value);

#endif
