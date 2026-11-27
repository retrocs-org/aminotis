#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include "aminotis.h"
#include "native.h"
#include "settings.h"

static struct ANClient client;
static struct ANRequest request;
static struct ANResponse reply;

static int active(void)
{
    int found;
    Forbid();
    found = FindPort(AN_PORT) || FindPort(AN_HISTORY_PORT) || FindPort("AMINOTIS.PRESENTER");
    Permit();
    return found;
}

static int popup(void)
{
    struct Screen *screen = LockPubScreen(NULL);
    struct Window *window;
    ULONG lock;
    int found = 0;
    if (screen) {
        lock = LockIBase(0);
        for (window = screen->FirstWindow; window; window = window->NextWindow)
            if (window->Title && !strcmp((const char *)window->Title, "AmiNotis Popup")) {
                found = 1;
                break;
            }
        UnlockIBase(lock);
        UnlockPubScreen(NULL, screen);
    }
    return found;
}

static int call(enum ANOperation operation)
{
    request.operation = operation;
    return an_call(&client, &request, &reply, 100) == AN_OK;
}

static int round_trip(unsigned cycle)
{
    struct timeval from, to;
    ULONG before, largest;
    unsigned i;
    before = AvailMem(MEMF_PUBLIC);
    largest = AvailMem(MEMF_PUBLIC | MEMF_LARGEST);
    if (!an_launch("AmiNotis:AmiNotisService"))
        return 0;
    an_request(&request, AN_STATUS);
    for (i = 0; i < 45; ++i) {
        Delay(10);
        if (call(AN_STATUS))
            break;
    }
    if (i == 45 || !an_launch("AmiNotis:AmiNotisPresenter"))
        return 0;
    for (i = 0; i < 50; ++i) {
        int available;
        Forbid();
        available = FindPort(AN_PRESENTER_PORT) != NULL;
        Permit();
        if (available)
            break;
        Delay(1);
    }
    if (i == 50)
        return 0;
    an_request(&request, AN_POST);
    strcpy(request.event.app, "Soak");
    strcpy(request.event.title, "Visible popup probe");
    GetSysTime(&from);
    if (!call(AN_POST))
        return 0;
    for (i = 0; i < 200 && !popup(); ++i)
        Delay(1);
    GetSysTime(&to);
    if (i == 200)
        return 0;

    for (i = 0; i < 18; ++i) {
        an_request(&request, AN_POST);
        strcpy(request.event.app, "Soak");
        sprintf(request.event.source, "sender-%u", i / 3);
        sprintf(request.event.event, "event-%u", i);
        strcpy(request.event.title, "Soak event");
        if (!call(AN_POST))
            return 0;
        an_close(&client);
    }

    an_request(&request, AN_STATUS);
    if (!call(AN_STATUS) || reply.status.count != 19)
        return 0;
    an_request(&request, AN_READ_ALL);
    request.revision = reply.status.revision;
    request.epoch = reply.status.epoch;
    request.epoch_fraction = reply.status.epoch_fraction;
    if (!call(AN_READ_ALL) || reply.status.unread)
        return 0;
    an_request(&request, AN_STOP);
    if (!call(AN_STOP))
        return 0;
    an_close(&client);
    for (i = 0; i < 70 && active(); ++i)
        Delay(10);
    if (active())
        return 0;
    Delay(25);
    printf("%u free=%lu->%lu largest=%lu->%lu popup-us=%lu\n", cycle,
        before, AvailMem(MEMF_PUBLIC), largest,
        AvailMem(MEMF_PUBLIC | MEMF_LARGEST),
        (to.tv_secs - from.tv_secs) * 1000000UL + to.tv_micro - from.tv_micro);
    fflush(stdout);
    return 1;
}

int main(int argc, char **argv)
{
    struct ANClock timer;
    unsigned rounds = argc > 1 ? (unsigned)atoi(argv[1]) : 12;
    unsigned i;
    if (!rounds || rounds > 100 || active() || an_option(AN_HISTORY_OPT) || !an_clock_open(&timer))
        return 20;
    for (i = 1; i <= rounds; ++i) {
        if (!round_trip(i))
            break;
    }
    an_close(&client);
    an_clock_close(&timer);
    if (i <= rounds) {
        printf("FAIL cycle %u\n", i);
        return 20;
    }
    puts("PASS soak");
    return 0;
}
