#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#ifdef _WIN32
#define _CRT_RAND_S
#endif
#include "platform.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <windows.h>
#else
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

typedef struct {
    void (*work)(void *);
    void *data;
} Job;

#ifdef _WIN32

struct Lock {
    CRITICAL_SECTION section;
};

static wchar_t *wide(const char *text)
{
    int size = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *result = malloc((size_t)size * sizeof(wchar_t));
    MultiByteToWideChar(CP_UTF8, 0, text, -1, result, size);
    return result;
}

Lock *lock_create(void)
{
    Lock *lock = malloc(sizeof(Lock));
    InitializeCriticalSection(&lock->section);
    return lock;
}

void lock_enter(Lock *lock) { EnterCriticalSection(&lock->section); }
void lock_leave(Lock *lock) { LeaveCriticalSection(&lock->section); }

static void __cdecl run_job(void *data)
{
    Job job = *(Job *)data;
    free(data);
    job.work(job.data);
}

int thread_start(void (*work)(void *), void *data)
{
    Job *job = malloc(sizeof(Job));
    job->work = work;
    job->data = data;
    if (_beginthread(run_job, 0, job) != (uintptr_t)-1) return 1;
    free(job);
    return 0;
}

void pause_ms(int milliseconds) { Sleep((DWORD)milliseconds); }
int64_t now_ms(void) { return (int64_t)GetTickCount64(); }

void random_bytes(uint8_t *data, size_t size)
{
    size_t i;
    for (i = 0; i < size; i++) {
        unsigned int value;
        if (rand_s(&value) != 0) abort();
        data[i] = (uint8_t)value;
    }
}

FILE *file_open(const char *path, const char *mode)
{
    wchar_t *name = wide(path), *kind = wide(mode);
    FILE *file = _wfopen(name, kind);
    free(name);
    free(kind);
    return file;
}

void file_remove(const char *path)
{
    wchar_t *name = wide(path);
    _wremove(name);
    free(name);
}

void folder_create(const char *path)
{
    wchar_t *name = wide(path);
    _wmkdir(name);
    free(name);
}

void folder_remove(const char *path)
{
    wchar_t *name = wide(path);
    _wrmdir(name);
    free(name);
}

static int seek_to(FILE *file, int64_t offset, int origin) { return _fseeki64(file, offset, origin); }
static int64_t position_of(FILE *file) { return _ftelli64(file); }

#else

struct Lock {
    pthread_mutex_t mutex;
};

Lock *lock_create(void)
{
    Lock *lock = malloc(sizeof(Lock));
    pthread_mutex_init(&lock->mutex, NULL);
    return lock;
}

void lock_enter(Lock *lock) { pthread_mutex_lock(&lock->mutex); }
void lock_leave(Lock *lock) { pthread_mutex_unlock(&lock->mutex); }

static void *run_job(void *data)
{
    Job job = *(Job *)data;
    free(data);
    job.work(job.data);
    return NULL;
}

int thread_start(void (*work)(void *), void *data)
{
    pthread_t thread;
    Job *job = malloc(sizeof(Job));
    job->work = work;
    job->data = data;
    if (pthread_create(&thread, NULL, run_job, job) != 0) {
        free(job);
        return 0;
    }
    pthread_detach(thread);
    return 1;
}

void pause_ms(int milliseconds)
{
    struct timespec time;
    time.tv_sec = milliseconds / 1000;
    time.tv_nsec = (long)(milliseconds % 1000) * 1000000L;
    nanosleep(&time, NULL);
}

int64_t now_ms(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (int64_t)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}

void random_bytes(uint8_t *data, size_t size)
{
    FILE *file = fopen("/dev/urandom", "rb");
    if (!file || fread(data, 1, size, file) != size) abort();
    fclose(file);
}

FILE *file_open(const char *path, const char *mode) { return fopen(path, mode); }
void file_remove(const char *path) { remove(path); }
void folder_create(const char *path) { mkdir(path, 0700); }
void folder_remove(const char *path) { rmdir(path); }

static int seek_to(FILE *file, int64_t offset, int origin) { return fseeko(file, (off_t)offset, origin); }
static int64_t position_of(FILE *file) { return (int64_t)ftello(file); }

#endif

int64_t now_seconds(void) { return (int64_t)time(NULL); }

void random_hex(char *text, size_t bytes)
{
    uint8_t value;
    size_t i;
    for (i = 0; i < bytes; i++) {
        random_bytes(&value, 1);
        snprintf(text + i * 2, 3, "%02x", value);
    }
}

char *text_copy(const char *text)
{
    size_t size = strlen(text ? text : "") + 1;
    char *copy = malloc(size);
    memcpy(copy, text ? text : "", size);
    return copy;
}

