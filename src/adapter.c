#include <stdio.h>
#include <string.h>
#include <dos/var.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <rexx/rxslib.h>
#include <rexx/storage.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/rexxsyslib.h>
#include <proto/utility.h>
#include "adapter.h"

extern struct RxsLib *RexxSysBase;
#define ROCKET_EVENT_PORT "AMINOTIS.AMIROCKET.EVENTS"
#define PENDING_LIMIT 4
#define REPLY_ANCHOR "AMINOTIS.ADAPTER.REPLIES"
enum AdapterCommand { QUERY = 1, SUBSCRIBE, SHOW, TEST_HOOK };

struct Pending {
    struct RexxMsg *message;
    struct MsgPort *target;
    APTR owner;
    STRPTR marker;
    ULONG sent, generation;
    int kind;
    char host[32];
};
struct ReplyStore {
    char name[sizeof(REPLY_ANCHOR)];
    struct Library *library;
    struct Pending pending[PENDING_LIMIT];
};
static struct ReplyStore *reply_store;
#define pending (reply_store->pending)
static struct MsgPort *replies, *hints;
static struct MsgPort *rocket;
static APTR rocket_owner;
static char amirc_option[32];
static char rocket_name[32], rocket_option[32], rocket_epoch[40];
static ULONG next_poll, next_subscription, rocket_unread, rocket_generation;
static int enabled, baseline, dirty, rocket_connected, rocket_subscribed;
static ULONG rocket_reply_at, amirc_test_at;
static LONG amirc_test_rc;
static struct ANResponse result;

static int numbered_port(const char *name, const char *prefix)
{
    char start[32];
    unsigned i, n = strlen(prefix);
    if (!name || strlen(name) >= sizeof(start) || strlen(name) < n)
        return 0;
    memcpy(start, name, n);
    start[n] = 0;
    if (Stricmp((STRPTR)start, (STRPTR)prefix))
        return 0;
    if (!name[n])
        return 1;
    if (name[n] != '.' || !name[n + 1])
        return 0;
    for (i = n + 1; name[i]; ++i)
        if (name[i] < '0' || name[i] > '9')
            return 0;
    return 1;
}

int an_amirc_port(const char *port)
{
    return numbered_port(port, "AMIRC");
}

static void free_message(struct Pending *slot)
{
    struct RexxMsg *message = slot->message;
    if ((message->rm_Action & RXFF_RESULT) && !message->rm_Result1 && message->rm_Result2)
        DeleteArgstring((STRPTR)message->rm_Result2);
    if (message->rm_Args[0])
        DeleteArgstring(message->rm_Args[0]);
    DeleteRexxMsg(message);
    if (slot->marker)
        DeleteArgstring(slot->marker);
    memset(slot, 0, sizeof(*slot));
}

static int open_replies(void)
{
    struct MsgPort *anchor;
    struct ReplyStore *data;
    BYTE signal;
    unsigned i;

    if (replies)
        return 1;
    if (!RexxSysBase)
        return 0;
    Forbid();
    anchor = FindPort(REPLY_ANCHOR);
    if (anchor) {
        if (anchor->mp_Flags == PA_IGNORE) {
            signal = AllocSignal(-1);
            if (signal >= 0) {
                reply_store = (struct ReplyStore *)anchor->mp_Node.ln_Name;
                anchor->mp_SigBit = signal;
                anchor->mp_SigTask = FindTask(NULL);
                anchor->mp_Flags = PA_SIGNAL;
                replies = anchor;
                for (i = 0; i < PENDING_LIMIT; ++i)
                    pending[i].kind = 0;
            }
        }
        Permit();
        return replies != NULL;
    }
    Permit();

    data = AllocVec(sizeof(*data), MEMF_PUBLIC | MEMF_CLEAR);
    if (!data)
        return 0;
    data->library = OpenLibrary(RXSNAME, 36);
    anchor = data->library ? CreateMsgPort() : NULL;
    if (!anchor) {
        if (data->library)
            CloseLibrary(data->library);
        FreeVec(data);
        return 0;
    }
    strcpy(data->name, REPLY_ANCHOR);
    anchor->mp_Node.ln_Name = data->name;
    Forbid();
    if (FindPort(REPLY_ANCHOR)) {
        Permit();
        DeleteMsgPort(anchor);
        CloseLibrary(data->library);
        FreeVec(data);
        return 0;
    }
    AddPort(anchor);
    Permit();
    replies = anchor;
    reply_store = data;
    return 1;
}

