#include "library.h"
#include "messages.h"
#include "peer.h"
#include "platform.h"
#include "web.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define PUT(type, body) \
    "INSERT INTO documents(_id, _rev, type, doc, seq, pending, deleted, updated_at) " \
    "VALUES(?1, '', '" type "', json_set(" body ", '$.type', '" type "', '$.updated_at', ?2), NULL, 1, 0, ?2) " \
    "ON CONFLICT(_id) DO UPDATE SET type=excluded.type, doc=excluded.doc, seq=NULL, pending=1, deleted=0, " \
    "updated_at=excluded.updated_at"

#define STATUS(id) \
    "CASE WHEN EXISTS(SELECT 1 FROM busy WHERE busy.id=" id ") " \
    "THEN (SELECT percent || ' %' FROM busy WHERE busy.id=" id ") " \
    "WHEN EXISTS(SELECT 1 FROM documents d WHERE d._id=" id " AND d.deleted=0) THEN 'In library' ELSE '' END"

typedef struct {
    char *a, *b, *c, *d;
} Task;

static char *root;
static char *catalog_next;
static int catalog_number;
static Lock *catalog_lock;

int library_open(const char *folder)
{
    char *path;
    int good;
    root = text_copy(folder);
    catalog_lock = lock_create();
    folder_create(root);
    path = library_file("books");
    folder_create(path);
    free(path);
    path = library_file("booknotes.sqlite");
    good = store_open(path);
    free(path);
    return good;
}

char *library_file(const char *name) { return text_format("%s/%s", root, name); }

static char *book_folder(const char *id)
{
    char *path = text_format("%s/books/%s", root, id), *c;
    for (c = path + strlen(root) + 7; *c; c++)
        if (!isalnum((unsigned char)*c)) *c = '-';
    return path;
}

char *book_path(const char *id, const char *format)
{
    char *folder = book_folder(id), *path = text_format("%s/book.%s", folder, format);
    free(folder);
    return path;
}

int valid_book_id(const char *id)
{
    size_t size;
    if (strncmp(id, "book:gutenberg:", 15) == 0) {
        size = strlen(id + 15);
        return size >= 1 && size <= 9 && strspn(id + 15, "0123456789") == size;
    }
    return strncmp(id, "book:sha256:", 12) == 0 && strlen(id + 12) == 64 && strspn(id + 12, "0123456789abcdef") == 64;
}

static void mark_deleted(const char *id)
{
    store_run("UPDATE documents SET deleted=1, pending=1, updated_at=?1 WHERE _id=?2", "is", now_seconds(), id);
}

void library_books(Rows *rows, const char *search)
{
    store_query(rows,
        "SELECT kind, id, title, author, percent FROM ("
        "SELECT 'friend' AS kind, substr(_id, 8) AS id, json_extract(doc, '$.name') AS title, 'Shared library' AS author,"
        " '' AS percent, 0 AS place, updated_at AS used FROM documents WHERE type='friend' AND deleted=0 AND ?1<>''"
        " UNION ALL "
        "SELECT 'book', b._id, json_extract(b.doc, '$.title'), json_extract(b.doc, '$.author'),"
        " CAST(round(json_extract(p.doc, '$.fraction') * 100) AS INTEGER) || ' %', 1,"
        " max(b.updated_at, coalesce(p.updated_at, 0))"
        " FROM documents b LEFT JOIN documents p ON p._id='position:' || b._id AND p.deleted=0"
        " WHERE b.type='book' AND b.deleted=0)"
        " WHERE ?1='' OR instr(lower(title), lower(?1)) OR (kind='book' AND instr(lower(author), lower(?1)))"
        " ORDER BY place, used DESC",
        "s", search);
}

char *book_value(const char *id, const char *name)
{
    char *path = text_format("$.%s", name);
    char *value = store_text("SELECT json_extract(doc, ?2) FROM documents WHERE _id=?1", "ss", id, path);
    free(path);
    return value ? value : text_copy("");
}

void book_delete(const char *id)
{
    char *format = book_value(id, "format"), *path = book_path(id, format), *folder = book_folder(id);
    char *position = text_format("position:%s", id);
    book_share(id, 0);
    mark_deleted(position);
    mark_deleted(id);
    file_remove(path);
    folder_remove(folder);
    free(format);
    free(path);
    free(folder);
    free(position);
}

