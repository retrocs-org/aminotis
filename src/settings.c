#include <stddef.h>
#include <proto/exec.h>
#include <exec/memory.h>
#include <stdio.h>
#include <string.h>
#include <dos/var.h>
#include <proto/dos.h>
#include "settings.h"

#define MUTES "ENVARC:AmiNotis/Mutes"
#define MUTES_PREVIOUS MUTES ".old"
#define MUTES_NEW MUTES ".new"
#define HISTORY "ENVARC:AmiNotis/History"
#define HISTORY_PREVIOUS HISTORY ".old"
#define HISTORY_NEW HISTORY ".new"
#define HISTORY_MAGIC 0x414E4831UL
#define HISTORY_VERSION 3UL
#define DIGEST_MARK 0x414e4431UL
#define END_MARK 0x7c95e181UL

struct HistoryHeader {
    ULONG magic, version, count, record_size, checksum;
};



static void make_drawer(const char *path)
{
    BPTR lock = CreateDir((STRPTR)path);
    if (lock)
        UnLock(lock);
}

ULONG an_completed_minutes(void)
{
    char value[16], extra;
    ULONG minutes;
    if (GetVar(AN_COMPLETED_OPT, value, sizeof(value), GVF_GLOBAL_ONLY) > 0 &&
        sscanf(value, "%lu %c", &minutes, &extra) == 1 && minutes <= 1440)
        return minutes;
    return 60;
}

int an_option(const char *name)
{
    char value[8];
    return GetVar((STRPTR)name, (STRPTR)value, sizeof(value), GVF_GLOBAL_ONLY) == 1 &&
           value[0] == '1';
}

int an_set_text(const char *name, const char *value)
{
    make_drawer("ENV:AmiNotis");
    make_drawer("ENVARC:AmiNotis");
    return SetVar((STRPTR)name, (STRPTR)value, (LONG)strlen(value),
                  GVF_GLOBAL_ONLY | GVF_SAVE_VAR) != 0;
}

int an_set_option(const char *name, int on)
{
    return an_set_text(name, on ? "1" : "0");
}

static ULONG read_rules(struct ANRule *rules, const char *path)
{
    BPTR file;
    char line[128], app[32], source[32], extra;
    ULONG flags;
    struct ANRule *rule;
    ULONG count = 0;
    char *newline;
    memset(rules, 0, AN_RULES * sizeof(*rules));
    file = Open((STRPTR)path, MODE_OLDFILE);
    if (!file)
        return 0;
    while (count < AN_RULES && FGets(file, (STRPTR)line, sizeof(line))) {
        newline = strchr(line, '\n');
        if (!newline && strlen(line) == sizeof(line) - 1) {
            while (FGets(file, (STRPTR)line, sizeof(line)) &&
                   !strchr(line, '\n') && strlen(line) == sizeof(line) - 1)
                {}
            continue;
        }
        if (line[0] == '#' || sscanf(line, " %31s %31s %lu %c", app, source, &flags, &extra) != 3 ||
            flags > 127 || !app[0] || !source[0])
            continue;
        rule = &rules[count++];
        strcpy(rule->app, app);
        if (strcmp(source, "-"))
            strcpy(rule->source, source);
        rule->flags = flags;
    }
    Close(file);
    return count;
}

void an_load_rules(struct ANStore *store)
{
    store->rule_count = read_rules(store->rules, "ENV:AmiNotis/Rules");
}

ULONG an_get_rule(const char *app, const char *instance)
{
    struct ANRule rules[AN_RULES];
    ULONG i, count = read_rules(rules, "ENV:AmiNotis/Rules");
    for (i = 0; i < count; ++i)
        if (!strcmp(rules[i].app, app) && !strcmp(rules[i].source, instance))
            return rules[i].flags;
    return AN_RULE_DEFAULT;
}