static int enqueue(const char *host, const char *command, int kind, ULONG now)
{
    struct Pending *slot = NULL;
    struct MsgPort *target;
    unsigned i;
    if (!host[0] || !open_replies())
        return AN_UNAVAILABLE;
    for (i = 0; i < PENDING_LIMIT; ++i) {
        if (!pending[i].message && !slot)
            slot = &pending[i];
    }
    if (!slot)
        return AN_BUSY;
    strcpy(slot->host, host);
    slot->message = CreateRexxMsg(replies, NULL, NULL);
    if (!slot->message)
        return AN_BUSY;
    if (!slot->message->rm_Node.mn_Node.ln_Name) {
        slot->marker = CreateArgstring((STRPTR)"REXX", 4);
        slot->message->rm_Node.mn_Node.ln_Name = (char *)slot->marker;
    }
    slot->message->rm_Args[0] = CreateArgstring((STRPTR)command, strlen(command));
    if (!slot->message->rm_Node.mn_Node.ln_Name || !slot->message->rm_Args[0]) {
        free_message(slot);
        return AN_BUSY;
    }
    slot->message->rm_Action = RXCOMM | (kind == QUERY ? RXFF_RESULT : 0);
    slot->kind = kind;
    slot->sent = now;
    slot->generation = rocket_generation;
    Forbid();
    target = FindPort((STRPTR)host);
    if (target) {
        for (i = 0; i < PENDING_LIMIT; ++i) {
            if (&pending[i] != slot && pending[i].message &&
                pending[i].target == target && pending[i].owner == target->mp_SigTask)
                break;
        }
        if (i == PENDING_LIMIT) {
            slot->target = target;
            slot->owner = target->mp_SigTask;
            PutMsg(target, &slot->message->rm_Node);
            Permit();
            return AN_OK;
        }
        Permit();
        free_message(slot);
        return AN_BUSY;
    }
    Permit();
    free_message(slot);
    return AN_UNAVAILABLE;
}

static int field(const char *input, const char *key, char *value, unsigned cap)
{
    const char *end;
    unsigned n = strlen(key), size;
    while (*input && *input != '\n' && *input != '\r') {
        while (*input == ' ' || *input == '\t')
            ++input;
        end = input + strcspn(input, " \t\r\n");
        if ((unsigned)(end - input) > n && input[n] == '=' && !strncmp(input, key, n)) {
            size = end - input - n - 1;
            if (!size || size >= cap)
                return 0;
            memcpy(value, input + n + 1, size);
            value[size] = 0;
            return 1;
        }
        input = end;
    }
    return 0;
}

static int parse_status(const struct RexxMsg *message, char *epoch, ULONG *unread,
                        int *connected)
{
    const char *text = (const char *)message->rm_Result2;
    char version[5], state[4], count[16];
    const char *p;
    ULONG value = 0, digit;

    if (message->rm_Result1 || !text || LengthArgstring((STRPTR)text) > 4096 ||
        !field(text, "version", version, sizeof(version)) || strcmp(version, "2") ||
        !field(text, "epoch", epoch, sizeof(rocket_epoch)) ||
        !field(text, "connected", state, sizeof(state)) ||
        (strcmp(state, "0") && strcmp(state, "1")) ||
        !field(text, "unread", count, sizeof(count)))
        return 0;
    for (p = count; *p; ++p) {
        if (*p < '0' || *p > '9')
            return 0;
        digit = *p - '0';
        if (value > (0xffffffffUL - digit) / 10)
            return 0;
        value = value * 10 + digit;
    }
    *connected = state[0] == '1';
    *unread = value;
    return 1;
}

static void publish_count(struct ANStore *store, const char *port, ULONG health,
                          int known, ULONG unread, ULONG now)
{
    struct ANRequest request;
    memset(&request, 0, sizeof(request));
    request.operation = AN_SOURCE_SET;
    strcpy(request.source.app, "AmiRocket");
    strcpy(request.source.name, "AmiRocket");
    strcpy(request.source.source, port);
    request.source.health = health;
    request.source.count_known = known;
    request.source.unread = unread;
    an_store_apply(store, &request, &result, now);
}

