/* AmiNotisSubscriber [app [instance]]. Ctrl-C exits. */
#include <stdio.h>
#include <string.h>
#include <exec/tasks.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "aminotis.h"

static struct ANClient client;
static struct ANResponse reply;
static struct ANEvent inbox[AN_MAX_HISTORY];

static int snapshot(struct ANRequest *request, struct ANStatus *cursor)
{
    unsigned count = 0, i;
    do {
        request->offset = count;
        an_use_cursor(request, cursor);
        if (an_call(&client, request, &reply, 100) != AN_OK ||
            reply.count > AN_PAGE || count + reply.count > AN_MAX_HISTORY ||
            (reply.more && !reply.count))
            return 0;
        *cursor = reply.status;
        if (cursor->capabilities & AN_CAP_CHANGE_MASK)
            request->flags |= AN_VIEW_SNAPSHOT;
        memcpy(&inbox[count], reply.page.events, reply.count * sizeof(inbox[0]));
        count += reply.count;
    } while (reply.more);
    printf("Inbox at %lu.%06lu / %lu, %u matching entries\n",
           cursor->epoch, cursor->epoch_fraction, cursor->revision, count);
    for (i = 0; i < count; ++i) {
        ULONG repeats = AN_GROUP_COUNT(inbox[i].presentation);
        printf("  %s/%s #%lu %s %s", inbox[i].app, inbox[i].source, inbox[i].id,
               inbox[i].unread ? "[unread]" : "[read]", inbox[i].title);
        if (repeats > 1)
            printf(" [%lu]", repeats);
        putchar('\n');
    }
    fflush(stdout);
    return 1;
}

int main(int argc, char **argv)
{
    struct ANRequest list, watch;
    struct ANStatus cursor;
    ULONG signals;
    int offline = 0, refresh = 1, result;
    if (argc > 3 || (argc > 1 && strlen(argv[1]) >= sizeof(list.event.app)) ||
        (argc > 2 && strlen(argv[2]) >= sizeof(list.event.source))) {
        puts("Usage: AmiNotisSubscriber [app [instance]]");
        return RETURN_ERROR;
    }
    an_request(&list, AN_LIST);
    if (argc > 1)
        strcpy(list.event.app, argv[1]);
    if (argc > 2) {
        strcpy(list.event.source, argv[2]);
        list.flags |= AN_SOURCE_FILTER;
    }
    an_request(&watch, AN_WATCH);
    watch.value = AN_CHANGE_HISTORY | AN_CHANGE_UNREAD;

    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        if (refresh) {
            memset(&cursor, 0, sizeof(cursor));
            list.flags &= ~AN_VIEW_SNAPSHOT;
            if (!snapshot(&list, &cursor)) {
                if (!offline) {
                    puts("Waiting for an inbox snapshot...");
                    fflush(stdout);
                    offline = 1;
                }
                Delay(50);
                continue;
            }
            offline = refresh = 0;
        }
        an_use_cursor(&watch, &cursor);
        result = an_submit(&client, &watch);
        if (result != AN_OK) {
            refresh = 1;
            Delay(50);
            continue;
        }
        do {
            signals = Wait((1UL << client.reply->mp_SigBit) | SIGBREAKF_CTRL_C);
        } while (!(signals & SIGBREAKF_CTRL_C) && !an_receive(&client, &reply));
        if (signals & SIGBREAKF_CTRL_C)
            break;
        refresh = an_watch_resync(&cursor, &reply) ||
                  !(reply.status.capabilities & AN_CAP_CHANGE_MASK) ||
                  (reply.id & watch.value);
        cursor = reply.status;
    }
    an_close(&client);
    return RETURN_OK;
}
