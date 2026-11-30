/* Use an isolated guest. BURST requires Save history; the default disables it. */
#include <stdio.h>
#include <string.h>
#include <exec/memory.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include "aminotis.h"
#include "native.h"
#include "settings.h"

static struct ANClient client;
static struct ANResponse response;

static int window_visible(const char *title)
{
    struct Screen *screen = LockPubScreen(NULL);
    struct Window *window;
    ULONG lock;
    int found = 0;
    if (screen) {
        lock = LockIBase(0);
        for (window = screen->FirstWindow; window; window = window->NextWindow) {
            if (window->Title && !strcmp((const char *)window->Title, title)) {
                found = 1;
                break;
            }
        }
        UnlockIBase(lock);
        UnlockPubScreen(NULL, screen);
    }
    return found;
}

static int run_profile(int low)
{
    struct ANRequest request;
    struct timeval before, after;
    ULONG available, running, capacity, popups, popup_wake, writer_wake;
    unsigned i;
    LONG elapsed;
    if (!an_set_option(AN_LOW_OPT, low)) {
        puts("FAIL setting memory profile");
        return 0;
    }
    available = AvailMem(MEMF_PUBLIC);
    if (!an_launch("AmiNotis:AmiNotisService")) {
        puts("FAIL starting service");
        return 0;
    }
    an_request(&request, AN_DIAGNOSTICS);
    for (i = 0; i < 30; ++i) {
        Delay(25);
        if (an_call(&client, &request, &response, 25) == AN_OK)
            break;
    }
    if (i == 30 || !an_launch("AmiNotis:AmiNotisPresenter")) {
        puts("FAIL waiting for service diagnostics");
        return 0;
    }
    Delay(160);
    if (an_call(&client, &request, &response, 25) != AN_OK) {
        puts("FAIL reading service diagnostics after settling");
        return 0;
    }
    capacity = response.count;
    popups = response.more;
    running = AvailMem(MEMF_PUBLIC);
    popup_wake = response.page.events[0].id;
    writer_wake = response.page.events[1].id;
    Delay(100);
    if (an_call(&client, &request, &response, 25) != AN_OK)
        return 0;
    popup_wake = response.page.events[0].id - popup_wake;
    writer_wake = response.page.events[1].id - writer_wake;

    an_request(&request, AN_POST);
    strcpy(request.event.app, "AmiNotisBenchmark");
    strcpy(request.event.title, "Popup latency");
    GetSysTime(&before);
    if (an_call(&client, &request, &response, 100) != AN_OK) {
        puts("FAIL submitting probe event");
        return 0;
    }
    for (i = 0; i < 100 && !window_visible("AmiNotis Popup"); ++i)
        Delay(1);
    GetSysTime(&after);
    elapsed = (after.tv_secs - before.tv_secs) * 1000000UL + after.tv_micro - before.tv_micro;
    printf("%s history=%lu popups=%lu public-memory-delta=%ld popup-us=%ld%s idle-wakes=%lu/%lu\n",
        low ? "low" : "standard", capacity, popups, (LONG)available - (LONG)running,
        elapsed, i == 100 ? " (timed out)" : "", popup_wake, writer_wake);

    an_request(&request, AN_STOP);
    an_call(&client, &request, &response, 25);
    an_close(&client);
    Delay(340);
    return i < 100;
}

#define BURST_SIZE 16

static LONG elapsed_since(const struct timeval *before)
{
    struct timeval after;
    GetSysTime(&after);
    return (after.tv_secs - before->tv_secs) * 1000000UL + after.tv_micro - before->tv_micro;
}