static void handle_reply(struct ANStore *store, struct Pending *slot, ULONG now)
{
    char epoch[40];
    ULONG unread;
    int connected;
    struct ANRequest request;

    if (slot->kind == TEST_HOOK) {
        amirc_test_at = now;
        amirc_test_rc = slot->message->rm_Result1;
        return;
    }
    if (slot->kind == SUBSCRIBE && slot->generation == rocket_generation &&
        slot->target == rocket && slot->owner == rocket_owner) {
        rocket_subscribed = slot->message->rm_Result1 == 0;
        return;
    }
    if (slot->kind != QUERY || slot->generation != rocket_generation ||
        slot->target != rocket || slot->owner != rocket_owner ||
        strcmp(slot->host, rocket_name))
        return;
    rocket_reply_at = now;
    if (!parse_status(slot->message, epoch, &unread, &connected)) {
        publish_count(store, rocket_name, AN_SOURCE_STALE, 0, 0, now);
        baseline = 0;
        return;
    }
    publish_count(store, rocket_name, connected ? AN_ONLINE : AN_OFFLINE, connected, unread, now);
    if (connected && baseline && rocket_connected && !strcmp(epoch, rocket_epoch) &&
        unread > rocket_unread) {
        memset(&request, 0, sizeof(request));
        request.operation = AN_POST;
        strcpy(request.event.app, "AmiRocket");
        strcpy(request.event.name, "AmiRocket");
        strcpy(request.event.source, rocket_name);
        strcpy(request.event.event, "unread-summary");
        strcpy(request.event.action, "show");
        strcpy(request.event.title, "New AmiRocket activity");
        sprintf(request.event.body, "AmiRocket now reports %lu unread messages.", unread);
        request.flags = AN_ATTENTION;
        an_store_apply(store, &request, &result, now);
    }
    baseline = 1;
    rocket_connected = connected;
    strcpy(rocket_epoch, epoch);
    rocket_unread = unread;
}

static void discover(struct ANStore *store, ULONG now)
{
    struct Node *node;
    struct MsgPort *port = NULL;
    APTR owner = NULL;
    char name[32] = "";
    Forbid();
    if (rocket_option[0]) {
        strcpy(name, rocket_option);
    } else {
        for (node = SysBase->PortList.lh_Head; node->ln_Succ; node = node->ln_Succ) {
            if (numbered_port(node->ln_Name, "AMIROCKET") &&
                (!name[0] || strcmp(node->ln_Name, name) < 0))
                strcpy(name, node->ln_Name);
        }
    }
    if (name[0])
        port = FindPort((STRPTR)name);
    if (port)
        owner = port->mp_SigTask;
    Permit();

    if (port != rocket || owner != rocket_owner || strcmp(name, rocket_name)) {
        if (rocket_name[0])
            publish_count(store, rocket_name, AN_OFFLINE, 0, 0, now);
        ++rocket_generation;
        rocket_subscribed = 0;
        rocket_reply_at = 0;
        rocket = port;
        rocket_owner = owner;
        strcpy(rocket_name, name);
        if (name[0]) {
            publish_count(store, name, port ? AN_UNKNOWN : AN_OFFLINE, 0, 0, now);
        }
        baseline = 0;
        next_poll = now;
        next_subscription = now;
        dirty = 0;
    }
}

int an_adapter_amirc_accept(const char *source)
{
    return !amirc_option[0] || !strcmp(amirc_option, "AUTO") ||
           !Stricmp((STRPTR)amirc_option, (STRPTR)source);
}

void an_adapter_open(void)
{
    char value[32];
    GetVar("AmiNotis/AmIRC", (STRPTR)amirc_option, sizeof(amirc_option), GVF_GLOBAL_ONLY);
    if (!RexxSysBase || GetVar((STRPTR)"AmiNotis/AmiRocket", (STRPTR)value, sizeof(value),
                              GVF_GLOBAL_ONLY) <= 0 || !strcmp(value, "OFF"))
        return;
    if (strcmp(value, "AUTO")) {
        if (!numbered_port(value, "AMIROCKET"))
            return;
        strcpy(rocket_option, value);
    }
    enabled = 1;
    open_replies();
    hints = CreateMsgPort();
    if (hints) {
        Forbid();
        if (!FindPort((STRPTR)ROCKET_EVENT_PORT)) {
            hints->mp_Node.ln_Name = ROCKET_EVENT_PORT;
            AddPort(hints);
        }
        Permit();
        if (!hints->mp_Node.ln_Name) {
            DeleteMsgPort(hints);
            hints = NULL;
        }
    }
}

static int hint_packet(const struct RexxMsg *message)
{
    return message->rm_Node.mn_Length == sizeof(*message) &&
           (message->rm_Action & RXCODEMASK) == RXCOMM && message->rm_Args[0];
}

static void read_hints(void)
{
    struct RexxMsg *message;
    unsigned limit = 16;
    if (!hints)
        return;
    while (limit-- && (message = (struct RexxMsg *)GetMsg(hints)) != NULL) {
        if (hint_packet(message)) {
            if (LengthArgstring(message->rm_Args[0]) >= 17 &&
                !strncmp((const char *)message->rm_Args[0], "AMIROCKET_EVENT2 ", 17))
                dirty = 1;
            message->rm_Result1 = 0;
            message->rm_Result2 = 0;
        }
        ReplyMsg(&message->rm_Node);
    }
}

