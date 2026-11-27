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
    LONG args[AN_ARGUMENTS];
    int result;

    memset(args, 0, sizeof(args));
    parser = ReadArgs(AN_TEMPLATE, args, NULL);
    if (!parser) {
        PrintFault(IoErr(), "AmiNotisNotify");
        return RETURN_ERROR;
    }
    result = an_parse(args, &request);
    FreeArgs(parser);
    if (!result) {
        puts("Invalid command or argument length.");
        return RETURN_ERROR;
    }
    result = an_call(&client, &request, &response, 100);
    an_close(&client);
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
