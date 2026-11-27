#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "store.h"

static struct ANStore store;
static struct ANEvent entries[AN_MAX_HISTORY];

static void init(ANNumber secs, ANNumber micros)
{
    an_store_init(&store, secs, micros);
    store.events = entries;
}
static struct ANRequest req;
static struct ANResponse res;
static ANNumber post_time = 100;

static void request(enum ANOperation operation)
{
    memset(&req, 0, sizeof(req));
    req.operation = operation;
}

static void snapshot(void)
{
    req.epoch = res.status.epoch;
    req.epoch_fraction = res.status.epoch_fraction;
    req.revision = res.status.revision;
}

static ANNumber post(const char *instance, const char *key, const char *title, ANNumber flags)
{
    request(AN_POST);
    strcpy(req.event.app, "QA");
    strcpy(req.event.source, instance);
    strcpy(req.event.event, key);
    strcpy(req.event.title, title);
    req.flags = flags;
    an_store_apply(&store, &req, &res, post_time);
    return res.id;
}

static void events(void)
{
    ANNumber first, second, revision;
    init(100, 1);
    first = post("A", "one", "R\xf6\xe4\xf6", 0);
    assert(res.result == AN_OK && res.status.unread == 1);
    assert(post("A", "one", "progress", 0) == first);
    assert(res.result == AN_REPLACED && res.status.unread == 1);
    revision = res.status.revision;
    second = post("B", "one", "other instance", 0);
    assert(second != first && res.status.unread == 2);

    request(AN_LIST);
    snapshot();
    req.revision = revision;
    an_store_apply(&store, &req, &res, 100);
    assert(res.result == AN_STALE);
    request(AN_READ_ALL);
    snapshot();
    req.revision = revision;
    an_store_apply(&store, &req, &res, 100);
    assert(res.status.unread == 1 && store.events[0].id == second && store.events[0].unread);
    post("A", "one", "done", AN_ATTENTION);
    assert(res.status.unread == 2);
    request(AN_WITHDRAW);
    strcpy(req.event.app, "QA");
    strcpy(req.event.source, "B");
    strcpy(req.event.event, "one");
    an_store_apply(&store, &req, &res, 100);
    assert(res.result == AN_OK && res.status.count == 1);
    request(AN_DISMISS);
    snapshot();
    ++req.epoch_fraction;
    req.id = first;
    an_store_apply(&store, &req, &res, 100);
    assert(res.result == AN_STALE && res.status.count == 1);
    request(AN_POST);
    memset(req.event.app, 'x', sizeof(req.event.app));
    an_store_apply(&store, &req, &res, 100);
    assert(res.result == AN_INVALID);
}

static void limits(void)
{
    ANNumber i;
    init(100, 1);
    for (i = 0; i < AN_MAX_HISTORY - 2; ++i) {
        post_time = 100 + 10 * i;
        assert(post("QA", "", "notification", 0) == i + 1);
    }
    assert(!post("QA", "", "reserved capacity", 0));
    assert(res.result == AN_INBOX_FULL && res.status.dropped == 1);
    request(AN_READ);
    snapshot();
    req.id = 2;
    an_store_apply(&store, &req, &res, post_time);
    assert(res.status.unread == AN_MAX_HISTORY - 3);
    assert(post("QA", "", "new", 0) == AN_MAX_HISTORY - 1);
    assert(store.events[AN_MAX_HISTORY - 3].id == 1);
    assert(store.events[AN_MAX_HISTORY - 4].id == 3);
    request(AN_POST);
    strcpy(req.event.app, "Important");
    strcpy(req.event.title, "Urgent");
    req.event.severity = AN_ERROR;
    for (i = 0; i < 3; ++i) {
        an_store_apply(&store, &req, &res, post_time);
        assert(res.result == AN_OK);
    }
    assert(res.status.count == AN_MAX_HISTORY && res.status.dropped == 2);
    request(AN_LIST);
    snapshot();
    req.offset = AN_MAX_HISTORY - 2;
    an_store_apply(&store, &req, &res, post_time);
    assert(res.count == 2 && !res.more);
}

