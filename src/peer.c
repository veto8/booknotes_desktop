#include "peer.h"
#include "library.h"
#include "messages.h"
#include "platform.h"
#include "third_party/irohnet.h"
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <fcntl.h>
#include <unistd.h>
#endif

#define CHUNK 65536
#define REQUEST_LIMIT 4096
#define LIST_LIMIT (4 * 1024 * 1024)
#define BOOK_LIMIT (1024LL * 1024 * 1024)
#define READ_TIME 60000
#define CONNECTION_LIMIT 16

static const char *protocol = "com.myridia.booknotes/library/1";
static const char *unreachable =
    "Your friend cannot be reached. Both of you need an internet connection, and your friend must have Booknotes open with sharing switched on.";
static Lock *start_lock, *count_lock;
static Endpoint_t *endpoint;
static int connections;
static char secret[65];

typedef struct {
    Connection_t *connection;
    RecvStream_t *receive;
    int64_t size;
} Answer;

static slice_ref_uint8_t bytes(const void *data, size_t size)
{
    slice_ref_uint8_t slice;
    slice.ptr = data;
    slice.len = size;
    return slice;
}

static int write_key(const char *path, const uint8_t key[32])
{
#ifdef _WIN32
    FILE *file = file_open(path, "wb");
    int good = file && fwrite(key, 1, 32, file) == 32;
    if (file && fclose(file) != 0) good = 0;
    return good;
#else
    int file = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    int good = file >= 0 && write(file, key, 32) == 32;
    if (file >= 0 && close(file) != 0) good = 0;
    return good;
#endif
}

void peer_prepare(void)
{
    char *path = library_file("peer.key");
    uint8_t key[32];
    FILE *file = file_open(path, "rb");
    int good = file && fread(key, 1, 32, file) == 32, i;
    if (file) fclose(file);
    if (!good) {
        random_bytes(key, 32);
        good = write_key(path, key);
    }
    for (i = 0; good && i < 32; i++) snprintf(secret + i * 2, 3, "%02x", key[i]);
    memset(key, 0, sizeof(key));
    free(path);
    start_lock = lock_create();
    count_lock = lock_create();
}

static SecretKey_t *read_secret(void)
{
    SecretKey_t *key = secret_key_default();
    if (secret[0] && secret_key_from_base32(secret, &key) == KEY_RESULT_OK) return key;
    secret_key_free(key);
    return NULL;
}

