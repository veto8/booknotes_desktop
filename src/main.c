#include <nappgui.h>
#include <osapp/osapp.h>
#include "dialogs.h"
#include "library.h"
#include "messages.h"
#include "peer.h"
#include "platform.h"
#include "server.h"
#include "third_party/qrcodegen.h"
#include "web.h"
#include <stdlib.h>
#include <string.h>

#define VERSION "0.1.0"
#define PROJECT_PAGE "https://github.com/veto8/booknotes_desktop"
#define SMALLEST_TEXT 60
#define LARGEST_TEXT 250
#define ACTION_LIMIT 64

typedef enum { SCREEN_LIBRARY, SCREEN_NOTES, SCREEN_CATALOG, SCREEN_FRIENDS, SCREEN_SHARE, SCREEN_REMOTE, SCREEN_READER } Screen;

typedef void (*Action)(void);

typedef struct _table_t Table;
struct _table_t {
    TableView *view;
    Rows rows;
    int columns[5];
    Action open;
    uint32_t last_row;
    int64_t last_click;
};

typedef struct _app_t App;
struct _app_t {
    Window *window;
    Panel *content, *drawer;
    Layout *main, *body;
    Label *title, *status, *book_title, *size_label, *notes_title, *share_status, *remote_status;
    Edit *book_search, *note_search, *catalog_search, *share_name, *invite;
    Button *sharing;
    PopUp *theme;
    ListBox *chapters;
    WebView *page;
    ImageView *code;
    Table books, notes, catalog, friends, shared, remote;
    Rows contents;
    Screen screen;
    bool_t drawer_open, settings_open, choosing_chapter;
    char *book_query, *note_query, *book, *notes_book, *start, *chapter, *friend_id, *friend_name, *remote_json;
    double fraction;
    int text_size, peer_status;
    Action actions[ACTION_LIMIT];
    uint32_t action_count;
};

static App *app;
static const char *themes[] = { "light", "sepia", "dark" };

static void replace(char **place, const char *text)
{
    char *copy = text ? text_copy(text) : NULL;
    free(*place);
    *place = copy;
}

static void set_status(const char *text) { label_text(app->status, text); }

static void on_button(App *data, Event *event)
{
    Button *button = event_sender(event, Button);
    (void)data;
    app->actions[button_get_tag(button)]();
}

static Button *action_button(const char *text, Action action)
{
    Button *button = button_push();
    app->actions[app->action_count] = action;
    button_text(button, text);
    button_tag(button, app->action_count++);
    button_OnClick(button, listener(app, on_button, App));
    return button;
}

static Label *plain_label(const char *text, real32_t width)
{
    Label *label = label_create();
    if (width > 0) {
        label_multiline(label, TRUE);
        label_min_width(label, width);
    }
    label_text(label, text);
    return label;
}

static Label *head_label(const char *text, real32_t size, real32_t width)
{
    Label *label = plain_label(text, width);
    Font *font = font_system(size, ekFBOLD);
    label_font(label, font);
    font_destroy(&font);
    return label;
}

static int selected_row(const Table *table)
{
    const ArrSt(uint32_t) *selected = tableview_selected(table->view);
    uint32_t row;
    if (arrst_size(selected, uint32_t) == 0) return -1;
    row = *arrst_get_const(selected, 0, uint32_t);
    return (int)row < table->rows.count ? (int)row : -1;
}

static int require_row(const Table *table, const char *text)
{
    int row = selected_row(table);
    if (row < 0) show_message("Booknotes", text);
    return row;
}

static unsigned *selected_rows(const Table *table, int *count)
{
    const ArrSt(uint32_t) *selected = tableview_selected(table->view);
    uint32_t size = arrst_size(selected, uint32_t), i;
    unsigned *rows = malloc((size + 1) * sizeof(unsigned));
    *count = 0;
    for (i = 0; i < (uint32_t)table->rows.count; i++) {
        uint32_t n;
        for (n = 0; n < size; n++) {
            if (*arrst_get_const(selected, n, uint32_t) == i) {
                rows[(*count)++] = i;
                break;
            }
        }
    }
    return rows;
}

static void on_table_data(Table *table, Event *event)
{
    if (event_type(event) == ekGUI_EVENT_TBL_NROWS) {
        *event_result(event, uint32_t) = (uint32_t)table->rows.count;
    } else if (event_type(event) == ekGUI_EVENT_TBL_CELL) {
        const EvTbPos *place = event_params(event, EvTbPos);
        EvTbCell *cell = event_result(event, EvTbCell);
        cell->text = rows_text(&table->rows, (int)place->row, table->columns[place->col]);
    }
}

static void on_table_click(Table *table, Event *event)
{
    const EvTbRow *row = event_params(event, EvTbRow);
    int64_t now = now_ms();
    int again = row->row == table->last_row && now - table->last_click < 450;
    table->last_row = row->row;
    table->last_click = again ? 0 : now;
    if (again && table->open && (int)row->row < table->rows.count) {
        tableview_deselect_all(table->view);
        tableview_select(table->view, &row->row, 1);
        table->open();
    }
}

static TableView *create_table(Table *table, const char **titles, const int *columns, const real32_t *widths, int count, bool_t several, Action open)
{
    int i;
    table->view = tableview_create();
    table->open = open;
    tableview_size(table->view, s2df(700, 420));
    tableview_OnData(table->view, listener(table, on_table_data, Table));
    tableview_OnRowClick(table->view, listener(table, on_table_click, Table));
    for (i = 0; i < count; i++) {
        uint32_t column = tableview_new_column_text(table->view);
        table->columns[i] = columns[i];
        tableview_header_title(table->view, column, titles[i]);
        tableview_column_width(table->view, column, widths[i]);
    }
    tableview_header_resizable(table->view, TRUE);
    tableview_multisel(table->view, several, FALSE);
    return table->view;
}

static void show_rows(Table *table, Rows rows, bool_t keep)
{
    int row = keep ? selected_row(table) : -1;
    uint32_t selected = (uint32_t)row;
    rows_free(&table->rows);
    table->rows = rows;
    tableview_deselect_all(table->view);
    tableview_update(table->view);
    if (row >= 0 && row < rows.count) tableview_select(table->view, &selected, 1);
}

static void load_books(void)
{
    Rows rows;
    library_books(&rows, app->book_query);
    show_rows(&app->books, rows, FALSE);
}

static void load_notes(void)
{
    Rows rows;
    library_notes(&rows, app->notes_book ? app->notes_book : "", app->note_query);
    show_rows(&app->notes, rows, FALSE);
}

static void load_catalog(void)
{
    Rows rows;
    library_catalog(&rows);
    show_rows(&app->catalog, rows, TRUE);
}