static void source_and_dnd(void)
{
    ANNumber revision;
    init(100, 1);
    request(AN_SET_DND);
    req.value = 60;
    an_store_apply(&store, &req, &res, 100);
    assert(res.status.dnd && res.status.dnd_until == 160);
    request(AN_POST);
    strcpy(req.event.app, "QA");
    strcpy(req.event.title, "Expires independently of DND");
    req.event.expires = 200;
    an_store_apply(&store, &req, &res, 110);
    assert(res.status.dnd && res.status.unread == 1);
    request(AN_SOURCE_SET);
    strcpy(req.source.app, "Rocket");
    req.source.health = AN_ONLINE;
    req.source.count_known = 1;
    req.source.unread = 12;
    an_store_apply(&store, &req, &res, 120);
    assert(res.status.sources == 2 && res.status.count == 1 && res.status.unread == 1);
    revision = res.status.revision;
    an_store_apply(&store, &req, &res, 130);
    assert(revision == res.status.revision);
    req.source.health = AN_SOURCE_STALE;
    req.source.count_known = 0;
    an_store_apply(&store, &req, &res, 160);
    assert(!res.status.dnd && res.status.count == 1);
    an_store_tick(&store, 200);
    assert(!store.status.count && !store.status.unread);
}

static void actions_and_filters(void)
{
    ANNumber token, id;
    init(400, 2);
    request(AN_ACTION_REGISTER);
    strcpy(req.event.app, "QA");
    strcpy(req.event.action, "open");
    an_store_apply(&store, &req, &res, 400);
    token = res.id;
    assert(res.result == AN_OK && token);

    request(AN_POST);
    strcpy(req.event.app, "QA");
    strcpy(req.event.title, "An event with an action");
    strcpy(req.event.action, "open");
    strcpy(req.event.item, "job-12");
    an_store_apply(&store, &req, &res, 400);
    id = res.id;
    assert(res.status.unread == 1);
    post_time = 401;
    assert(post("other", "job-12", "Different instance", 0));

    request(AN_LIST);
    req.flags = AN_SOURCE_FILTER;
    strcpy(req.event.app, "QA");
    an_store_apply(&store, &req, &res, 401);
    assert(res.count == 1 && res.page.events[0].id == id);

    request(AN_OPEN_SOURCE);
    snapshot();
    req.id = id;
    an_store_apply(&store, &req, &res, 402);
    assert(res.result == AN_OK && res.count == 0);
    an_store_apply(&store, &req, &res, 402);
    assert(res.result == AN_BUSY);

    request(AN_ACTION_TAKE);
    snapshot();
    req.value = token;
    strcpy(req.event.app, "QA");
    strcpy(req.event.action, "open");
    an_store_apply(&store, &req, &res, 403);
    assert(res.result == AN_OK && res.id == id && res.count == 1);
    assert(!strcmp(res.page.events[0].item, "job-12"));
    an_store_apply(&store, &req, &res, 404);
    assert(res.result == AN_OK && res.count == 0);
    an_store_apply(&store, &req, &res, 435);
    assert(res.result == AN_NOT_FOUND);
}

static void inbox_tools(void)
{
    ANNumber id, baseline;
    init(500, 2);
    post_time = 500;
    id = post("Host", "wake-up", "R\xd6Kvarning", 0);
    assert(id && res.status.unread == 1);
    request(AN_WATCH);
    snapshot();
    baseline = req.revision;
    an_store_apply(&store, &req, &res, 500);
    assert(res.id == 0);
    request(AN_LIST);
    strcpy(req.event.title, "r\xf6k");
    an_store_apply(&store, &req, &res, 501);
    assert(res.count == 1);
    req.flags = AN_SEVERITY_FILTER;
    req.event.severity = AN_ERROR;
    an_store_apply(&store, &req, &res, 501);
    assert(res.count == 0);

    request(AN_PRESENT);
    an_store_apply(&store, &req, &res, 501);
    assert(res.count == 1);
    request(AN_MUTE_SOURCE);
    strcpy(req.event.app, "QA");
    strcpy(req.event.source, "Host");
    req.value = 20;
    an_store_apply(&store, &req, &res, 502);
    assert(res.id == 522);
    request(AN_SNOOZE);
    snapshot();
    req.id = id;
    req.value = 5;
    an_store_apply(&store, &req, &res, 502);
    assert(res.status.unread == 0);
    request(AN_LIST);
    an_store_apply(&store, &req, &res, 503);
    assert(res.count == 0);
    req.flags = AN_INCLUDE_SNOOZED;
    an_store_apply(&store, &req, &res, 503);
    assert(res.count == 1);
    request(AN_PRESENT);
    an_store_apply(&store, &req, &res, 507);
    assert(res.count == 0 && res.status.unread == 1);
    request(AN_WATCH);
    snapshot();
    req.revision = baseline;
    an_store_apply(&store, &req, &res, 507);
    assert(res.id == (AN_CHANGE_HISTORY | AN_CHANGE_UNREAD | AN_CHANGE_SOURCES | AN_CHANGE_MUTES));
    an_store_apply(&store, &req, &res, 522);
    assert(res.id & AN_CHANGE_SOURCES);
}

