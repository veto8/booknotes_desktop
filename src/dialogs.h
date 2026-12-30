#ifndef BOOKNOTES_DIALOGS_H
#define BOOKNOTES_DIALOGS_H

#include "library.h"

typedef enum { NOTE_CANCEL, NOTE_SAVE, NOTE_DELETE } NoteChoice;

struct _window_t;

void dialogs_window(struct _window_t *window);
void show_message(const char *title, const char *text);
int show_question(const char *title, const char *text, const char *action);
char *show_input(const char *title, const char *text, const char *action);
void show_link(const char *title, const char *text, const char *action, const char *url);
void show_share(const char *subject, const char *text);
NoteChoice show_note(const char *source, const char *quote, const char *chapter, int existing, char **text);
char *note_share_text(const Rows *notes, const unsigned *chosen, int count);
char *quote_share_text(const char *author, const char *title, const char *chapter, const char *quote, const char *text);

#endif
