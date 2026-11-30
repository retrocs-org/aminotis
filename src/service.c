#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <dos/dos.h>
#include <dos/rdargs.h>
#include <exec/lists.h>
#include <exec/memory.h>
#include <rexx/storage.h>
#include <rexx/rxslib.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/rexxsyslib.h>
#include <proto/timer.h>
#include "aminotis_wire.h"
#include "legacy.h"
#include "store.h"
#include "native.h"
#include "command.h"
#include "adapter.h"
#include "settings.h"

struct RxsLib *RexxSysBase;
static struct ANStore store;
static struct ANResponse rexx_response;
static struct List watchers;
/* Keep the in-flight request linked so SDK cancellation can remove it. */
static struct List in_flight;
static int stopping, open_history, reload_rules;
static ULONG last_amirc;

static struct MsgPort *publish(char *name)
{
    struct MsgPort *port = CreateMsgPort();
    if (!port)
        return NULL;
    Forbid();
    if (FindPort(name)) {
        Permit();
        DeleteMsgPort(port);
        return NULL;
    }
    port->mp_Node.ln_Name = name;
    AddPort(port);
    Permit();
    return port;
}

static int request_history_erase(void)
{
    ULONG size = offsetof(struct ANHistoryFlush, events);
    struct MsgPort *writer;
    struct ANHistoryFlush *message = AllocVec(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!message)
        return 0;
    message->message.mn_Length = size;
    message->magic = AN_FLUSH_MAGIC;
    message->erase_history = 1;
    Forbid();
    writer = FindPort(AN_HISTORY_PORT);
    if (writer)
        PutMsg(writer, &message->message);
    Permit();
    if (!writer)
        FreeVec(message);
    return writer != NULL;
}

static void update_presenter(void)
{
    int available;
    Forbid();
    available = FindPort(AN_PRESENTER_PORT) != NULL;
    Permit();
    if (!available)
        store.pending_count = 0;
    store.presenter_enabled = available;
}

static void dispatch(const struct ANRequest *request, struct ANResponse *response, ULONG now)
{
    if ((request->operation == AN_POST || request->operation == AN_UPDATE) &&
        memchr(request->event.app, 0, sizeof(request->event.app)) &&
        memchr(request->event.source, 0, sizeof(request->event.source)) &&
        !strcmp(request->event.app, "AmIRC") && !an_adapter_amirc_accept(request->event.source)) {
        memset(response, 0, sizeof(*response));
        response->status = store.status;
        response->result = AN_UNAVAILABLE;
        return;
    }
    if (request->operation == AN_ERASE_HISTORY &&
        an_same_epoch(&store.status, request) && request->revision <= store.status.revision &&
        !request_history_erase()) {
        memset(response, 0, sizeof(*response));
        response->status = store.status;
        response->result = AN_UNAVAILABLE;
        return;
    }
    update_presenter();
    an_store_apply(&store, request, response, now);
    if ((request->operation == AN_POST || request->operation == AN_UPDATE) &&
        (response->result == AN_OK || response->result == AN_REPLACED) &&
        !strcmp(request->event.app, "AmIRC"))
        last_amirc = now;
    if (request->operation == AN_ADAPTER_STATUS && response->result == AN_OK) {
        an_adapter_report(response);
        response->more = last_amirc;
    }
    if (request->operation == AN_TEST_HOOK && response->result == AN_OK)
        response->result = memchr(request->event.source, 0, sizeof(request->event.source)) ?
                           an_adapter_test(request->event.source) : AN_INVALID;
    if (request->operation == AN_STOP && response->result == AN_OK)
        stopping = 1;
    if (request->operation == AN_RELOAD_RULES && response->result == AN_OK)
        reload_rules = 1;
    if (request->operation == AN_OPEN_HISTORY && response->result == AN_OK)
        open_history = 1;
    if (request->operation == AN_OPEN_SOURCE && response->result == AN_OK && response->count) {
        const struct ANEvent *entry = &response->page.events[0];
        ULONG start, end;
        if (!strcmp(entry->app, "AmiNotis") && !strcmp(entry->source, "QuietHours") &&
            !strcmp(entry->action, "quiet-digest") && sscanf(entry->item, "%lu %lu", &start, &end) == 2) {
            store.digest_focus_start = start;
            store.digest_focus_end = end;
            open_history = 1;
        } else {
            response->result = an_adapter_show(entry->app, entry->source);
        }
    }
}