void book_details(const char *id, const char *json)
{
    store_run(
        "UPDATE documents SET doc=json_set(doc, '$.title', coalesce(nullif(json_extract(?2, '$.title'), ''),"
        " json_extract(doc, '$.title')), '$.author', coalesce(nullif(json_extract(?2, '$.author'), ''),"
        " json_extract(doc, '$.author')), '$.updated_at', ?3), pending=1, updated_at=?3 WHERE _id=?1 AND deleted=0",
        "ssi", id, json, now_seconds());
}

void position_save(const char *id, const char *json)
{
    char *position = text_format("position:%s", id);
    store_run(
        PUT("position", "json_object('schema', 1, 'book', ?3, 'cfi', coalesce(json_extract(?4, '$.cfi'), ''),"
                        " 'fraction', coalesce(json_extract(?4, '$.fraction'), 0))"),
        "siss", position, now_seconds(), id, json);
    free(position);
}

void library_notes(Rows *rows, const char *book, const char *search)
{
    store_query(rows,
        "WITH notes AS (SELECT n._id AS id, json_extract(n.doc, '$.book') AS book, json_extract(n.doc, '$.cfi') AS cfi,"
        " json_extract(n.doc, '$.quote') AS quote, json_extract(n.doc, '$.text') AS text,"
        " json_extract(n.doc, '$.chapter') AS chapter, json_extract(n.doc, '$.fraction') AS fraction,"
        " json_extract(n.doc, '$.created_at') AS created,"
        " coalesce(nullif(json_extract(b.doc, '$.title'), ''), 'Unknown book') AS title,"
        " coalesce(json_extract(b.doc, '$.author'), '') AS author, coalesce(b.deleted, 1)=0 AS present"
        " FROM documents n LEFT JOIN documents b ON b._id=json_extract(n.doc, '$.book')"
        " WHERE n.type='book_note' AND n.deleted=0)"
        " SELECT id, book, cfi, quote, text, chapter, fraction, title, author, present,"
        " replace(quote, char(10), ' '), replace(text, char(10), ' '),"
        " CAST(round(fraction * 100) AS INTEGER) || ' %' || CASE chapter WHEN '' THEN '' ELSE ', ' || chapter END,"
        " strftime('%Y-%m-%d', created, 'unixepoch', 'localtime')"
        " FROM notes WHERE (?1='' OR book=?1) AND (?2='' OR instr(lower(quote), lower(?2)) OR instr(lower(text), lower(?2))"
        " OR instr(lower(title), lower(?2)) OR instr(lower(author), lower(?2)) OR instr(lower(chapter), lower(?2)))"
        " ORDER BY (SELECT max(o.created) FROM notes o WHERE o.book=notes.book) DESC, book, fraction, created",
        "ss", book, search);
}

int note_save(const char *id, const char *book, const char *cfi, const char *quote, const char *text, const char *chapter, double fraction)
{
    char made[37], hex[33];
    int64_t now = now_seconds();
    if (!id || !*id) {
        random_hex(hex, 16);
        hex[12] = '4';
        hex[16] = "89ab"[hex[16] % 4];
        snprintf(made, sizeof(made), "%.8s-%.4s-%.4s-%.4s-%.12s", hex, hex + 8, hex + 12, hex + 16, hex + 20);
        id = made;
    }
    return store_run(
        PUT("book_note", "json_object('schema', 1, 'book', ?3, 'cfi', ?4, 'quote', ?5, 'text', ?6, 'chapter', ?7,"
                         " 'fraction', ?8, 'created_at', coalesce((SELECT json_extract(o.doc, '$.created_at')"
                         " FROM documents o WHERE o._id=?1), ?2))"),
        "sisssssd", id, now, book, cfi, quote, text, chapter, fraction);
}

void note_delete(const char *id) { mark_deleted(id); }

void library_friends(Rows *rows)
{
    store_query(rows,
        "SELECT substr(_id, 8), json_extract(doc, '$.name') FROM documents WHERE type='friend' AND deleted=0"
        " ORDER BY lower(json_extract(doc, '$.name'))", "");
}

char *friend_add(const char *invite)
{
    static const char *start = "booknotes://friend/";
    const char *text = strstr(invite, start);
    char id[72], *name, *end;
    int good;
    if (!text) return NULL;
    text += strlen(start);
    if (strspn(text, "0123456789abcdef") != 64 || strncmp(text + 64, "?name=", 6) != 0) return NULL;
    snprintf(id, sizeof(id), "friend:%.64s", text);
    name = text_copy(text + 70);
    end = name + strcspn(name, "& \t\r\n");
    *end = 0;
    text_url_decode(name);
    text_trim(name);
    text_limit(name, NAME_LIMIT);
    good = *name && store_run(PUT("friend", "json_object('schema', 1, 'name', ?3)"), "sis", id, now_seconds(), name);
    if (good) return name;
    free(name);
    return NULL;
}