static int run_burst(void)
{
    struct ANClient producers[BURST_SIZE] = {{0}};
    struct MsgPort *burst_reply;
    struct ANRequest request;
    struct timeval before;
    ULONG baseline, ready, minimum, current, saved, dropped, skipped = 0;
    struct ANEvent initial_view;
    unsigned i, tick, next = 0, accepted = 0, submitted = 0, replies = 0;
    unsigned rate_limited = 0, full = 0, other = 0;
    ULONG accepted_ids[BURST_SIZE], stored = 0;
    LONG popup = -1, inbox = -1, queue = -1, history = -1;
    int rc = 20;

    baseline = AvailMem(MEMF_PUBLIC);
    burst_reply = CreateMsgPort();
    if (!burst_reply)
        return rc;
    if (!an_launch("AmiNotis:AmiNotisService"))
        goto done;
    an_request(&request, AN_DIAGNOSTICS);
    for (i = 0; i < 20; ++i) {
        Delay(25);
        if (an_call(&client, &request, &response, 25) == AN_OK)
            break;
    }
    if (i == 20 || !an_launch("AmiNotis:AmiNotisPresenter") || !an_launch("AmiNotis:AmiNotisDashboard"))
        goto done;
    Delay(550);
    if (!window_visible("AmiNotis Dashboard") ||
        an_call(&client, &request, &response, 50) != AN_OK || response.status.dnd) {
        puts("FAIL dashboard or service did not settle");
        goto done;
    }
    saved = response.id;
    initial_view = response.page.events[3];
    dropped = response.status.presentation_dropped;
    ready = AvailMem(MEMF_PUBLIC);
    an_request(&request, AN_POST);
    strcpy(request.event.app, "AmiNotisBenchmark");
    GetSysTime(&before);
    /* Submit as one burst so the service has the full queue at once. */
    Forbid();
    for (i = 0; i < BURST_SIZE; ++i) {
        sprintf(request.event.source, "Worker%u", i / 4);
        sprintf(request.event.title, "Burst notification %u", i + 1);
        producers[i].reply = burst_reply;
        if (an_submit(&producers[i], &request) == AN_OK)
            ++submitted;
    }
    minimum = AvailMem(MEMF_PUBLIC);
    Permit();
    an_request(&request, AN_DIAGNOSTICS);
    for (tick = 0; tick < 1000; ++tick) {
        current = AvailMem(MEMF_PUBLIC);
        if (current < minimum)
            minimum = current;
        if (popup < 0 && window_visible("AmiNotis Popup"))
            popup = elapsed_since(&before);
        /* A shared port avoids exhausting task signals on a 16-post burst. */
        while (next < BURST_SIZE) {
            if (producers[next].pending) {
                if (!an_receive(&producers[next], &response))
                    break;
                ++replies;
                if (response.result == AN_OK)
                    accepted_ids[accepted++] = response.id;
                else if (response.result == AN_BUSY)
                    ++rate_limited;
                else if (response.result == AN_INBOX_FULL)
                    ++full;
                else
                    ++other;
            }
            ++next;
        }
        if (inbox < 0 && replies == submitted)
            inbox = elapsed_since(&before);
        if (inbox >= 0 && (queue < 0 || history < 0) && tick % 5 == 0 &&
            an_call(&client, &request, &response, 25) == AN_OK) {
            skipped = response.status.presentation_dropped - dropped;
            if (queue < 0 && !response.page.events[2].id)
                queue = elapsed_since(&before);
            if (history < 0 && response.id > saved)
                history = elapsed_since(&before);
        }
        if (queue >= 0 && history >= 0 && popup >= 0)
            break;
        Delay(1);
    }
    printf("burst sent=%u accepted=%u replies=%u ready-delta=%ld peak-sampled-delta=%ld "
           "min-free=%lu first-popup-us=%ld replies-us=%ld presenter-drain-us=%ld "
           "history-save-us=%ld presentation-omitted=%lu\n",
           submitted, accepted, replies, (LONG)baseline - (LONG)ready,
           (LONG)baseline - (LONG)minimum, minimum, popup, inbox, queue, history, skipped);
    for (i = 0; i < 20; ++i) {
        if (an_call(&client, &request, &response, 25) == AN_OK &&
            response.page.events[3].attention != initial_view.attention)
            break;
        Delay(5);
    }
    if (response.result == AN_OK) {
        printf("dashboard history-pages=%lu source-pages=%lu snapshot-attempts=%lu completed=%lu\n",
               response.page.events[3].id - initial_view.id,
               response.page.events[3].created - initial_view.created,
               response.page.events[3].updated - initial_view.updated,
               response.page.events[3].attention - initial_view.attention);
    }
    an_request(&request, AN_LIST);
    strcpy(request.event.app, "AmiNotisBenchmark");
    request.flags = AN_INCLUDE_SNOOZED;
    for (;;) {
        unsigned row;
        if (an_call(&client, &request, &response, 50) != AN_OK) {
            puts("FAIL unable to verify stored burst notifications");
            goto done;
        }
        for (row = 0; row < response.count; ++row)
            for (i = 0; i < accepted; ++i)
                if (response.page.events[row].id == accepted_ids[i])
                    ++stored;
        if (!response.more)
            break;
        if (!response.count || request.offset + response.count >= AN_MAX_HISTORY)
            goto done;
        request.offset += response.count;
        request.flags |= AN_VIEW_SNAPSHOT;
        an_use_cursor(&request, &response.status);
    }
    printf("burst attempted=%u submit-failed=%u rate-limited=%u inbox-full=%u other=%u stored=%lu\n",
           BURST_SIZE, BURST_SIZE - submitted, rate_limited, full, other, stored);
    if (accepted == BURST_SIZE && stored == BURST_SIZE && popup >= 0 && queue >= 0 && history >= 0)
        rc = 0;
done:
    for (i = 0; i < BURST_SIZE; ++i) {
        producers[i].reply = NULL;
        an_close(&producers[i]);
    }
    DeleteMsgPort(burst_reply);
    an_request(&request, AN_STOP);
    an_call(&client, &request, &response, 50);
    return rc;
}

