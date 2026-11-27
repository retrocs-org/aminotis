#ifndef AMINOTIS_LEGACY_H
#define AMINOTIS_LEGACY_H

#include "aminotis.h"

/* The initial NovaDock bridge shipped against this smaller draft layout. */
struct ANLegacyEvent {
    ANNumber id, created, updated, attention, expires, severity, unread;
    char app[32], name[48], source[32], event[48], group[32], action[32], item[64];
    char title[81], body[513];
};

struct ANLegacyStatus {
    ANNumber epoch, epoch_fraction, revision, capabilities;
    ANNumber count, unread, dropped, coalesced, dnd, dnd_until, sources;
};

struct ANLegacyMessage {
    struct Message message;
    ANNumber magic, version, phase;
    struct {
        ANNumber operation, flags, id, offset, limit;
        ANNumber epoch, epoch_fraction, revision, value;
        struct ANLegacyEvent event;
        struct ANSource source;
    } request;
    struct {
        ANNumber result, id, count, more;
        struct ANLegacyStatus status;
        union {
            struct ANLegacyEvent events[AN_PAGE];
            struct ANSource sources[AN_PAGE];
        } page;
    } response;
};

#endif