void friend_remove(const char *id)
{
    char *document = text_format("friend:%s", id);
    mark_deleted(document);
    free(document);
}

char *invite_link(void)
{
    char id[65], *name = setting_get("share_name", ""), *encoded, *link = NULL;
    text_trim(name);
    if (*name && peer_id(id)) {
        encoded = text_url_encode(name);
        link = text_format("booknotes://friend/%s?name=%s", id, encoded);
        free(encoded);
    }
    free(name);
    return link;
}

void library_shared(Rows *rows)
{
    store_query(rows,
        "SELECT _id, json_extract(doc, '$.title'), json_extract(doc, '$.author'),"
        " CASE WHEN _id IN (SELECT id FROM shared_books) THEN 'Shared' ELSE '' END"
        " FROM documents WHERE type='book' AND deleted=0 ORDER BY updated_at DESC", "");
}

void book_share(const char *id, int shared)
{
    store_run(shared ? "INSERT OR IGNORE INTO shared_books(id) VALUES(?1)" : "DELETE FROM shared_books WHERE id=?1", "s", id);
}

char *shared_list(void)
{
    return store_text(
        "SELECT json_group_array(json_object('id', _id, 'title', json_extract(doc, '$.title'),"
        " 'author', json_extract(doc, '$.author'), 'size', book_size(_id, json_extract(doc, '$.format'))))"
        " FROM documents WHERE type='book' AND deleted=0 AND _id IN (SELECT id FROM shared_books)", "");
}

char *shared_path(const char *id)
{
    char *format = store_text(
        "SELECT json_extract(doc, '$.format') FROM documents WHERE _id=?1 AND type='book' AND deleted=0"
        " AND _id IN (SELECT id FROM shared_books)", "s", id);
    char *path = format ? book_path(id, format) : NULL;
    free(format);
    return path;
}

void library_catalog(Rows *rows)
{
    store_query(rows,
        "SELECT number, url, title, author, language, " STATUS("('book:gutenberg:' || number)") " FROM catalog ORDER BY place", "");
}

void library_remote(Rows *rows, const char *json)
{
    store_query(rows,
        "SELECT DISTINCT id, title, author, size, " STATUS("r.id") " FROM ("
        "SELECT json_extract(value, '$.id') AS id, json_extract(value, '$.title') AS title,"
        " json_extract(value, '$.author') AS author,"
        " printf('%.1f MB', coalesce(json_extract(value, '$.size'), 0) / 1000000.0) AS size"
        " FROM json_each(?1)) r WHERE valid_book(r.id)", "s", json);
}

static void start_task(void (*work)(void *), const char *a, const char *b, const char *c, const char *d)
{
    Task *task = malloc(sizeof(Task));
    task->a = text_copy(a);
    task->b = text_copy(b);
    task->c = text_copy(c);
    task->d = text_copy(d);
    thread_start(work, task);
}

static void free_task(Task *task)
{
    free(task->a);
    free(task->b);
    free(task->c);
    free(task->d);
    free(task);
}

static void send_error(char *error)
{
    message_send(MESSAGE_ERROR, 0, NULL, error ? error : "The action did not work.");
    free(error);
}

static unsigned read_number(const uint8_t *data, int size)
{
    unsigned value = 0;
    while (size-- > 0) value = value << 8 | data[size];
    return value;
}

static int ends_with(const char *text, size_t size, const char *end)
{
    size_t length = strlen(end), i;
    if (size < length) return 0;
    for (i = 0; i < length; i++)
        if (tolower((unsigned char)text[size - length + i]) != end[i]) return 0;
    return 1;
}

