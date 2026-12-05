/* SPDX-License-Identifier: MIT */
#include "translator.h"

#include <curl/curl.h>
#include <net/net.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRANSLATOR_RESPONSE_LIMIT (24u * 1024u)
#define TRANSLATOR_CA_FILE "/dev_hdd0/game/P5L000002/USRDIR/cacert.pem"

typedef struct {
    char *data;
    size_t size;
    size_t capacity;
} response_buffer;

static int curl_ready = 0;
static int net_ready = 0;
static char last_error[160] = "Translator is ready";

static size_t receive_body(char *ptr, size_t size, size_t count, void *userdata)
{
    response_buffer *buffer = (response_buffer *)userdata;
    size_t bytes = size * count;
    char *next;
    size_t capacity;

    if (!buffer || bytes > TRANSLATOR_RESPONSE_LIMIT - buffer->size)
        return 0;

    if (buffer->size + bytes + 1 > buffer->capacity) {
        capacity = buffer->capacity ? buffer->capacity : 2048;
        while (capacity < buffer->size + bytes + 1)
            capacity *= 2;
        if (capacity > TRANSLATOR_RESPONSE_LIMIT + 1)
            capacity = TRANSLATOR_RESPONSE_LIMIT + 1;
        next = (char *)realloc(buffer->data, capacity);
        if (!next)
            return 0;
        buffer->data = next;
        buffer->capacity = capacity;
    }

    memcpy(buffer->data + buffer->size, ptr, bytes);
    buffer->size += bytes;
    buffer->data[buffer->size] = '\0';
    return bytes;
}

static int append_utf8(char *out, size_t cap, size_t *used, unsigned long cp)
{
    unsigned char bytes[4];
    size_t n;

    if (cp <= 0x7f) {
        bytes[0] = (unsigned char)cp; n = 1;
    } else if (cp <= 0x7ff) {
        bytes[0] = (unsigned char)(0xc0 | (cp >> 6));
        bytes[1] = (unsigned char)(0x80 | (cp & 0x3f)); n = 2;
    } else if (cp <= 0xffff) {
        if (cp >= 0xd800 && cp <= 0xdfff) return 0;
        bytes[0] = (unsigned char)(0xe0 | (cp >> 12));
        bytes[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3f));
        bytes[2] = (unsigned char)(0x80 | (cp & 0x3f)); n = 3;
    } else if (cp <= 0x10ffff) {
        bytes[0] = (unsigned char)(0xf0 | (cp >> 18));
        bytes[1] = (unsigned char)(0x80 | ((cp >> 12) & 0x3f));
        bytes[2] = (unsigned char)(0x80 | ((cp >> 6) & 0x3f));
        bytes[3] = (unsigned char)(0x80 | (cp & 0x3f)); n = 4;
    } else {
        return 0;
    }

    if (*used + n >= cap) return 0;
    memcpy(out + *used, bytes, n);
    *used += n;
    out[*used] = '\0';
    return 1;
}

static int hex4(const char *p, unsigned long *value)
{
    int i;
    unsigned long v = 0;
    for (i = 0; i < 4; i++) {
        unsigned char c = (unsigned char)p[i];
        unsigned int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return 0;
        v = (v << 4) | d;
    }
    *value = v;
    return 1;
}