ULONG an_adapter_signals(void)
{
    ULONG mask = hints ? 1UL << hints->mp_SigBit : 0;
    if (replies)
        mask |= 1UL << replies->mp_SigBit;
    return mask;
}

void an_adapter_tick(struct ANStore *store, ULONG now)
{
    struct Message *reply;
    unsigned i;
    int working = 0;
    if (enabled) {
        open_replies();
        discover(store, now);
    }
    read_hints();
    if (replies) {
        while ((reply = GetMsg(replies)) != NULL) {
            for (i = 0; i < PENDING_LIMIT; ++i) {
                if ((struct Message *)pending[i].message == reply) {
                    handle_reply(store, &pending[i], now);
                    free_message(&pending[i]);
                    break;
                }
            }
        }
    }
    if (!rocket || !replies)
        return;
    for (i = 0; i < PENDING_LIMIT; ++i) {
        if (pending[i].message && pending[i].target == rocket && pending[i].owner == rocket_owner) {
            working = 1;
            if (pending[i].kind != SHOW && now - pending[i].sent >= 4) {
                baseline = 0;
                publish_count(store, rocket_name, AN_SOURCE_STALE, 0, 0, now);
            }
        }
    }
    if (working)
        return;
    if (hints && next_subscription <= now &&
        enqueue(rocket_name, "SUBSCRIBE " ROCKET_EVENT_PORT " 2", SUBSCRIBE, now) == AN_OK) {
        next_subscription = now + 60;
    } else if ((next_poll <= now || dirty) &&
               enqueue(rocket_name, "DOCKSTATUS", QUERY, now) == AN_OK) {
        next_poll = now + 15;
        dirty = 0;
    }
}

void an_adapter_report(struct ANResponse *response)
{
    struct ANSource *item = &response->page.sources[0];
    strcpy(item->app, "AmiRocket");
    strcpy(item->source, rocket_name[0] ? rocket_name : rocket_option);
    item->updated = rocket_reply_at;
    item->health = rocket ? AN_ONLINE : AN_OFFLINE;
    response->id = enabled ? (rocket_subscribed ? 2 : 1) : 0;
    item = &response->page.sources[1];
    strcpy(item->app, "AmIRC");
    strcpy(item->source, amirc_option[0] ? amirc_option : "AUTO");
    item->updated = amirc_test_at;
    item->unread = (ULONG)amirc_test_rc;
    response->count = 2;
}

int an_adapter_test(const char *source)
{
    struct Node *node;
    char host[32] = "";
    if (source[0] && strcmp(source, "AUTO")) {
        if (!an_amirc_port(source))
            return AN_INVALID;
        strcpy(host, source);
    } else if (an_amirc_port(amirc_option)) {
        strcpy(host, amirc_option);
    } else {
        Forbid();
        for (node = SysBase->PortList.lh_Head; node->ln_Succ; node = node->ln_Succ)
            if (an_amirc_port(node->ln_Name)) {
                strcpy(host, node->ln_Name);
                break;
            }
        Permit();
    }
    return !strcmp(amirc_option, "OFF") ? AN_UNAVAILABLE :
           enqueue(host, "SAY /RX AmiNotisNotify TEST", TEST_HOOK, 0);
}

int an_adapter_show(const char *app, const char *source)
{
    if ((!strcmp(app, "AmIRC") && an_amirc_port(source)) ||
        (!strcmp(app, "AmiRocket") && numbered_port(source, "AMIROCKET"))) {
        return enqueue(source, "SHOW", SHOW, 0);
    }
    return AN_NOT_FOUND;
}

void an_adapter_close(void)
{
    struct Message *message;
    unsigned i;
    int outstanding = 0;
    if (hints) {
        RemPort(hints);
        while ((message = GetMsg(hints)) != NULL) {
            if (hint_packet((struct RexxMsg *)message)) {
                ((struct RexxMsg *)message)->rm_Result1 = 10;
                ((struct RexxMsg *)message)->rm_Result2 = 0;
            }
            ReplyMsg(message);
        }
        DeleteMsgPort(hints);
    }
    if (!replies)
        return;
    Forbid();
    while ((message = GetMsg(replies)) != NULL) {
        for (i = 0; i < PENDING_LIMIT; ++i)
            if ((struct Message *)pending[i].message == message)
                free_message(&pending[i]);
    }
    for (i = 0; i < PENDING_LIMIT; ++i)
        if (pending[i].message)
            outstanding = 1;
    if (outstanding) {
        replies->mp_Flags = PA_IGNORE;
        replies->mp_SigTask = NULL;
        FreeSignal(replies->mp_SigBit);
    }
    Permit();
    if (!outstanding) {
        RemPort(replies);
        DeleteMsgPort(replies);
        CloseLibrary(reply_store->library);
        FreeVec(reply_store);
    }
}
