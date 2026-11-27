#include <string.h>
#include <proto/utility.h>
#include "command.h"

static int copy_arg(char *target, size_t size, LONG argument)
{
    const char *value = (const char *)argument;
    if (!value)
        return 1;
    if (strlen(value) >= size)
        return 0;
    strcpy(target, value);
    return 1;
}

int an_parse(const LONG *args, struct ANRequest *request)
{
    struct ANEvent *event;
    const char *level = (const char *)args[6];
    const char *dnd = (const char *)args[12];
    int modes = 0;
    memset(request, 0, sizeof(*request));
    request->operation = AN_POST;
    if (args[7]) { request->operation = AN_UPDATE; ++modes; }
    if (args[8]) { request->operation = AN_WITHDRAW; ++modes; }
    if (args[9]) { request->operation = AN_STATUS; ++modes; }
    if (args[10]) { request->operation = AN_OPEN_HISTORY; ++modes; }
    if (args[11]) { request->operation = AN_STOP; ++modes; }
    if (dnd) {
        request->operation = AN_SET_DND;
        ++modes;
        if (!Stricmp((STRPTR)dnd, "ON"))
            request->value = (ANNumber)~0UL;
        else if (!Stricmp((STRPTR)dnd, "HOUR"))
            request->value = 3600;
        else if (Stricmp((STRPTR)dnd, "OFF"))
            return 0;
    }
    if (modes > 1)
        return 0;
    event = &request->event;
    if (!copy_arg(event->app, sizeof(event->app), args[0]) ||
        !copy_arg(event->title, sizeof(event->title), args[1]) ||
        !copy_arg(event->body, sizeof(event->body), args[2]) ||
        !copy_arg(event->event, sizeof(event->event), args[3]) ||
        !copy_arg(event->source, sizeof(event->source), args[4]) ||
        !copy_arg(event->name, sizeof(event->name), args[5]) ||
        !copy_arg(event->group, sizeof(event->group), args[14]))
        return 0;
    if (level) {
        if (!Stricmp((STRPTR)level, "WARN") || !Stricmp((STRPTR)level, "WARNING"))
            event->severity = AN_WARNING;
        else if (!Stricmp((STRPTR)level, "ERROR"))
            event->severity = AN_ERROR;
        else if (Stricmp((STRPTR)level, "INFO"))
            return 0;
    }
    if (!strcmp(event->app, "AmIRC") && event->source[0])
        strcpy(event->action, "show");
    if (args[13])
        request->flags = AN_ATTENTION;
    if (args[16]) {
        if (request->operation != AN_POST || !event->group[0] || event->event[0])
            return 0;
        request->flags |= AN_COALESCE_GROUP;
    }
    if (args[15]) {
        if (*(const LONG *)args[15] <= 0)
            return 0;
        event->expires = *(const LONG *)args[15];
    }
    if (args[17]) {
        const char *job = (const char *)args[17];
        LONG progress = args[18] ? *(const LONG *)args[18] : (LONG)AN_JOB_UNKNOWN;
        if ((request->operation != AN_POST && request->operation != AN_UPDATE) ||
            !event->event[0] || args[16] || (args[18] && (progress < 0 || progress > 100)))
            return 0;
        if (!Stricmp((STRPTR)job, "RUNNING"))
            event->presentation = AN_JOB_RUNNING;
        else if (!Stricmp((STRPTR)job, "COMPLETE"))
            event->presentation = AN_JOB_COMPLETE;
        else if (!Stricmp((STRPTR)job, "FAILED"))
            event->presentation = AN_JOB_FAILED;
        else
            return 0;
        request->flags |= AN_JOB;
        request->value = progress;
    } else if (args[18]) {
        return 0;
    }
    return 1;
}
