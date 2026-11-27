#include <string.h>
#include <stdio.h>
#include "store.h"

#define VALID_TEXT(object, field) \
    (memchr((object)->field, 0, sizeof((object)->field)) != NULL)

static void advance(struct ANStore *store, ANNumber changes)
{
    unsigned i;
    ++store->status.revision;
    for (i = 0; changes; ++i, changes >>= 1)
        if (changes & 1)
            store->changed_at[i] = store->status.revision;
}

ANNumber an_store_changes(const struct ANStore *store, const struct ANRequest *request)
{
    ANNumber changes = 0;
    unsigned i;
    if (!an_same_epoch(&store->status, request) || !request->revision ||
        request->revision > store->status.revision)
        return AN_CHANGE_ALL;
    for (i = 0; i < sizeof(store->changed_at) / sizeof(store->changed_at[0]); ++i)
        if (store->changed_at[i] > request->revision)
            changes |= 1UL << i;
    return changes;
}

void an_store_watch(const struct ANStore *store, const struct ANRequest *request, struct ANResponse *response)
{
    response->status = store->status;
    response->id = an_store_changes(store, request);
    response->count = store->manual_dnd;
    if (!an_same_epoch(&store->status, request) || !request->revision ||
        request->revision > store->status.revision ||
        store->status.revision - request->revision > 1)
        response->more = AN_WATCH_RESYNC;
}

void an_store_init(struct ANStore *store, ANNumber seconds, ANNumber micros)
{
    memset(store, 0, sizeof(*store));
    store->status.epoch = seconds;
    store->status.epoch_fraction = micros;
    store->status.revision = 1;
    store->status.capabilities = AN_CAP_HISTORY | AN_CAP_WATCH | AN_CAP_DND |
                                 AN_CAP_SOURCES | AN_CAP_OPEN_HISTORY | AN_CAP_OPEN_SOURCE |
                                 AN_CAP_ACTIONS | AN_CAP_PERSISTENCE | AN_CAP_CHANGE_MASK | AN_CAP_INBOX_TOOLS | AN_CAP_PERSISTENT_INBOX | AN_CAP_POPUP_REASONS | AN_CAP_ADVANCED | AN_CAP_RULE_PREVIEW | AN_CAP_RESUMABLE_WATCH | AN_CAP_GROUP_COUNT | AN_CAP_DIGEST_SNAPSHOT | AN_CAP_JOBS | AN_CAP_INBOX_PRIORITY | AN_CAP_COMPLETED_JOBS;
    store->capacity = AN_MAX_HISTORY;
    store->popup_limit = 3;
    store->presenter_enabled = 1;
}

int an_same_epoch(const struct ANStatus *status, const struct ANRequest *request)
{
    return status->epoch == request->epoch &&
           status->epoch_fraction == request->epoch_fraction;
}

static void remove_event(struct ANStore *store, ANNumber index)
{
    struct ANStatus *status = &store->status;
    ANNumber changes = AN_CHANGE_HISTORY | (store->events[index].unread ? AN_CHANGE_UNREAD : 0);
    status->unread -= store->events[index].unread;
    if (store->events[index].unread)
        status->badge -= store->events[index].badge;
    --status->count;
    memmove(&store->events[index], &store->events[index + 1],
            (status->count - index) * sizeof(store->events[0]));
    memmove(&store->snoozed[index], &store->snoozed[index + 1],
            (status->count - index) * sizeof(store->snoozed[0]));
    advance(store, changes);
}

static void enqueue_presentation(struct ANStore *store, struct ANEvent *event);
static ANNumber presentation(const struct ANStore *store, const struct ANEvent *event, ANNumber now);

static void quiet_tick(struct ANStore *store, ANNumber now)
{
    ANNumber start = store->policy.start * 60, end = store->policy.end * 60;
    struct ANDigest *digest = &store->digest;
    ANNumber seconds = now % 86400UL, until = 0, dnd;
    int active = 0;

    if (store->manual_until && now >= store->manual_until) {
        store->manual_dnd = 0;
        store->manual_until = 0;
    }
    store->quiet_next = 0;
    if (store->policy.enabled && start != end) {
        active = start < end ? seconds >= start && seconds < end :
                               seconds >= start || seconds < end;
        store->quiet_next = now + ((active ? end : start) + 86400UL - seconds) % 86400UL;
    }
    if (digest->quiet_start && (!active || now >= digest->quiet_end)) {
        if (!digest->end)
            digest->start = digest->quiet_start;
        digest->end = now < digest->quiet_end ? now : digest->quiet_end;
        digest->quiet_start = 0;
        digest->quiet_end = 0;
        if (digest->other || digest->sources[0].count)
            advance(store, AN_CHANGE_HISTORY);
    }
    if (active && !digest->quiet_start)
        digest->quiet_start = now;
    if (active && digest->quiet_end != store->quiet_next) {
        digest->quiet_end = store->quiet_next;
        if (digest->other || digest->sources[0].count)
            advance(store, AN_CHANGE_HISTORY);
    }
    store->scheduled = active;
    dnd = store->manual_dnd || active;
    if (dnd && (!store->manual_dnd || store->manual_until)) {
        if (active)
            until = store->quiet_next;
        if (store->manual_until > until)
            until = store->manual_until;
    }
    if (dnd != store->status.dnd || until != store->status.dnd_until) {
        store->status.dnd = dnd;
        store->status.dnd_until = until;
        advance(store, AN_CHANGE_DND);
    }
}

void an_store_completed_minutes(struct ANStore *store, ANNumber minutes)
{
    if (store->completed_minutes != minutes) {
        store->completed_minutes = minutes;
        advance(store, AN_CHANGE_HISTORY);
    }
}

static int completed_job(const struct ANStore *store, const struct ANEvent *event, ANNumber now)
{
    ANNumber state = event->presentation & AN_JOB_STATE;
    return store->completed_minutes &&
           (state == AN_JOB_COMPLETE || (state == AN_JOB_FAILED && !event->unread)) &&
           !(event->presentation & AN_EVENT_PIN) && now >= event->updated &&
           now - event->updated >= store->completed_minutes * 60;
}

