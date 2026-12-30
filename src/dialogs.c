#include <nappgui.h>
#include <osapp/osapp.h>
#include "dialogs.h"
#include "platform.h"
#include <stdlib.h>
#include <string.h>

#define FIRST_BUTTON 100
#define MAIL_LIMIT 1500

static Window *owner;
static Window *dialog;

void dialogs_window(Window *window) { owner = window; }

static void on_dialog_button(void *data, Event *event)
{
    Button *button = event_sender(event, Button);
    (void)data;
    window_stop_modal(dialog, button_get_tag(button));
}

static Layout *button_row(const char **labels, int count)
{
    Layout *row = layout_create((uint32_t)count + 1, 1);
    int i;
    layout_hexpand(row, 0);
    for (i = 0; i < count; i++) {
        Button *button = button_push();
        button_text(button, labels[i]);
        button_tag(button, (uint32_t)(FIRST_BUTTON + i));
        button_OnClick(button, listener(NULL, on_dialog_button, void));
        layout_button(row, button, (uint32_t)i + 1, 0);
        layout_hmargin(row, (uint32_t)i, 8);
    }
    return row;
}

static Label *text_label(const char *text, real32_t width)
{
    Label *label = label_create();
    label_multiline(label, TRUE);
    label_min_width(label, width);
    label_text(label, text);
    return label;
}

static Window *open_dialog(const char *title, Layout *layout)
{
    Panel *panel = panel_create();
    Window *window = window_create(ekWINDOW_TITLE | ekWINDOW_CLOSE | ekWINDOW_ESC);
    layout_margin(layout, 16);
    panel_layout(panel, layout);
    window_panel(window, panel);
    window_title(window, title);
    if (owner) {
        V2Df origin = window_get_origin(owner);
        window_origin(window, v2df(origin.x + 120, origin.y + 90));
    }
    return window;
}

static int run_dialog(Window *window)
{
    Window *before = dialog;
    uint32_t result;
    dialog = window;
    result = window_modal(window, before ? before : owner);
    dialog = before;
    return result >= FIRST_BUTTON ? (int)(result - FIRST_BUTTON) : -1;
}

static int text_dialog(const char *title, const char *text, const char **labels, int count)
{
    Layout *layout = layout_create(1, 2);
    Window *window;
    int result;
    layout_label(layout, text_label(text, 460), 0, 0);
    layout_layout(layout, button_row(labels, count), 0, 1);
    layout_vmargin(layout, 0, 16);
    window = open_dialog(title, layout);
    result = run_dialog(window);
    window_destroy(&window);
    return result;
}

void show_message(const char *title, const char *text)
{
    const char *labels[] = { "OK" };
    text_dialog(title, text, labels, 1);
}

int show_question(const char *title, const char *text, const char *action)
{
    const char *labels[2];
    labels[0] = "Cancel";
    labels[1] = action;
    return text_dialog(title, text, labels, 2) == 1;
}

void show_link(const char *title, const char *text, const char *action, const char *url)
{
    const char *labels[2];
    labels[0] = action;
    labels[1] = "Close";
    if (text_dialog(title, text, labels, 2) == 0) osapp_open_url(url);
}

char *show_input(const char *title, const char *text, const char *action)
{
    Layout *layout = layout_create(1, 3);
    Edit *edit = edit_multiline();
    const char *labels[2];
    char *result = NULL;
    Window *window;
    labels[0] = "Cancel";
    labels[1] = action;
    edit_min_width(edit, 460);
    edit_min_height(edit, 90);
    layout_label(layout, text_label(text, 460), 0, 0);
    layout_edit(layout, edit, 0, 1);
    layout_layout(layout, button_row(labels, 2), 0, 2);
    layout_vmargin(layout, 0, 8);
    layout_vmargin(layout, 1, 16);
    window = open_dialog(title, layout);
    if (run_dialog(window) == 1) result = text_copy(edit_get_text(edit));
    window_destroy(&window);
    return result;
}

static void save_text(const char *text)
{
    const char *types[] = { "txt" };
    const char *path = comwin_save_file(dialog ? dialog : owner, types, 1, NULL);
    char *target;
    FILE *file;
    size_t size = strlen(text);
    int good;
    if (!path || !*path) return;
    target = strlen(path) > 4 && strcmp(path + strlen(path) - 4, ".txt") == 0 ? text_copy(path) : text_format("%s.txt", path);
    file = file_open(target, "wb");
    good = file && fwrite(text, 1, size, file) == size;
    if (file && fclose(file) != 0) good = 0;
    if (!good) show_message("Share", "The file cannot be saved.");
    free(target);
}