static int save_rule(const char *app, const char *instance, ULONG flags, const char *file)
{
    static struct ANRule rules[AN_RULES];
    static char text[AN_RULES * 72 + 1];
    struct ANRule *rule;
    ULONG i, count;
    char *p = text;
    char path[64];

    if (!app[0] || strlen(app) >= sizeof(rules[0].app) ||
        strlen(instance) >= sizeof(rules[0].source) ||
        strpbrk(app, " \t\r\n") || strpbrk(instance, " \t\r\n") || app[0] == '#')
        return 0;
    sprintf(path, "ENV:%s", file);
    count = read_rules(rules, path);
    for (i = 0; i < count; ++i)
        if (!strcmp(rules[i].app, app) && !strcmp(rules[i].source, instance))
            break;
    if (flags == ~0UL) {
        if (i == count)
            return 1;
        --count;
        memmove(&rules[i], &rules[i + 1], (count - i) * sizeof(rules[0]));
    } else {
        if (i == AN_RULES)
            return 0;
        rule = &rules[i];
        strcpy(rule->app, app);
        strcpy(rule->source, instance);
        rule->flags = flags;
        if (i == count)
            ++count;
    }
    for (i = 0; i < count; ++i) {
        rule = &rules[i];
        p += sprintf(p, "%s %s %lu\n", rule->app,
                     rule->source[0] ? rule->source : "-", rule->flags);
    }
    return an_set_text(file, count ? text : "\n");
}

int an_save_rule(const char *app, const char *instance, ULONG flags)
{
    return save_rule(app, instance, flags, "AmiNotis/Rules");
}

ULONG an_load_dashboard_rules(struct ANRule *rules)
{
    return read_rules(rules, "ENV:AmiNotis/DashboardRules");
}

int an_save_dashboard_rule(const char *app, const char *instance, ULONG mode)
{
    return save_rule(app, instance, mode, "AmiNotis/DashboardRules");
}

int an_remove_dashboard_rule(const char *app, const char *instance)
{
    return save_rule(app, instance, ~0UL, "AmiNotis/DashboardRules");
}

static int valid_policy(const struct ANPolicy *policy)
{
    return policy->enabled <= 1 && policy->start < 1440 && policy->end < 1440 &&
           (!policy->enabled || policy->start != policy->end) &&
           policy->read_days <= 3650 && policy->unread_days <= 3650;
}

void an_load_policy(struct ANPolicy *policy)
{
    char value[64], extra;
    memset(policy, 0, sizeof(*policy));
    if (GetVar("AmiNotis/Policy", (STRPTR)value, sizeof(value), GVF_GLOBAL_ONLY) > 0 &&
        (sscanf(value, "%lu %lu %lu %lu %lu %c", &policy->enabled, &policy->start,
                &policy->end, &policy->read_days, &policy->unread_days, &extra) != 5 ||
         !valid_policy(policy)))
        memset(policy, 0, sizeof(*policy));
}

int an_set_policy(const struct ANPolicy *policy)
{
    char value[64];
    if (!valid_policy(policy))
        return 0;
    sprintf(value, "%lu %lu %lu %lu %lu", policy->enabled, policy->start, policy->end,
            policy->read_days, policy->unread_days);
    return an_set_text("AmiNotis/Policy", value);
}

static int erase_file(const char *path)
{
    return DeleteFile((STRPTR)path) || IoErr() == ERROR_OBJECT_NOT_FOUND ||
           IoErr() == ERROR_DIR_NOT_FOUND;
}

int an_history_erase(void)
{
    int old = erase_file(HISTORY_PREVIOUS), stage = erase_file(HISTORY_NEW);
    return old && stage && erase_file(HISTORY);
}

static ULONG checksum(const void *data, ULONG bytes, ULONG sum)
{
    const unsigned char *p = (const unsigned char *)data;

    while (bytes--) {
        sum ^= *p++;
        sum *= 16777619UL;
    }
    return sum;
}

static int valid(const struct ANEvent *entry)
{
#define TERMINATED(field) (memchr(entry->field, 0, sizeof(entry->field)) != NULL)
    return entry->id && entry->severity <= AN_ERROR &&
           entry->unread <= 1 && entry->badge <= 1 &&
           TERMINATED(app) && TERMINATED(name) && TERMINATED(source) &&
           TERMINATED(event) && TERMINATED(group) && TERMINATED(action) &&
           TERMINATED(item) && TERMINATED(title) && TERMINATED(body);
#undef TERMINATED
}

