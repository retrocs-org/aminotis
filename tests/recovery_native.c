/* Requires a disposable guest. Changes quiet-hours preferences and restarts the service. */
#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include "aminotis.h"
#include "native.h"
#include "settings.h"

static struct ANClient client;
static struct ANResponse reply;
static struct ANRequest request;

static int available(void)
{
    unsigned tries;
    for (tries = 0; tries < 40; ++tries) {
        an_request(&request, AN_STATUS);
        if (an_call(&client, &request, &reply, 50) == AN_OK)
            return 1;
        Delay(25);
    }
    return 0;
}

static int query(const char *app, const char *source)
{
    an_request(&request, AN_LIST);
    strcpy(request.event.app, app);
    strcpy(request.event.source, source);
    return an_call(&client, &request, &reply, 100) == AN_OK;
}

static int expect(int pass, const char *report)
{
    printf("%s %s\n", pass ? "PASS" : "FAIL", report);
    fflush(stdout);
    return pass;
}

static int restart(void)
{
    an_request(&request, AN_STOP);
    if (an_call(&client, &request, &reply, 100) != AN_OK)
        return 0;
    Delay(300);
    return an_launch("AmiNotis:AmiNotisService") && available();
}

static int run(void)
{
    struct ANPolicy policy = {0, 0, 0, 0, 0};
    struct ANStatus cursor;
    ULONG id;
    unsigned tries;
    if (!expect(available() && reply.status.dnd, "service starts during quiet hours"))
        return 0;
    cursor = reply.status;
    an_request(&request, AN_POST);
    request.flags = AN_COALESCE_GROUP;
    strcpy(request.event.app, "RecoveryQA");
    strcpy(request.event.source, "Room");
    strcpy(request.event.group, "thread");
    strcpy(request.event.title, "Before restart");
    if (!expect(an_call(&client, &request, &reply, 100) == AN_OK, "posted quiet event"))
        return 0;
    id = reply.id;
    strcpy(request.event.title, "Latest group title");
    if (!expect(an_call(&client, &request, &reply, 100) == AN_REPLACED && reply.id == id,
                "group replaced by stable ID"))
        return 0;
    an_request(&request, AN_WATCH);
    an_use_cursor(&request, &cursor);
    if (!expect(an_call(&client, &request, &reply, 100) == AN_OK &&
                reply.more == AN_WATCH_RESYNC && (reply.id & AN_CHANGE_HISTORY),
                "watch catches missed changes"))
        return 0;
    cursor = reply.status;
    if (!expect(restart(), "restarted native service"))
        return 0;
    an_request(&request, AN_WATCH);
    an_use_cursor(&request, &cursor);
    if (!expect(an_call(&client, &request, &reply, 100) == AN_OK &&
                an_watch_resync(&cursor, &reply), "old watch cursor detects new session"))
        return 0;
    if (!expect(query("RecoveryQA", "Room") && reply.count == 1 &&
                AN_GROUP_COUNT(reply.page.events[0].presentation) == 2 &&
                !strcmp(reply.page.events[0].title, "Latest group title"),
                "group count survives history reload"))
        return 0;

    an_request(&request, AN_RELOAD_RULES);
    if (!an_set_policy(&policy) || an_call(&client, &request, &reply, 100) != AN_OK)
        return 0;
    for (tries = 0; tries < 20; ++tries) {
        Delay(25);
        if (query("AmiNotis", "QuietHours") && reply.count)
            break;
    }
    if (!expect(tries < 20 && reply.count == 1 &&
                strstr(reply.page.events[0].body, "RecoveryQA/Room: 1") != NULL,
                "restored digest contains original source and count"))
        return 0;
    return expect(restart() && query("AmiNotis", "QuietHours") && reply.count == 1,
                  "digest remains in inbox after another restart");
}

int main(void)
{
    ULONG minute = (an_wall_seconds() / 60) % 1440;
    struct ANPolicy policy = {1, (minute + 1439) % 1440, (minute + 15) % 1440, 0, 0};
    int ok = an_set_policy(&policy) && an_set_option(AN_HISTORY_OPT, 1) &&
             an_launch("AmiNotis:AmiNotisService") && run();
    an_request(&request, AN_STOP);
    an_call(&client, &request, &reply, 100);
    an_close(&client);
    return ok ? RETURN_OK : RETURN_FAIL;
}