static void popup_explanations(void)
{
    unsigned i;
    char instance[8];
    init(700, 10);
    post_time = 700;
    for (i = 0; i < 9; ++i) {
        sprintf(instance, "local%u", i / 3);
        assert(post(instance, "", "Queued event", 0));
    }
    assert((store.events[0].presentation & AN_POPUP_REASON) == AN_POPUP_QUEUE_FULL);
    assert((store.events[1].presentation & AN_POPUP_REASON) == AN_POPUP_QUEUED);
    request(AN_SET_DND);
    req.value = 60;
    an_store_apply(&store, &req, &res, 700);
    assert((store.events[1].presentation & AN_POPUP_REASON) == AN_POPUP_DND);
    assert(!store.pending_count);
    assert(post("other", "update", "New while quiet", 0));
    assert((store.events[0].presentation & AN_POPUP_REASON) == AN_POPUP_DND);
    assert(post("other", "update", "Updated quietly", 0));
    assert((store.events[0].presentation & AN_POPUP_REASON) == AN_POPUP_UPDATE);
}

static void advanced_policy_and_batches(void)
{
    ANNumber ids[2], rule;
    init(86400, 41);
    store.policy.enabled = 1;
    store.policy.start = 23 * 60;
    store.policy.end = 7 * 60;
    store.policy.read_days = 2;
    store.policy.unread_days = 5;
    store.rule_count = 1;
    strcpy(store.rules[0].app, "QA");
    strcpy(store.rules[0].source, "*");
    rule = AN_RULE_DEFAULT | AN_RULE_QUIET_EXCEPTION;
    store.rules[0].flags = rule;
    post_time = 86400 + 60;
    ids[0] = post("a", "batch-a", "Ordinary quiet-hours event", 0);
    assert(ids[0] && res.status.dnd && !store.pending_count);
    request(AN_POST);
    strcpy(req.event.app, "QA");
    strcpy(req.event.source, "b");
    strcpy(req.event.title, "Critical exception");
    req.event.severity = AN_ERROR;
    an_store_apply(&store, &req, &res, post_time);
    ids[1] = res.id;
    assert(ids[1] && store.pending_count == 1);
    request(AN_PRESENT);
    an_store_apply(&store, &req, &res, post_time);
    assert(res.count == 1 && (res.page.events[0].presentation & AN_PRESENT_QUIET_OVERRIDE));

    request(AN_BATCH);
    snapshot();
    req.limit = 2;
    req.flags = AN_DISMISS;
    memcpy(req.event.body, ids, sizeof(ids));
    an_store_apply(&store, &req, &res, post_time + 1);
    assert(res.count == 2 && !res.status.count);
    request(AN_UNDO);
    snapshot();
    an_store_apply(&store, &req, &res, post_time + 2);
    assert(res.count == 2 && res.status.unread == 2);

    request(AN_BATCH);
    snapshot();
    req.limit = 2;
    req.flags = AN_READ;
    memcpy(req.event.body, ids, sizeof(ids));
    an_store_apply(&store, &req, &res, post_time + 3);
    assert(res.count == 2 && !res.status.unread);
    an_store_tick(&store, post_time + 3 + 2 * 86400UL);
    assert(!store.status.count);
}