static int load_from(struct ANStore *store, ULONG now, const char *name, int only_mutes)
{
    BPTR file;
    struct HistoryHeader header;
    struct ANDigest digest;
    struct ANEvent entry;
    struct ANSource mutes[AN_MAX_SOURCES];
    ULONG i, j, end, sum = 2166136261UL, used = 0, mute_count = 0, saved = 0;
    ULONG ids[AN_MAX_HISTORY], latest = 0, deadline, live = 0;
    int good;

    file = Open((STRPTR)name, MODE_OLDFILE);
    if (!file)
        return 0;
    good = Read(file, &header, sizeof(header)) == sizeof(header) &&
        header.magic == HISTORY_MAGIC && (header.version >= 1 && header.version <= HISTORY_VERSION) &&
        header.count <= AN_MAX_HISTORY && header.record_size == sizeof(entry) &&
        (!only_mutes || (header.version >= 2 && !header.count));
    for (i = 0; good && i < header.count; ++i) {
        good = Read(file, &entry, sizeof(entry)) == sizeof(entry) && valid(&entry);
        if (!good)
            break;
        sum = checksum(&entry, sizeof(entry), sum);
        for (j = 0; j < i; ++j)
            if (ids[j] == entry.id)
                good = 0;
        ids[i] = entry.id;
        if (entry.id > latest)
            latest = entry.id;
        if (!entry.expires || entry.expires > now)
            ++live;
        if (used < store->capacity && (!entry.expires || entry.expires > now)) {
            deadline = header.version >= 2 ? entry.presentation : 0;
            entry.presentation = header.version >= 3 ? entry.attention & (AN_POPUP_REASON | AN_EVENT_ATTRIBUTES) : 0;
            entry.attention = store->status.revision;
            if (deadline) {
                entry.unread = deadline <= now;
                if (entry.unread)
                    entry.presentation = (entry.presentation & AN_EVENT_ATTRIBUTES) | AN_POPUP_MANUAL_RESTORE;
            }
            store->snoozed[used] = deadline > now ? deadline : 0;
            store->events[used++] = entry;
        }
    }
    if (good && header.version >= 2) {
        good = Read(file, &saved, sizeof(saved)) == sizeof(saved) &&
               Read(file, &mute_count, sizeof(mute_count)) == sizeof(mute_count) &&
               mute_count <= AN_MAX_SOURCES &&
               Read(file, mutes, mute_count * sizeof(mutes[0])) == (LONG)(mute_count * sizeof(mutes[0]));
        if (good) {
            sum = checksum(&saved, sizeof(saved), sum);
            sum = checksum(&mute_count, sizeof(mute_count), sum);
            sum = checksum(mutes, mute_count * sizeof(mutes[0]), sum);
        }
    }
    good = good && Read(file, &end, sizeof(end)) == sizeof(end) &&
           end == END_MARK && header.checksum == sum;
    memset(&digest, 0, sizeof(digest));
    /* Older readers finish at END_MARK and still load the inbox. */
    if (good && !only_mutes && Read(file, &end, sizeof(end)) == sizeof(end) && end == DIGEST_MARK) {
        ULONG digest_sum;
        int valid_digest = Read(file, &digest_sum, sizeof(digest_sum)) == sizeof(digest_sum) &&
            Read(file, &digest, sizeof(digest)) == sizeof(digest) &&
            digest_sum == checksum(&digest, sizeof(digest), header.checksum) &&
            (!digest.quiet_start || digest.quiet_end >= digest.quiet_start) &&
            (!digest.end || digest.end >= digest.start);
        for (i = 0; valid_digest && i < AN_MAX_SOURCES; ++i)
            valid_digest = memchr(digest.sources[i].app, 0, sizeof(digest.sources[i].app)) &&
                           memchr(digest.sources[i].instance, 0, sizeof(digest.sources[i].instance));
        if (!valid_digest)
            memset(&digest, 0, sizeof(digest));
    }
    Close(file);
    if (!good)
        return 0;

    if (live > store->capacity)
        return 2;
    if (!only_mutes) {
        store->digest = digest;
        store->last_save = saved;
        store->next_id = latest;
        store->status.count = used;
        for (i = 0; i < used; ++i)
            if (store->events[i].unread) {
                ++store->status.unread;
                store->status.badge += store->events[i].badge;
            }
    } else {
        /* At startup the only registered sources so far are migrated mutes. */
        store->status.sources = 0;
        memset(store->stats, 0, sizeof(store->stats));
    }
    for (i = 0; i < mute_count; ++i) {
        if (mutes[i].updated <= now || !memchr(mutes[i].app, 0, sizeof(mutes[i].app)) ||
            !memchr(mutes[i].source, 0, sizeof(mutes[i].source)) ||
            !memchr(mutes[i].name, 0, sizeof(mutes[i].name)))
            continue;
        store->sources[store->status.sources] = mutes[i];
        store->sources[store->status.sources].health = AN_UNKNOWN;
        store->sources[store->status.sources].count_known = 0;
        store->sources[store->status.sources].unread = 0;
        store->sources[store->status.sources].updated = 0;
        store->stats[store->status.sources++].muted_until = mutes[i].updated;
    }
    return 1;
}

