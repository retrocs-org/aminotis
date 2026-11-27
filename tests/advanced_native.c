#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include "aminotis.h"

static struct ANClient client;
static struct ANRequest request;
static struct ANResponse response;
static struct ANStatus epoch;
static const char source[] = "AdvancedQA";

static void setup(enum ANOperation operation)
{
    an_request(&request, operation);
    request.epoch = epoch.epoch;
    request.epoch_fraction = epoch.epoch_fraction;
    strcpy(request.event.app, source);
}

static int call(void)
{
    return an_call(&client, &request, &response, 100) == AN_OK;
}

int main(void)
{
    ANNumber id, token, ids[2];
    const char *stage = "status";
    unsigned i;
    setup(AN_STATUS);
    if (!call())
        goto failed;
    epoch = response.status;
    stage = "register named action";
    setup(AN_ACTION_REGISTER);
    strcpy(request.event.action, "retry");
    strcpy(request.event.title, "Retry download");
    if (!call())
        goto failed;
    token = response.id;
    stage = "post sample";
    for (i = 0; i < 2; ++i) {
        setup(AN_POST);
        strcpy(request.event.title, "Advanced sample");
        strcpy(request.event.item, "job-42");
        if (!call())
            goto failed;
        ids[i] = response.id;
    }
    id = ids[0];
    stage = "list action label";
    setup(AN_ACTION_LIST);
    request.id = id;
    if (!call() || response.count != 1 ||
        strcmp(response.page.events[0].title, "Retry download"))
        goto failed;
    stage = "dispatch action without a default action";
    setup(AN_OPEN_SOURCE);
    request.id = id;
    strcpy(request.event.action, "retry");
    if (!call())
        goto failed;
    stage = "take registered action";
    setup(AN_ACTION_TAKE);
    request.value = token;
    strcpy(request.event.action, "retry");
    if (!call() || response.count != 1 || strcmp(response.page.events[0].item, "job-42"))
        goto failed;
    stage = "bulk dismiss";
    setup(AN_BATCH);
    request.flags = AN_DISMISS;
    request.limit = 2;
    memcpy(request.event.body, ids, sizeof(ids));
    if (!call() || response.count != 2)
        goto failed;
    stage = "undo bulk";
    setup(AN_UNDO);
    if (!call() || response.count != 2)
        goto failed;
    stage = "adapter diagnostics";
    setup(AN_ADAPTER_STATUS);
    if (!call() || response.count != 2)
        goto failed;
    stage = "erase history";
    setup(AN_ERASE_HISTORY);
    if (!call() || response.status.count)
        goto failed;
    an_close(&client);
    puts("PASS named actions, bulk dismiss and undo, adapter status and erase acceptance");
    return 0;

failed:
    printf("FAIL %s\n", stage);
    an_close(&client);
    return 20;
}
