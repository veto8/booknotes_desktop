#ifndef BOOKNOTES_MESSAGES_H
#define BOOKNOTES_MESSAGES_H

typedef enum {
    MESSAGE_PAGE,
    MESSAGE_ERROR,
    MESSAGE_BOOK_ADDED,
    MESSAGE_PROGRESS,
    MESSAGE_CATALOG,
    MESSAGE_FRIEND_BOOKS,
    MESSAGE_FRIEND_ERROR,
    MESSAGE_SHARING
} MessageKind;

typedef struct Message {
    struct Message *next;
    MessageKind kind;
    int number;
    char *name;
    char *text;
} Message;

void messages_prepare(void);
void message_send(MessageKind kind, int number, const char *name, const char *text);
Message *message_take(void);
void message_free(Message *message);

#endif
