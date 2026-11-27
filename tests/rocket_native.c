/* A local protocol-2 fixture. No AmiRocket account or server is needed. */
#include <stdio.h>
#include <string.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/rexxsyslib.h>
#include <rexx/rxslib.h>
#include <rexx/storage.h>
#include "aminotis.h"

struct RxsLib *RexxSysBase;
static struct ANClient client;
static struct ANResponse response;
static struct MsgPort *host;
static struct RexxMsg *hint;
static unsigned long remote_unread = 12;
static unsigned queries, subscriptions;

static void pump(void)
{
    struct RexxMsg *message;
    char result[128];
    const char *command;
    while ((message = (struct RexxMsg *)GetMsg(host)) != NULL) {
        if (message == hint) {
            DeleteArgstring(hint->rm_Args[0]);
            DeleteRexxMsg(hint);
            hint = NULL;
            continue;
        }
        command = (const char *)message->rm_Args[0];
        message->rm_Result1 = 0;
        message->rm_Result2 = 0;
        if (!strcmp(command, "DOCKSTATUS")) {
            ++queries;
            sprintf(result, "version=2 epoch=fixture connected=1 unread=%lu iconified=0", remote_unread);
            message->rm_Result2 = (LONG)CreateArgstring((STRPTR)result, strlen(result));
        } else if (!strcmp(command, "SUBSCRIBE AMINOTIS.AMIROCKET.EVENTS 2")) {
            ++subscriptions;
        } else if (strcmp(command, "SHOW")) {
            message->rm_Result1 = 10;
        }
        ReplyMsg(&message->rm_Node);
    }
}

static int source_is(unsigned long health, int known, unsigned long count,
                     unsigned long inbox)
{
    struct ANRequest request;
    unsigned i;
    an_request(&request, AN_SOURCE_LIST);
    if (an_call(&client, &request, &response, 8) != AN_OK ||
        response.status.unread != inbox)
        return 0;
    for (i = 0; i < response.count; ++i) {
        if (!strcmp(response.page.sources[i].source, "AMIROCKET.2") &&
            response.page.sources[i].health == health &&
            response.page.sources[i].count_known == (ULONG)known &&
            (!known || response.page.sources[i].unread == count))
            return 1;
    }
    return 0;
}

static int wait_source(unsigned long health, int known, unsigned long count,
                       unsigned long inbox, unsigned ticks)
{
    while (ticks) {
        pump();
        if (source_is(health, known, count, inbox))
            return 1;
        Delay(5);
        ticks -= 5;
    }
    return 0;
}

static int send_hint(void)
{
    static const char command[] = "AMIROCKET_EVENT2 fixture 2 MESSAGE";
    struct MsgPort *target;
    hint = CreateRexxMsg(host, NULL, NULL);
    if (!hint)
        return 0;
    hint->rm_Args[0] = CreateArgstring((STRPTR)command, sizeof(command) - 1);
    if (!hint->rm_Args[0])
        return 0;
    hint->rm_Action = RXCOMM;
    Forbid();
    target = FindPort("AMINOTIS.AMIROCKET.EVENTS");
    if (target)
        PutMsg(target, &hint->rm_Node);
    Permit();
    return target != NULL;
}

int main(void)
{
    const char *failure = "initial baseline";
    int ok = 0;

    RexxSysBase = (struct RxsLib *)OpenLibrary(RXSNAME, 36);
    host = RexxSysBase ? CreateMsgPort() : NULL;
    if (!host)
        return 20;
    host->mp_Node.ln_Name = "AMIROCKET.2";
    AddPort(host);

    if (!wait_source(AN_ONLINE, 1, 12, 0, 300) || !queries || !subscriptions)
        goto done;
    failure = "native hint and unread increase";
    remote_unread = 13;
    if (!send_hint())
        goto done;
    /* Handle the hint reply through the same native port without treating it
       as a command. The service must query before its 15-second fallback. */
    if (!wait_source(AN_ONLINE, 1, 13, 1, 300))
        goto done;
    failure = "disconnect preserves notification";
    RemPort(host);
    if (!wait_source(AN_OFFLINE, 0, 0, 1, 300)) {
        AddPort(host);
        goto done;
    }
    failure = "reattach baseline";
    remote_unread = 30;
    AddPort(host);
    if (!wait_source(AN_ONLINE, 1, 30, 1, 300))
        goto done;
    ok = 1;

done:
    RemPort(host);
    pump();
    DeleteMsgPort(host);
    an_close(&client);
    CloseLibrary((struct Library *)RexxSysBase);
    if (ok)
        puts("PASS AmiRocket v2 baseline, native hint, separate counts, disconnect and reattach");
    else
        printf("FAIL AmiRocket %s\n", failure);
    return ok ? 0 : 20;
}
