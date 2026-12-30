#ifndef BOOKNOTES_LIBRARY_H
#define BOOKNOTES_LIBRARY_H

#include "store.h"

#define NAME_LIMIT 40

enum { BOOK_KIND, BOOK_ID, BOOK_TITLE, BOOK_AUTHOR, BOOK_READ };
enum { NOTE_ID, NOTE_BOOK, NOTE_CFI, NOTE_QUOTE, NOTE_TEXT, NOTE_CHAPTER, NOTE_FRACTION, NOTE_TITLE, NOTE_AUTHOR,
    NOTE_IN_LIBRARY, NOTE_SHORT_QUOTE, NOTE_SHORT_TEXT, NOTE_PLACE, NOTE_DATE };
enum { FOUND_NUMBER, FOUND_URL, FOUND_TITLE, FOUND_AUTHOR, FOUND_LANGUAGE, FOUND_STATUS };
enum { REMOTE_ID, REMOTE_TITLE, REMOTE_AUTHOR, REMOTE_SIZE, REMOTE_STATUS };
enum { FRIEND_ID, FRIEND_NAME };
enum { SHARED_ID, SHARED_TITLE, SHARED_AUTHOR, SHARED_STATE };

int library_open(const char *folder);
char *library_file(const char *name);
char *book_path(const char *id, const char *format);
int valid_book_id(const char *id);

void library_books(Rows *rows, const char *search);
char *book_value(const char *id, const char *name);
void book_delete(const char *id);
void book_details(const char *id, const char *json);
void position_save(const char *id, const char *json);

void library_notes(Rows *rows, const char *book, const char *search);
int note_save(const char *id, const char *book, const char *cfi, const char *quote, const char *text, const char *chapter, double fraction);
void note_delete(const char *id);

void library_friends(Rows *rows);
char *friend_add(const char *invite);
void friend_remove(const char *id);
char *invite_link(void);
void library_shared(Rows *rows);
void book_share(const char *id, int shared);
char *shared_list(void);
char *shared_path(const char *id);

void catalog_search(const char *text);
int catalog_more(void);
void library_catalog(Rows *rows);
void library_remote(Rows *rows, const char *json);

void book_import(const char *path);
void book_download(const char *number, const char *url, const char *title, const char *author);
void friend_books(const char *friend_id);
void friend_book_get(const char *friend_id, const char *id, const char *title, const char *author);

#endif