static int extract_translated_text(const char *json, char *out, size_t cap)
{
    const char *p = strstr(json, "\"translatedText\"");
    size_t used = 0;

    if (!p) return 0;
    p = strchr(p, ':');
    if (!p) return 0;
    while (*++p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {}
    if (*p++ != '"') return 0;
    out[0] = '\0';

    while (*p && *p != '"') {
        unsigned long cp;
        if ((unsigned char)*p >= 0x80) {
            unsigned char lead = (unsigned char)*p;
            size_t n = (lead >= 0xC2 && lead <= 0xDF) ? 2 :
                       (lead >= 0xE0 && lead <= 0xEF) ? 3 :
                       (lead >= 0xF0 && lead <= 0xF4) ? 4 : 0;
            size_t k;
            if (!n || used + n >= cap) return 0;
            for (k = 1; k < n; k++)
                if (((unsigned char)p[k] & 0xC0) != 0x80) return 0;
            memcpy(out + used, p, n);
            used += n;
            p += n;
            out[used] = '\0';
            continue;
        }
        if (*p != '\\') {
            cp = (unsigned char)*p++;
            if (!append_utf8(out, cap, &used, cp)) return 0;
            continue;
        }
        p++;
        if (!*p) return 0;
        switch (*p++) {
            case '"': cp = '"'; break;
            case '\\': cp = '\\'; break;
            case '/': cp = '/'; break;
            case 'b': cp = 8; break;
            case 'f': cp = 12; break;
            case 'n': cp = 10; break;
            case 'r': cp = 13; break;
            case 't': cp = 9; break;
            case 'u':
                if (!hex4(p, &cp)) return 0;
                p += 4;
                if (cp >= 0xd800 && cp <= 0xdbff && p[0] == '\\' && p[1] == 'u') {
                    unsigned long low;
                    if (hex4(p + 2, &low) && low >= 0xdc00 && low <= 0xdfff) {
                        cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                        p += 6;
                    }
                }
                break;
            default: return 0;
        }
        if (!append_utf8(out, cap, &used, cp)) return 0;
    }
    return *p == '"' && used > 0;
}

int translator_init(void)
{
    s32 net_rc;
    CURLcode rc;
    if (!net_ready) {
        net_rc = netInitialize();
        if (net_rc != 0) {
            snprintf(last_error, sizeof(last_error), "PS3 network init failed: %d", (int)net_rc);
            return -1;
        }
        net_ready = 1;
    }
    rc = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (rc != CURLE_OK) {
        snprintf(last_error, sizeof(last_error), "curl init failed: %d", (int)rc);
        netDeinitialize();
        net_ready = 0;
        return -1;
    }
    curl_ready = 1;
    snprintf(last_error, sizeof(last_error), "Ready");
    return 0;
}

void translator_shutdown(void)
{
    if (curl_ready) {
        curl_global_cleanup();
        curl_ready = 0;
    }
    if (net_ready) {
        netDeinitialize();
        net_ready = 0;
    }
}

const char *translator_last_error(void)
{
    return last_error;
}

int translator_translate(const char *text, const char *target,
                         char *output, size_t output_capacity)
{
    CURL *curl = NULL;
    CURLcode rc;
    char *escaped = NULL;
    char *url = NULL;
    long http_code = 0;
    response_buffer body;
    int result = -1;
    size_t url_size;

    memset(&body, 0, sizeof(body));
    if (!curl_ready && translator_init() != 0) return -1;
    if (!text || !*text || !target || !*target || !output || output_capacity < 2) {
        snprintf(last_error, sizeof(last_error), "Enter text and choose a target language");
        return -1;
    }
    if (strlen(text) > 500) {
        snprintf(last_error, sizeof(last_error), "Text limit is 500 UTF-8 bytes");
        return -1;
    }

    output[0] = '\0';
    curl = curl_easy_init();
    if (!curl) {
        snprintf(last_error, sizeof(last_error), "Could not create HTTPS request");
        goto done;
    }

    escaped = curl_easy_escape(curl, text, 0);
    if (!escaped) {
        snprintf(last_error, sizeof(last_error), "Could not encode input text");
        goto done;
    }

    url_size = strlen(escaped) + strlen(target) + 96;
    url = (char *)malloc(url_size);
    if (!url) {
        snprintf(last_error, sizeof(last_error), "Out of memory");
        goto done;
    }
    snprintf(url, url_size,
             "https://api.mymemory.translated.net/get?q=%s&langpair=autodetect%%7C%s&mt=1",
             escaped, target);

    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, receive_body);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "PS5-Premium-PS3-Translator/1.0");
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CAINFO, TRANSLATOR_CA_FILE);

    rc = curl_easy_perform(curl);
    if (rc != CURLE_OK) {
        snprintf(last_error, sizeof(last_error), "HTTPS error: %s", curl_easy_strerror(rc));
        goto done;
    }
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    if (http_code != 200 || !body.data) {
        snprintf(last_error, sizeof(last_error), "Translation server HTTP %ld", http_code);
        goto done;
    }
    if (!extract_translated_text(body.data, output, output_capacity)) {
        snprintf(last_error, sizeof(last_error), "No translation returned (check quota or language)");
        goto done;
    }

    snprintf(last_error, sizeof(last_error), "Translation complete");
    result = 0;

done:
    if (url) free(url);
    if (escaped) curl_free(escaped);
    if (curl) curl_easy_cleanup(curl);
    if (body.data) free(body.data);
    return result;
}
