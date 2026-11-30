#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "aminotis.h"
#include "settings.h"

static struct ANClient client;
static struct ANResponse response;

static int fail(const char *reason)
{
    printf("FAIL %s\n", reason);
    an_close(&client);
    return 20;
}

static int upgrade_history(int seed)
{
    struct ANRequest request;
    ANNumber read_id = 0;
    unsigned i, read = 0, unread = 0;
    if (seed) {
        for (i = 0; i < 20; ++i) {
            an_request(&request, AN_STATUS);
            if (an_call(&client, &request, &response, 50) == AN_OK)
                break;
            Delay(25);
        }
        if (i == 20)
            return fail("0.1 gateway did not become available");
        for (i = 0; i < 2; ++i) {
            int result;
            an_request(&request, AN_POST);
            strcpy(request.event.app, "UpgradeQA");
            strcpy(request.event.title, i ? "Unread across upgrade" : "Read across upgrade");
            result = an_call(&client, &request, &response, 100);
            if (result != AN_OK) {
                printf("Upgrade seed post returned %d\n", result);
                return fail("seed upgrade history");
            }
            if (!i)
                read_id = response.id;
        }
        an_request(&request, AN_READ);
        an_use_cursor(&request, &response.status);
        request.id = read_id;
        if (an_call(&client, &request, &response, 50) != AN_OK)
            return fail("seed acknowledged history");
        return 0;
    }
    an_request(&request, AN_LIST);
    strcpy(request.event.app, "UpgradeQA");
    if (an_call(&client, &request, &response, 50) != AN_OK || response.count != 2)
        return fail("upgrade history count");
    for (i = 0; i < response.count; ++i) {
        const struct ANEvent *event = &response.page.events[i];
        read += !event->unread && !strcmp(event->title, "Read across upgrade");
        unread += event->unread && !strcmp(event->title, "Unread across upgrade");
    }
    if (read != 1 || unread != 1 || !an_option(AN_BOOT_OPT) || !an_option(AN_HISTORY_OPT))
        return fail("upgrade did not preserve history or boot settings");
    puts("PASS running gateway restored both read states and kept boot and save options");
    return 0;
}

static int shared_state(const char *mode)
{
    struct ANClient observer = {0};
    struct ANRequest request;
    struct ANStatus cursor;
    ANNumber kept, deleted;
    unsigned i;
    static const char *const titles[] = {"Acknowledged by a client", "Dismissed by a client"};

    if (!strcmp(mode, "SYNCMUTATE")) {
        for (i = 0; i < 2; ++i) {
            an_request(&request, AN_POST);
            strcpy(request.event.app, "SharedStateQA");
            strcpy(request.event.title, titles[i]);
            if (an_call(&client, &request, &response, 50) != AN_OK)
                return fail("post shared-state fixture");
        }
        an_request(&request, AN_LIST);
        strcpy(request.event.app, "SharedStateQA");
        if (an_call(&observer, &request, &response, 50) != AN_OK || response.count != 2) {
            an_close(&observer);
            return fail("observer initial snapshot");
        }
        cursor = response.status;
        kept = response.page.events[1].id;
        deleted = response.page.events[0].id;
        an_request(&request, AN_WATCH);
        an_use_cursor(&request, &cursor);
        request.value = AN_CHANGE_HISTORY | AN_CHANGE_UNREAD;
        if (an_submit(&observer, &request) != AN_OK) {
            an_close(&observer);
            return fail("observer watch");
        }
        an_request(&request, AN_READ);
        an_use_cursor(&request, &cursor);
        request.id = kept;
        if (an_call(&client, &request, &response, 50) != AN_OK) {
            an_close(&observer);
            return fail("mark read");
        }
        an_request(&request, AN_DISMISS);
        an_use_cursor(&request, &cursor);
        request.id = deleted;
        if (an_call(&client, &request, &response, 50) != AN_OK) {
            an_close(&observer);
            return fail("dismiss from other client");
        }
        for (i = 0; i < 50 && !an_receive(&observer, &response); ++i)
            Delay(1);
        if (i == 50 || response.result != AN_OK || !(response.id & AN_CHANGE_HISTORY)) {
            an_close(&observer);
            return fail("observer did not receive change");
        }
    }
    an_request(&request, AN_LIST);
    strcpy(request.event.app, "SharedStateQA");
    i = an_call(&observer, &request, &response, 50) == AN_OK && response.count == 1 &&
        !response.page.events[0].unread && !strcmp(response.page.events[0].title, titles[0]);
    an_close(&observer);
    if (!i)
        return fail("shared read/dismiss snapshot");
    puts(!strcmp(mode, "SYNCMUTATE") ? "PASS two clients agree after read and dismissal" :
                                       "PASS read and dismissal survived bridge restart");
    return 0;
}