int peer_id(char hex[65])
{
    SecretKey_t *key = read_secret();
    PublicKey_t id;
    int i;
    if (!key) return 0;
    id = secret_key_public(key);
    secret_key_free(key);
    for (i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", id.key.idx[i]);
    return 1;
}

static int is_sharing(void)
{
    char *value = setting_get("sharing", "0");
    int on = strcmp(value, "1") == 0;
    free(value);
    return on;
}

static int send_bytes(SendStream_t **stream, const void *data, size_t size)
{
    return size == 0 || send_stream_write_timeout(stream, bytes(data, size), READ_TIME) == ENDPOINT_RESULT_OK;
}

static int send_answer_head(SendStream_t **stream, int found, int64_t size)
{
    uint8_t head[9];
    int i;
    head[0] = (uint8_t)found;
    for (i = 0; i < 8; i++) head[8 - i] = (uint8_t)((uint64_t)size >> (i * 8));
    return send_bytes(stream, head, sizeof(head));
}

static int64_t receive_some(RecvStream_t **stream, void *data, size_t size)
{
    slice_mut_uint8_t slice;
    slice.ptr = data;
    slice.len = size;
    return recv_stream_read_timeout(stream, slice, READ_TIME);
}

static int receive_all(RecvStream_t **stream, uint8_t *data, size_t size)
{
    while (size > 0) {
        int64_t part = receive_some(stream, data, size);
        if (part <= 0) return 0;
        data += part;
        size -= (size_t)part;
    }
    return 1;
}

static int send_book(SendStream_t **send, const char *path)
{
    FILE *file = file_open(path, "rb");
    uint8_t *data;
    int64_t left = file_size(path);
    int good;
    if (!file) return send_answer_head(send, 0, 0);
    data = malloc(CHUNK);
    good = send_answer_head(send, 1, left);
    while (good && left > 0) {
        size_t part = fread(data, 1, left < CHUNK ? (size_t)left : CHUNK, file);
        good = part > 0 && send_bytes(send, data, part);
        left -= (int64_t)part;
    }
    free(data);
    fclose(file);
    return good;
}

static int answer_request(SendStream_t **send, RecvStream_t **receive)
{
    char request[REQUEST_LIMIT + 1], *get, *id, *data = NULL;
    int64_t size = 0, part;
    int good;
    while ((part = receive_some(receive, request + size, (size_t)(REQUEST_LIMIT - size))) > 0) {
        size += part;
        if (size == REQUEST_LIMIT) return 0;
    }
    if (part < 0) return 0;
    request[size] = 0;
    get = store_text("SELECT json_extract(?1, '$.get')", "s", request);
    id = store_text("SELECT json_extract(?1, '$.id')", "s", request);
    if (get && is_sharing()) {
        if (strcmp(get, "list") == 0) data = shared_list();
        else if (strcmp(get, "book") == 0 && id) data = shared_path(id);
    }
    if (!data) good = send_answer_head(send, 0, 0);
    else if (strcmp(get, "list") == 0) good = send_answer_head(send, 1, (int64_t)strlen(data)) && send_bytes(send, data, strlen(data));
    else good = send_book(send, data);
    free(data);
    free(get);
    free(id);
    return good;
}

static void connection_work(void *data)
{
    Connection_t *connection = data;
    int good = 1;
    while (good && is_sharing()) {
        SendStream_t *send = send_stream_default();
        RecvStream_t *receive = recv_stream_default();
        if (connection_accept_bi(&connection, &send, &receive) != ENDPOINT_RESULT_OK) {
            send_stream_free(send);
            recv_stream_free(receive);
            break;
        }
        good = answer_request(&send, &receive);
        if (good) send_stream_finish(send);
        else send_stream_free(send);
        recv_stream_free(receive);
    }
    connection_close(connection);
    lock_enter(count_lock);
    connections--;
    lock_leave(count_lock);
}

static void accept_work(void *data)
{
    (void)data;
    for (;;) {
        Connection_t *connection = connection_default();
        Vec_uint8_t name = rust_buffer_alloc(0);
        EndpointResult_t result = endpoint_accept_any(&endpoint, &name, &connection);
        int room = 0;
        rust_buffer_free(name);
        if (result != ENDPOINT_RESULT_OK) {
            connection_free(connection);
            pause_ms(50);
            continue;
        }
        lock_enter(count_lock);
        if (connections < CONNECTION_LIMIT && is_sharing()) {
            connections++;
            room = 1;
        }
        lock_leave(count_lock);
        if (room && thread_start(connection_work, connection)) continue;
        if (room) {
            lock_enter(count_lock);
            connections--;
            lock_leave(count_lock);
        }
        connection_close(connection);
    }
}

static int start_endpoint(void)
{
    int good;
    lock_enter(start_lock);
    good = endpoint != NULL;
    if (!good) {
        SecretKey_t *key = read_secret();
        if (key) {
            EndpointConfig_t config = endpoint_config_default();
            Endpoint_t *created = endpoint_default();
            config.relay_mode = RELAY_MODE_DEFAULT;
            config.discovery_cfg = DISCOVERY_CONFIG_D_N_S;
            endpoint_config_add_alpn(&config, bytes(protocol, strlen(protocol)));
            endpoint_config_add_secret_key(&config, key);
            good = endpoint_bind(&config, NULL, NULL, &created) == ENDPOINT_RESULT_OK;
            endpoint_config_free(config);
            if (good) endpoint = created;
            else endpoint_free(created);
        }
        if (good) good = thread_start(accept_work, NULL);
    }
    lock_leave(start_lock);
    return good;
}

static void share_work(void *data)
{
    (void)data;
    message_send(MESSAGE_SHARING, PEER_STARTING, NULL, NULL);
    if (!start_endpoint()) message_send(MESSAGE_SHARING, PEER_FAILED, NULL, NULL);
    else message_send(MESSAGE_SHARING, endpoint_online(&endpoint, 30000) == ENDPOINT_RESULT_OK ? PEER_READY : PEER_NO_CONNECTION, NULL, NULL);
}

void peer_share(void) { thread_start(share_work, NULL); }

static void end_answer(Answer *answer)
{
    recv_stream_free(answer->receive);
    connection_close(answer->connection);
}

static int ask(const char *friend_id, const char *request, Answer *answer, char **error)
{
    PublicKey_t id = public_key_default();
    SendStream_t *send;
    uint8_t head[9];
    int i;
    if (public_key_from_base32(friend_id, &id) != KEY_RESULT_OK || !start_endpoint()) {
        *error = text_copy("The connection cannot be started on this computer.");
        return 0;
    }
    answer->connection = connection_default();
    if (endpoint_connect(&endpoint, bytes(protocol, strlen(protocol)), endpoint_addr_new(id), &answer->connection) != ENDPOINT_RESULT_OK) {
        connection_free(answer->connection);
        *error = text_copy(unreachable);
        return 0;
    }
    send = send_stream_default();
    answer->receive = recv_stream_default();
    if (connection_open_bi(&answer->connection, &send, &answer->receive) != ENDPOINT_RESULT_OK || !send_bytes(&send, request, strlen(request))) {
        send_stream_free(send);
        end_answer(answer);
        *error = text_copy(unreachable);
        return 0;
    }
    if (send_stream_finish(send) != ENDPOINT_RESULT_OK || !receive_all(&answer->receive, head, sizeof(head))) {
        end_answer(answer);
        *error = text_copy(unreachable);
        return 0;
    }
    answer->size = 0;
    for (i = 1; i < 9; i++) answer->size = (int64_t)((uint64_t)answer->size << 8 | head[i]);
    if (head[0] == 1 && answer->size >= 0) return 1;
    end_answer(answer);
    *error = text_copy("Your friend does not share this at the moment.");
    return 0;
}

char *peer_list(const char *friend_id, char **error)
{
    Answer answer;
    char *json = NULL;
    if (!ask(friend_id, "{\"get\":\"list\"}", &answer, error)) return NULL;
    if (answer.size > LIST_LIMIT) {
        *error = text_copy("The list of books is too large.");
    } else {
        json = malloc((size_t)answer.size + 1);
        json[answer.size] = 0;
        if (!receive_all(&answer.receive, (uint8_t *)json, (size_t)answer.size)) {
            free(json);
            json = NULL;
            *error = text_copy(unreachable);
        }
    }
    end_answer(&answer);
    return json;
}

int peer_fetch(const char *friend_id, const char *book_id, const char *path, void (*progress)(const char *, int), char **error)
{
    Answer answer;
    char *request = text_format("{\"get\":\"book\",\"id\":\"%s\"}", book_id);
    uint8_t *data;
    FILE *file;
    int64_t done = 0;
    int shown = 0, good = ask(friend_id, request, &answer, error);
    free(request);
    if (!good) return 0;
    file = answer.size <= BOOK_LIMIT ? file_open(path, "wb") : NULL;
    if (!file) {
        *error = text_copy(answer.size > BOOK_LIMIT ? "This book is too large." : "The book cannot be saved.");
        end_answer(&answer);
        return 0;
    }
    data = malloc(CHUNK);
    while (good && done < answer.size) {
        int64_t left = answer.size - done;
        int64_t part = receive_some(&answer.receive, data, left < CHUNK ? (size_t)left : CHUNK);
        if (part <= 0) {
            *error = text_copy(unreachable);
            good = 0;
        } else if (fwrite(data, 1, (size_t)part, file) != (size_t)part) {
            *error = text_copy("The book cannot be saved.");
            good = 0;
        } else {
            int percent;
            done += part;
            percent = (int)(done * 100 / answer.size);
            if (percent > shown) progress(book_id, shown = percent);
        }
    }
    free(data);
    if (fclose(file) != 0 && good) {
        *error = text_copy("The book cannot be saved.");
        good = 0;
    }
    end_answer(&answer);
    return good;
}