void an_store_tick(struct ANStore *store, ANNumber now)
{
    ANNumber i = store->status.count, days;
    int completed_changed = 0;
    quiet_tick(store, now);
    while (i) {
        --i;
        days = store->events[i].unread ? store->policy.unread_days : store->policy.read_days;
        if ((store->events[i].expires && now >= store->events[i].expires) ||
            (!store->snoozed[i] && !(store->events[i].presentation & AN_EVENT_PIN) && days && now >= store->events[i].updated &&
             now - store->events[i].updated >= days * 86400UL)) {
            remove_event(store, i);
        } else if (store->snoozed[i] && now >= store->snoozed[i]) {
            struct ANEvent *event = &store->events[i];
            store->snoozed[i] = 0;
            event->unread = 1;
            ++store->status.unread;
            store->status.badge += event->badge;
            event->updated = now;
            advance(store, AN_CHANGE_HISTORY | AN_CHANGE_UNREAD);
            event->attention = store->status.revision;
            event->presentation = (event->presentation & AN_EVENT_ATTRIBUTES) |
                                  presentation(store, event, now);
            enqueue_presentation(store, event);
        } else if (store->completed_clock && completed_job(store, &store->events[i], now) !=
                   completed_job(store, &store->events[i], store->completed_clock)) {
            completed_changed = 1;
        }
    }
    store->completed_clock = now;
    if (completed_changed)
        advance(store, AN_CHANGE_HISTORY);
    for (i = 0; i < AN_ACTION_SLOTS; ++i) {
        if (store->actions[i].token && now >= store->actions[i].expires) {
            memset(&store->actions[i], 0, sizeof(store->actions[i]));
            advance(store, AN_CHANGE_ACTIONS);
        }
    }
    for (i = 0; i < store->status.sources; ++i) {
        if (store->stats[i].muted_until && now >= store->stats[i].muted_until) {
            store->stats[i].muted_until = 0;
            store->mutes_changed = 1;
            advance(store, AN_CHANGE_SOURCES | AN_CHANGE_MUTES);
        }
    }
    if (store->undo_until && now >= store->undo_until)
        store->undo_count = 0;
}

static int find_event(const struct ANStore *store, const struct ANRequest *request)
{
    const struct ANEvent *event;
    ANNumber i;
    for (i = 0; i < store->status.count; ++i) {
        event = &store->events[i];
        if (request->id) {
            if (event->id == request->id)
                return (int)i;
        } else if (request->event.event[0] &&
                   !strcmp(event->app, request->event.app) &&
                   !strcmp(event->source, request->event.source) &&
                   !strcmp(event->event, request->event.event)) {
            return (int)i;
        }
    }
    return -1;
}

static int valid_key(const struct ANEvent *event)
{
    return VALID_TEXT(event, app) && VALID_TEXT(event, source) &&
           VALID_TEXT(event, event) && event->app[0];
}

static int valid_event(const struct ANEvent *event, ANNumber now)
{
    return valid_key(event) && VALID_TEXT(event, name) &&
           VALID_TEXT(event, title) && VALID_TEXT(event, body) &&
           VALID_TEXT(event, group) && VALID_TEXT(event, action) &&
           VALID_TEXT(event, item) && event->title[0] &&
           event->severity <= AN_ERROR && (!event->expires || now < event->expires);
}

static void set_source(struct ANStore *store, const struct ANSource *source,
                       struct ANResponse *response, ANNumber now);

static ANNumber resolve_rules(const struct ANStore *store, const struct ANEvent *event,
                              ANNumber *matches)
{
    ANNumber i, rules = AN_RULE_DEFAULT;
    int exact = 0;
    *matches = 0;
    for (i = 0; i < store->rule_count; ++i) {
        if (strcmp(store->rules[i].app, "*") && strcmp(store->rules[i].app, event->app))
            continue;
        if (!strcmp(store->rules[i].source, event->source)) {
            ++*matches;
            if (!exact) {
                rules = store->rules[i].flags;
                exact = 1;
            }
        } else if (!strcmp(store->rules[i].source, "*")) {
            ++*matches;
            if (!exact)
                rules = store->rules[i].flags;
        }
    }
    return rules;
}

static ANNumber event_rules(const struct ANStore *store, const struct ANEvent *event)
{
    ANNumber matches;
    return resolve_rules(store, event, &matches);
}

static int source_index(const struct ANStore *store, const char *app, const char *instance)
{
    ANNumber i;
    for (i = 0; i < store->status.sources; ++i)
        if (!strcmp(store->sources[i].app, app) && !strcmp(store->sources[i].source, instance))
            return (int)i;
    return -1;
}

static ANNumber presentation_at(const struct ANStore *store, const struct ANEvent *event,
                                ANNumber now, ANNumber rules, int scheduled, int manual)
{
    int source = source_index(store, event->app, event->source), app;
    if (!(rules & AN_RULE_ENABLED))
        return AN_POPUP_RULE;
    if (manual || (scheduled &&
        (event->severity != AN_ERROR || !(rules & AN_RULE_QUIET_EXCEPTION))))
        return AN_POPUP_DND;
    if (source >= 0 && store->stats[source].muted_until > now)
        return AN_POPUP_MUTED;
    app = source_index(store, event->app, "*");
    if (app >= 0 && store->stats[app].muted_until > now)
        return AN_POPUP_MUTED;
    if (!store->presenter_enabled)
        return AN_POPUP_CLIENT_ONLY;
    return ((rules & AN_RULE_POPUP) ? AN_PRESENT_POPUP | AN_POPUP_QUEUED : AN_POPUP_RULE) |
           ((rules & AN_RULE_SOUND) ? AN_PRESENT_SOUND : 0) |
           ((event->severity == AN_ERROR && (rules & AN_RULE_QUIET_EXCEPTION)) ?
                AN_PRESENT_QUIET_OVERRIDE : 0);
}

static ANNumber presentation(const struct ANStore *store, const struct ANEvent *event, ANNumber now)
{
    return presentation_at(store, event, now, event_rules(store, event),
                           store->scheduled != 0, store->manual_dnd != 0);
}

static void simulate(const struct ANStore *store, const struct ANRequest *request,
                     struct ANResponse *response, ANNumber now)
{
    const struct ANEvent *event = &request->event;
    ANNumber rules, matches, minutes, at;
    int scheduled, manual;
    if (!valid_key(event) || event->severity > AN_ERROR || request->value >= 1440) {
        response->result = AN_INVALID;
        return;
    }
    rules = resolve_rules(store, event, &matches);
    minutes = request->value;
    at = now + (minutes * 60 + 86400UL - now % 86400UL) % 86400UL;
    if (minutes == now / 60 % 1440)
        at = now;
    scheduled = store->policy.enabled && (store->policy.start < store->policy.end ?
                minutes >= store->policy.start && minutes < store->policy.end :
                minutes >= store->policy.start || minutes < store->policy.end);
    manual = store->manual_dnd && (!store->manual_until || at < store->manual_until);
    response->id = rules;
    response->count = matches;
    response->more = presentation_at(store, event, at, rules, scheduled, manual);
}