static void finish(struct ANMessage *message)
{
    message->phase = AN_REPLIED;
    ReplyMsg(&message->message);
}

static int watch_ready(const struct ANRequest *request, ANNumber changes)
{
    return !request->value || !an_same_epoch(&store.status, request) ||
           !request->revision || request->revision > store.status.revision ?
           changes != 0 : (changes & request->value) != 0;
}

static void wake_watchers(void)
{
    struct ANMessage *message;
    struct Node *node = watchers.lh_Head;
    ANNumber changes;
    while (node->ln_Succ) {
        message = (struct ANMessage *)node;
        node = node->ln_Succ;
        changes = an_store_changes(&store, &message->request);
        if (stopping || watch_ready(&message->request, changes)) {
            Remove(&message->message.mn_Node);
            an_store_watch(&store, &message->request, &message->response);
            message->response.result = stopping ? AN_UNAVAILABLE : AN_OK;
            finish(message);
        }
    }
}

static void legacy_message(struct ANLegacyMessage *message, ULONG now)
{
    static struct ANResponse response;
    struct ANRequest request;
    const struct ANLegacyEvent *event = &message->request.event;
    struct ANLegacyStatus *status = &message->response.status;

    memset(&message->response, 0, sizeof(message->response));
    if (stopping) {
        message->response.result = AN_UNAVAILABLE;
    } else if (message->request.operation == AN_STATUS || message->request.operation == AN_POST) {
        memset(&request, 0, sizeof(request));
        request.operation = message->request.operation;
        request.flags = message->request.flags & AN_ATTENTION;
        request.event.severity = event->severity;
        request.event.expires = event->expires;
#define COPY_TEXT(field) memcpy(request.event.field, event->field, sizeof(event->field))
        COPY_TEXT(app);
        COPY_TEXT(name);
        COPY_TEXT(source);
        COPY_TEXT(event);
        COPY_TEXT(group);
        COPY_TEXT(action);
        COPY_TEXT(item);
        COPY_TEXT(title);
        COPY_TEXT(body);
#undef COPY_TEXT
        dispatch(&request, &response, now);
        message->response.result = response.result;
        message->response.id = response.id;
        status->epoch = response.status.epoch;
        status->epoch_fraction = response.status.epoch_fraction;
        status->revision = response.status.revision;
        status->capabilities = AN_CAP_HISTORY;
        status->count = response.status.count;
        status->unread = response.status.unread;
        status->dropped = response.status.dropped;
        status->coalesced = response.status.coalesced;
        status->dnd = response.status.dnd;
        status->dnd_until = response.status.dnd_until;
        status->sources = response.status.sources;
    } else {
        message->response.result = AN_VERSION_ERROR;
    }
    message->phase = AN_REPLIED;
    ReplyMsg(&message->message);
}

static int native_message(struct MsgPort *native, ULONG now)
{
    static struct ANRequest request;
    static struct ANResponse response;
    struct ANMessage *message;
    struct Node *node;
    unsigned watch_count = 0;
    Forbid();
    message = (struct ANMessage *)GetMsg(native);
    if (!message) {
        Permit();
        return 0;
    }
    if (message->message.mn_Length == sizeof(struct ANLegacyMessage) &&
        message->magic == AN_MAGIC && message->version == 1) {
        legacy_message((struct ANLegacyMessage *)message, now);
    } else if (message->message.mn_Length != sizeof(*message) || message->magic != AN_MAGIC) {
        ReplyMsg(&message->message);
    } else {
        if (stopping || message->version != AN_VERSION) {
            memset(&message->response, 0, sizeof(message->response));
            message->response.result = stopping ? AN_UNAVAILABLE : AN_VERSION_ERROR;
        } else {
            request = message->request;
            AddTail(&in_flight, &message->message.mn_Node);
            Permit();
            dispatch(&request, &response, now);
            Forbid();
            /* DOS or library calls may yield. A timed-out client can have
               unlinked and freed the original packet during dispatch. */
            message = (struct ANMessage *)RemHead(&in_flight);
            if (!message) {
                Permit();
                return 1;
            }
            message->response = response;
            if (request.operation == AN_WATCH &&
                !watch_ready(&request, response.id)) {
                for (node = watchers.lh_Head; node->ln_Succ; node = node->ln_Succ)
                    ++watch_count;
                if (watch_count < AN_WATCH_LIMIT) {
                    message->phase = AN_PARKED;
                    AddTail(&watchers, &message->message.mn_Node);
                    Permit();
                    return 1;
                }
                message->response.result = AN_BUSY;
            }
        }
        finish(message);
    }
    Permit();
    return 1;
}