static const char *zip_format(FILE *file)
{
    static const char *images[] = { ".jpg", ".jpeg", ".png", ".gif", ".webp" };
    uint8_t *data;
    long size, tail, at;
    unsigned names, start, length;
    int epub = 0, fiction = 0, comic = 0, i;
    fseek(file, 0, SEEK_END);
    size = ftell(file);
    tail = size < 65557 ? size : 65557;
    data = malloc((size_t)tail + 1);
    fseek(file, size - tail, SEEK_SET);
    if (tail < 22 || fread(data, 1, (size_t)tail, file) != (size_t)tail) {
        free(data);
        return NULL;
    }
    for (at = tail - 22; at >= 0 && memcmp(data + at, "PK\5\6", 4) != 0; at--) continue;
    length = at < 0 ? 0 : read_number(data + at + 12, 4);
    start = at < 0 ? 0 : read_number(data + at + 16, 4);
    free(data);
    if (length == 0 || length > 64u * 1024 * 1024 || (long)start > size - (long)length) return NULL;
    data = malloc(length);
    fseek(file, (long)start, SEEK_SET);
    names = (unsigned)fread(data, 1, length, file);
    for (start = 0; start + 46 <= names && memcmp(data + start, "PK\1\2", 4) == 0;) {
        unsigned name = read_number(data + start + 28, 2);
        const char *text = (const char *)data + start + 46;
        if (start + 46 + name > names) break;
        if (name == 22 && memcmp(text, "META-INF/container.xml", 22) == 0) epub = 1;
        if (ends_with(text, name, ".fb2")) fiction = 1;
        for (i = 0; i < 5; i++)
            if (ends_with(text, name, images[i])) comic = 1;
        start += 46 + name + read_number(data + start + 30, 2) + read_number(data + start + 32, 2);
    }
    free(data);
    return epub ? "epub" : fiction ? "fb2.zip" : comic ? "cbz" : NULL;
}

static const char *book_format(const char *path, char **error)
{
    char head[4097];
    size_t size, i;
    const char *format = NULL;
    FILE *file = file_open(path, "rb");
    if (!file) {
        *error = text_copy("The file cannot be read.");
        return NULL;
    }
    size = fread(head, 1, 4096, file);
    if (size > 4 && memcmp(head, "PK", 2) == 0) format = zip_format(file);
    fclose(file);
    if (format) return format;
    if (size >= 68 && (memcmp(head + 60, "BOOKMOBI", 8) == 0 || memcmp(head + 60, "TEXtREAd", 8) == 0)) return "mobi";
    for (i = 0; i < size; i++)
        if (head[i] == 0) head[i] = ' ';
    head[size] = 0;
    if (strstr(head, "<FictionBook")) return "fb2";
    *error = text_copy(strncmp(head, "%PDF", 4) == 0 ? "PDF files are not supported." : "This file is not a supported book.");
    return NULL;
}

static int add_book(const char *path, const char *id, const char *title, const char *author, const char *language, const char *number, char **error)
{
    const char *format = book_format(path, error);
    char *folder, *target;
    int good;
    if (!format) return 0;
    folder = book_folder(id);
    target = book_path(id, format);
    folder_create(folder);
    good = file_copy(path, target);
    if (!good) *error = text_copy("The book cannot be saved.");
    if (good && !store_run(
            PUT("book", "json_patch(json_object('schema', 1, 'format', ?3, 'title', ?4, 'author', ?5, 'language', ?6),"
                        " json_object('gutenberg_id', CAST(?7 AS INTEGER)))"),
            "sisssss", id, now_seconds(), format, title, author, language, number)) {
        *error = text_format("The book cannot be saved: %s", store_error());
        good = 0;
    }
    free(folder);
    free(target);
    return good;
}

static void import_work(void *data)
{
    Task *task = data;
    char hex[65], *id = NULL, *error = NULL, *title, *c;
    if (file_sha256(task->a, hex)) {
        id = text_format("book:sha256:%s", hex);
        title = task->a;
        for (c = task->a; *c; c++)
            if (*c == '/' || *c == '\\') title = c + 1;
        title = text_copy(title);
        c = strrchr(title, '.');
        if (c && c != title) *c = 0;
        if (add_book(task->a, id, title, "", "", NULL, &error)) message_send(MESSAGE_BOOK_ADDED, 1, id, NULL);
        else send_error(error);
        free(title);
        free(id);
    } else {
        send_error(text_copy("The file cannot be read."));
    }
    free_task(task);
}

void book_import(const char *path) { start_task(import_work, path, NULL, NULL, NULL); }

static char *incoming_file(void)
{
    char hex[17], *name, *path;
    random_hex(hex, 8);
    name = text_format("incoming-%s", hex);
    path = library_file(name);
    free(name);
    return path;
}

static int set_busy(const char *id)
{
    return store_run("INSERT INTO busy(id, percent) VALUES(?1, 0)", "s", id);
}

static void clear_busy(const char *id) { store_run("DELETE FROM busy WHERE id=?1", "s", id); }