static int rate_ok(struct ANStore *store, const struct ANEvent *event, ANNumber now)
{
    struct ANRate *rate, *free_slot = NULL;
    ANNumber i;
    for (i = 0; i < AN_MAX_SOURCES; ++i) {
        rate = &store->rates[i];
        if (!strcmp(rate->app, event->app) && !strcmp(rate->source, event->source)) {
            if (now < rate->window || now - rate->window >= 10) {
                rate->window = now;
                rate->count = 0;
            }
            if (rate->count >= 8)
                return 0;
            ++rate->count;
            return 1;
        }
        if (!free_slot && (!rate->app[0] || now < rate->window || now - rate->window >= 10))
            free_slot = rate;
    }
    if (!free_slot)
        return 0;
    strcpy(free_slot->app, event->app);
    strcpy(free_slot->source, event->source);
    free_slot->window = now;
    free_slot->count = 1;
    return 1;
}

void an_store_remember_source(struct ANStore *store, const struct ANEvent *event, ANNumber now)
{
    struct ANSource source;
    static struct ANResponse ignored;
    ANNumber i;
    for (i = 0; i < store->status.sources; ++i) {
        if (!strcmp(store->sources[i].app, event->app) &&
            !strcmp(store->sources[i].source, event->source))
            return;
    }
    memset(&source, 0, sizeof(source));
    memset(&ignored, 0, sizeof(ignored));
    strcpy(source.app, event->app);
    strcpy(source.name, event->name);
    strcpy(source.source, event->source);
    set_source(store, &source, &ignored, now);
}

