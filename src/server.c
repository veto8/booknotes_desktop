#include "server.h"
#include "messages.h"
#include "platform.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET Socket_t;
typedef int Length_t;
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
typedef int Socket_t;
typedef socklen_t Length_t;
#define INVALID_SOCKET (-1)
#define close_socket close
#endif

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#define HEAD_LIMIT 16384
#define BODY_LIMIT (8 * 1024 * 1024)
#define COMMAND_LIMIT 64
#define WAIT_LIMIT 20000

static const char *policy =
    "default-src 'none'; script-src 'self'; style-src 'self' blob: 'unsafe-inline'; img-src 'self' blob: data:; "
    "font-src blob: data:; media-src blob: data:; connect-src 'self' blob: data:; frame-src blob: data:; "
    "form-action 'none'; base-uri 'none'";

static Socket_t listener_socket = INVALID_SOCKET;
static int port;
static Lock *lock;
static char *reader;
static char key[33];
static char *book;
static int session;
static char *commands[COMMAND_LIMIT];
static int command_count;

static int send_all(Socket_t client, const char *data, size_t size)
{
    while (size > 0) {
        int part = (int)send(client, data, size > 65536 ? 65536 : (int)size, MSG_NOSIGNAL);
        if (part <= 0) return 0;
        data += part;
        size -= (size_t)part;
    }
    return 1;
}

static int send_head(Socket_t client, const char *status, const char *type, int64_t size)
{
    char *head = text_format(
        "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %lld\r\nCache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\nContent-Security-Policy: %s\r\nConnection: close\r\n\r\n",
        status, type, (long long)size, policy);
    int good = send_all(client, head, strlen(head));
    free(head);
    return good;
}

static void send_status(Socket_t client, const char *status) { send_head(client, status, "text/plain", 0); }

static const char *file_type(const char *path)
{
    const char *end = strrchr(path, '.');
    if (end && strcmp(end, ".html") == 0) return "text/html; charset=utf-8";
    if (end && strcmp(end, ".js") == 0) return "text/javascript; charset=utf-8";
    if (end && strcmp(end, ".css") == 0) return "text/css; charset=utf-8";
    return "application/octet-stream";
}

static void send_file(Socket_t client, const char *path)
{
    char data[65536];
    size_t size;
    FILE *file = file_open(path, "rb");
    if (!file) {
        send_status(client, "404 Not Found");
        return;
    }
    if (send_head(client, "200 OK", file_type(path), file_size(path)))
        while ((size = fread(data, 1, sizeof(data), file)) > 0 && send_all(client, data, size)) continue;
    fclose(file);
}

static int key_session(const char *text)
{
    int found;
    lock_enter(lock);
    found = key[0] && strncmp(text, key, 32) == 0 ? session : 0;
    lock_leave(lock);
    return found;
}

static void send_command(Socket_t client, const char *used_key)
{
    int64_t end = now_ms() + WAIT_LIMIT;
    while (now_ms() < end) {
        char *command = NULL;
        lock_enter(lock);
        if (strncmp(used_key, key, 32) != 0) {
            lock_leave(lock);
            send_status(client, "404 Not Found");
            return;
        }
        if (command_count > 0) {
            command = commands[0];
            memmove(commands, commands + 1, (size_t)--command_count * sizeof(char *));
        }
        lock_leave(lock);
        if (command) {
            if (send_head(client, "200 OK", "application/json", (int64_t)strlen(command))) send_all(client, command, strlen(command));
            free(command);
            return;
        }
        pause_ms(30);
    }
    send_status(client, "204 No Content");
}

static char *read_body(Socket_t client, const char *head, const char *start, size_t have)
{
    const char *line = strstr(head, "\r\nContent-Length:");
    long size;
    char *body;
    if (!line) line = strstr(head, "\r\ncontent-length:");
    size = line ? atol(line + 17) : 0;
    if (size < 0 || size > BODY_LIMIT) return NULL;
    body = malloc((size_t)size + 1);
    if (have > (size_t)size) have = (size_t)size;
    memcpy(body, start, have);
    while (have < (size_t)size) {
        int part = (int)recv(client, body + have, (int)((size_t)size - have), 0);
        if (part <= 0) {
            free(body);
            return NULL;
        }
        have += (size_t)part;
    }
    body[size] = 0;
    return body;
}