static void pins_and_simulation(void)
{
    static struct ANRequest digest;
    ANNumber id;
    init(86400, 84);
    store.policy.enabled = 1;
    store.policy.start = 23 * 60;
    store.policy.end = 7 * 60;
    store.policy.unread_days = 1;
    strcpy(store.rules[0].app, "*");
    strcpy(store.rules[0].source, "*");
    store.rules[0].flags = AN_RULE_DEFAULT;
    strcpy(store.rules[1].app, "QA");
    strcpy(store.rules[1].source, "*");
    store.rules[1].flags = AN_RULE_DEFAULT | AN_RULE_QUIET_EXCEPTION;
    store.rule_count = 2;

    request(AN_SIMULATE);
    strcpy(req.event.app, "QA");
    req.event.severity = AN_ERROR;
    req.value = 6 * 60;
    an_store_apply(&store, &req, &res, 86400);
    assert(res.count == 2 && (res.more & AN_PRESENT_POPUP) && !res.status.count);
    req.event.severity = AN_INFO;
    an_store_apply(&store, &req, &res, 86400);
    assert(res.more == AN_POPUP_DND && !store.pending_count);

    post_time = 86460;
    id = post("One", "pin-test", "Arrived while quiet", 0);
    assert(id);
    request(AN_PIN);
    snapshot();
    req.id = id;
    req.value = 1;
    an_store_apply(&store, &req, &res, post_time);
    assert(res.result == AN_OK && (store.events[0].presentation & AN_EVENT_PIN));
    request(AN_LIST);
    req.flags = AN_ONLY_PINNED;
    an_store_apply(&store, &req, &res, post_time);
    assert(res.count == 1 && res.page.events[0].id == id);

    an_store_tick(&store, 86400 + 7 * 3600);
    assert(an_store_digest(&store, &digest, 86400 + 7 * 3600));
    assert(!strcmp(digest.event.action, "quiet-digest"));
    assert(strstr(digest.event.body, "QA/One: 1"));
    request(AN_LIST);
    req.flags = AN_QUIET_WINDOW;
    req.value = 86400;
    req.event.updated = 86400 + 7 * 3600;
    an_store_apply(&store, &req, &res, 86400 + 7 * 3600);
    assert(res.count == 1 && res.page.events[0].id == id);
    an_store_digest_done(&store);
    assert(!an_store_digest(&store, &digest, 86400 + 7 * 3600 + 20));
    an_store_tick(&store, post_time + 2 * 86400UL);
    assert(store.status.count == 1);
}

static void resumable_watch_and_group_counts(void)
{
    struct ANStatus cursor;
    ANNumber id;

    init(100, 47);
    request(AN_STATUS);
    an_store_apply(&store, &req, &res, 100);
    cursor = res.status;

    request(AN_POST);
    req.flags = AN_COALESCE_GROUP;
    strcpy(req.event.app, "QA");
    strcpy(req.event.source, "One");
    strcpy(req.event.group, "room");
    strcpy(req.event.title, "First");
    req.flags = 0;
    an_store_apply(&store, &req, &res, 100);
    assert(res.result == AN_OK);
    req.flags = AN_COALESCE_GROUP;
    an_store_apply(&store, &req, &res, 100);
    id = res.id;
    assert(res.result == AN_OK);
    strcpy(req.event.title, "Latest");
    an_store_apply(&store, &req, &res, 101);
    assert(res.result == AN_REPLACED && res.id == id && res.status.count == 2);
    assert(AN_GROUP_COUNT(store.events[0].presentation) == 2);
    strcpy(req.event.source, "Two");
    an_store_apply(&store, &req, &res, 101);
    assert(res.result == AN_OK && res.id != id && res.status.count == 3);
    strcpy(req.event.event, "specific-key");
    an_store_apply(&store, &req, &res, 101);
    assert(res.result == AN_INVALID);

    request(AN_WATCH);
    snapshot();
    an_store_apply(&store, &req, &res, 101);
    assert(!res.id && !res.more);
    req.revision = cursor.revision;
    an_store_apply(&store, &req, &res, 101);
    assert((res.id & AN_CHANGE_HISTORY) && res.more == AN_WATCH_RESYNC);
    ++req.epoch_fraction;
    an_store_apply(&store, &req, &res, 101);
    assert(res.id == AN_CHANGE_ALL && res.more == AN_WATCH_RESYNC);
}