static void rexx_message(struct RexxMsg *message, ULONG now)
{
    struct RDArgs *parser, *parsed;
    struct ANRequest request;
    LONG args[AN_ARGUMENTS];
    char command[1024], result_text[128];
    ULONG length, result = AN_INVALID;

    if (message->rm_Node.mn_Length < sizeof(*message) || !IsRexxMsg(message)) {
        ReplyMsg(&message->rm_Node);
        return;
    }
    if (stopping) {
        result = AN_UNAVAILABLE;
    } else if ((message->rm_Action & 0xff000000UL) == RXCOMM && message->rm_Args[0]) {
        length = LengthArgstring(message->rm_Args[0]);
        if (length < sizeof(command) - 1 && !memchr(message->rm_Args[0], '\n', length)) {
            memcpy(command, message->rm_Args[0], length);
            command[length++] = '\n';
            command[length] = 0;
            parser = (struct RDArgs *)AllocDosObject(DOS_RDARGS, NULL);
            if (parser) {
                memset(args, 0, sizeof(args));
                parser->RDA_Source.CS_Buffer = (STRPTR)command;
                parser->RDA_Source.CS_Length = length;
                parser->RDA_Flags = RDAF_NOPROMPT;
                parsed = ReadArgs(AN_TEMPLATE, args, parser);
                if (parsed) {
                    if (an_parse(args, &request)) {
                        dispatch(&request, &rexx_response, now);
                        result = rexx_response.result;
                    }
                    FreeArgs(parsed);
                }
                FreeDosObject(DOS_RDARGS, parser);
            }
        }
    }
    message->rm_Result1 = 10;
    message->rm_Result2 = result;
    if (result == AN_OK || result == AN_REPLACED) {
        message->rm_Result1 = 0;
        message->rm_Result2 = 0;
        if (message->rm_Action & RXFF_RESULT) {
            sprintf(result_text, "ID %lu UNREAD %lu DND %lu",
                    rexx_response.id, rexx_response.status.unread, rexx_response.status.dnd);
            message->rm_Result2 = (LONG)CreateArgstring(result_text, strlen(result_text));
            if (!message->rm_Result2)
                message->rm_Result1 = 20;
        }
    }
    ReplyMsg(&message->rm_Node);
}

static void flush_history(void)
{
    struct ANHistoryFlush *snapshot = NULL;
    struct MsgPort *writer;
    ULONG i, count, bytes;
    int save = an_option(AN_HISTORY_OPT);
    if (!save && !store.mutes_changed)
        return;
    count = save ? store.status.count : 0;
    bytes = offsetof(struct ANHistoryFlush, events) + count * sizeof(store.events[0]);
    snapshot = AllocVec(bytes, MEMF_PUBLIC | MEMF_CLEAR);
    if (!snapshot)
        return;
    snapshot->message.mn_Length = bytes;
    snapshot->magic = AN_FLUSH_MAGIC;
    snapshot->count = count;
    snapshot->save_history = save;
    snapshot->digest = store.digest;
    snapshot->save_mutes = store.mutes_changed;
    memcpy(snapshot->events, store.events, count * sizeof(store.events[0]));
    for (i = 0; i < count; ++i) {
        snapshot->events[i].attention = store.events[i].presentation & (AN_POPUP_REASON | AN_EVENT_ATTRIBUTES);
        snapshot->events[i].presentation = store.snoozed[i];
    }
    for (i = 0; i < store.status.sources; ++i)
        if (store.stats[i].muted_until) {
            snapshot->mutes[snapshot->mute_count] = store.sources[i];
            snapshot->mutes[snapshot->mute_count++].updated = store.stats[i].muted_until;
        }
    Forbid();
    writer = FindPort(AN_HISTORY_PORT);
    if (writer)
        PutMsg(writer, &snapshot->message);
    Permit();
    if (!writer) {
        if (snapshot->save_mutes)
            an_mutes_save(snapshot->mutes, snapshot->mute_count);
        if (snapshot->save_history)
            an_history_save(snapshot->events, snapshot->count, snapshot->mutes, snapshot->mute_count, &snapshot->digest);
        FreeVec(snapshot);
    }
}