static int full_snapshot(const char *query, ULONG expected)
{
    struct ANRequest request;
    struct ANStatus cursor = {0};
    struct timeval start;
    ULONG rows = 0, pages = 0;
    an_request(&request, AN_LIST);
    strcpy(request.event.app, "FullInboxQA");
    strcpy(request.event.title, query);
    GetSysTime(&start);
    do {
        an_use_cursor(&request, &cursor);
        request.offset = rows;
        if (an_call(&client, &request, &response, 100) != AN_OK ||
            (response.more && !response.count))
            return 0;
        cursor = response.status;
        request.flags |= AN_VIEW_SNAPSHOT;
        rows += response.count;
        ++pages;
    } while (response.more && rows <= AN_MAX_HISTORY);
    printf("query=%s rows=%lu pages=%lu snapshot-us=%ld\n",
           query[0] ? query : "all", rows, pages, elapsed_since(&start));
    return !response.more && rows == expected;
}

static int run_full(void)
{
    struct ANRequest request;
    ULONG i, capacity;
    int ok = 0;
    if (!an_launch("AmiNotis:AmiNotisService"))
        return 20;
    Delay(100);
    an_request(&request, AN_STATUS);
    if (an_call(&client, &request, &response, 100) != AN_OK || response.status.count) {
        puts("FAIL full-inbox benchmark requires a running service with empty history");
        goto stop;
    }
    capacity = an_option(AN_LOW_OPT) ? AN_LOW_HISTORY : AN_MAX_HISTORY;
    for (i = 0; i < capacity; ++i) {
        an_request(&request, AN_POST);
        strcpy(request.event.app, "FullInboxQA");
        sprintf(request.event.source, "Worker%lu", i / 4);
        request.event.severity = AN_WARNING;
        sprintf(request.event.title, i == 0 ? "FindMe %lu" : "Full inbox event %lu", i);
        if (an_call(&client, &request, &response, 100) != AN_OK) {
            printf("FAIL full-inbox post %lu, result %lu\n", i, response.result);
            goto stop;
        }
    }
    ok = full_snapshot("", capacity) && full_snapshot("FindMe", 1) && full_snapshot("", capacity);
stop:
    an_request(&request, AN_STOP);
    an_call(&client, &request, &response, 100);
    return ok ? 0 : 20;
}

int main(int argc, char **argv)
{
    struct ANClock clock;
    int old, ok, standard;
    int burst = argc == 2 && !strcmp(argv[1], "BURST");
    int full = argc == 2 && !strcmp(argv[1], "FULL");
    Forbid();
    ok = FindPort(AN_PORT) == NULL;
    Permit();
    if (!ok || an_option(AN_HISTORY_OPT) != burst || !an_clock_open(&clock)) {
        puts("FAIL benchmark requires a stopped service and the expected Save history setting");
        return 20;
    }
    if (full) {
        ok = run_full();
        an_close(&client);
        an_clock_close(&clock);
        return ok;
    }
    if (burst) {
        ok = run_burst();
        an_close(&client);
        an_clock_close(&clock);
        return ok;
    }
    old = an_option(AN_LOW_OPT);
    standard = run_profile(0);
    ok = run_profile(1) && standard;
    an_set_option(AN_LOW_OPT, old);
    an_close(&client);
    an_clock_close(&clock);
    return ok ? 0 : 20;
}
