#ifndef AMINOTIS_STORE_H
#define AMINOTIS_STORE_H
#include "aminotis.h"

#define AN_RULES 24
#define AN_RULE_ENABLED 1UL
#define AN_RULE_STORE 2UL
#define AN_RULE_POPUP 4UL
#define AN_RULE_SOUND 8UL
#define AN_RULE_BADGE 16UL
#define AN_RULE_GROUP 32UL
#define AN_RULE_QUIET_EXCEPTION 64UL
#define AN_RULE_DEFAULT (AN_RULE_ENABLED | AN_RULE_STORE | AN_RULE_POPUP | AN_RULE_BADGE)

struct ANRule {
    char app[32], source[32];
    ANNumber flags;
};

struct ANRate {
    char app[32], source[32];
    ANNumber window, count;
};

#define AN_ACTION_SLOTS 8
struct ANAction {
    char app[32], source[32], action[32], item[64], label[81];
    ANNumber token, expires, event_id;
};

struct ANSourceStats {
    ANNumber dropped, replaced, muted_until;
};

struct ANPolicy {
    ANNumber enabled, start, end, read_days, unread_days;
};

struct ANUndo {
    struct ANEvent event;
    ANNumber index, snooze;
};

struct ANDigestSource {
    char app[32], instance[32];
    ANNumber count;
};

struct ANDigest {
    ANNumber quiet_start, quiet_end, start, end, other;
    struct ANDigestSource sources[AN_MAX_SOURCES];
};

struct ANStore {
    struct ANStatus status;
    ANNumber next_id, changed_at[9];
    struct ANEvent *events;
    ANNumber capacity, popup_limit, last_save, idle_wakes[2], view_pages[2], view_starts, view_ends;
    ANNumber snoozed[AN_MAX_HISTORY];
    struct ANSource sources[AN_MAX_SOURCES];
    struct ANSourceStats stats[AN_MAX_SOURCES];
    struct ANRule rules[AN_RULES];
    struct ANRate rates[AN_MAX_SOURCES];
    struct ANEvent pending[8];
    struct ANAction actions[AN_ACTION_SLOTS];
    ANNumber pending_count, rule_count, next_action;
    int mutes_changed;
    struct ANPolicy policy;
    ANNumber completed_minutes, completed_clock;
    int presenter_enabled;
    ANNumber manual_dnd, manual_until, scheduled, quiet_next;
    struct ANDigest digest;
    ANNumber digest_next, digest_focus_start, digest_focus_end;
    struct ANUndo undo[AN_MAX_BATCH];
    ANNumber undo_count, undo_until, undo_kind;
};

void an_store_init(struct ANStore *store, ANNumber seconds, ANNumber micros);
void an_store_remember_source(struct ANStore *store, const struct ANEvent *event, ANNumber now);
int an_store_digest(struct ANStore *store, struct ANRequest *request, ANNumber now);
void an_store_digest_done(struct ANStore *store);
void an_store_completed_minutes(struct ANStore *store, ANNumber minutes);
void an_store_tick(struct ANStore *store, ANNumber now);
void an_store_apply(struct ANStore *store, const struct ANRequest *request,
                    struct ANResponse *response, ANNumber now);
void an_store_watch(const struct ANStore *store, const struct ANRequest *request, struct ANResponse *response);
ANNumber an_store_changes(const struct ANStore *store, const struct ANRequest *request);
int an_same_epoch(const struct ANStatus *status, const struct ANRequest *request);
#endif