static void restore_quiet_digest(void)
{
    static struct ANDigest saved;
    static struct ANRequest digest;
    ANNumber restart = 86400 + 8 * 3600;
    init(86400, 5);
    store.policy.enabled = 1;
    store.policy.start = 23 * 60;
    store.policy.end = 7 * 60;
    post_time = 86460;
    assert(post("One", "before-restart", "Missed popup", 0));
    saved = store.digest;
    init(restart, 18);
    store.digest = saved;
    /* A different source took the first slot after restart. */
    strcpy(store.sources[0].app, "Other");
    store.status.sources = 1;
    an_store_tick(&store, restart);
    assert(an_store_digest(&store, &digest, restart));
    assert(strstr(digest.event.body, "QA/One: 1"));
    assert(store.digest.end == 86400 + 7 * 3600);
    an_store_digest_done(&store);
    assert(!an_store_digest(&store, &digest, restart + 20));
}

static void app_pause(void)
{
    init(100, 7);
    request(AN_MUTE_SOURCE);
    strcpy(req.event.app, "QA");
    strcpy(req.event.source, "*");
    req.value = 900;
    an_store_apply(&store, &req, &res, 100);
    assert(res.result == AN_OK && res.id == 1000);

    post_time = 110;
    assert(post("New instance", "one", "Still in inbox", 0));
    assert((store.events[0].presentation & AN_POPUP_REASON) == AN_POPUP_MUTED);
    assert(store.status.count == 1 && !store.pending_count);

    post_time = 1000;
    assert(post("New instance", "two", "Presentation resumed", 0));
    assert(store.pending_count == 1);
}

static void jobs(void)
{
    ANNumber id;
    init(100, 1);
    request(AN_POST);
    req.flags = AN_JOB;
    strcpy(req.event.app, "Backup");
    strcpy(req.event.event, "nightly");
    strcpy(req.event.title, "Backup running");
    req.event.presentation = AN_JOB_RUNNING;
    req.value = 37;
    an_store_apply(&store, &req, &res, 100);
    id = res.id;
    assert(id && !store.pending_count && !res.status.unread);
    assert(AN_EVENT_COUNTER(store.events[0].presentation) == 37);
    assert(!AN_GROUP_COUNT(store.events[0].presentation));
    req.operation = AN_UPDATE;
    req.event.presentation = AN_JOB_COMPLETE;
    req.value = 100;
    an_store_apply(&store, &req, &res, 101);
    assert(res.id == id && store.pending_count == 1 && res.status.unread == 1);
    assert((store.events[0].presentation & AN_JOB_STATE) == AN_JOB_COMPLETE);
    an_store_apply(&store, &req, &res, 102);
    assert(res.id == id && store.pending_count == 1);
    req.value = AN_JOB_UNKNOWN + 1;
    an_store_apply(&store, &req, &res, 103);
    assert(res.result == AN_INVALID);
    an_store_completed_minutes(&store, 1);
    request(AN_LIST);
    req.flags = AN_HIDE_COMPLETED;
    an_store_apply(&store, &req, &res, 161);
    assert(res.count == 1);
    an_store_apply(&store, &req, &res, 162);
    assert(res.count == 0);
    req.flags = AN_ONLY_COMPLETED;
    an_store_apply(&store, &req, &res, 162);
    assert(res.count == 1 && res.page.events[0].id == id);
}

static void gateway_without_workbench_popups(void)
{
    init(200, 1);
    store.presenter_enabled = 0;
    post_time = 200;
    assert(post("Gateway", "", "Available to subscribers", 0));
    assert(!store.pending_count);
    assert((store.events[0].presentation & AN_POPUP_REASON) == AN_POPUP_CLIENT_ONLY);

    request(AN_SET_DND);
    req.value = 60;
    an_store_apply(&store, &req, &res, 201);
    post_time = 202;
    assert(post("Gateway", "", "Available during quiet", 0));
    request(AN_LIST);
    an_store_apply(&store, &req, &res, 202);
    assert(res.count == 2 && res.status.dnd);
}

int main(void)
{
    events();
    limits();
    source_and_dnd();
    actions_and_filters();
    inbox_tools();
    popup_explanations();
    advanced_policy_and_batches();
    pins_and_simulation();
    resumable_watch_and_group_counts();
    restore_quiet_digest();
    app_pause();
    jobs();
    gateway_without_workbench_popups();
    puts("AmiNotis store tests passed.");
    return 0;
}