static void enqueue_presentation(struct ANStore *store, struct ANEvent *event)
{
    if (!(event->presentation & (AN_PRESENT_POPUP | AN_PRESENT_SOUND)))
        return;
    if (store->pending_count >= sizeof(store->pending) / sizeof(store->pending[0])) {
        ++store->status.presentation_dropped;
        if (event->presentation & AN_PRESENT_POPUP)
            event->presentation = (event->presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_QUEUE_FULL;
        advance(store, AN_CHANGE_DIAGNOSTICS);
        return;
    }
    store->pending[store->pending_count++] = *event;
    advance(store, AN_CHANGE_PRESENTATION);
}

static void count_quiet(struct ANDigest *digest, const struct ANEvent *event)
{
    struct ANDigestSource *source;
    unsigned i;
    for (i = 0; i < AN_MAX_SOURCES; ++i) {
        source = &digest->sources[i];
        if (!source->count) {
            strcpy(source->app, event->app);
            strcpy(source->instance, event->source);
        } else if (strcmp(source->app, event->app) || strcmp(source->instance, event->source)) {
            continue;
        }
        if (source->count != (ANNumber)-1)
            ++source->count;
        return;
    }
    if (digest->other != (ANNumber)-1)
        ++digest->other;
}

static int priority_slot(const struct ANStore *store, ANNumber severity)
{
    ANNumber i = store->status.count;
    ANNumber limit = store->capacity;
    int unread = -1;
    if (severity == AN_INFO && limit > 2)
        limit -= 2;
    if (i < limit)
        return (int)i;
    while (i) {
        const struct ANEvent *candidate = &store->events[--i];
        if (store->snoozed[i] || (candidate->presentation & AN_EVENT_PIN) ||
            candidate->severity > severity)
            continue;
        if (!candidate->unread)
            return (int)i;
        if (severity == AN_ERROR && candidate->severity < severity && unread < 0)
            unread = (int)i;
    }
    return unread;
}

static void put_event(struct ANStore *store, const struct ANRequest *request,
                      struct ANResponse *response, ANNumber now)
{
    struct ANStatus *status = &store->status;
    struct ANEvent event;
    const struct ANEvent *old;
    ANNumber index, rules, group_count, changes = AN_CHANGE_HISTORY;
    ANNumber job = (request->flags & AN_JOB) ? request->event.presentation : 0;
    int found, attention, source, grouped;

    if (!valid_event(&request->event, now) ||
        (request->operation == AN_POST && request->id) ||
        ((request->flags & AN_JOB) && (!request->event.event[0] || !job ||
         (job & ~AN_JOB_STATE) || request->value > AN_JOB_UNKNOWN ||
         (request->flags & AN_COALESCE_GROUP))) ||
        ((request->flags & AN_COALESCE_GROUP) &&
         (request->operation != AN_POST || !request->event.group[0] || request->event.event[0]))) {
        response->result = AN_INVALID;
        return;
    }
    rules = event_rules(store, &request->event);
    if (!(rules & AN_RULE_ENABLED)) {
        response->result = AN_UNAVAILABLE;
        return;
    }
    found = find_event(store, request);
    grouped = request->operation == AN_POST && !request->event.event[0] &&
              request->event.group[0] && ((rules & AN_RULE_GROUP) || (request->flags & AN_COALESCE_GROUP));
    if (found < 0 && !request->id && !request->event.event[0] &&
        request->event.group[0] && (grouped || (rules & AN_RULE_GROUP))) {
        for (index = 0; index < status->count; ++index) {
            old = &store->events[index];
            if (!old->event[0] && !strcmp(old->group, request->event.group) &&
                !strcmp(old->app, request->event.app) && !strcmp(old->source, request->event.source) &&
                ((rules & AN_RULE_GROUP) || AN_GROUP_COUNT(old->presentation))) {
                found = (int)index;
                break;
            }
        }
    }
    if (found < 0 && request->operation == AN_UPDATE) {
        response->result = AN_NOT_FOUND;
        return;
    }

    event = request->event;
    an_store_remember_source(store, &event, now);
    source = source_index(store, event.app, event.source);
    event.updated = now;
    event.presentation = AN_POPUP_UPDATE;
    event.badge = (rules & AN_RULE_BADGE) != 0;
    attention = found < 0 || (request->flags & AN_ATTENTION);
    if (job)
        attention = job != AN_JOB_RUNNING && (found < 0 ||
            (store->events[found].presentation & AN_JOB_STATE) != job);
    if (attention && !rate_ok(store, &event, now)) {
        if (found < 0) {
            ++status->dropped;
            if (source >= 0)
                ++store->stats[source].dropped;
            advance(store, AN_CHANGE_DIAGNOSTICS);
            response->result = AN_BUSY;
            return;
        }
        attention = 0;
        event.presentation = AN_POPUP_RATE_LIMIT;
    }
    if (attention)
        event.presentation = presentation(store, &event, now);
    if (job)
        event.presentation |= job | (request->value << AN_GROUP_COUNT_SHIFT);
    if (!(rules & AN_RULE_STORE)) {
        event.id = ++store->next_id;
        event.created = now;
        advance(store, AN_CHANGE_DIAGNOSTICS);
        enqueue_presentation(store, &event);
        response->id = event.id;
        return;
    }
    if (found >= 0) {
        old = &store->events[found];
        if (strcmp(old->app, event.app) || strcmp(old->source, event.source) ||
            strcmp(old->event, event.event)) {
            response->result = AN_INVALID;
            return;
        }
        event.id = old->id;
        event.created = old->created;
        event.unread = old->unread;
        event.badge = old->badge;
        event.attention = old->attention;
        event.presentation |= old->presentation & (job ?
            AN_EVENT_PIN | AN_EVENT_QUIET : AN_EVENT_ATTRIBUTES);
        if (grouped) {
            group_count = AN_GROUP_COUNT(old->presentation);
            if (!group_count)
                group_count = 1;
            if (group_count < AN_GROUP_COUNT(AN_GROUP_COUNT_MASK))
                ++group_count;
            event.presentation = (event.presentation & ~AN_GROUP_COUNT_MASK) |
                                 (group_count << AN_GROUP_COUNT_SHIFT);
        }
        index = (ANNumber)found;
        ++status->coalesced;
        if (source >= 0)
            ++store->stats[source].replaced;
        if (store->snoozed[index]) {
            attention = 0;
            event.presentation = (event.presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_SNOOZED;
        }
        changes |= AN_CHANGE_DIAGNOSTICS;
        response->result = AN_REPLACED;
    } else {
        int slot = priority_slot(store, event.severity);
        if (slot < 0) {
            ++status->dropped;
            if (source >= 0)
                ++store->stats[source].dropped;
            advance(store, AN_CHANGE_DIAGNOSTICS);
            response->result = AN_INBOX_FULL;
            return;
        }
        if ((ANNumber)slot < status->count) {
            if (store->events[slot].unread) {
                int displaced = source_index(store, store->events[slot].app, store->events[slot].source);
                ++status->dropped;
                if (displaced >= 0)
                    ++store->stats[displaced].dropped;
            }
            remove_event(store, (ANNumber)slot);
        }
        memmove(&store->events[1], &store->events[0],
                status->count * sizeof(event));
        memmove(&store->snoozed[1], &store->snoozed[0],
                status->count * sizeof(store->snoozed[0]));
        store->snoozed[0] = 0;
        ++status->count;
        event.id = ++store->next_id;
        event.created = now;
        event.unread = 0;
        event.attention = 0;
        if (grouped)
            event.presentation |= 1UL << AN_GROUP_COUNT_SHIFT;
        index = 0;
    }

    if (attention && !event.unread)
        changes |= AN_CHANGE_UNREAD;
    advance(store, changes);
    if (attention) {
        if (!event.unread) {
            ++status->unread;
            status->badge += event.badge;
        }
        event.unread = 1;
        event.attention = status->revision;
        if (store->scheduled && (event.presentation & AN_POPUP_REASON) == AN_POPUP_DND &&
            (found < 0 || !(old->presentation & AN_EVENT_QUIET) || old->updated < store->digest.quiet_start)) {
            event.presentation |= AN_EVENT_QUIET;
            count_quiet(&store->digest, &event);
        }
    }
    enqueue_presentation(store, &event);
    store->events[index] = event;
    response->id = event.id;
}

static unsigned char fold(unsigned char value)
{
    if ((value >= 'A' && value <= 'Z') ||
        (value >= 0xc0 && value <= 0xde && value != 0xd7))
        return value + 32;
    return value;
}

static int contains(const char *text, const char *query)
{
    const char *a, *b;
    for (; *text; ++text) {
        for (a = text, b = query; *a && *b && fold(*a) == fold(*b); ++a, ++b)
            {}
        if (!*b)
            return 1;
    }
    return !*query;
}

static void list_events(const struct ANStore *store, const struct ANRequest *request,
                        struct ANResponse *response)
{
    ANNumber i, skipped = 0, limit = request->limit;
    const struct ANEvent *event;
    if (!VALID_TEXT(&request->event, app) || !VALID_TEXT(&request->event, source) ||
        !VALID_TEXT(&request->event, title) ||
        ((request->flags & AN_SEVERITY_FILTER) && request->event.severity > AN_ERROR)) {
        response->result = AN_INVALID;
        return;
    }
    if (!limit || limit > AN_PAGE)
        limit = AN_PAGE;

    for (i = 0; i < store->status.count; ++i) {
        event = &store->events[i];
        if ((request->flags & AN_ONLY_COMPLETED) && !completed_job(store, event, store->completed_clock))
            continue;
        if ((request->flags & AN_HIDE_COMPLETED) && completed_job(store, event, store->completed_clock))
            continue;
        if ((request->flags & AN_ONLY_PINNED) && !(event->presentation & AN_EVENT_PIN))
            continue;
        if ((request->flags & AN_QUIET_WINDOW) &&
            (!(event->presentation & AN_EVENT_QUIET) ||
             ((event->updated < request->value || event->updated > request->event.updated) &&
              (event->created < request->value || event->created > request->event.updated))))
            continue;
        if (request->flags & AN_ONLY_SNOOZED) {
            if (!store->snoozed[i])
                continue;
        } else if (store->snoozed[i] && !(request->flags & AN_INCLUDE_SNOOZED)) {
            continue;
        }
        if ((request->flags & AN_SEVERITY_FILTER) && event->severity != request->event.severity)
            continue;
        if (request->event.title[0] &&
            !contains(event->title, request->event.title) && !contains(event->body, request->event.title) &&
            !contains(event->app, request->event.title) && !contains(event->name, request->event.title))
            continue;
        if ((request->flags & AN_UNREAD_ONLY) && !event->unread)
            continue;
        if (request->event.app[0] && strcmp(event->app, request->event.app))
            continue;
        if ((request->event.source[0] || (request->flags & AN_SOURCE_FILTER)) &&
            strcmp(event->source, request->event.source))
            continue;
        if (skipped++ < request->offset)
            continue;
        if (response->count == limit) {
            response->more = 1;
            break;
        }
        response->page.events[response->count] = *event;
        if (request->flags & (AN_SAVE_SNAPSHOT | AN_ONLY_SNOOZED)) {
            response->page.events[response->count].attention = event->presentation & (AN_POPUP_REASON | AN_EVENT_ATTRIBUTES);
            response->page.events[response->count].presentation = store->snoozed[i];
        }
        ++response->count;
    }
}

static void modify_event(struct ANStore *store, const struct ANRequest *request,
                         struct ANResponse *response, ANNumber now)
{
    int found;
    ANNumber i, kept;
    if (!request->id && (!valid_key(&request->event) || !request->event.event[0])) {
        response->result = AN_INVALID;
        return;
    }
    found = find_event(store, request);
    if (found < 0) {
        response->result = AN_NOT_FOUND;
    } else if (request->operation == AN_UNSNOOZE) {
        if (store->snoozed[found]) {
            struct ANEvent *event = &store->events[found];
            store->snoozed[found] = 0;
            event->presentation = (event->presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_MANUAL_RESTORE;
            event->unread = 1;
            ++store->status.unread;
            store->status.badge += event->badge;
            advance(store, AN_CHANGE_HISTORY | AN_CHANGE_UNREAD);
            event->attention = store->status.revision;
        }
    } else if (request->operation == AN_SNOOZE) {
        struct ANEvent *event = &store->events[found];
        if (!request->value || request->value > 86400) {
            response->result = AN_INVALID;
            return;
        }
        store->snoozed[found] = now + request->value;
        event->presentation = (event->presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_SNOOZED;
        store->status.unread -= event->unread;
        if (event->unread)
            store->status.badge -= event->badge;
        advance(store, AN_CHANGE_HISTORY | (event->unread ? AN_CHANGE_UNREAD : 0));
        event->unread = 0;
        for (i = 0, kept = 0; i < store->pending_count; ++i) {
            if (store->pending[i].id != event->id) {
                if (i != kept)
                    store->pending[kept] = store->pending[i];
                ++kept;
            }
        }
        store->pending_count = kept;
    } else if (request->operation != AN_READ) {
        remove_event(store, (ANNumber)found);
    } else if (store->events[found].unread) {
        store->events[found].unread = 0;
        store->events[found].updated = now;
        --store->status.unread;
        store->status.badge -= store->events[found].badge;
        advance(store, AN_CHANGE_HISTORY | AN_CHANGE_UNREAD);
    }
}

static void remember_undo(struct ANStore *store, int index, ANNumber now, ANNumber kind)
{
    struct ANUndo *item = &store->undo[store->undo_count++];
    item->event = store->events[index];
    item->snooze = store->snoozed[index];
    item->index = (ANNumber)index;
    store->undo_until = now + 30;
    store->undo_kind = kind;
}

static void batch(struct ANStore *store, const struct ANRequest *request,
                  struct ANResponse *response, ANNumber now)
{
    struct ANRequest item;
    ANNumber ids[AN_MAX_BATCH], i, j;
    int index;
    if (!request->limit || request->limit > AN_MAX_BATCH ||
        (request->flags != AN_READ && request->flags != AN_DISMISS && request->flags != AN_SNOOZE) ||
        (request->flags == AN_SNOOZE && (!request->value || request->value > 86400))) {
        response->result = AN_INVALID;
        return;
    }
    memcpy(ids, request->event.body, request->limit * sizeof(ids[0]));
    memset(&item, 0, sizeof(item));
    item.operation = request->flags;
    item.value = request->value;
    for (i = 0; i < request->limit; ++i) {
        item.id = ids[i];
        if (!item.id || find_event(store, &item) < 0) {
            response->result = AN_NOT_FOUND;
            return;
        }
        for (j = 0; j < i; ++j)
            if (ids[j] == ids[i]) {
                response->result = AN_INVALID;
                return;
            }
    }
    if (item.operation != AN_READ)
        store->undo_count = 0;
    for (i = 0; i < request->limit; ++i) {
        item.id = ids[i];
        index = find_event(store, &item);
        if (item.operation != AN_READ)
            remember_undo(store, index, now, item.operation);
        modify_event(store, &item, response, now);
        ++response->count;
    }
}

static void undo(struct ANStore *store, struct ANResponse *response, ANNumber now)
{
    struct ANUndo *old;
    struct ANEvent event;
    struct ANRequest lookup;
    ANNumber i, index;
    int found;
    if (!store->undo_count) {
        response->result = AN_NOT_FOUND;
        return;
    }
    if (store->undo_kind == AN_DISMISS &&
        store->status.count + store->undo_count > store->capacity) {
        response->result = AN_BUSY;
        return;
    }
    memset(&lookup, 0, sizeof(lookup));
    for (i = store->undo_count; i; --i) {
        old = &store->undo[i - 1];
        event = old->event;
        if (event.expires && event.expires <= now)
            continue;
        if (store->undo_kind == AN_DISMISS) {
            lookup.event = event;
            if (find_event(store, &lookup) >= 0)
                continue;
            index = old->index < store->status.count ? old->index : store->status.count;
            memmove(&store->events[index + 1], &store->events[index],
                    (store->status.count - index) * sizeof(event));
            memmove(&store->snoozed[index + 1], &store->snoozed[index],
                    (store->status.count - index) * sizeof(store->snoozed[0]));
            ++store->status.count;
            store->events[index] = event;
        } else {
            lookup.id = event.id;
            found = find_event(store, &lookup);
            if (found < 0 || !store->snoozed[found])
                continue;
            index = (ANNumber)found;
            store->events[index].presentation =
                (store->events[index].presentation & AN_EVENT_ATTRIBUTES) |
                (event.presentation & ~AN_EVENT_ATTRIBUTES);
            store->events[index].unread = event.unread;
        }
        store->snoozed[index] = old->snooze > now ? old->snooze : 0;
        if (event.unread) {
            ++store->status.unread;
            store->status.badge += event.badge;
        }
        advance(store, AN_CHANGE_HISTORY | (event.unread ? AN_CHANGE_UNREAD : 0));
        store->events[index].attention = store->status.revision;
        ++response->count;
    }
    store->undo_count = 0;
    if (!response->count)
        response->result = AN_NOT_FOUND;
}

static void set_source(struct ANStore *store, const struct ANSource *source,
                       struct ANResponse *response, ANNumber now)
{
    struct ANSource *current;
    ANNumber i;
    if (!VALID_TEXT(source, app) || !VALID_TEXT(source, source) ||
        !VALID_TEXT(source, name) || !source->app[0] ||
        source->health > AN_SOURCE_STALE || source->count_known > 1) {
        response->result = AN_INVALID;
        return;
    }
    for (i = 0; i < store->status.sources; ++i) {
        current = &store->sources[i];
        if (!strcmp(current->app, source->app) && !strcmp(current->source, source->source)) {
            if (current->health == source->health &&
                current->count_known == source->count_known &&
                current->unread == source->unread && !strcmp(current->name, source->name)) {
                if (source->health == AN_ONLINE || source->health == AN_OFFLINE)
                    current->updated = now;
                return;
            }
            break;
        }
    }
    if (i == AN_MAX_SOURCES) {
        response->result = AN_BUSY;
        return;
    }
    if (i == store->status.sources)
        ++store->status.sources;
    store->sources[i] = *source;
    store->sources[i].updated = now;
    advance(store, AN_CHANGE_SOURCES);
}

static struct ANAction *find_action(struct ANStore *store, const struct ANEvent *event)
{
    ANNumber i;
    struct ANAction *slot;
    for (i = 0; i < AN_ACTION_SLOTS; ++i) {
        slot = &store->actions[i];
        if (slot->token && !strcmp(slot->app, event->app) &&
            !strcmp(slot->source, event->source) && !strcmp(slot->action, event->action))
            return slot;
    }
    return NULL;
}

static void action_request(struct ANStore *store, const struct ANRequest *request,
                           struct ANResponse *response, ANNumber now)
{
    const struct ANEvent *key = &request->event;
    struct ANAction *slot;
    ANNumber i;
    if (!valid_key(key) || !VALID_TEXT(key, action) || !VALID_TEXT(key, title) || !key->action[0]) {
        response->result = AN_INVALID;
        return;
    }
    slot = find_action(store, key);
    if (request->operation == AN_ACTION_REGISTER && !slot) {
        for (i = 0; i < AN_ACTION_SLOTS; ++i) {
            slot = &store->actions[i];
            if (!slot->token) {
                strcpy(slot->app, key->app);
                strcpy(slot->source, key->source);
                strcpy(slot->action, key->action);
                strcpy(slot->label, key->title[0] ? key->title : key->action);
                slot->token = ++store->next_action;
                slot->expires = now + 30;
                response->id = slot->token;
                advance(store, AN_CHANGE_ACTIONS);
                return;
            }
        }
        response->result = AN_BUSY;
    } else if (!slot || slot->token != request->value || !an_same_epoch(&store->status, request)) {
        response->result = slot && request->operation == AN_ACTION_REGISTER ? AN_BUSY : AN_NOT_FOUND;
    } else if (request->operation == AN_ACTION_REMOVE) {
        memset(slot, 0, sizeof(*slot));
        advance(store, AN_CHANGE_ACTIONS);
    } else if (request->operation == AN_ACTION_TAKE) {
        slot->expires = now + 30;
        if (slot->event_id) {
            response->id = slot->event_id;
            response->count = 1;
            strcpy(response->page.events[0].item, slot->item);
            strcpy(response->page.events[0].action, slot->action);
            slot->event_id = 0;
        }
    } else {
        slot->expires = now + 30;
        response->id = slot->token;
    }
}

static void open_source(struct ANStore *store, const struct ANRequest *request,
                        struct ANResponse *response)
{
    const struct ANEvent *event;
    struct ANEvent key;
    struct ANAction *slot;
    int index = find_event(store, request);
    if (!request->id || index < 0) {
        response->result = AN_NOT_FOUND;
        return;
    }

    event = &store->events[index];
    if (!VALID_TEXT(&request->event, action)) {
        response->result = AN_INVALID;
        return;
    }
    key = *event;
    if (request->event.action[0])
        strcpy(key.action, request->event.action);
    slot = find_action(store, &key);
    if (!slot && request->event.action[0]) {
        response->result = AN_NOT_FOUND;
    } else if (!slot) {
        response->count = 1;
        response->page.events[0] = *event;
    } else if (slot->event_id) {
        response->result = AN_BUSY;
    } else {
        strcpy(slot->item, event->item);
        slot->event_id = event->id;
        advance(store, AN_CHANGE_ACTIONS);
    }
}

static void list_actions(struct ANStore *store, const struct ANRequest *request,
                         struct ANResponse *response)
{
    ANNumber i;
    int index = request->id ? find_event(store, request) : -1;
    const struct ANEvent *event;
    const struct ANAction *slot;
    if (index < 0) {
        response->result = AN_NOT_FOUND;
        return;
    }
    event = &store->events[index];
    for (i = request->offset; i < AN_ACTION_SLOTS && response->count < AN_PAGE; ++i) {
        slot = &store->actions[i];
        if (slot->token && !strcmp(slot->app, event->app) && !strcmp(slot->source, event->source)) {
            strcpy(response->page.events[response->count].action, slot->action);
            strcpy(response->page.events[response->count++].title, slot->label);
        }
    }
    response->id = i;
    response->more = i < AN_ACTION_SLOTS;
}

int an_store_digest(struct ANStore *store, struct ANRequest *request, ANNumber now)
{
    const struct ANDigest *digest = &store->digest;
    ANNumber i, total = digest->other;
    char *out;
    if (store->scheduled || store->manual_dnd || !digest->end || now < store->digest_next)
        return 0;
    for (i = 0; i < AN_MAX_SOURCES; ++i)
        total = (ANNumber)-1 - total < digest->sources[i].count ?
                (ANNumber)-1 : total + digest->sources[i].count;
    if (!total) {
        an_store_digest_done(store);
        return 0;
    }
    store->digest_next = now + 15;
    memset(request, 0, sizeof(*request));
    request->operation = AN_POST;
    strcpy(request->event.app, "AmiNotis");
    strcpy(request->event.source, "QuietHours");
    strcpy(request->event.action, "quiet-digest");
    sprintf(request->event.item, "%lu %lu", (unsigned long)digest->start, (unsigned long)digest->end);
    strcpy(request->event.title, "Quiet hours summary");
    out = request->event.body;
    out += sprintf(out, "%lu notifications arrived during quiet hours.\n", (unsigned long)total);
    for (i = 0; i < AN_MAX_SOURCES; ++i) {
        const struct ANDigestSource *source = &digest->sources[i];
        if (source->count && out - request->event.body < 425)
            out += sprintf(out, "%.24s%s%.12s: %lu\n", source->app,
                           source->instance[0] ? "/" : "", source->instance,
                           (unsigned long)source->count);
    }
    if (digest->other)
        out += sprintf(out, "Other sources: %lu\n", (unsigned long)digest->other);
    *out = 0;
    return 1;
}

void an_store_digest_done(struct ANStore *store)
{
    memset(store->digest.sources, 0, sizeof(store->digest.sources));
    store->digest.other = 0;
    store->digest.start = 0;
    store->digest.end = 0;
    store->digest_next = 0;
}

void an_store_apply(struct ANStore *store, const struct ANRequest *request,
                    struct ANResponse *response, ANNumber now)
{
    ANNumber i;
    struct ANStatus *status = &store->status;
    memset(response, 0, sizeof(*response));
    an_store_tick(store, now);

    if ((request->id || request->operation == AN_READ_ALL ||
         request->operation == AN_CLEAR || request->operation == AN_BATCH ||
         request->operation == AN_UNDO || request->operation == AN_ERASE_HISTORY ||
         (request->revision && (request->operation == AN_LIST ||
                               request->operation == AN_SOURCE_LIST))) &&
        (!an_same_epoch(status, request) || request->revision > status->revision)) {
        response->result = AN_STALE;
        response->status = *status;
        return;
    }
    switch (request->operation) {
    case AN_WATCH:
        an_store_watch(store, request, response);
        break;
    case AN_DIGEST_SNAPSHOT:
        if (!an_same_epoch(status, request) || request->revision != status->revision) {
            response->result = AN_STALE;
            break;
        }
        response->page.events[0].created = store->digest.quiet_start;
        response->page.events[0].expires = store->digest.quiet_end;
        response->page.events[0].updated = store->digest.start;
        response->page.events[0].attention = store->digest.end;
        response->id = store->digest.other;
        for (i = request->offset; i < AN_MAX_SOURCES && response->count < AN_PAGE; ++i) {
            const struct ANDigestSource *source = &store->digest.sources[i];
            struct ANEvent *entry;
            if (!source->count)
                break;
            entry = &response->page.events[response->count++];
            strcpy(entry->app, source->app);
            strcpy(entry->source, source->instance);
            entry->badge = source->count;
        }
        response->more = i < AN_MAX_SOURCES && store->digest.sources[i].count;
        break;
    case AN_STATUS:
    case AN_STOP:
    case AN_OPEN_HISTORY:
        break;
    case AN_POST:
    case AN_UPDATE:
        put_event(store, request, response, now);
        break;
    case AN_BATCH:
        batch(store, request, response, now);
        break;
    case AN_UNDO:
        undo(store, response, now);
        break;
    case AN_SIMULATE:
        simulate(store, request, response, now);
        break;
    case AN_PIN: {
        int index = request->id ? find_event(store, request) : -1;
        if (index < 0) {
            response->result = AN_NOT_FOUND;
        } else if (request->value > 1) {
            response->result = AN_INVALID;
        } else if ((store->events[index].presentation & AN_EVENT_PIN) !=
                   (request->value ? AN_EVENT_PIN : 0)) {
            store->events[index].presentation ^= AN_EVENT_PIN;
            advance(store, AN_CHANGE_HISTORY);
        }
        break;
    }
    case AN_DIGEST_VIEW:
        response->id = store->digest_focus_start;
        response->more = store->digest_focus_end;
        store->digest_focus_start = 0;
        store->digest_focus_end = 0;
        break;
    case AN_POLICY:
        response->id = store->quiet_next;
        response->count = store->policy.start;
        response->more = store->policy.end;
        response->page.events[0].id = store->policy.enabled;
        response->page.events[0].created = store->policy.read_days;
        response->page.events[0].updated = store->policy.unread_days;
        break;
    case AN_ERASE_HISTORY:
        while (status->count)
            remove_event(store, status->count - 1);
        store->undo_count = 0;
        store->pending_count = 0;
        an_store_digest_done(store);
        break;
    case AN_READ:
    case AN_DISMISS:
    case AN_SNOOZE:
    case AN_UNSNOOZE:
    case AN_WITHDRAW:
        if (request->id && (request->operation == AN_DISMISS ||
            (request->operation == AN_SNOOZE && request->value && request->value <= 86400))) {
            int found = find_event(store, request);
            if (found >= 0) {
                store->undo_count = 0;
                remember_undo(store, found, now, request->operation);
            }
        }
        modify_event(store, request, response, now);
        break;
    case AN_READ_ALL:
        for (i = 0; i < status->count; ++i) {
            if (store->events[i].unread && store->events[i].attention <= request->revision) {
                store->events[i].unread = 0;
                store->events[i].updated = now;
                --status->unread;
                status->badge -= store->events[i].badge;
                advance(store, AN_CHANGE_HISTORY | AN_CHANGE_UNREAD);
            }
        }
        break;
    case AN_CLEAR:
        store->undo_count = 0;
        i = status->count;
        while (i) {
            --i;
            if (store->events[i].attention <= request->revision)
                remove_event(store, i);
        }
        break;
    case AN_LIST:
        if (!(request->flags & AN_SAVE_SNAPSHOT)) {
            ++store->view_pages[0];
            if (!request->offset)
                ++store->view_starts;
        }
        if (request->revision && ((request->flags & AN_VIEW_SNAPSHOT) ?
            (an_store_changes(store, request) & AN_CHANGE_HISTORY) :
            request->revision != status->revision))
            response->result = AN_STALE;
        else {
            list_events(store, request, response);
            if (!(request->flags & AN_SAVE_SNAPSHOT) && !response->more)
                ++store->view_ends;
        }
        break;
    case AN_ACTION_LIST:
        list_actions(store, request, response);
        break;
    case AN_OPEN_SOURCE:
        open_source(store, request, response);
        break;
    case AN_ACTION_REGISTER:
    case AN_ACTION_TAKE:
    case AN_ACTION_REMOVE:
        action_request(store, request, response, now);
        break;
    case AN_RELOAD_RULES:
    case AN_ADAPTER_STATUS:
    case AN_TEST_HOOK:
        break;
    case AN_SOURCE_DIAGNOSTICS:
    case AN_MUTE_SOURCE: {
        int source, app_scope;
        if (!valid_key(&request->event) ||
            (request->operation == AN_MUTE_SOURCE && request->value > 86400)) {
            response->result = AN_INVALID;
            break;
        }
        source = source_index(store, request->event.app, request->event.source);
        if (source < 0 && request->operation == AN_MUTE_SOURCE && request->value &&
            !strcmp(request->event.source, "*")) {
            struct ANSource app;
            memset(&app, 0, sizeof(app));
            strcpy(app.app, request->event.app);
            strcpy(app.source, "*");
            set_source(store, &app, response, now);
            if (response->result != AN_OK)
                break;
            source = source_index(store, app.app, app.source);
        }
        if (source < 0) {
            response->result = AN_NOT_FOUND;
            break;
        }
        if (request->operation == AN_MUTE_SOURCE) {
            store->stats[source].muted_until = request->value ? now + request->value : 0;
            store->mutes_changed = 1;
            advance(store, AN_CHANGE_SOURCES | AN_CHANGE_MUTES);
        }
        response->id = store->stats[source].muted_until;
        if (request->operation == AN_SOURCE_DIAGNOSTICS) {
            app_scope = source_index(store, request->event.app, "*");
            if (app_scope >= 0 && store->stats[app_scope].muted_until > response->id)
                response->id = store->stats[app_scope].muted_until;
        }
        response->count = store->stats[source].dropped;
        response->more = store->stats[source].replaced;
        response->page.sources[0] = store->sources[source];
        break;
    }
    case AN_MUTE_LIST:
        for (i = request->offset; i < status->sources && response->count < AN_PAGE; ++i) {
            if (store->stats[i].muted_until) {
                response->page.sources[response->count] = store->sources[i];
                response->page.sources[response->count++].updated = store->stats[i].muted_until;
            }
        }
        response->id = i;
        response->more = i < status->sources;
        break;
    case AN_WORKER_WAKE:
        if (request->value < 2)
            ++store->idle_wakes[request->value];
        else
            response->result = AN_INVALID;
        break;
    case AN_DIAGNOSTICS:
        response->page.events[0].id = store->idle_wakes[0];
        response->page.events[1].id = store->idle_wakes[1];
        response->page.events[2].id = store->pending_count;
        response->page.events[3].id = store->view_pages[0];
        response->page.events[3].created = store->view_pages[1];
        response->page.events[3].updated = store->view_starts;
        response->page.events[3].attention = store->view_ends;
        response->id = store->last_save;
        response->count = store->capacity;
        response->more = store->popup_limit;
        break;
    case AN_STORAGE_WAKE:
        advance(store, AN_CHANGE_STORAGE_SETTINGS);
        break;
    case AN_STORAGE_REPORT:
        if (request->value > 4) {
            response->result = AN_INVALID;
        } else if (status->storage != request->value || request->offset || request->flags) {
            status->storage = request->value;
            if (request->offset || request->flags)
                store->last_save = request->offset;
            advance(store, AN_CHANGE_DIAGNOSTICS);
        }
        break;
    case AN_POPUP_FAILED: {
        int index = request->id ? find_event(store, request) : -1;
        if (index >= 0 && store->events[index].attention == request->offset &&
            store->events[index].updated == request->value &&
            (store->events[index].presentation & AN_POPUP_REASON) == AN_POPUP_QUEUED) {
            store->events[index].presentation = (store->events[index].presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_DISPLAY_FAILED;
            advance(store, AN_CHANGE_HISTORY);
        }
        break;
    }
    case AN_SET_DND:
        if (request->value > 86400UL && request->value != (ANNumber)~0UL) {
            response->result = AN_INVALID;
        } else {
            ANNumber before = store->status.revision;
            store->manual_dnd = request->value != 0;
            store->manual_until = !store->manual_dnd || request->value == (ANNumber)~0UL ?
                                  0 : now + request->value;
            quiet_tick(store, now);
            if (store->status.revision == before)
                advance(store, AN_CHANGE_DND);
            if (store->manual_dnd) {
                ANNumber queued, entry;
                for (queued = 0; queued < store->pending_count; ++queued)
                    for (entry = 0; entry < status->count; ++entry)
                        if (store->events[entry].id == store->pending[queued].id &&
                            store->events[entry].attention == store->pending[queued].attention &&
                            (store->events[entry].presentation & AN_POPUP_REASON) == AN_POPUP_QUEUED) {
                            store->events[entry].presentation = (store->events[entry].presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_DND;
                            advance(store, AN_CHANGE_HISTORY);
                            break;
                        }
                store->pending_count = 0;
            }

        }
        break;
    case AN_PRESENT:
        if (store->manual_dnd) {
            store->pending_count = 0;
        } else if (store->scheduled) {
            ANNumber kept = 0, entry;
            for (i = 0; i < store->pending_count; ++i) {
                if (store->pending[i].presentation & AN_PRESENT_QUIET_OVERRIDE) {
                    if (kept != i)
                        store->pending[kept] = store->pending[i];
                    ++kept;
                } else {
                    for (entry = 0; entry < status->count; ++entry)
                        if (store->events[entry].id == store->pending[i].id &&
                            store->events[entry].attention == store->pending[i].attention) {
                            store->events[entry].presentation = (store->events[entry].presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_DND;
                            advance(store, AN_CHANGE_HISTORY);
                            break;
                        }
                }
            }
            store->pending_count = kept;
        }
        while (response->count < AN_PAGE && response->count < store->pending_count)
            ++response->count;
        memcpy(response->page.events, store->pending, response->count * sizeof(store->pending[0]));
        store->pending_count -= response->count;
        memmove(store->pending, &store->pending[response->count],
                store->pending_count * sizeof(store->pending[0]));
        response->more = store->pending_count != 0;
        break;
    case AN_SOURCE_SET:
        set_source(store, &request->source, response, now);
        break;
    case AN_SOURCE_LIST:
        ++store->view_pages[1];
        if (request->revision && ((request->flags & AN_VIEW_SNAPSHOT) ?
            (an_store_changes(store, request) & AN_CHANGE_SOURCES) :
            request->revision != status->revision)) {
            response->result = AN_STALE;
            break;
        }
        for (i = request->offset; i < status->sources && response->count < AN_PAGE; ++i)
            response->page.sources[response->count++] = store->sources[i];
        response->more = i < status->sources;
        break;
    default:
        response->result = AN_INVALID;
        break;
    }
    response->status = *status;
}
