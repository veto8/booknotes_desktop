#include "web.h"
#include "platform.h"
#include <curl/curl.h>
#include <stdlib.h>
#include <string.h>

#define MAX_TEXT (16 * 1024 * 1024)

typedef struct {
    char *data;
    size_t size;
} Text;

void web_prepare(void) { curl_global_init(CURL_GLOBAL_DEFAULT); }

static size_t add_text(char *data, size_t unit, size_t count, void *target)
{
    Text *text = target;
    size_t size = unit * count;
    char *room;
    if (text->size + size > MAX_TEXT) return 0;
    room = realloc(text->data, text->size + size + 1);
    if (!room) return 0;
    text->data = room;
    memcpy(room + text->size, data, size);
    text->size += size;
    room[text->size] = 0;
    return size;
}

static size_t add_file(char *data, size_t unit, size_t count, void *target)
{
    return fwrite(data, unit, count, target) * unit;
}

static int get(const char *url, curl_write_callback write, void *target, char **error)
{
    CURL *curl = curl_easy_init();
    CURLcode result;
    long status = 0;
    char *address = strncmp(url, "http://", 7) == 0 ? text_format("https://%s", url + 7) : text_copy(url);
    curl_easy_setopt(curl, CURLOPT_URL, address);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
#endif
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "Booknotes");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, target);
    result = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    free(address);
    if (result != CURLE_OK) *error = text_copy(curl_easy_strerror(result));
    else if (status != 200) *error = text_format("The server answered with status %ld.", status);
    return result == CURLE_OK && status == 200;
}

char *web_text(const char *url, char **error)
{
    Text text = { NULL, 0 };
    if (get(url, add_text, &text, error)) return text.data ? text.data : text_copy("");
    free(text.data);
    return NULL;
}

int web_download(const char *url, const char *path, char **error)
{
    FILE *file = file_open(path, "wb");
    int good;
    if (!file) {
        *error = text_copy("The book cannot be saved.");
        return 0;
    }
    good = get(url, add_file, file, error);
    if (fclose(file) != 0 && good) {
        *error = text_copy("The book cannot be saved.");
        good = 0;
    }
    if (!good) file_remove(path);
    return good;
}