static void load_friends(void)
{
    Rows rows;
    library_friends(&rows);
    show_rows(&app->friends, rows, FALSE);
}

static void load_shared(void)
{
    Rows rows;
    library_shared(&rows);
    show_rows(&app->shared, rows, TRUE);
}

static void load_remote(void)
{
    Rows rows;
    library_remote(&rows, app->remote_json ? app->remote_json : "[]");
    show_rows(&app->remote, rows, TRUE);
}

static void update_window(void)
{
    layout_show_col(app->body, 0, app->drawer_open);
    layout_show_col(app->body, 2, app->settings_open);
    window_update(app->window);
}

static void go(Screen screen)
{
    static const char *titles[] = { "Library", "My notes", "Free books (Gutenberg)", "Friends", "Share my library", "", "" };
    bool_t reading = screen == SCREEN_READER || (screen == SCREEN_NOTES && app->book && app->notes_book);
    app->screen = screen;
    if (screen == SCREEN_REMOTE) label_text(app->title, app->friend_name);
    else if (screen == SCREEN_READER) label_text(app->title, "Booknotes");
    else label_text(app->title, titles[screen]);
    if (screen == SCREEN_LIBRARY) load_books();
    if (screen == SCREEN_NOTES) load_notes();
    if (screen == SCREEN_CATALOG) load_catalog();
    if (screen == SCREEN_FRIENDS) load_friends();
    if (screen == SCREEN_SHARE) load_shared();
    set_status("");
    panel_visible_layout(app->content, (uint32_t)screen);
    panel_update(app->content);
    panel_visible_layout(app->drawer, reading ? 1 : 0);
    panel_update(app->drawer);
    update_window();
}

static void send_value(const char *name, const char *json)
{
    char *command = store_text("SELECT json_object('name', ?1, 'value', json(?2))", "ss", name, json);
    if (command) server_command(command);
    free(command);
}

static void send_text(const char *name, const char *text)
{
    char *command = store_text("SELECT json_object('name', ?1, 'value', ?2)", "ss", name, text);
    if (command) server_command(command);
    free(command);
}

static void close_book(void)
{
    if (!app->book) return;
    server_close();
    webview_navigate(app->page, "about:blank");
    replace(&app->book, NULL);
    rows_free(&app->contents);
    listbox_clear(app->chapters);
}

static void open_book(const char *id, const char *cfi)
{
    char *format = book_value(id, "format"), *path = book_path(id, format), *title, *address;
    if (!file_exists(path)) {
        show_message("Booknotes", "The book file was not found.");
    } else {
        char *next = text_copy(id), *start = text_copy(cfi);
        close_book();
        replace(&app->book, next);
        replace(&app->start, start);
        replace(&app->chapter, "");
        app->fraction = 0;
        title = book_value(next, "title");
        label_text(app->book_title, title);
        go(SCREEN_READER);
        address = server_open(path);
        webview_navigate(app->page, address);
        free(title);
        free(address);
        free(next);
        free(start);
    }
    free(format);
    free(path);
}

static void open_remote(const char *id, const char *name)
{
    replace(&app->friend_id, id);
    replace(&app->friend_name, name);
    replace(&app->remote_json, NULL);
    load_remote();
    go(SCREEN_REMOTE);
    label_text(app->remote_status, "Connecting\xE2\x80\xA6");
    friend_books(app->friend_id);
}

static void action_library(void)
{
    close_book();
    go(SCREEN_LIBRARY);
}

static void action_open_book(void)
{
    int row = require_row(&app->books, "Choose a book in the list first.");
    char *id, *name;
    if (row < 0) return;
    id = text_copy(rows_text(&app->books.rows, row, BOOK_ID));
    name = text_copy(rows_text(&app->books.rows, row, BOOK_TITLE));
    if (strcmp(rows_text(&app->books.rows, row, BOOK_KIND), "friend") == 0) open_remote(id, name);
    else open_book(id, "");
    free(id);
    free(name);
}

static void action_open_file(void)
{
    const char *types[] = { "epub", "mobi", "azw3", "azw", "fb2", "fbz", "cbz", "zip" };
    const char *path = comwin_open_file(app->window, types, 8, NULL);
    if (!path || !*path) return;
    set_status("Opening the file\xE2\x80\xA6");
    book_import(path);
}

static void action_delete_book(void)
{
    int row = require_row(&app->books, "Choose a book in the list first.");
    char *text;
    if (row < 0) return;
    if (strcmp(rows_text(&app->books.rows, row, BOOK_KIND), "friend") == 0) {
        show_message("Booknotes", "This is a friend. You can remove friends in the Friends list.");
        return;
    }
    text = text_format("\xE2\x80\x9C%s\xE2\x80\x9D will be deleted. Its notes stay in My notes.", rows_text(&app->books.rows, row, BOOK_TITLE));
    if (show_question("Delete book?", text, "Delete")) {
        book_delete(rows_text(&app->books.rows, row, BOOK_ID));
        load_books();
    }
    free(text);
}

static void action_all_notes(void)
{
    close_book();
    replace(&app->notes_book, NULL);
    label_text(app->notes_title, "All notes of all books");
    go(SCREEN_NOTES);
}

static void action_book_notes(void)
{
    char *title, *text;
    if (!app->book) return;
    replace(&app->notes_book, app->book);
    title = book_value(app->book, "title");
    text = text_format("Notes in \xE2\x80\x9C%s\xE2\x80\x9D", title);
    label_text(app->notes_title, text);
    free(title);
    free(text);
    go(SCREEN_NOTES);
}

static void action_back_to_book(void)
{
    if (app->book) go(SCREEN_READER);
}

static void edit_note(int row)
{
    const Rows *rows = &app->notes.rows;
    char *text = text_copy(rows_text(rows, row, NOTE_TEXT));
    char *cfi = text_copy(rows_text(rows, row, NOTE_CFI));
    NoteChoice choice = show_note(rows_text(rows, row, NOTE_TITLE), rows_text(rows, row, NOTE_QUOTE), rows_text(rows, row, NOTE_CHAPTER), 1, &text);
    if (choice == NOTE_SAVE) {
        if (!note_save(rows_text(rows, row, NOTE_ID), rows_text(rows, row, NOTE_BOOK), cfi, rows_text(rows, row, NOTE_QUOTE), text,
                rows_text(rows, row, NOTE_CHAPTER), atof(rows_text(rows, row, NOTE_FRACTION))))
            show_message("Booknotes", "The note could not be saved.");
    }
    if (choice == NOTE_DELETE) {
        int i, others = 0;
        for (i = 0; i < rows->count; i++)
            if (i != row && strcmp(rows_text(rows, i, NOTE_CFI), cfi) == 0) others = 1;
        note_delete(rows_text(rows, row, NOTE_ID));
        if (app->book && !others && strcmp(app->book, rows_text(rows, row, NOTE_BOOK)) == 0) send_text("removeNote", cfi);
    }
    if (choice != NOTE_CANCEL) load_notes();
    free(text);
    free(cfi);
}

