#ifndef AMINOTIS_SETTINGS_H
#define AMINOTIS_SETTINGS_H
#include "store.h"

#define AN_SERVICE_LOG "RAM:AmiNotis-service.log"
#define AN_TOAST_OPT "AmiNotis/WorkbenchToasts"
#define AN_LOW_OPT "AmiNotis/LowMemory"
#define AN_LOW_HISTORY 24
#define AN_COMPLETED_OPT "AmiNotis/CompletedMinutes"
ULONG an_completed_minutes(void);
#define AN_HISTORY_OPT "AmiNotis/SaveHistory"
#define AN_HISTORY_PORT "AMINOTIS.HISTORY"
#define AN_FLUSH_MAGIC 0x414e464dUL
struct ANHistoryFlush {
    struct Message message;
    ULONG magic, count, mute_count, save_history, save_mutes, erase_history;
    struct ANSource mutes[AN_MAX_SOURCES];
    struct ANDigest digest;
    struct ANEvent events[AN_MAX_HISTORY];
};
#define AN_BOOT_OPT "AmiNotis/Boot"
int an_set_text(const char *name, const char *value);
ULONG an_get_rule(const char *app, const char *instance);
int an_save_rule(const char *app, const char *instance, ULONG flags);
ULONG an_load_dashboard_rules(struct ANRule *rules);
int an_save_dashboard_rule(const char *app, const char *instance, ULONG mode);
int an_remove_dashboard_rule(const char *app, const char *instance);
int an_option(const char *name);
int an_set_option(const char *name, int on);
void an_load_policy(struct ANPolicy *policy);
int an_set_policy(const struct ANPolicy *policy);
int an_history_erase(void);
void an_load_rules(struct ANStore *store);
void an_mutes_load(struct ANStore *store, ULONG now);
int an_mutes_save(const struct ANSource *mutes, ULONG count);
int an_history_load(struct ANStore *store, ULONG now);
int an_history_save(const struct ANEvent *events, ULONG count,
                    const struct ANSource *mutes, ULONG mute_count, const struct ANDigest *digest);
ULONG an_wall_seconds(void);
#endif