static void answer(Socket_t client)
{
    char head[HEAD_LIMIT + 1], method[8], address[1024], host[32], *end = NULL, *path, *file = NULL;
    size_t size = 0;
    int post, number;
    while (!end && size < HEAD_LIMIT) {
        int part = (int)recv(client, head + size, (int)(HEAD_LIMIT - size), 0);
        if (part <= 0) return;
        size += (size_t)part;
        head[size] = 0;
        end = strstr(head, "\r\n\r\n");
    }
    snprintf(host, sizeof(host), ": 127.0.0.1:%d\r\n", port);
    if (!end || sscanf(head, "%7s /%1023s", method, address) != 2 || !strstr(head, host) || strlen(address) < 34
        || address[32] != '/' || (number = key_session(address)) == 0) {
        send_status(client, "404 Not Found");
        return;
    }
    path = address + 33;
    path[strcspn(path, "?")] = 0;
    post = strcmp(method, "POST") == 0;
    if (post && strcmp(path, "commands") == 0) {
        send_command(client, address);
    } else if (post && strncmp(path, "event/", 6) == 0) {
        char *body = read_body(client, head, end + 4, size - (size_t)(end + 4 - head));
        if (body) message_send(MESSAGE_PAGE, number, path + 6, body);
        send_status(client, body ? "204 No Content" : "400 Bad Request");
        free(body);
    } else if (!post && strncmp(path, "reader/", 7) == 0 && !strstr(path, "..") && !strchr(path, '\\')) {
        file = text_format("%s/%s", reader, path + 7);
    } else if (!post && strncmp(path, "book", 4) == 0) {
        lock_enter(lock);
        file = text_copy(book);
        lock_leave(lock);
    } else {
        send_status(client, "404 Not Found");
    }
    if (file) send_file(client, file);
    free(file);
}

static void client_work(void *data)
{
    Socket_t client = *(Socket_t *)data;
    free(data);
    answer(client);
#ifdef _WIN32
    shutdown(client, SD_SEND);
#else
    shutdown(client, SHUT_WR);
#endif
    close_socket(client);
}

static void listen_work(void *data)
{
    (void)data;
    for (;;) {
        Socket_t client = accept(listener_socket, NULL, NULL), *copy;
#ifdef _WIN32
        DWORD limit = 30000;
#else
        struct timeval limit = { 30, 0 };
#endif
        if (client == INVALID_SOCKET) {
            pause_ms(50);
            continue;
        }
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&limit, sizeof(limit));
        setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&limit, sizeof(limit));
#ifdef SO_NOSIGPIPE
        {
            int on = 1;
            setsockopt(client, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
        }
#endif
        copy = malloc(sizeof(Socket_t));
        *copy = client;
        if (!thread_start(client_work, copy)) {
            free(copy);
            close_socket(client);
        }
    }
}

int server_start(const char *reader_folder)
{
    struct sockaddr_in address;
    Length_t size = sizeof(address);
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return 0;
#endif
    lock = lock_create();
    reader = text_copy(reader_folder);
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    listener_socket = socket(AF_INET, SOCK_STREAM, 0);
    if (listener_socket == INVALID_SOCKET) return 0;
    if (bind(listener_socket, (struct sockaddr *)&address, sizeof(address)) != 0 || listen(listener_socket, 32) != 0) return 0;
    if (getsockname(listener_socket, (struct sockaddr *)&address, &size) != 0) return 0;
    port = ntohs(address.sin_port);
    return thread_start(listen_work, NULL);
}

static void clear_session(void)
{
    while (command_count > 0) free(commands[--command_count]);
    free(book);
    book = NULL;
    key[0] = 0;
}

char *server_open(const char *book_path)
{
    char *address;
    lock_enter(lock);
    clear_session();
    random_hex(key, 16);
    session++;
    book = text_copy(book_path);
    address = text_format("http://127.0.0.1:%d/%s/reader/desktop.html", port, key);
    lock_leave(lock);
    return address;
}

int server_session(void)
{
    int number;
    lock_enter(lock);
    number = session;
    lock_leave(lock);
    return number;
}

void server_close(void)
{
    lock_enter(lock);
    clear_session();
    lock_leave(lock);
}

void server_command(const char *json)
{
    lock_enter(lock);
    if (key[0] && command_count < COMMAND_LIMIT) commands[command_count++] = text_copy(json);
    lock_leave(lock);
}
