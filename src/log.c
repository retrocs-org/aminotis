#include <stdio.h>
#include <string.h>
#include <dos/rdargs.h>
#include <proto/dos.h>
#include <proto/utility.h>
#include "aminotis.h"

#define LOG_TEMPLATE "TAG/K,SOURCE/K,LEVEL/K,TITLE/K,ID/K,FILE/K,STDIN/S,REPORT/S,MESSAGE/M"
enum LogArgument { LOG_TAG, LOG_SOURCE, LOG_LEVEL, LOG_TITLE, LOG_ID, LOG_FILE,
                   LOG_STDIN, LOG_REPORT, LOG_MESSAGE, LOG_ARGUMENTS };

static struct ANResponse response;

static int copy_option(char *field, size_t capacity, LONG argument)
{
    const char *value = (const char *)argument;
    if (!value)
        return 1;
    if (strlen(value) >= capacity)
        return 0;
    strcpy(field, value);
    return 1;
}

static int from_words(char *text, size_t capacity, const char *const *words)
{
    size_t used = 0, length;
    unsigned i;
    for (i = 0; words[i]; ++i) {
        length = strlen(words[i]);
        if (length + (i != 0) >= capacity - used)
            return 0;
        if (i)
            text[used++] = ' ';
        memcpy(text + used, words[i], length);
        used += length;
    }
    text[used] = 0;
    return 1;
}

static int from_stream(char *text, size_t capacity, const char *file)
{
    BPTR stream = file ? Open((STRPTR)file, MODE_OLDFILE) : Input();
    char input[128];
    LONG length, i;
    size_t used = 0;
    int ok = 1;
    if (!stream)
        return 0;
    while (ok && (length = Read(stream, input, sizeof(input))) > 0) {
        for (i = 0; i < length; ++i) {
            if (input[i] == '\r')
                continue;
            if (!input[i] || used == capacity - 1) {
                ok = 0;
                break;
            }
            text[used++] = input[i];
        }
    }
    if (file)
        Close(stream);
    while (used && text[used - 1] == '\n')
        --used;
    text[used] = 0;
    return ok && length >= 0;
}

static int event_options(struct ANEvent *event, const LONG *args)
{
    const char *level = (const char *)args[LOG_LEVEL];
    const char *first_line;
    size_t length;
    strcpy(event->app, "Shell");
    if (!copy_option(event->app, sizeof(event->app), args[LOG_TAG]) || !event->app[0] ||
        !copy_option(event->source, sizeof(event->source), args[LOG_SOURCE]) ||
        !copy_option(event->title, sizeof(event->title), args[LOG_TITLE]) ||
        !copy_option(event->event, sizeof(event->event), args[LOG_ID]))
        return 0;
    if (level) {
        if (!Stricmp((STRPTR)level, "WARN") || !Stricmp((STRPTR)level, "WARNING"))
            event->severity = AN_WARNING;
        else if (!Stricmp((STRPTR)level, "ERROR"))
            event->severity = AN_ERROR;
        else if (Stricmp((STRPTR)level, "INFO"))
            return 0;
    }
    if (args[LOG_MESSAGE]) {
        if (args[LOG_FILE] || args[LOG_STDIN] ||
            !from_words(event->body, sizeof(event->body), (const char *const *)args[LOG_MESSAGE]))
            return 0;
    } else if (args[LOG_FILE] || args[LOG_STDIN]) {
        if ((args[LOG_FILE] && args[LOG_STDIN]) ||
            !from_stream(event->body, sizeof(event->body), (const char *)args[LOG_FILE]))
            return 0;
    }
    first_line = event->body + strspn(event->body, " \t\r\n");
    if (!*first_line)
        return 0;
    if (!event->title[0]) {
        length = strcspn(first_line, "\r\n");
        if (length >= sizeof(event->title))
            length = sizeof(event->title) - 1;
        memcpy(event->title, first_line, length);
        event->title[length] = 0;
    }
    return 1;
}

int main(void)
{
    struct ANClient client = {0};
    struct ANRequest request;
    struct RDArgs *parsed;
    LONG args[LOG_ARGUMENTS] = {0};
    int valid, result;
    parsed = ReadArgs(LOG_TEMPLATE, args, NULL);
    if (!parsed) {
        PrintFault(IoErr(), "AmiNotisLog");
        return RETURN_ERROR;
    }
    an_request(&request, AN_POST);
    valid = event_options(&request.event, args);
    FreeArgs(parsed);
    if (!valid) {
        fputs("AmiNotisLog: supply a message, FILE or STDIN. Body limit is 512 bytes.\n", stderr);
        return RETURN_ERROR;
    }
    result = an_call(&client, &request, &response, 100);
    an_close(&client);
    if (result != AN_OK && result != AN_REPLACED) {
        const char *reason = result == AN_UNAVAILABLE ? "bridge unavailable" :
                             result == AN_INBOX_FULL ? "inbox full" :
                             result == AN_BUSY ? "bridge busy or source rate limited" :
                             result == AN_TIMEOUT ? "request timed out" : "post rejected";
        fprintf(stderr, "AmiNotisLog: %s (%d).\n", reason, result);
        return RETURN_ERROR;
    }
    if (args[LOG_REPORT])
        printf("%lu\n", response.id);
    return RETURN_OK;
}