char *text_format(const char *format, ...)
{
    va_list values, again;
    int size;
    char *text;
    va_start(values, format);
    va_copy(again, values);
    size = vsnprintf(NULL, 0, format, values);
    va_end(values);
    text = malloc((size_t)size + 1);
    vsnprintf(text, (size_t)size + 1, format, again);
    va_end(again);
    return text;
}

char *text_url_encode(const char *text)
{
    static const char *plain = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.~";
    char *result = malloc(strlen(text) * 3 + 1), *out = result;
    for (; *text; text++) {
        if (strchr(plain, *text)) *out++ = *text;
        else out += sprintf(out, "%%%02X", (unsigned char)*text);
    }
    *out = 0;
    return result;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void text_url_decode(char *text)
{
    char *out = text;
    while (*text) {
        if (*text == '%' && hex_digit(text[1]) >= 0 && hex_digit(text[2]) >= 0) {
            *out++ = (char)(hex_digit(text[1]) * 16 + hex_digit(text[2]));
            text += 3;
        } else {
            *out++ = *text++;
        }
    }
    *out = 0;
}

void text_trim(char *text)
{
    static const char *space = " \t\r\n";
    size_t start = strspn(text, space), size = strlen(text + start);
    memmove(text, text + start, size + 1);
    while (size > 0 && strchr(space, text[size - 1])) text[--size] = 0;
}

void text_limit(char *text, int characters)
{
    for (; *text; text++) {
        if (((unsigned char)*text & 0xC0) != 0x80 && characters-- == 0) {
            *text = 0;
            return;
        }
    }
}

int64_t file_size(const char *path)
{
    FILE *file = file_open(path, "rb");
    int64_t size;
    if (!file) return 0;
    seek_to(file, 0, SEEK_END);
    size = position_of(file);
    fclose(file);
    return size;
}

int file_exists(const char *path)
{
    FILE *file = file_open(path, "rb");
    if (!file) return 0;
    fclose(file);
    return 1;
}

int file_copy(const char *from, const char *to)
{
    FILE *in = file_open(from, "rb"), *out = in ? file_open(to, "wb") : NULL;
    char data[65536];
    size_t size;
    int good = in && out;
    while (good && (size = fread(data, 1, sizeof(data), in)) > 0) good = fwrite(data, 1, size, out) == size;
    if (in) {
        if (ferror(in)) good = 0;
        fclose(in);
    }
    if (out && fclose(out) != 0) good = 0;
    if (out && !good) file_remove(to);
    return good;
}

static const uint32_t rounds[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static uint32_t rotate(uint32_t value, int count) { return value >> count | value << (32 - count); }

static void hash_block(uint32_t state[8], const uint8_t *data)
{
    uint32_t w[64], v[8];
    int i;
    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)data[i * 4] << 24 | (uint32_t)data[i * 4 + 1] << 16 | (uint32_t)data[i * 4 + 2] << 8 | data[i * 4 + 3];
    for (; i < 64; i++) {
        uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (rotate(a, 7) ^ rotate(a, 18) ^ a >> 3) + w[i - 7] + (rotate(b, 17) ^ rotate(b, 19) ^ b >> 10);
    }
    memcpy(v, state, sizeof(v));
    for (i = 0; i < 64; i++) {
        uint32_t t1 = v[7] + (rotate(v[4], 6) ^ rotate(v[4], 11) ^ rotate(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + rounds[i] + w[i];
        uint32_t t2 = (rotate(v[0], 2) ^ rotate(v[0], 13) ^ rotate(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(uint32_t));
        v[4] += t1;
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++) state[i] += v[i];
}

int file_sha256(const char *path, char hex[65])
{
    uint32_t state[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    uint8_t block[128];
    uint64_t total = 0;
    size_t size, blocks;
    int i;
    FILE *file = file_open(path, "rb");
    if (!file) return 0;
    while ((size = fread(block, 1, 64, file)) == 64) {
        hash_block(state, block);
        total += 64;
    }
    if (ferror(file)) {
        fclose(file);
        return 0;
    }
    fclose(file);
    total = (total + size) * 8;
    memset(block + size, 0, sizeof(block) - size);
    block[size] = 0x80;
    blocks = size < 56 ? 1 : 2;
    for (i = 0; i < 8; i++) block[blocks * 64 - 1 - (size_t)i] = (uint8_t)(total >> (i * 8));
    hash_block(state, block);
    if (blocks == 2) hash_block(state, block + 64);
    for (i = 0; i < 8; i++) snprintf(hex + i * 8, 9, "%08x", state[i]);
    return 1;
}