ULONG an_wall_seconds(void)
{
    struct DateStamp date;
    DateStamp(&date);
    return date.ds_Days * 86400UL + date.ds_Minute * 60UL + date.ds_Tick / TICKS_PER_SECOND;
}

int an_history_load(struct ANStore *store, ULONG now)
{
    int result = load_from(store, now, HISTORY, 0);
    if (result)
        return result == 2 ? 3 : 1;
    result = load_from(store, now, HISTORY_PREVIOUS, 0);
    return result == 2 ? 3 : result ? 2 : 0;
}

void an_mutes_load(struct ANStore *store, ULONG now)
{
    if (!load_from(store, now, MUTES, 1))
        load_from(store, now, MUTES_PREVIOUS, 1);
}

static int save_snapshot(const char *path, const char *previous, const char *stage,
                         const struct ANEvent *events, ULONG count,
                         const struct ANSource *mutes, ULONG mute_count, const struct ANDigest *digest)
{
    struct HistoryHeader header;
    BPTR file, lock;
    ULONG bytes = count * sizeof(events[0]), end = END_MARK, saved = an_wall_seconds();
    ULONG mute_bytes = mute_count * sizeof(mutes[0]);
    int written, had_old = 0;

    make_drawer("ENVARC:AmiNotis");
    file = Open(stage, MODE_NEWFILE);
    if (!file)
        return 0;
    header.magic = HISTORY_MAGIC;
    header.version = HISTORY_VERSION;
    header.count = count;
    header.record_size = sizeof(events[0]);
    header.checksum = checksum(events, bytes, 2166136261UL);
    header.checksum = checksum(&saved, sizeof(saved), header.checksum);
    header.checksum = checksum(&mute_count, sizeof(mute_count), header.checksum);
    header.checksum = checksum(mutes, mute_bytes, header.checksum);
    written = Write(file, &header, sizeof(header)) == sizeof(header) &&
              (!bytes || Write(file, (APTR)events, bytes) == (LONG)bytes) &&
              Write(file, &saved, sizeof(saved)) == sizeof(saved) &&
              Write(file, &mute_count, sizeof(mute_count)) == sizeof(mute_count) &&
              Write(file, (APTR)mutes, mute_bytes) == (LONG)mute_bytes &&
              Write(file, &end, sizeof(end)) == sizeof(end);
    if (written && digest && (digest->other || digest->sources[0].count)) {
        ULONG marker = DIGEST_MARK;
        ULONG digest_sum = checksum(digest, sizeof(*digest), header.checksum);
        written = Write(file, &marker, sizeof(marker)) == sizeof(marker) &&
                  Write(file, &digest_sum, sizeof(digest_sum)) == sizeof(digest_sum) &&
                  Write(file, (APTR)digest, sizeof(*digest)) == sizeof(*digest);
    }
    if (!Close(file) || !written) {
        DeleteFile(stage);
        return 0;
    }

    lock = Lock(path, ACCESS_READ);
    if (lock) {
        UnLock(lock);
        DeleteFile(previous);
        if (!Rename(path, previous)) {
            DeleteFile(stage);
            return 0;
        }
        had_old = 1;
    }
    if (!Rename(stage, path)) {
        if (had_old)
            Rename(previous, path);
        return 0;
    }
    return 1;
}

int an_history_save(const struct ANEvent *events, ULONG count,
                    const struct ANSource *mutes, ULONG mute_count, const struct ANDigest *digest)
{
    return save_snapshot(HISTORY, HISTORY_PREVIOUS, HISTORY_NEW, events, count, mutes, mute_count, digest);
}

int an_mutes_save(const struct ANSource *mutes, ULONG count)
{
    return save_snapshot(MUTES, MUTES_PREVIOUS, MUTES_NEW, NULL, 0, mutes, count, NULL);
}
