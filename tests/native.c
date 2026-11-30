#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include "aminotis.h"

static struct ANResponse reply, watch_reply;
static struct ANClient writer, reader;

static int fail(const char *text)
{
    printf("FAIL %s\n", text);
    an_close(&writer);
    an_close(&reader);
    return 10;
}

int main(void)
{
    struct ANRequest req;
    struct ANStatus snapshot;
    unsigned i;
    ULONG read_id, dismissed_id;
    an_request(&req, AN_STATUS);
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("discover");
    snapshot = reply.status;
    an_request(&req, AN_WATCH);
    req.epoch = snapshot.epoch;
    req.epoch_fraction = snapshot.epoch_fraction;
    req.revision = snapshot.revision;
    if (an_submit(&reader, &req) != AN_OK)
        return fail("watch");
    Delay(3);
    an_request(&req, AN_POST);
    strcpy(req.event.app, "NativeQA");
    strcpy(req.event.event, "concurrent");
    strcpy(req.event.title, "Watch change");
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("post");
    for (i = 0; i < 100 && !an_receive(&reader, &watch_reply); ++i)
        Delay(1);
    if (i == 100 || watch_reply.result != AN_OK || watch_reply.status.revision <= snapshot.revision)
        return fail("watch reply");
    an_request(&req, AN_READ_ALL);
    req.epoch = snapshot.epoch;
    req.epoch_fraction = snapshot.epoch_fraction;
    req.revision = snapshot.revision;
    if (an_call(&writer, &req, &reply, 100) != AN_OK || reply.status.unread != 1)
        return fail("snapshot acknowledgement");
    an_request(&req, AN_WATCH);
    req.epoch = reply.status.epoch;
    req.epoch_fraction = reply.status.epoch_fraction;
    req.revision = reply.status.revision;
    if (an_call(&reader, &req, &watch_reply, 3) != AN_TIMEOUT)
        return fail("watch cancellation on timeout");
    an_request(&req, AN_WATCH);
    req.epoch = reply.status.epoch;
    req.epoch_fraction = reply.status.epoch_fraction;
    req.revision = reply.status.revision;
    req.value = AN_CHANGE_DND;
    if (an_submit(&reader, &req) != AN_OK)
        return fail("filtered watch");
    an_request(&req, AN_SOURCE_SET);
    strcpy(req.source.app, "Test source");
    req.source.health = AN_ONLINE;
    if (an_call(&writer, &req, &reply, 100) != AN_OK ||
        an_receive(&reader, &watch_reply))
        return fail("unrelated change woke watcher");
    an_request(&req, AN_SET_DND);
    req.value = 60;
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("DND mutation");
    for (i = 0; i < 100 && !an_receive(&reader, &watch_reply); ++i)
        Delay(1);
    if (i == 100 || watch_reply.id != (AN_CHANGE_DND | AN_CHANGE_SOURCES))
        return fail("combined watch mask");
    an_request(&req, AN_SET_DND);
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("reset quiet");
    an_request(&req, AN_POST);
    strcpy(req.event.app, "ReconnectQA");
    strcpy(req.event.title, "Keep as read");
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("reconnect fixture post");
    read_id = reply.id;
    strcpy(req.event.title, "Dismiss while offline");
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("reconnect fixture second post");
    dismissed_id = reply.id;
    snapshot = reply.status;
    an_close(&reader);
    an_request(&req, AN_READ);
    an_use_cursor(&req, &snapshot);
    req.id = read_id;
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("offline read");
    an_request(&req, AN_DISMISS);
    an_use_cursor(&req, &reply.status);
    req.id = dismissed_id;
    if (an_call(&writer, &req, &reply, 100) != AN_OK)
        return fail("offline dismiss");
    an_request(&req, AN_WATCH);
    an_use_cursor(&req, &snapshot);
    req.value = AN_CHANGE_HISTORY | AN_CHANGE_UNREAD;
    if (an_call(&reader, &req, &watch_reply, 100) != AN_OK ||
        watch_reply.status.revision == snapshot.revision)
        return fail("reconnect catch-up watch");
    an_request(&req, AN_LIST);
    strcpy(req.event.app, "ReconnectQA");
    if (an_call(&reader, &req, &reply, 100) != AN_OK ||
        reply.count != 1 || reply.more || reply.page.events[0].id != read_id ||
        reply.page.events[0].unread)
        return fail("reconnect snapshot lost read or dismiss");
    an_close(&reader);
    an_close(&writer);
    puts("PASS SDK discovery, publish, watch, snapshot acknowledgement, cancellation and selective wakeup");
    return 0;
}