static void action_edit_note(void)
{
    int row = require_row(&app->notes, "Choose a note in the list first.");
    if (row >= 0) edit_note(row);
}

static void action_open_note(void)
{
    int row = require_row(&app->notes, "Choose a note in the list first.");
    char *book, *cfi;
    if (row < 0) return;
    if (strcmp(rows_text(&app->notes.rows, row, NOTE_IN_LIBRARY), "1") != 0) {
        edit_note(row);
        return;
    }
    book = text_copy(rows_text(&app->notes.rows, row, NOTE_BOOK));
    cfi = text_copy(rows_text(&app->notes.rows, row, NOTE_CFI));
    if (app->book && strcmp(app->book, book) == 0) {
        go(SCREEN_READER);
        send_text("goTo", cfi);
    } else {
        open_book(book, cfi);
    }
    free(book);
    free(cfi);
}

static void share_notes(const unsigned *chosen, int count)
{
    char *text;
    if (count == 0) {
        show_message("Booknotes", "There are no notes to share.");
        return;
    }
    text = note_share_text(&app->notes.rows, chosen, count);
    show_share("My notes", text);
    free(text);
}

static void action_share_notes(void)
{
    int count;
    unsigned *chosen = selected_rows(&app->notes, &count);
    if (count == 0) show_message("Booknotes", "Choose notes in the list first. Hold Ctrl to choose several.");
    else share_notes(chosen, count);
    free(chosen);
}

static void action_share_all_notes(void) { share_notes(NULL, app->notes.rows.count); }

static void action_delete_notes(void)
{
    int count, i;
    unsigned *chosen = selected_rows(&app->notes, &count);
    char *title = count == 1 ? text_copy("Delete this note?") : text_format("Delete %d notes?", count);
    if (count == 0) {
        show_message("Booknotes", "Choose notes in the list first. Hold Ctrl to choose several.");
    } else if (show_question(title, "This cannot be undone.", "Delete")) {
        for (i = 0; i < count; i++) {
            note_delete(rows_text(&app->notes.rows, (int)chosen[i], NOTE_ID));
            if (app->book && strcmp(app->book, rows_text(&app->notes.rows, (int)chosen[i], NOTE_BOOK)) == 0)
                send_text("removeNote", rows_text(&app->notes.rows, (int)chosen[i], NOTE_CFI));
        }
        load_notes();
    }
    free(title);
    free(chosen);
}

static void action_catalog(void) { go(SCREEN_CATALOG); }

static void action_search_catalog(void)
{
    char *text = text_copy(edit_get_text(app->catalog_search));
    text_trim(text);
    if (*text) {
        catalog_search(text);
        load_catalog();
        set_status("Searching\xE2\x80\xA6");
    }
    free(text);
}

static void action_more_catalog(void) { set_status(catalog_more() ? "Searching\xE2\x80\xA6" : "There are no more books for this search."); }

static void action_get_found(void)
{
    int row = require_row(&app->catalog, "Choose a book in the list first.");
    const Rows *rows = &app->catalog.rows;
    if (row < 0 || *rows_text(rows, row, FOUND_STATUS)) return;
    book_download(rows_text(rows, row, FOUND_NUMBER), rows_text(rows, row, FOUND_URL), rows_text(rows, row, FOUND_TITLE), rows_text(rows, row, FOUND_AUTHOR));
    load_catalog();
}

static void action_friends(void) { go(SCREEN_FRIENDS); }

static void add_friend(const char *invite)
{
    char *name = friend_add(invite), *text;
    if (!name) {
        show_message("Booknotes", "This is not a Booknotes invite.");
        return;
    }
    text = text_format("%s was added to your friends. You can now find the name in the library search.", name);
    load_friends();
    show_message("Friends", text);
    free(text);
    free(name);
}

static void action_add_friend(void)
{
    char *text = show_input("Add friend", "Paste the invite from your friend here.", "Add");
    if (text && *text) add_friend(text);
    free(text);
}

static void action_open_friend(void)
{
    int row = require_row(&app->friends, "Choose a friend in the list first.");
    char *id, *name;
    if (row < 0) return;
    id = text_copy(rows_text(&app->friends.rows, row, FRIEND_ID));
    name = text_copy(rows_text(&app->friends.rows, row, FRIEND_NAME));
    open_remote(id, name);
    free(id);
    free(name);
}

static void action_remove_friend(void)
{
    int row = require_row(&app->friends, "Choose a friend in the list first.");
    char *text;
    if (row < 0) return;
    text = text_format("%s will be removed from your friends.", rows_text(&app->friends.rows, row, FRIEND_NAME));
    if (show_question("Remove friend?", text, "Remove")) {
        friend_remove(rows_text(&app->friends.rows, row, FRIEND_ID));
        load_friends();
    }
    free(text);
}

static void action_get_remote(void)
{
    int row = require_row(&app->remote, "Choose a book in the list first.");
    const Rows *rows = &app->remote.rows;
    if (row < 0 || *rows_text(rows, row, REMOTE_STATUS)) return;
    friend_book_get(app->friend_id, rows_text(rows, row, REMOTE_ID), rows_text(rows, row, REMOTE_TITLE), rows_text(rows, row, REMOTE_AUTHOR));
    load_remote();
}

static void action_reload_remote(void)
{
    if (!app->friend_id) return;
    label_text(app->remote_status, "Connecting\xE2\x80\xA6");
    friend_books(app->friend_id);
}

static bool_t is_sharing(void) { return button_get_state(app->sharing) == ekGUI_ON; }

