#include "store.h"
#include "library.h"
#include "platform.h"
#include <sqlite3.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static sqlite3 *database;

static void sql_book_size(sqlite3_context *context, int count, sqlite3_value **values)
{
    const char *id = (const char *)sqlite3_value_text(values[0]);
    const char *format = (const char *)sqlite3_value_text(values[1]);
    (void)count;
    if (id && format) {
        char *path = book_path(id, format);
        sqlite3_result_int64(context, file_size(path));
        free(path);
    }
}

static void sql_valid_book(sqlite3_context *context, int count, sqlite3_value **values)
{
    const char *id = (const char *)sqlite3_value_text(values[0]);
    (void)count;
    sqlite3_result_int(context, id && valid_book_id(id));
}

int store_open(const char *path)
{
    static const char *schema =
        "CREATE TABLE IF NOT EXISTS documents("
        "_id TEXT PRIMARY KEY, _rev TEXT, type TEXT NOT NULL, doc TEXT NOT NULL, seq INTEGER,"
        "pending INTEGER NOT NULL DEFAULT 0, deleted INTEGER NOT NULL DEFAULT 0, updated_at INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS documents_type ON documents(type, deleted);"
        "CREATE TABLE IF NOT EXISTS sync_state(key TEXT PRIMARY KEY, value TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT NOT NULL);"
        "CREATE TABLE IF NOT EXISTS shared_books(id TEXT PRIMARY KEY);"
        "CREATE TEMP TABLE busy(id TEXT PRIMARY KEY, percent INTEGER NOT NULL);"
        "CREATE TEMP TABLE catalog(place INTEGER PRIMARY KEY, number INTEGER UNIQUE, title TEXT, author TEXT,"
        "language TEXT, url TEXT);";
    if (sqlite3_open_v2(path, &database, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK) return 0;
    sqlite3_busy_timeout(database, 5000);
    sqlite3_create_function(database, "book_size", 2, SQLITE_UTF8, NULL, sql_book_size, NULL, NULL);
    sqlite3_create_function(database, "valid_book", 1, SQLITE_UTF8, NULL, sql_valid_book, NULL, NULL);
    return sqlite3_exec(database, schema, NULL, NULL, NULL) == SQLITE_OK;
}

const char *store_error(void) { return sqlite3_errmsg(database); }

static sqlite3_stmt *prepare(const char *sql, const char *types, va_list values)
{
    sqlite3_stmt *statement = NULL;
    int i;
    if (sqlite3_prepare_v2(database, sql, -1, &statement, NULL) != SQLITE_OK) return NULL;
    for (i = 0; types[i]; i++) {
        if (types[i] == 'i') {
            sqlite3_bind_int64(statement, i + 1, va_arg(values, int64_t));
        } else if (types[i] == 'd') {
            sqlite3_bind_double(statement, i + 1, va_arg(values, double));
        } else {
            const char *text = va_arg(values, const char *);
            if (text) sqlite3_bind_text(statement, i + 1, text, -1, SQLITE_TRANSIENT);
        }
    }
    return statement;
}

int store_run(const char *sql, const char *types, ...)
{
    va_list values;
    sqlite3_stmt *statement;
    int result = SQLITE_ERROR;
    va_start(values, types);
    statement = prepare(sql, types, values);
    va_end(values);
    if (statement) {
        while ((result = sqlite3_step(statement)) == SQLITE_ROW) continue;
        sqlite3_finalize(statement);
    }
    return result == SQLITE_DONE;
}

static int read_rows(Rows *rows, sqlite3_stmt *statement)
{
    int result = SQLITE_ERROR, room = 0, i;
    memset(rows, 0, sizeof(*rows));
    if (!statement) return 0;
    rows->columns = sqlite3_column_count(statement);
    while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
        if (rows->count == room) {
            room = room ? room * 2 : 32;
            rows->cells = realloc(rows->cells, (size_t)(room * rows->columns) * sizeof(char *));
        }
        for (i = 0; i < rows->columns; i++)
            rows->cells[rows->count * rows->columns + i] = text_copy((const char *)sqlite3_column_text(statement, i));
        rows->count++;
    }
    sqlite3_finalize(statement);
    if (result == SQLITE_DONE) return 1;
    rows_free(rows);
    return 0;
}

int store_query(Rows *rows, const char *sql, const char *types, ...)
{
    va_list values;
    sqlite3_stmt *statement;
    va_start(values, types);
    statement = prepare(sql, types, values);
    va_end(values);
    return read_rows(rows, statement);
}

char *store_text(const char *sql, const char *types, ...)
{
    va_list values;
    sqlite3_stmt *statement;
    char *text = NULL;
    va_start(values, types);
    statement = prepare(sql, types, values);
    va_end(values);
    if (!statement) return NULL;
    if (sqlite3_step(statement) == SQLITE_ROW && sqlite3_column_type(statement, 0) != SQLITE_NULL)
        text = text_copy((const char *)sqlite3_column_text(statement, 0));
    sqlite3_finalize(statement);
    return text;
}

const char *rows_text(const Rows *rows, int row, int column)
{
    if (row < 0 || row >= rows->count || column < 0 || column >= rows->columns) return "";
    return rows->cells[row * rows->columns + column];
}

void rows_free(Rows *rows)
{
    int i;
    for (i = 0; i < rows->count * rows->columns; i++) free(rows->cells[i]);
    free(rows->cells);
    memset(rows, 0, sizeof(*rows));
}

char *setting_get(const char *key, const char *missing)
{
    char *value = store_text("SELECT value FROM settings WHERE key=?1", "s", key);
    return value ? value : text_copy(missing);
}

void setting_set(const char *key, const char *value)
{
    store_run("INSERT INTO settings(key, value) VALUES(?1, ?2) ON CONFLICT(key) DO UPDATE SET value=excluded.value", "ss", key, value);
}
