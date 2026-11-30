#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include "command.h"

static struct ANResponse response;

int main(void)
{
    struct ANClient client = {0};
    struct ANRequest request;
    struct RDArgs *parser;
    LONG args[AN_ARGUMENTS + 2];
    LONG ttl;
    int result, machine;

    memset(args, 0, sizeof(args));
    parser = ReadArgs(AN_SHELL_TEMPLATE, args, NULL);
    if (!parser) {
        PrintFault(IoErr(), "AmiNotisNotify");
        return RETURN_ERROR;
    }
    result = an_parse(args, &request);
    machine = args[AN_ARGUMENTS] != 0;
    ttl = args[AN_ARGUMENTS + 1] ? *(const LONG *)args[AN_ARGUMENTS + 1] : 0;
    if (args[AN_ARGUMENTS + 1]) {
        struct DateStamp stamp;
        ULONG now;
        DateStamp(&stamp);
        now = stamp.ds_Days * 86400UL + stamp.ds_Minute * 60UL + stamp.ds_Tick / TICKS_PER_SECOND;
        if (ttl <= 0 || (ULONG)ttl > ~0UL - now || request.event.expires ||
            (request.operation != AN_POST && request.operation != AN_UPDATE))
            result = 0;
        else
            request.event.expires = now + ttl;
    }
    FreeArgs(parser);
    if (!result || (machine && request.operation != AN_STATUS)) {
        puts("Invalid command or argument length.");
        return RETURN_ERROR;
    }
    result = an_call(&client, &request, &response, 100);
    an_close(&client);
    if (machine) {
        if (result == AN_UNAVAILABLE) {
            puts("state=stopped");
            return RETURN_ERROR;
        }
        if (result != AN_OK) {
            printf("state=unknown result=%d\n", result);
            return RETURN_FAIL;
        }
        printf("state=running storage=%s unread=%lu count=%lu dropped=%lu revision=%lu\n",
               response.status.storage == 2 ? "failed" :
               response.status.storage == 0 ? "session" : "enabled",
               response.status.unread, response.status.count,
               response.status.dropped, response.status.revision);
        return response.status.storage == 2 ? RETURN_WARN : RETURN_OK;
    }
    if (result != AN_OK && result != AN_REPLACED) {
        if (result == AN_INBOX_FULL)
            puts("Inbox capacity reached. Notification skipped.");
        else
            printf("AmiNotis request failed (%d).\n", result);
        return RETURN_ERROR;
    }
    if (request.operation == AN_STATUS)
        printf("Running. %lu unread of %lu, DND %s, %lu source summaries.\n",
               response.status.unread, response.status.count,
               response.status.dnd ? "on" : "off", response.status.sources);
    else if (response.id)
        printf("%lu\n", response.id);
    return RETURN_OK;
}