enum ServiceLog { LOG_START, LOG_STOP, LOG_STATE };

static void service_log(enum ServiceLog reason)
{
    BPTR log = Open(AN_SERVICE_LOG, reason == LOG_START ? MODE_NEWFILE : MODE_READWRITE);
    char line[160];
    if (!log)
        return;
    if (reason == LOG_START) {
        sprintf(line, "AmiNotis gateway started. Inbox capacity %lu. History status %lu.\n",
                store.capacity, store.status.storage);
    } else {
        Seek(log, 0, OFFSET_END);
        if (reason == LOG_STATE && Seek(log, 0, OFFSET_CURRENT) > 8000) {
            Close(log);
            return;
        }
        sprintf(line, "%s. Inbox %lu, unread %lu, sources %lu, dropped %lu, storage %lu.\n",
                reason == LOG_STOP ? "Gateway stopped" : "Gateway status changed",
                store.status.count, store.status.unread, store.status.sources, store.status.dropped,
                store.status.storage);
    }
    Write(log, line, strlen(line));
    Close(log);
}

int main(void)
{
    struct ANClock clock;
    struct timeval now;
    struct MsgPort *native, *rexx = NULL;
    struct RexxMsg *message;
    ULONG signals, mask, logged_storage, logged_dropped;
    unsigned i;
    int restored;

    an_install_assign();
    if (!an_clock_open(&clock))
        return RETURN_FAIL;
    GetSysTime(&now);
    an_store_init(&store, now.tv_secs, now.tv_micro);
    store.presenter_enabled = 0;
    if (an_option(AN_LOW_OPT)) {
        store.capacity = AN_LOW_HISTORY;
        store.popup_limit = 1;
    }
    store.events = AllocVec(store.capacity * sizeof(store.events[0]), MEMF_CLEAR);
    if (!store.events) {
        an_clock_close(&clock);
        return RETURN_FAIL;
    }
    an_load_rules(&store);
    an_load_policy(&store.policy);
    store.completed_minutes = an_completed_minutes();
    if (an_option(AN_HISTORY_OPT)) {
        restored = an_history_load(&store, now.tv_secs);
        if (restored == 3) {
            FreeVec(store.events);
            store.capacity = AN_MAX_HISTORY;
            store.events = AllocVec(store.capacity * sizeof(store.events[0]), MEMF_CLEAR);
            if (!store.events) {
                an_clock_close(&clock);
                return RETURN_FAIL;
            }
            restored = an_history_load(&store, now.tv_secs);
        }
        store.status.storage = restored == 2 ? 4 : restored ? 3 : 1;
    }
    an_mutes_load(&store, now.tv_secs);
    for (i = 0; i < store.status.count; ++i)
        an_store_remember_source(&store, &store.events[i], now.tv_secs);
    watchers.lh_Head = (struct Node *)&watchers.lh_Tail;
    watchers.lh_TailPred = (struct Node *)&watchers.lh_Head;
    in_flight.lh_Head = (struct Node *)&in_flight.lh_Tail;
    in_flight.lh_TailPred = (struct Node *)&in_flight.lh_Head;
    native = publish(AN_PORT);
    an_clock_arm(&clock, 1, 0);
    if (!native) {
        FreeVec(store.events);
        an_clock_close(&clock);
        return RETURN_WARN;
    }
    RexxSysBase = (struct RxsLib *)OpenLibrary(RXSNAME, 36);
    if (RexxSysBase)
        rexx = publish(AN_REXX_PORT);
    an_adapter_open();
    mask = (1UL << native->mp_SigBit) | (1UL << clock.port->mp_SigBit) | SIGBREAKF_CTRL_C;
    if (rexx)
        mask |= 1UL << rexx->mp_SigBit;

    service_log(LOG_START);
    logged_storage = store.status.storage;
    logged_dropped = store.status.dropped;
    an_launch("AmiNotis:AmiNotisHistoryWriter");
    if (an_option(AN_TOAST_OPT) && !an_presenter_running())
        an_launch("AmiNotis:AmiNotisPresenter MANAGED");
    do {
        signals = Wait(mask | an_adapter_signals());
        if (signals & SIGBREAKF_CTRL_C)
            stopping = 1;
        if (signals & (1UL << clock.port->mp_SigBit)) {
            WaitIO(&clock.io->tr_node);
            an_clock_arm(&clock, 1, 0);
        }
        GetSysTime(&now);
        update_presenter();
        an_store_tick(&store, now.tv_secs);
        for (i = 0; i < AN_QUEUE_LIMIT && !stopping; ++i)
            if (!native_message(native, now.tv_secs))
                break;
        if (rexx) {
            for (i = 0; i < 8 && !stopping; ++i) {
                message = (struct RexxMsg *)GetMsg(rexx);
                if (!message)
                    break;
                rexx_message(message, now.tv_secs);
            }
        }
        if (signals & ((1UL << clock.port->mp_SigBit) | an_adapter_signals()))
            an_adapter_tick(&store, now.tv_secs);
        if (!stopping) {
            static struct ANRequest digest;
            static struct ANResponse digest_reply;
            if (an_store_digest(&store, &digest, now.tv_secs)) {
                dispatch(&digest, &digest_reply, now.tv_secs);
                if (digest_reply.result == AN_OK || digest_reply.result == AN_REPLACED)
                    an_store_digest_done(&store);
            }
        }
        Forbid();
        wake_watchers();
        if (native->mp_MsgList.lh_Head->ln_Succ)
            Signal(FindTask(NULL), 1UL << native->mp_SigBit);
        if (rexx && rexx->mp_MsgList.lh_Head->ln_Succ)
            Signal(FindTask(NULL), 1UL << rexx->mp_SigBit);
        Permit();
        if (reload_rules && !stopping) {
            an_load_rules(&store);
            an_load_policy(&store.policy);
            an_store_completed_minutes(&store, an_completed_minutes());
            an_store_tick(&store, now.tv_secs);
            reload_rules = 0;
        }
        if (open_history && !stopping) {
            BPTR dashboard = Lock("SYS:Utilities/AmiNotisDashboard", ACCESS_READ);
            if (dashboard) {
                UnLock(dashboard);
                an_launch("SYS:Utilities/AmiNotisDashboard");
            } else {
                an_launch("AmiNotis:AmiNotisDashboard");
            }
        }
        open_history = 0;
        if (logged_storage != store.status.storage || logged_dropped != store.status.dropped) {
            logged_storage = store.status.storage;
            logged_dropped = store.status.dropped;
            service_log(LOG_STATE);
        }
    } while (!stopping);

    Forbid();
    RemPort(native);
    if (rexx)
        RemPort(rexx);
    Permit();
    while (native_message(native, now.tv_secs))
        {}
    flush_history();
    service_log(LOG_STOP);
    FreeVec(store.events);
    DeleteMsgPort(native);
    if (rexx) {
        while ((message = (struct RexxMsg *)GetMsg(rexx)) != NULL)
            rexx_message(message, now.tv_secs);
        DeleteMsgPort(rexx);
    }
    Forbid();
    wake_watchers();
    Permit();
    an_adapter_close();
    if (RexxSysBase)
        CloseLibrary((struct Library *)RexxSysBase);
    an_clock_close(&clock);
    return RETURN_OK;
}