void show_share(const char *subject, const char *text)
{
    const char *labels[] = { "Copy", "Save as file", "Send by e-mail", "Close" };
    int with_mail = strlen(text) <= MAIL_LIMIT, choice;
    Layout *layout = layout_create(1, 3);
    TextView *view = textview_create();
    Window *window;
    textview_size(view, s2df(520, 280));
    textview_wrap(view, TRUE);
    textview_writef(view, text);
    textview_editable(view, FALSE);
    if (!with_mail) labels[2] = "Close";
    layout_label(layout, text_label(with_mail ? "Copy the text, save it or send it." : "Copy the text or save it. It is too long for an e-mail link.", 520), 0, 0);
    layout_textview(layout, view, 0, 1);
    layout_layout(layout, button_row(labels, with_mail ? 4 : 3), 0, 2);
    layout_vmargin(layout, 0, 8);
    layout_vmargin(layout, 1, 16);
    window = open_dialog("Share", layout);
    while ((choice = run_dialog(window)) >= 0) {
        if (choice == 0) {
            textview_select(view, 0, -1);
            textview_copy(view);
        } else if (choice == 1) {
            save_text(text);
        } else if (choice == 2 && with_mail) {
            char *title = text_url_encode(subject), *body = text_url_encode(text);
            char *url = text_format("mailto:?subject=%s&body=%s", title, body);
            osapp_open_url(url);
            free(title);
            free(body);
            free(url);
        } else {
            break;
        }
    }
    window_destroy(&window);
}

NoteChoice show_note(const char *source, const char *quote, const char *chapter, int existing, char **text)
{
    const char *labels[] = { "Delete", "Share", "Cancel", "Save" };
    Layout *layout = layout_create(1, 5);
    TextView *passage = textview_create(), *remark = textview_create();
    NoteChoice result = NOTE_CANCEL;
    Window *window;
    int offset = existing ? 0 : 2, choice;
    textview_size(passage, s2df(520, 110));
    textview_wrap(passage, TRUE);
    textview_writef(passage, quote);
    textview_editable(passage, FALSE);
    textview_size(remark, s2df(520, 150));
    textview_wrap(remark, TRUE);
    textview_editable(remark, TRUE);
    if (**text) textview_writef(remark, *text);
    layout_label(layout, text_label(source, 520), 0, 0);
    layout_textview(layout, passage, 0, 1);
    layout_label(layout, text_label("Your remark (optional)", 520), 0, 2);
    layout_textview(layout, remark, 0, 3);
    layout_layout(layout, button_row(labels + offset, 4 - offset), 0, 4);
    layout_vmargin(layout, 0, 8);
    layout_vmargin(layout, 1, 12);
    layout_vmargin(layout, 2, 4);
    layout_vmargin(layout, 3, 16);
    window = open_dialog(existing ? "Note" : "New note", layout);
    while ((choice = run_dialog(window)) >= 0) {
        choice += offset;
        if (choice == 0 && show_question("Delete this note?", "This cannot be undone.", "Delete")) {
            result = NOTE_DELETE;
            break;
        }
        if (choice == 1) {
            char *written = text_copy(textview_get_text(remark)), *shared;
            text_trim(written);
            shared = quote_share_text("", source, chapter, quote, written);
            show_share(source, shared);
            free(written);
            free(shared);
        }
        if (choice == 2) break;
        if (choice == 3) {
            free(*text);
            *text = text_copy(textview_get_text(remark));
            text_trim(*text);
            result = NOTE_SAVE;
            break;
        }
    }
    window_destroy(&window);
    return result;
}

static char *join(char *first, const char *between, char *second)
{
    char *text;
    if (!*first || !*second) between = "";
    text = text_format("%s%s%s", first, between, second);
    free(first);
    free(second);
    return text;
}

static char *source_text(const char *author, const char *title)
{
    return *author ? text_format("%s: %s", author, title) : text_copy(title);
}

static char *note_body(const char *chapter, const char *quote, const char *text)
{
    char *body = join(text_copy(chapter), "\n", text_format("\xE2\x80\x9C%s\xE2\x80\x9D", quote));
    return join(body, "\n", text_copy(text));
}

char *quote_share_text(const char *author, const char *title, const char *chapter, const char *quote, const char *text)
{
    return join(note_body(chapter, quote, text), "\n\n", source_text(author, title));
}

char *note_share_text(const Rows *notes, const unsigned *chosen, int count)
{
    char *text = text_copy("");
    const char *book = NULL;
    int i;
    for (i = 0; i < count; i++) {
        int row = chosen ? (int)chosen[i] : i;
        const char *next = rows_text(notes, row, NOTE_BOOK);
        if (!book || strcmp(book, next) != 0) {
            text = join(text, "\n\n==========\n\n", source_text(rows_text(notes, row, NOTE_AUTHOR), rows_text(notes, row, NOTE_TITLE)));
            text = join(text, "\n\n", note_body(rows_text(notes, row, NOTE_CHAPTER), rows_text(notes, row, NOTE_QUOTE), rows_text(notes, row, NOTE_TEXT)));
        } else {
            text = join(text, "\n\n---\n\n", note_body(rows_text(notes, row, NOTE_CHAPTER), rows_text(notes, row, NOTE_QUOTE), rows_text(notes, row, NOTE_TEXT)));
        }
        book = next;
    }
    return text;
}