int main(int argc, char **argv)
{
    struct ANRequest request;
    ANNumber id, epoch, fraction;
    if (argc > 1 && (!strcmp(argv[1], "TOASTSON") || !strcmp(argv[1], "TOASTSOFF"))) {
        int gateway, presenter, expected = !strcmp(argv[1], "TOASTSON");
        Forbid();
        gateway = FindPort(AN_PORT) != NULL;
        presenter = FindPort(AN_PRESENTER_PORT) != NULL;
        Permit();
        if (gateway != expected || presenter != expected)
            return fail("gateway and toast daemon lifecycle");
        puts(expected ? "PASS gateway and toast daemon running" :
                        "PASS gateway and toast daemon stopped");
        return 0;
    }
    if (argc > 1 && (!strcmp(argv[1], "UPGRADESEED") || !strcmp(argv[1], "UPGRADEVERIFY"))) {
        int result = upgrade_history(!strcmp(argv[1], "UPGRADESEED"));
        an_close(&client);
        return result;
    }
    if (argc > 1 && (!strcmp(argv[1], "SYNCMUTATE") || !strcmp(argv[1], "SYNCRESTORE"))) {
        int result = shared_state(argv[1]);
        an_close(&client);
        return result;
    }
    if (argc > 1 && !strcmp(argv[1], "VERIFYMUTE")) {
        an_request(&request, AN_STATUS);
        if (an_call(&client, &request, &response, 50) != AN_OK || response.status.count)
            return fail("history disabled remains empty");
        an_request(&request, AN_SOURCE_DIAGNOSTICS);
        strcpy(request.event.app, "PersistenceQA");
        if (an_call(&client, &request, &response, 50) != AN_OK || response.id <= an_wall_seconds())
            return fail("independent mute survived restart");
        an_request(&request, AN_POST);
        strcpy(request.event.app, "PersistenceQA");
        strcpy(request.event.title, "No popup");
        if (an_call(&client, &request, &response, 50) != AN_OK)
            return fail("post while muted");
        an_request(&request, AN_LIST);
        if (an_call(&client, &request, &response, 50) != AN_OK || !response.count ||
            (response.page.events[0].presentation & AN_POPUP_REASON) != AN_POPUP_MUTED)
            return fail("muted popup reason");
        puts("PASS independent mute and popup reason with history disabled");
    } else if (argc > 1 && !strcmp(argv[1], "RESTORE")) {
        an_request(&request, AN_LIST);
        request.flags = AN_ONLY_SNOOZED;
        if (an_call(&client, &request, &response, 50) != AN_OK || response.count != 1 ||
            response.status.unread != 0 || response.page.events[0].presentation <= an_wall_seconds())
            return fail("snooze survived restart");
        id = response.page.events[0].id;
        epoch = response.status.epoch;
        fraction = response.status.epoch_fraction;
        an_request(&request, AN_SOURCE_DIAGNOSTICS);
        strcpy(request.event.app, "PersistenceQA");
        if (an_call(&client, &request, &response, 50) != AN_OK || response.id <= an_wall_seconds())
            return fail("mute survived restart");
        an_request(&request, AN_UNSNOOZE);
        request.id = id;
        request.epoch = epoch;
        request.epoch_fraction = fraction;
        if (an_call(&client, &request, &response, 50) != AN_OK || response.status.unread != 1)
            return fail("manual restore");
        an_request(&request, AN_DIAGNOSTICS);
        if (an_call(&client, &request, &response, 50) != AN_OK || !response.id)
            return fail("last save timestamp");
        puts("PASS persisted snooze, mute, last save timestamp and manual restore");
    } else {
        an_request(&request, AN_POST);
        strcpy(request.event.app, "PersistenceQA");
        strcpy(request.event.title, "Keep this across restart");
        if (an_call(&client, &request, &response, 50) != AN_OK)
            return fail("post");
        id = response.id;
        epoch = response.status.epoch;
        fraction = response.status.epoch_fraction;
        an_request(&request, AN_MUTE_SOURCE);
        request.value = 900;
        strcpy(request.event.app, "PersistenceQA");
        if (an_call(&client, &request, &response, 50) != AN_OK)
            return fail("mute");
        an_request(&request, AN_SNOOZE);
        request.id = id;
        request.epoch = epoch;
        request.epoch_fraction = fraction;
        request.value = 900;
        if (an_call(&client, &request, &response, 50) != AN_OK || response.status.unread)
            return fail("snooze");
    }
    an_close(&client);
    return 0;
}