static Image *code_image(const char *text)
{
    static uint8_t code[qrcodegen_BUFFER_LEN_MAX], work[qrcodegen_BUFFER_LEN_MAX];
    const int scale = 5, border = 4;
    byte_t *pixels;
    Image *image;
    int size, width, x, y;
    if (!qrcodegen_encodeText(text, work, code, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN, qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) return NULL;
    size = qrcodegen_getSize(code);
    width = (size + border * 2) * scale;
    pixels = malloc((size_t)width * (size_t)width);
    for (y = 0; y < width; y++)
        for (x = 0; x < width; x++)
            pixels[y * width + x] = qrcodegen_getModule(code, x / scale - border, y / scale - border) ? 0 : 255;
    image = image_from_pixels((uint32_t)width, (uint32_t)width, ekGRAY8, pixels, NULL, 0);
    free(pixels);
    return image;
}

static void show_sharing(void)
{
    char *link = is_sharing() ? invite_link() : NULL;
    Image *image = link ? code_image(link) : NULL;
    const char *text = "Off. Nobody can see your books.";
    if (is_sharing()) {
        text = "Connecting\xE2\x80\xA6";
        if (app->peer_status == PEER_READY) text = "On. Friends can get books while Booknotes is open.";
        if (app->peer_status == PEER_NO_CONNECTION) text = "No internet connection.";
        if (app->peer_status == PEER_FAILED) text = "Sharing could not be started on this computer.";
    }
    label_text(app->share_status, text);
    edit_text(app->invite, link ? link : "");
    imageview_image(app->code, image);
    if (image) image_destroy(&image);
    free(link);
}

static void action_share_library(void)
{
    go(SCREEN_SHARE);
    show_sharing();
}

static void save_share_name(void)
{
    char *name = text_copy(edit_get_text(app->share_name));
    text_trim(name);
    text_limit(name, NAME_LIMIT);
    setting_set("share_name", name);
    free(name);
}

static void on_share_name(App *data, Event *event)
{
    (void)data;
    (void)event;
    save_share_name();
    show_sharing();
}

static void on_sharing(App *data, Event *event)
{
    char *name;
    (void)data;
    (void)event;
    save_share_name();
    name = setting_get("share_name", "");
    if (is_sharing() && !*name) {
        button_state(app->sharing, ekGUI_OFF);
        show_message("Share my library", "Enter your name first. Friends find your library with this name.");
    }
    free(name);
    setting_set("sharing", is_sharing() ? "1" : "0");
    if (is_sharing()) peer_share();
    show_sharing();
}

static void action_send_invite(void)
{
    char *link = is_sharing() ? invite_link() : NULL, *name, *text;
    if (!link) {
        show_message("Share my library", "Enter your name and switch sharing on first.");
        return;
    }
    name = setting_get("share_name", "");
    text = text_format("%s shares books with you in Booknotes. Open Friends, choose the invite field and paste this message:\n\n%s", name, link);
    show_share("Booknotes invite", text);
    free(name);
    free(text);
    free(link);
}

static void change_shared(int shared)
{
    int count, i;
    unsigned *chosen = selected_rows(&app->shared, &count);
    if (count == 0) show_message("Share my library", "Choose books in the list first. Hold Ctrl to choose several.");
    for (i = 0; i < count; i++) book_share(rows_text(&app->shared.rows, (int)chosen[i], SHARED_ID), shared);
    free(chosen);
    load_shared();
}

static void action_share_books(void) { change_shared(1); }
static void action_unshare_books(void) { change_shared(0); }

static void share_every_book(int shared)
{
    int i;
    for (i = 0; i < app->shared.rows.count; i++) book_share(rows_text(&app->shared.rows, i, SHARED_ID), shared);
    load_shared();
}

static void action_share_every(void) { share_every_book(1); }
static void action_share_none(void) { share_every_book(0); }

static void action_note(void) { send_text("selection", "note"); }
static void action_quote(void) { send_text("selection", "quote"); }
static void action_previous(void) { send_value("turn", "false"); }
static void action_next(void) { send_value("turn", "true"); }

static void action_drawer(void)
{
    app->drawer_open = !app->drawer_open;
    update_window();
}

static void action_settings(void)
{
    app->settings_open = !app->settings_open;
    update_window();
}

static char *style_json(void)
{
    return store_text("SELECT json_object('fontSize', ?1, 'theme', ?2)", "is", (int64_t)app->text_size, themes[popup_get_selected(app->theme)]);
}

static void change_style(void)
{
    char *style = style_json(), *text = text_format("%d %%", app->text_size);
    label_text(app->size_label, text);
    free(text);
    text = text_format("%d", app->text_size);
    setting_set("text_size", text);
    setting_set("theme", themes[popup_get_selected(app->theme)]);
    if (app->book) send_value("setStyle", style);
    free(text);
    free(style);
}

static void change_size(int step)
{
    int size = app->text_size + step;
    if (size < SMALLEST_TEXT || size > LARGEST_TEXT) return;
    app->text_size = size;
    change_style();
}

static void action_smaller(void) { change_size(-10); }
static void action_larger(void) { change_size(10); }

static void on_theme(App *data, Event *event)
{
    (void)data;
    (void)event;
    change_style();
}

static void action_help(void)
{
    show_message("Help",
        "Turn pages: arrow keys, mouse wheel, or click the left or right side of the page.\n\n"
        "Chapters and notes: open the Menu at the top left.\n\n"
        "Text size and colors: open Settings at the top right.\n\n"
        "Write a note: select text with the mouse, then press Note.\n\n"
        "See all notes: Menu, My notes. Hold Ctrl to choose several notes to share or delete.\n\n"
        "Share a passage: select the text, then press Share quote.\n\n"
        "Share books: Menu, Share my library. Add friends with their invite, then search for their name in the library.");
}

static void action_about(void)
{
    show_link("About Booknotes",
        "Booknotes " VERSION "\n\nRead books, mark passages, write notes and share them. No account, no AI, no ads.\n\n"
        "Free software under the GPL 3 license. The book pages are shown with foliate-js (MIT). Sharing uses iroh (MIT or Apache 2.0). "
        "The window is made with NAppGUI (MIT), the QR code with the QR Code generator library by Project Nayuki (MIT).",
        "Project page", PROJECT_PAGE);
}

static void action_contact(void)
{
    show_link("Contact", "Do you have a question, an idea or a problem? Write to us on the project page.", "Write to us", PROJECT_PAGE "/issues");
}

static void on_book_search(App *data, Event *event)
{
    (void)data;
    replace(&app->book_query, event_params(event, EvText)->text);
    text_trim(app->book_query);
    load_books();
}

static void on_note_search(App *data, Event *event)
{
    (void)data;
    replace(&app->note_query, event_params(event, EvText)->text);
    text_trim(app->note_query);
    load_notes();
}

static void on_chapter(App *data, Event *event)
{
    const EvButton *choice = event_params(event, EvButton);
    const char *target = rows_text(&app->contents, (int)choice->index, 1);
    (void)data;
    if (app->choosing_chapter || !*target) return;
    if (app->screen != SCREEN_READER) go(SCREEN_READER);
    send_text("goTo", target);
}

static void page_ready(void)
{
    char *format = book_value(app->book, "format"), *style = style_json(), *position = text_format("position:%s", app->book), *command;
    char *file = strcmp(format, "epub") == 0 ? text_copy("../book") : text_format("../book.%s", format);
    char *cfi = *app->start ? text_copy(app->start)
        : store_text("SELECT json_extract(doc, '$.cfi') FROM documents WHERE _id=?1 AND deleted=0", "s", position);
    command = store_text(
        "SELECT json_object('name', 'open', 'value', json_object('file', ?1, 'cfi', coalesce(?2, ''), 'style', json(?3),"
        " 'notes', (SELECT json_group_array(cfi) FROM (SELECT DISTINCT json_extract(doc, '$.cfi') AS cfi FROM documents"
        " WHERE type='book_note' AND deleted=0 AND json_extract(doc, '$.book')=?4))))",
        "ssss", file, cfi, style, app->book);
    if (command) server_command(command);
    free(format);
    free(style);
    free(position);
    free(file);
    free(cfi);
    free(command);
}

static void page_contents(const char *json)
{
    int i;
    rows_free(&app->contents);
    store_query(&app->contents,
        "SELECT json_extract(value, '$.label'), json_extract(value, '$.href'), json_extract(value, '$.level') FROM json_each(?1)", "s", json);
    listbox_clear(app->chapters);
    for (i = 0; i < app->contents.count; i++) {
        char *text = text_format("%*s%s", atoi(rows_text(&app->contents, i, 2)) * 4, "", rows_text(&app->contents, i, 0));
        listbox_add_elem(app->chapters, text, NULL);
        free(text);
    }
}

static void page_moved(const char *json)
{
    char *chapter = store_text("SELECT json_extract(?1, '$.chapter')", "s", json);
    char *fraction = store_text("SELECT json_extract(?1, '$.fraction')", "s", json), *text;
    int i;
    position_save(app->book, json);
    app->fraction = fraction ? atof(fraction) : 0;
    if (strcmp(app->chapter, chapter ? chapter : "") != 0) {
        replace(&app->chapter, chapter ? chapter : "");
        app->choosing_chapter = TRUE;
        for (i = 0; i < app->contents.count; i++) {
            if (strcmp(rows_text(&app->contents, i, 0), app->chapter) == 0) {
                listbox_select(app->chapters, (uint32_t)i, TRUE);
                break;
            }
        }
        app->choosing_chapter = FALSE;
    }
    text = text_format("%d %%%s%s", (int)(app->fraction * 100 + 0.5), *app->chapter ? "   " : "", app->chapter);
    if (app->screen == SCREEN_READER) set_status(text);
    free(text);
    free(chapter);
    free(fraction);
}

static int find_note(Rows *rows, const char *cfi)
{
    int i;
    library_notes(rows, app->book, "");
    for (i = 0; i < rows->count; i++)
        if (strcmp(rows_text(rows, i, NOTE_CFI), cfi) == 0) return i;
    return -1;
}

static void page_note(const char *cfi, const char *quote)
{
    Rows rows;
    int row = find_note(&rows, cfi), others = 0, i;
    char *book = text_copy(app->book), *title = book_value(app->book, "title");
    char *text = text_copy(rows_text(&rows, row, NOTE_TEXT));
    char *chapter = text_copy(row >= 0 ? rows_text(&rows, row, NOTE_CHAPTER) : app->chapter);
    double fraction = row >= 0 ? atof(rows_text(&rows, row, NOTE_FRACTION)) : app->fraction;
    if (row >= 0) quote = rows_text(&rows, row, NOTE_QUOTE);
    if (row >= 0 || *quote) {
        NoteChoice choice = show_note(title, quote, chapter, row >= 0, &text);
        if (choice == NOTE_SAVE) {
            if (note_save(rows_text(&rows, row, NOTE_ID), book, cfi, quote, text, chapter, fraction)) send_text("addNote", cfi);
            else show_message("Booknotes", "The note could not be saved.");
        }
        if (choice == NOTE_DELETE) {
            for (i = 0; i < rows.count; i++)
                if (i != row && strcmp(rows_text(&rows, i, NOTE_CFI), cfi) == 0) others = 1;
            note_delete(rows_text(&rows, row, NOTE_ID));
            if (!others) send_text("removeNote", cfi);
        }
    }
    rows_free(&rows);
    free(book);
    free(title);
    free(text);
    free(chapter);
}

static void page_selection(const char *json)
{
    char *mode = store_text("SELECT json_extract(?1, '$.mode')", "s", json);
    char *cfi = store_text("SELECT json_extract(?1, '$.cfi')", "s", json);
    char *text = store_text("SELECT json_extract(?1, '$.text')", "s", json);
    if (!mode || !text || !*text) {
        show_message("Booknotes", "Select text on the page with the mouse first.");
    } else if (strcmp(mode, "quote") == 0) {
        char *author = book_value(app->book, "author"), *title = book_value(app->book, "title");
        char *shared = quote_share_text(author, title, "", text, "");
        show_share(title, shared);
        free(author);
        free(title);
        free(shared);
    } else if (cfi && *cfi) {
        page_note(cfi, text);
    }
    free(mode);
    free(cfi);
    free(text);
}

static void page_event(int session, const char *name, const char *text)
{
    if (!app->book || session != server_session()) return;
    if (strcmp(name, "ready") == 0) page_ready();
    else if (strcmp(name, "opened") == 0) page_contents(text);
    else if (strcmp(name, "relocated") == 0) page_moved(text);
    else if (strcmp(name, "showMenu") == 0) action_drawer();
    else if (strcmp(name, "noteTapped") == 0) page_note(text, "");
    else if (strcmp(name, "selection") == 0) page_selection(text);
    else if (strcmp(name, "details") == 0) {
        char *title;
        book_details(app->book, text);
        title = book_value(app->book, "title");
        label_text(app->book_title, title);
        free(title);
    } else if (strcmp(name, "openLink") == 0) {
        if (strncmp(text, "https://", 8) == 0 || strncmp(text, "http://", 7) == 0 || strncmp(text, "mailto:", 7) == 0) osapp_open_url(text);
    } else if (strcmp(name, "failed") == 0) {
        char *message = text_copy(text);
        action_library();
        show_message("The book cannot be opened", message);
        free(message);
    }
}

static void book_added(const char *id, bool_t open)
{
    if (app->screen == SCREEN_LIBRARY) load_books();
    if (app->screen == SCREEN_CATALOG) load_catalog();
    if (app->screen == SCREEN_REMOTE) load_remote();
    if (app->screen == SCREEN_SHARE) load_shared();
    if (app->screen != SCREEN_READER) set_status("");
    if (open) open_book(id, "");
}

static void handle_message(const Message *message)
{
    switch (message->kind) {
    case MESSAGE_PAGE:
        page_event(message->number, message->name, message->text);
        break;
    case MESSAGE_ERROR:
        if (app->screen != SCREEN_READER) set_status("");
        show_message("Booknotes", message->text);
        break;
    case MESSAGE_BOOK_ADDED:
        book_added(message->name, message->number != 0);
        break;
    case MESSAGE_PROGRESS:
        if (app->screen == SCREEN_REMOTE) load_remote();
        break;
    case MESSAGE_CATALOG:
        if (app->screen == SCREEN_CATALOG) {
            load_catalog();
            set_status(message->number && app->catalog.rows.count == 0 ? "No books found." : "");
        }
        break;
    case MESSAGE_FRIEND_BOOKS:
        if (app->friend_id && strcmp(app->friend_id, message->name) == 0) {
            replace(&app->remote_json, message->text);
            load_remote();
            label_text(app->remote_status, app->remote.rows.count ? "Choose a book and press Get." : "No books are shared yet.");
        }
        break;
    case MESSAGE_FRIEND_ERROR:
        if (app->friend_id && strcmp(app->friend_id, message->name) == 0) label_text(app->remote_status, message->text);
        break;
    case MESSAGE_SHARING:
        app->peer_status = message->number;
        show_sharing();
        break;
    }
}

static Layout *button_line(Button **buttons, uint32_t count)
{
    Layout *line = layout_create(count + 1, 1);
    uint32_t i;
    for (i = 0; i < count; i++) {
        layout_button(line, buttons[i], i, 0);
        layout_hmargin(line, i, 8);
    }
    layout_hexpand(line, count);
    return line;
}

static Edit *search_edit(const char *text)
{
    Edit *edit = edit_create();
    edit_phtext(edit, text);
    return edit;
}

static Layout *screen_layout(Layout *top, TableView *table, Layout *buttons)
{
    Layout *layout = layout_create(1, 3);
    layout_layout(layout, top, 0, 0);
    layout_tableview(layout, table, 0, 1);
    layout_layout(layout, buttons, 0, 2);
    layout_vexpand(layout, 1);
    layout_vmargin(layout, 0, 8);
    layout_vmargin(layout, 1, 8);
    layout_margin(layout, 10);
    return layout;
}

static Layout *library_layout(void)
{
    const char *titles[] = { "Title", "Author", "Read" };
    const int columns[] = { BOOK_TITLE, BOOK_AUTHOR, BOOK_READ };
    const real32_t widths[] = { 380, 220, 70 };
    Layout *top = layout_create(1, 1);
    Button *buttons[4];
    app->book_search = search_edit("Search books or friends");
    edit_OnFilter(app->book_search, listener(app, on_book_search, App));
    layout_edit(top, app->book_search, 0, 0);
    buttons[0] = action_button("Open", action_open_book);
    buttons[1] = action_button("Open file\xE2\x80\xA6", action_open_file);
    buttons[2] = action_button("Free books (Gutenberg)", action_catalog);
    buttons[3] = action_button("Delete", action_delete_book);
    return screen_layout(top, create_table(&app->books, titles, columns, widths, 3, FALSE, action_open_book), button_line(buttons, 4));
}

static Layout *notes_layout(void)
{
    const char *titles[] = { "Book", "Passage", "Remark", "Place", "Date" };
    const int columns[] = { NOTE_TITLE, NOTE_SHORT_QUOTE, NOTE_SHORT_TEXT, NOTE_PLACE, NOTE_DATE };
    const real32_t widths[] = { 150, 240, 170, 110, 90 };
    Layout *top = layout_create(1, 2);
    Button *buttons[5];
    app->notes_title = plain_label("All notes of all books", 0);
    app->note_search = search_edit("Search notes");
    edit_OnFilter(app->note_search, listener(app, on_note_search, App));
    layout_label(top, app->notes_title, 0, 0);
    layout_edit(top, app->note_search, 0, 1);
    layout_halign(top, 0, 0, ekJUSTIFY);
    layout_vmargin(top, 0, 6);
    buttons[0] = action_button("Show in book", action_open_note);
    buttons[1] = action_button("Edit", action_edit_note);
    buttons[2] = action_button("Share selected", action_share_notes);
    buttons[3] = action_button("Share all", action_share_all_notes);
    buttons[4] = action_button("Delete", action_delete_notes);
    return screen_layout(top, create_table(&app->notes, titles, columns, widths, 5, TRUE, action_open_note), button_line(buttons, 5));
}

static Layout *catalog_layout(void)
{
    const char *titles[] = { "Title", "Author", "Language", "" };
    const int columns[] = { FOUND_TITLE, FOUND_AUTHOR, FOUND_LANGUAGE, FOUND_STATUS };
    const real32_t widths[] = { 340, 200, 70, 80 };
    Layout *top = layout_create(2, 1);
    Button *buttons[2];
    app->catalog_search = search_edit("Title or author");
    layout_edit(top, app->catalog_search, 0, 0);
    layout_button(top, action_button("Search", action_search_catalog), 1, 0);
    layout_hexpand(top, 0);
    layout_hmargin(top, 0, 8);
    buttons[0] = action_button("Get", action_get_found);
    buttons[1] = action_button("More", action_more_catalog);
    return screen_layout(top, create_table(&app->catalog, titles, columns, widths, 4, FALSE, action_get_found), button_line(buttons, 2));
}

static Layout *friends_layout(void)
{
    const char *titles[] = { "Name" };
    const int columns[] = { FRIEND_NAME };
    const real32_t widths[] = { 600 };
    Layout *top = layout_create(1, 1);
    Button *buttons[4];
    layout_label(top, plain_label("Add a friend with the invite from their phone or computer.", 0), 0, 0);
    buttons[0] = action_button("Open library", action_open_friend);
    buttons[1] = action_button("Add friend\xE2\x80\xA6", action_add_friend);
    buttons[2] = action_button("Show my own QR code", action_share_library);
    buttons[3] = action_button("Remove", action_remove_friend);
    return screen_layout(top, create_table(&app->friends, titles, columns, widths, 1, FALSE, action_open_friend), button_line(buttons, 4));
}

static Layout *share_layout(void)
{
    const char *titles[] = { "", "Title", "Author" };
    const int columns[] = { SHARED_STATE, SHARED_TITLE, SHARED_AUTHOR };
    const real32_t widths[] = { 80, 340, 200 };
    Layout *top = layout_create(2, 1), *form = layout_create(1, 6), *layout;
    Button *buttons[4];
    char *name = setting_get("share_name", ""), *on = setting_get("sharing", "0");
    app->share_name = edit_create();
    edit_text(app->share_name, name);
    edit_OnChange(app->share_name, listener(app, on_share_name, App));
    app->sharing = button_check();
    button_text(app->sharing, "Share my library");
    button_state(app->sharing, strcmp(on, "1") == 0 ? ekGUI_ON : ekGUI_OFF);
    button_OnClick(app->sharing, listener(app, on_sharing, App));
    app->share_status = plain_label("", 400);
    app->invite = edit_create();
    edit_editable(app->invite, FALSE);
    app->code = imageview_create();
    imageview_size(app->code, s2df(270, 270));
    imageview_scale(app->code, ekGUI_SCALE_ASPECT);
    layout_label(form, plain_label("Your name. Friends find your library with this name.", 0), 0, 0);
    layout_edit(form, app->share_name, 0, 1);
    layout_button(form, app->sharing, 0, 2);
    layout_label(form, app->share_status, 0, 3);
    layout_edit(form, app->invite, 0, 4);
    layout_button(form, action_button("Send invite\xE2\x80\xA6", action_send_invite), 0, 5);
    layout_halign(form, 0, 5, ekLEFT);
    layout_vmargin(form, 0, 4);
    layout_vmargin(form, 1, 8);
    layout_vmargin(form, 2, 8);
    layout_vmargin(form, 3, 8);
    layout_vmargin(form, 4, 8);
    layout_layout(top, form, 0, 0);
    layout_imageview(top, app->code, 1, 0);
    layout_hexpand(top, 0);
    layout_hmargin(top, 0, 16);
    layout_valign(top, 0, 0, ekTOP);
    buttons[0] = action_button("Share selected", action_share_books);
    buttons[1] = action_button("Do not share selected", action_unshare_books);
    buttons[2] = action_button("Share all", action_share_every);
    buttons[3] = action_button("Share none", action_share_none);
    layout = layout_create(1, 2);
    layout_label(layout, plain_label("Everyone with your invite can get the books marked Shared. Share only books you may pass on, such as free Gutenberg books. Your notes are never shared here.", 640), 0, 0);
    layout_layout(layout, button_line(buttons, 4), 0, 1);
    layout_vmargin(layout, 0, 8);
    free(name);
    free(on);
    return screen_layout(top, create_table(&app->shared, titles, columns, widths, 3, TRUE, NULL), layout);
}

static Layout *remote_layout(void)
{
    const char *titles[] = { "Title", "Author", "Size", "" };
    const int columns[] = { REMOTE_TITLE, REMOTE_AUTHOR, REMOTE_SIZE, REMOTE_STATUS };
    const real32_t widths[] = { 330, 200, 80, 80 };
    Layout *top = layout_create(1, 1);
    Button *buttons[3];
    app->remote_status = plain_label("", 640);
    layout_label(top, app->remote_status, 0, 0);
    buttons[0] = action_button("Get", action_get_remote);
    buttons[1] = action_button("Try again", action_reload_remote);
    buttons[2] = action_button("Friends", action_friends);
    return screen_layout(top, create_table(&app->remote, titles, columns, widths, 4, FALSE, action_get_remote), button_line(buttons, 3));
}

static Layout *reader_layout(void)
{
    Layout *layout = layout_create(1, 2);
    Button *buttons[4];
    buttons[0] = action_button("Note", action_note);
    buttons[1] = action_button("Share quote", action_quote);
    buttons[2] = action_button("\xE2\x80\xB9 Previous page", action_previous);
    buttons[3] = action_button("Next page \xE2\x80\xBA", action_next);
    app->page = webview_create();
    webview_size(app->page, s2df(700, 520));
    layout_layout(layout, button_line(buttons, 4), 0, 0);
    layout_webview(layout, app->page, 0, 1);
    layout_vexpand(layout, 1);
    layout_vmargin(layout, 0, 8);
    layout_margin4(layout, 10, 0, 0, 0);
    return layout;
}

static Layout *drawer_list(Button **buttons, uint32_t count)
{
    Layout *layout = layout_create(1, count);
    uint32_t i;
    layout_hsize(layout, 0, 220);
    for (i = 0; i < count; i++) {
        layout_button(layout, buttons[i], 0, i);
        layout_halign(layout, 0, i, ekJUSTIFY);
        if (i + 1 < count) layout_vmargin(layout, i, 6);
    }
    return layout;
}

static Layout *library_drawer(void)
{
    Layout *layout = layout_create(1, 2);
    Button *buttons[6];
    buttons[0] = action_button("Library", action_library);
    buttons[1] = action_button("My notes", action_all_notes);
    buttons[2] = action_button("Open file\xE2\x80\xA6", action_open_file);
    buttons[3] = action_button("Free books (Gutenberg)", action_catalog);
    buttons[4] = action_button("Friends", action_friends);
    buttons[5] = action_button("Share my library", action_share_library);
    layout_layout(layout, drawer_list(buttons, 6), 0, 0);
    layout_vexpand(layout, 1);
    layout_margin(layout, 10);
    return layout;
}

static Layout *reader_drawer(void)
{
    Layout *layout = layout_create(1, 4);
    Button *first[1], *buttons[3];
    first[0] = action_button("\xE2\x86\x90 Other books", action_library);
    app->book_title = head_label("", 15, 220);
    buttons[0] = action_button("Read", action_back_to_book);
    buttons[1] = action_button("Notes in this book", action_book_notes);
    buttons[2] = action_button("All my notes", action_all_notes);
    app->chapters = listbox_create();
    listbox_size(app->chapters, s2df(220, 300));
    listbox_OnSelect(app->chapters, listener(app, on_chapter, App));
    layout_layout(layout, drawer_list(first, 1), 0, 0);
    layout_label(layout, app->book_title, 0, 1);
    layout_layout(layout, drawer_list(buttons, 3), 0, 2);
    layout_listbox(layout, app->chapters, 0, 3);
    layout_vexpand(layout, 3);
    layout_vmargin(layout, 0, 12);
    layout_vmargin(layout, 1, 12);
    layout_vmargin(layout, 2, 12);
    layout_margin(layout, 10);
    return layout;
}

static Layout *settings_layout(void)
{
    Layout *layout = layout_create(1, 9), *size = layout_create(3, 1);
    Button *buttons[3];
    char *text = setting_get("text_size", "110"), *theme = setting_get("theme", "dark");
    uint32_t i;
    app->text_size = atoi(text);
    if (app->text_size < SMALLEST_TEXT || app->text_size > LARGEST_TEXT) app->text_size = 110;
    free(text);
    text = text_format("%d %%", app->text_size);
    app->size_label = head_label(text, 14, 0);
    label_align(app->size_label, ekCENTER);
    layout_button(size, action_button("A \xE2\x88\x92", action_smaller), 0, 0);
    layout_label(size, app->size_label, 1, 0);
    layout_button(size, action_button("A +", action_larger), 2, 0);
    layout_halign(size, 1, 0, ekJUSTIFY);
    layout_hexpand(size, 1);
    app->theme = popup_create();
    popup_add_elem(app->theme, "Light", NULL);
    popup_add_elem(app->theme, "Sepia", NULL);
    popup_add_elem(app->theme, "Dark", NULL);
    popup_selected(app->theme, 2);
    for (i = 0; i < 3; i++)
        if (strcmp(theme, themes[i]) == 0) popup_selected(app->theme, i);
    popup_OnSelect(app->theme, listener(app, on_theme, App));
    buttons[0] = action_button("Help", action_help);
    buttons[1] = action_button("About", action_about);
    buttons[2] = action_button("Contact", action_contact);
    layout_hsize(layout, 0, 220);
    layout_label(layout, head_label("Settings", 18, 0), 0, 0);
    layout_label(layout, head_label("Text size", 14, 0), 0, 1);
    layout_label(layout, plain_label("Makes the text in books smaller or larger.", 220), 0, 2);
    layout_layout(layout, size, 0, 3);
    layout_label(layout, head_label("Colors", 14, 0), 0, 4);
    layout_label(layout, plain_label("Changes the book pages. The window uses the colors of your system.", 220), 0, 5);
    layout_popup(layout, app->theme, 0, 6);
    layout_layout(layout, drawer_list(buttons, 3), 0, 7);
    layout_vexpand(layout, 8);
    layout_vmargin(layout, 0, 16);
    layout_vmargin(layout, 1, 2);
    layout_vmargin(layout, 2, 8);
    layout_vmargin(layout, 3, 20);
    layout_vmargin(layout, 4, 2);
    layout_vmargin(layout, 5, 8);
    layout_vmargin(layout, 6, 24);
    layout_margin(layout, 10);
    free(text);
    free(theme);
    return layout;
}

static Layout *main_layout(void)
{
    Layout *top = layout_create(3, 1);
    Panel *settings = panel_create();
    app->main = layout_create(1, 3);
    app->body = layout_create(3, 1);
    app->content = panel_create();
    app->drawer = panel_create();
    app->title = head_label("Booknotes", 18, 0);
    layout_button(top, action_button("\xE2\x98\xB0 Menu", action_drawer), 0, 0);
    layout_label(top, app->title, 1, 0);
    layout_button(top, action_button("Settings \xE2\x8B\xAE", action_settings), 2, 0);
    layout_halign(top, 1, 0, ekJUSTIFY);
    layout_hexpand(top, 1);
    layout_hmargin(top, 0, 12);
    layout_hmargin(top, 1, 12);
    layout_margin(top, 8);
    panel_layout(app->content, library_layout());
    panel_layout(app->content, notes_layout());
    panel_layout(app->content, catalog_layout());
    panel_layout(app->content, friends_layout());
    panel_layout(app->content, share_layout());
    panel_layout(app->content, remote_layout());
    panel_layout(app->content, reader_layout());
    panel_layout(app->drawer, library_drawer());
    panel_layout(app->drawer, reader_drawer());
    panel_layout(settings, settings_layout());
    layout_panel(app->body, app->drawer, 0, 0);
    layout_panel(app->body, app->content, 1, 0);
    layout_panel(app->body, settings, 2, 0);
    layout_hexpand(app->body, 1);
    app->status = plain_label("", 0);
    layout_layout(app->main, top, 0, 0);
    layout_layout(app->main, app->body, 0, 1);
    layout_label(app->main, app->status, 0, 2);
    layout_halign(app->main, 0, 2, ekJUSTIFY);
    layout_vexpand(app->main, 1);
    layout_show_col(app->body, 2, FALSE);
    return app->main;
}

static void on_close(App *data, Event *event)
{
    (void)data;
    (void)event;
    osapp_finish();
}

static char *reader_folder(void)
{
    static const char *places[] = { "reader", "../Resources/reader", "../share/booknotes/reader" };
    char program[1024], *end, *slash, *path, *page;
    int i, found;
    memset(program, 0, sizeof(program));
    bfile_dir_exec(program, sizeof(program) - 1);
    end = strrchr(program, '/');
    slash = strrchr(program, '\\');
    if (slash && (!end || slash > end)) end = slash;
    if (end) *end = 0;
    for (i = 0; i < 3; i++) {
        path = text_format("%s/%s", program, places[i]);
        page = text_format("%s/desktop.html", path);
        found = file_exists(page);
        free(page);
        if (found) return path;
        free(path);
    }
    return text_copy("reader");
}

static void open_argument(void)
{
    char_t text[2048];
    if (osapp_argc() < 2) return;
    memset(text, 0, sizeof(text));
    osapp_argv(1, text, sizeof(text));
    if (strncmp(text, "booknotes://", 12) == 0) add_friend(text);
    else if (file_exists(text)) book_import(text);
}

static App *i_create(void)
{
    char_t folder[1024];
    char *data, *pages;
    Panel *panel;
    int ready;
    app = heap_new0(App);
    app->drawer_open = TRUE;
    app->book_query = text_copy("");
    app->note_query = text_copy("");
    app->start = text_copy("");
    app->chapter = text_copy("");
    app->friend_name = text_copy("");
    messages_prepare();
    web_prepare();
    bfile_dir_data(folder, sizeof(folder));
    folder_create(folder);
    data = text_format("%s/booknotes", folder);
    ready = library_open(data);
    free(data);
    if (ready) peer_prepare();
    pages = reader_folder();
    ready = server_start(pages) && ready;
    free(pages);
    app->window = window_create(ekWINDOW_STDRES);
    dialogs_window(app->window);
    panel = panel_create();
    panel_layout(panel, main_layout());
    window_panel(app->window, panel);
    window_title(app->window, "Booknotes");
    window_origin(app->window, v2df(120, 80));
    window_OnClose(app->window, listener(app, on_close, App));
    window_show(app->window);
    go(SCREEN_LIBRARY);
    if (!ready) show_message("Booknotes", "The library cannot be opened. Your notes cannot be saved.");
    else if (is_sharing()) peer_share();
    if (ready) open_argument();
    return app;
}

static void i_update(App *data, const real64_t previous, const real64_t current)
{
    Message *message;
    (void)data;
    (void)previous;
    (void)current;
    while ((message = message_take()) != NULL) {
        handle_message(message);
        message_free(message);
    }
}

static void free_table(Table *table) { rows_free(&table->rows); }

static void i_destroy(App **data)
{
    server_close();
    window_destroy(&app->window);
    free_table(&app->books);
    free_table(&app->notes);
    free_table(&app->catalog);
    free_table(&app->friends);
    free_table(&app->shared);
    free_table(&app->remote);
    rows_free(&app->contents);
    free(app->book_query);
    free(app->note_query);
    free(app->book);
    free(app->notes_book);
    free(app->start);
    free(app->chapter);
    free(app->friend_id);
    free(app->friend_name);
    free(app->remote_json);
    heap_delete(data, App);
}

#include <osapp/osmain.h>
osmain_sync(0.04, i_create, i_destroy, i_update, "", App)