static void download_work(void *data)
{
    Task *task = data;
    char *id = text_format("book:gutenberg:%s", task->a), *path = incoming_file(), *error = NULL;
    int good = web_download(task->b, path, &error) && add_book(path, id, task->c, task->d, "", task->a, &error);
    file_remove(path);
    clear_busy(id);
    message_send(MESSAGE_BOOK_ADDED, 0, id, NULL);
    if (!good) send_error(error);
    free(id);
    free(path);
    free_task(task);
}

void book_download(const char *number, const char *url, const char *title, const char *author)
{
    char *id = text_format("book:gutenberg:%s", number);
    if (set_busy(id)) start_task(download_work, number, url, title, author);
    free(id);
}

static void catalog_work(void *data)
{
    Task *task = data;
    char *error = NULL, *json = web_text(task->a, &error), *next;
    int number = atoi(task->b), current, good = 0;
    lock_enter(catalog_lock);
    current = number == catalog_number;
    if (json && current) {
        good = store_run(
            "INSERT OR IGNORE INTO catalog(number, title, author, language, url)"
            " SELECT json_extract(r.value, '$.id'), json_extract(r.value, '$.title'),"
            " coalesce((SELECT group_concat(json_extract(a.value, '$.name'), '; ') FROM json_each(r.value, '$.authors') a), ''),"
            " coalesce((SELECT group_concat(l.value, ', ') FROM json_each(r.value, '$.languages') l), ''),"
            " json_extract(r.value, '$.formats.\"application/epub+zip\"')"
            " FROM json_each(?1, '$.results') r"
            " WHERE json_extract(r.value, '$.formats.\"application/epub+zip\"') IS NOT NULL", "s", json);
        next = store_text("SELECT json_extract(?1, '$.next')", "s", json);
        free(catalog_next);
        catalog_next = next;
    }
    lock_leave(catalog_lock);
    if (current) {
        message_send(MESSAGE_CATALOG, good, NULL, NULL);
        if (!good) {
            send_error(error ? error : text_copy("The answer from the server is not valid."));
            error = NULL;
        }
    }
    free(error);
    free(json);
    free_task(task);
}

static void load_catalog(const char *url)
{
    char number[16];
    snprintf(number, sizeof(number), "%d", ++catalog_number);
    start_task(catalog_work, url, number, NULL, NULL);
}

void catalog_search(const char *text)
{
    char *query = text_url_encode(text);
    char *url = text_format("https://gutendex.com/books/?mime_type=application%%2Fepub%%2Bzip&search=%s", query);
    lock_enter(catalog_lock);
    free(catalog_next);
    catalog_next = NULL;
    store_run("DELETE FROM catalog", "");
    load_catalog(url);
    lock_leave(catalog_lock);
    free(query);
    free(url);
}

int catalog_more(void)
{
    int found;
    lock_enter(catalog_lock);
    found = catalog_next != NULL;
    if (found) load_catalog(catalog_next);
    lock_leave(catalog_lock);
    return found;
}

static void friend_books_work(void *data)
{
    Task *task = data;
    char *error = NULL, *json = peer_list(task->a, &error);
    if (json) message_send(MESSAGE_FRIEND_BOOKS, 0, task->a, json);
    else message_send(MESSAGE_FRIEND_ERROR, 0, task->a, error);
    free(json);
    free(error);
    free_task(task);
}

void friend_books(const char *friend_id) { start_task(friend_books_work, friend_id, NULL, NULL, NULL); }

static void show_progress(const char *id, int percent)
{
    store_run("UPDATE busy SET percent=?2 WHERE id=?1", "si", id, (int64_t)percent);
    message_send(MESSAGE_PROGRESS, percent, id, NULL);
}

static void friend_book_work(void *data)
{
    Task *task = data;
    char hex[65], *path = incoming_file(), *error = NULL;
    const char *number = strncmp(task->b, "book:gutenberg:", 15) == 0 ? task->b + 15 : NULL;
    int good = peer_fetch(task->a, task->b, path, show_progress, &error);
    if (good && !number && (!file_sha256(path, hex) || strcmp(hex, task->b + 12) != 0)) {
        error = text_copy("The book file is damaged.");
        good = 0;
    }
    good = good && add_book(path, task->b, task->c, task->d, "", number, &error);
    file_remove(path);
    clear_busy(task->b);
    message_send(MESSAGE_BOOK_ADDED, 0, task->b, NULL);
    if (!good) send_error(error);
    free(path);
    free_task(task);
}

void friend_book_get(const char *friend_id, const char *id, const char *title, const char *author)
{
    if (valid_book_id(id) && set_busy(id)) start_task(friend_book_work, friend_id, id, title, author);
}
