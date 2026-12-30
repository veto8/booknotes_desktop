#include "messages.h"
#include "platform.h"
#include <stdlib.h>

static Lock *lock;
static Message *first, *last;

void messages_prepare(void) { lock = lock_create(); }

void message_send(MessageKind kind, int number, const char *name, const char *text)
{
    Message *message = calloc(1, sizeof(Message));
    message->kind = kind;
    message->number = number;
    message->name = text_copy(name);
    message->text = text_copy(text);
    lock_enter(lock);
    if (last) last->next = message;
    else first = message;
    last = message;
    lock_leave(lock);
}

Message *message_take(void)
{
    Message *message;
    lock_enter(lock);
    message = first;
    if (message) first = message->next;
    if (!first) last = NULL;
    lock_leave(lock);
    return message;
}

void message_free(Message *message)
{
    free(message->name);
    free(message->text);
    free(message);
}
