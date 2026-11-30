#include <stdio.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <stddef.h>
#include <string.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#include "aminotis.h"
#include "settings.h"
#include "native.h"
#include "chooser.h"

static struct ANClient client;
static struct ANResponse reply, wake;
static struct ANClient subscriber;
#ifdef AN_HISTORY_WRITER
static ULONG last_written;
#else
#define POPUPS 3
struct Popup {
    struct Window *window;
    struct ANEvent event;
    ULONG epoch, fraction;
    unsigned ticks;
    ULONG notifications;
    ULONG recent[8];
    unsigned recent_next;
};
static struct Popup popups[POPUPS];
static unsigned popup_limit = POPUPS;
static struct ANResponse action_response;

static ULONG screen_width(struct Screen *screen, const char *text)
{
    struct RastPort port = screen->RastPort;
    return TextLength(&port, (STRPTR)text, strlen(text));
}

static void paint(struct RastPort *port, unsigned x, unsigned y, unsigned width, const char *text)
{
    unsigned length = strlen(text);
    while (length && TextLength(port, (STRPTR)text, length) > (LONG)width)
        --length;
    Move(port, x, y);
    Text(port, (STRPTR)text, length);
}

static unsigned button_top(const struct Window *window)
{
    return window->Height - window->RPort->Font->tf_YSize - 12;
}

static void toast_button(struct Window *window, unsigned column, const char *label)
{
    struct RastPort *port = window->RPort;
    unsigned left = window->Width * column / 3 + 6;
    unsigned right = window->Width * (column + 1) / 3 - 7;
    unsigned top = button_top(window), bottom = window->Height - 5;
    unsigned text_width = TextLength(port, (STRPTR)label, strlen(label));
    SetAPen(port, 1);
    Move(port, left, bottom);
    Draw(port, left, top);
    Draw(port, right, top);
    Draw(port, right, bottom);
    Draw(port, left, bottom);
    paint(port, left + (text_width < right - left ? (right - left - text_width) / 2 : 2),
          top + port->Font->tf_Baseline + 3, right - left - 3, label);
}

static void draw_popup(struct Popup *popup)
{
    struct Window *window = popup->window;
    struct RastPort *port = window->RPort;
    const struct ANEvent *event = &popup->event;
    const char *app = event->name[0] ? event->name : event->app;
    char caption[96], text[sizeof(event->body)], summary[64];
    char *newline;
    unsigned y, width = window->Width, height = window->Height;

    sprintf(caption, "%s%s%s", event->severity == AN_ERROR ? "Error  " :
            event->severity == AN_WARNING ? "Warning  " : "", app,
            event->action[0] || event->item[0] ? "  [Actions]" : "");
    strcpy(text, event->body);
    newline = strchr(text, '\n');
    if (newline)
        *newline = 0;
    SetAPen(port, 2);
    RectFill(port, 0, 0, width - 1, height - 1);
    SetAPen(port, 0);
    RectFill(port, 2, 2, width - 3, height - 3);
    SetAPen(port, 1);
    y = port->Font->tf_Baseline + 5;
    paint(port, 9, y, width - 18, caption);
    sprintf(summary, "%lu new notifications", popup->notifications);
    paint(port, 9, y + port->Font->tf_YSize + 1, width - 18,
          popup->notifications > 1 ? summary : event->title);
    paint(port, 9, y + (port->Font->tf_YSize + 1) * 2, width - 18, text);
    toast_button(window, 0, "Open");
    if (event->action[0] || event->item[0])
        toast_button(window, 1, "Actions");
    toast_button(window, 2, "Dismiss");
}

static int present(const struct ANEvent *event, const struct ANStatus *status)
{
    struct Screen *screen;
    struct Popup *popup;
    ULONG width, height, top;
    unsigned slot, i, count = popup_limit;

    if (event->presentation & AN_PRESENT_SOUND)
        DisplayBeep(NULL);
    if (!(event->presentation & AN_PRESENT_POPUP))
        return 1;
    for (i = 0; i < popup_limit; ++i) {
        popup = &popups[i];
        if (popup->window && popup->epoch == status->epoch &&
            popup->fraction == status->epoch_fraction &&
            !strcmp(popup->event.app, event->app) && !strcmp(popup->event.source, event->source) &&
            ((popup->event.presentation ^ event->presentation) & AN_PRESENT_QUIET_OVERRIDE) == 0) {
            unsigned j;
            for (j = 0; j < sizeof(popup->recent) / sizeof(popup->recent[0]); ++j)
                if (event->id && popup->recent[j] == event->id)
                    break;
            if (j == sizeof(popup->recent) / sizeof(popup->recent[0])) {
                popup->recent[popup->recent_next] = event->id;
                popup->recent_next = (popup->recent_next + 1) % (sizeof(popup->recent) / sizeof(popup->recent[0]));
                if (popup->notifications < ~0UL)
                    ++popup->notifications;
            }
            popup->event = *event;
            popup->ticks = 200;
            draw_popup(popup);
            return 1;
        }
    }
    screen = LockPubScreen(NULL);
    if (!screen)
        return 0;
    height = screen->RastPort.Font->tf_YSize * 4 + 24;
    top = (ULONG)screen->BarHeight + 5;
    if ((ULONG)screen->Height <= top || (ULONG)screen->Width < 96) {
        UnlockPubScreen(NULL, screen);
        return 0;
    }
    while (count && top + count * (height + 4) > (ULONG)screen->Height)
        --count;
    if (!count) {
        UnlockPubScreen(NULL, screen);
        return 0;
    }
    slot = 0;
    for (i = 1; i < count; ++i)
        if (popups[i].ticks < popups[slot].ticks)
            slot = i;
    popup = &popups[slot];
    width = screen_width(screen, event->title) + 20;
    top = screen_width(screen, "Dismiss");
    if (screen_width(screen, "Actions") > top)
        top = screen_width(screen, "Actions");
    if (screen_width(screen, "Open") > top)
        top = screen_width(screen, "Open");
    if (width < 3 * (top + 18))
        width = 3 * (top + 18);
    top = (ULONG)screen->BarHeight + 5;
    if (width < 230)
        width = 230;
    if (width > (ULONG)screen->Width - 12)
        width = (ULONG)screen->Width - 12;
    if (width > 480)
        width = 480;

    if (popup->window)
        CloseWindow(popup->window);
    popup->ticks = 0;
    popup->window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)screen, WA_Title, (ULONG)"AmiNotis Popup", WA_Borderless, TRUE,
        WA_Activate, FALSE, WA_SmartRefresh, TRUE, WA_Left, (ULONG)screen->Width - width - 6,
        WA_Top, top + slot * (height + 4), WA_Width, width, WA_Height, height,
        WA_IDCMP, IDCMP_REFRESHWINDOW | IDCMP_MOUSEBUTTONS, TAG_DONE);
    if (popup->window) {
        popup->event = *event;
        popup->epoch = status->epoch;
        popup->fraction = status->epoch_fraction;
        popup->notifications = 1;
        memset(popup->recent, 0, sizeof(popup->recent));
        popup->recent[0] = event->id;
        popup->recent_next = 1;
        SetFont(popup->window->RPort, screen->RastPort.Font);
        draw_popup(popup);
        popup->ticks = 200;
    }
    UnlockPubScreen(NULL, screen);
    return popup->window != NULL;
}

static void popup_action(const struct Popup *popup)
{
    struct ANChoice choices[AN_CHOICES];
    struct ANStatus status;
    struct ANRequest request;
    struct EasyStruct prompt = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"AmiNotis actions",
                               (CONST_STRPTR)"%s", NULL};
    char buttons[56], *end;
    const char *key = NULL, *label;
    int count, first, i, shown, choice, result, refresh;
    memset(&status, 0, sizeof(status));
    status.epoch = popup->epoch;
    status.epoch_fraction = popup->fraction;
    do {
        key = NULL;
        first = 0;
        refresh = 0;
        count = an_fetch_actions(&popup->event, &status, choices);
        while (count > 0) {
            end = buttons;
            shown = count - first > 2 ? 2 : count - first;
            for (i = 0; i < shown; ++i) {
                label = choices[first + i].label;
                while (*label && end - buttons < (i + 1) * 11) {
                    *end++ = *label == '|' || *label == '%' || (unsigned char)*label < 32 ? ' ' : *label;
                    ++label;
                }
                *end++ = '|';
            }
            if (first + shown < count) {
                strcpy(end, "More|Cancel");
            } else {
                strcpy(end, "Cancel");
            }
            prompt.es_GadgetFormat = (CONST_STRPTR)buttons;
            choice = EasyRequest(NULL, &prompt, NULL, popup->event.title);
            if (!choice)
                return;
            if (choice <= shown) {
                key = choices[first + choice - 1].key;
                break;
            }
            first += shown;
        }
        an_action_target(&request, &popup->event, &status, key);
        result = an_call(&client, &request, &action_response, 25);
        if (result != AN_OK) {
            prompt.es_GadgetFormat = (CONST_STRPTR)"Refresh actions|Close";
            refresh = EasyRequest(NULL, &prompt, NULL, result == AN_NOT_FOUND ?
                "The action expired or the handler closed." :
                result == AN_UNAVAILABLE ? "The source app is unavailable." :
                result == AN_BUSY ? "The app already has a pending action." :
                "The action could not be delivered.");
        }
    } while (refresh);
}

static void check_popup(struct Popup *popup, int quiet, int tick)
{
    struct IntuiMessage *message;
    ULONG kind;
    UWORD code;
    WORD x, y;
    if (!popup->window)
        return;
    while ((message = (struct IntuiMessage *)GetMsg(popup->window->UserPort)) != NULL) {
        kind = message->Class;
        code = message->Code;
        x = message->MouseX;
        y = message->MouseY;
        ReplyMsg(&message->ExecMessage);
        if (kind == IDCMP_REFRESHWINDOW) {
            BeginRefresh(popup->window);
            draw_popup(popup);
            EndRefresh(popup->window, TRUE);
        } else if (!quiet && kind == IDCMP_MOUSEBUTTONS && code == SELECTDOWN &&
                   y >= (WORD)button_top(popup->window) && y <= popup->window->Height - 5 &&
                   x >= 0 && x < popup->window->Width) {
            unsigned column = 3 * (x + 1) / popup->window->Width;
            if (column > 2)
                column = 2;
            if ((unsigned)x < popup->window->Width * column / 3 + 6 ||
                (unsigned)x > popup->window->Width * (column + 1) / 3 - 7)
                continue;
            if (column == 0) {
                char command[128];
                BPTR installed = Lock("SYS:Utilities/AmiNotisDashboard", ACCESS_READ);
                if (installed)
                    UnLock(installed);
                sprintf(command, "%s TOAST %lu %lu %lu",
                        installed ? "SYS:Utilities/AmiNotisDashboard" : "AmiNotis:AmiNotisDashboard",
                        popup->event.id, popup->epoch, popup->fraction);
                an_launch(command);
                popup->ticks = 0;
            } else if (column == 2) {
                popup->ticks = 0;
            } else if (popup->event.action[0] || popup->event.item[0]) {
                popup_action(popup);
                popup->ticks = 0;
            }
            if (!popup->ticks)
                break;
        }
    }
    if (tick)
        popup->ticks = popup->ticks > 25 ? popup->ticks - 25 : 0;
    if (quiet || !popup->ticks) {
        CloseWindow(popup->window);
        popup->window = NULL;
        popup->ticks = 0;
    }
}

#endif

#ifdef AN_HISTORY_WRITER
static int read_mutes(struct ANSource *mutes, ULONG *count, ULONG revision, ULONG epoch, ULONG fraction)
{
    struct ANRequest request;
    *count = 0;
    an_request(&request, AN_MUTE_LIST);
    do {
        if (an_call(&client, &request, &reply, 25) != AN_OK ||
            reply.status.revision != revision || reply.status.epoch != epoch ||
            reply.status.epoch_fraction != fraction || reply.count > AN_PAGE ||
            *count + reply.count > AN_MAX_SOURCES)
            return 0;
        memcpy(&mutes[*count], reply.page.sources, reply.count * sizeof(mutes[0]));
        *count += reply.count;
        request.offset = reply.id;
    } while (reply.more);
    return 1;
}

static int save_mutes(void)
{
    struct ANRequest request;
    struct ANSource mutes[AN_MAX_SOURCES];
    ULONG count;
    an_request(&request, AN_STATUS);
    if (an_call(&client, &request, &reply, 25) != AN_OK)
        return 0;
    return read_mutes(mutes, &count, reply.status.revision, reply.status.epoch,
                      reply.status.epoch_fraction) && an_mutes_save(mutes, count);
}

static int read_digest(struct ANDigest *digest, const struct ANStatus *cursor)
{
    struct ANRequest request;
    ULONG i;
    memset(digest, 0, sizeof(*digest));
    if (!(cursor->capabilities & AN_CAP_DIGEST_SNAPSHOT))
        return 1;
    an_request(&request, AN_DIGEST_SNAPSHOT);
    an_use_cursor(&request, cursor);
    do {
        if (an_call(&client, &request, &reply, 25) != AN_OK || reply.count > AN_PAGE ||
            request.offset + reply.count > AN_MAX_SOURCES || (reply.more && !reply.count))
            return 0;
        digest->quiet_start = reply.page.events[0].created;
        digest->quiet_end = reply.page.events[0].expires;
        digest->start = reply.page.events[0].updated;
        digest->end = reply.page.events[0].attention;
        digest->other = reply.id;
        for (i = 0; i < reply.count; ++i) {
            struct ANDigestSource *source = &digest->sources[request.offset++];
            strcpy(source->app, reply.page.events[i].app);
            strcpy(source->instance, reply.page.events[i].source);
            source->count = reply.page.events[i].badge;
        }
    } while (reply.more);
    return 1;
}

static int save_history(void)
{
    struct ANRequest request;
    struct ANEvent *snapshot;
    struct ANSource mutes[AN_MAX_SOURCES];
    struct ANStatus cursor;
    struct ANDigest digest;
    ULONG count = 0, mute_count = 0, capacity;
    int ok = 0;

    an_request(&request, AN_DIAGNOSTICS);
    if (an_call(&client, &request, &reply, 25) != AN_OK)
        return 0;
    capacity = reply.status.count;
    cursor = reply.status;
    if (capacity > AN_MAX_HISTORY)
        return 0;
    snapshot = capacity ? AllocVec(capacity * sizeof(*snapshot), MEMF_PUBLIC) : NULL;
    if (capacity && !snapshot)
        return 0;
    an_request(&request, AN_LIST);
    request.flags = AN_INCLUDE_SNOOZED | AN_SAVE_SNAPSHOT;
    an_use_cursor(&request, &cursor);
    do {
        request.offset = count;
        if (an_call(&client, &request, &reply, 25) != AN_OK ||
            reply.count > AN_PAGE || count + reply.count > capacity)
            goto done;
        if (reply.count)
            memcpy(&snapshot[count], reply.page.events, reply.count * sizeof(snapshot[0]));
        count += reply.count;
    } while (reply.more);

    if (!read_mutes(mutes, &mute_count, cursor.revision, cursor.epoch, cursor.epoch_fraction) ||
        !read_digest(&digest, &cursor))
        goto done;
    ok = an_history_save(snapshot, count, mutes, mute_count, &digest);
    if (ok)
        last_written = an_wall_seconds();
done:
    if (snapshot)
        FreeVec(snapshot);
    return ok;
}

#endif

static struct MsgPort *claim(void)
{
    struct MsgPort *port = CreateMsgPort();
    if (!port)
        return NULL;
#ifdef AN_HISTORY_WRITER
    port->mp_Node.ln_Name = AN_HISTORY_PORT;
#else
    port->mp_Node.ln_Name = AN_PRESENTER_PORT;
#endif
    Forbid();
    if (FindPort(port->mp_Node.ln_Name)) {
        Permit();
        DeleteMsgPort(port);
        return NULL;
    }
    AddPort(port);
    Permit();
    return port;
}

static ULONG watch_interest(void)
{
#ifdef AN_HISTORY_WRITER
    return AN_CHANGE_STORAGE_SETTINGS | AN_CHANGE_MUTES |
           (an_option(AN_HISTORY_OPT) ? AN_CHANGE_HISTORY : 0);
#else
    return AN_CHANGE_PRESENTATION | AN_CHANGE_DND;
#endif
}

#ifdef AN_HISTORY_WRITER
static int flush_pending(struct MsgPort *port)
{
    struct ANHistoryFlush *message;
    int stopped = 0;
    while ((message = (struct ANHistoryFlush *)GetMsg(port)) != NULL) {
        if (message->message.mn_Length >= offsetof(struct ANHistoryFlush, events) &&
            message->magic == AN_FLUSH_MAGIC && message->count <= AN_MAX_HISTORY &&
            message->mute_count <= AN_MAX_SOURCES &&
            message->message.mn_Length == offsetof(struct ANHistoryFlush, events) +
                message->count * sizeof(message->events[0])) {
            if (message->erase_history) {
                struct ANRequest request;
                int erased = an_history_erase();
                an_request(&request, AN_STORAGE_REPORT);
                request.value = erased ? (an_option(AN_HISTORY_OPT) ? 1 : 0) : 2;
                if (erased)
                    request.flags = 1;
                last_written = 0;
                an_call(&client, &request, &reply, 25);
            } else {
                if (message->save_mutes)
                    an_mutes_save(message->mutes, message->mute_count);
                if (message->save_history)
                    an_history_save(message->events, message->count, message->mutes, message->mute_count, &message->digest);
                stopped = 1;
            }
            FreeVec(message);
        } else {
            ReplyMsg(&message->message);
        }
    }
    return stopped;
}

static void persist(void)
{
    struct ANRequest request;
    int storage = 0;
    if (an_option(AN_HISTORY_OPT)) {
        if (!save_history())
            storage = 2;
        else
            storage = reply.status.storage >= 3 ? reply.status.storage : 1;
    }
    an_request(&request, AN_STORAGE_REPORT);
    request.value = storage;
    request.offset = storage && storage != 2 ? last_written : 0;
    an_call(&client, &request, &reply, 25);
}
#else
static int drain(void)
{
    struct ANRequest request;
    unsigned page, i;
    an_request(&request, AN_PRESENT);
    for (page = 0; page < 2; ++page) {
        if (an_call(&client, &request, &reply, 25) != AN_OK)
            return 0;
        for (i = 0; i < reply.count; ++i) {
            if (!present(&reply.page.events[i], &reply.status)) {
                struct ANRequest failed;
                an_request(&failed, AN_POPUP_FAILED);
                failed.id = reply.page.events[i].id;
                failed.value = reply.page.events[i].updated;
                failed.offset = reply.page.events[i].attention;
                failed.epoch = reply.status.epoch;
                failed.epoch_fraction = reply.status.epoch_fraction;
                an_call(&client, &failed, &action_response, 10);
            }
        }
        if (!reply.more)
            return 1;
    }
    return 1;
}
#endif

int main(int argc, char **argv)
{
    struct ANRequest request;
    struct ANStatus seen = {0};
    struct MsgPort *guard;
    struct ANClock timer;
    ULONG signals, mask, interest = watch_interest(), changes = 0;
    unsigned lost = 0;
    int armed = 0, tick, result, retry = 0, idle_wake;
#ifdef AN_HISTORY_WRITER
    int dirty = 0, mutes_dirty = 0, save_failed = 0;
#endif
#ifndef AN_HISTORY_WRITER
    unsigned i;
    int visible = 0, manual_quiet = 0;
#endif

#ifdef AN_HISTORY_WRITER
    (void)argc;
    (void)argv;
    /* Report disk errors to the gateway without blocking on DOS requesters. */
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;
#else
    if (an_option(AN_LOW_OPT))
        popup_limit = 1;
#endif
    guard = claim();
    if (!guard)
        return RETURN_WARN;
#ifndef AN_HISTORY_WRITER
    if (argc == 2 && !strcmp(argv[1], "MANAGED") && !an_option(AN_TOAST_OPT)) {
        RemPort(guard);
        DeleteMsgPort(guard);
        return RETURN_OK;
    }
#endif
    if (!an_clock_open(&timer)) {
        RemPort(guard);
        DeleteMsgPort(guard);
        return RETURN_FAIL;
    }
    for (;;) {
        if (!subscriber.pending && !retry) {
            an_request(&request, AN_WATCH);
            request.epoch = seen.epoch;
            request.epoch_fraction = seen.epoch_fraction;
            request.revision = seen.revision;
            request.value = interest;
            result = an_submit(&subscriber, &request);
            if (result != AN_OK) {
                if (result == AN_UNAVAILABLE && ++lost >= 4) {
#ifndef AN_HISTORY_WRITER
                    if (an_option(AN_TOAST_OPT))
                        lost = 0;
                    else
#endif
                        break;
                }
                retry = 1;
            }
        }

        if (!armed) {
#ifdef AN_HISTORY_WRITER
            if (retry || dirty || mutes_dirty) {
                an_clock_arm(&timer, retry || mutes_dirty ? 1 : save_failed ? 3 : 10, 0);
                armed = 1;
            }
#else
            if (retry || visible) {
                an_clock_arm(&timer, 0, 500000);
                armed = 1;
            }
#endif
        }
        mask = SIGBREAKF_CTRL_C | (1UL << timer.port->mp_SigBit);
#ifdef AN_HISTORY_WRITER
        mask |= 1UL << guard->mp_SigBit;
#endif
        if (subscriber.reply)
            mask |= 1UL << subscriber.reply->mp_SigBit;
#ifndef AN_HISTORY_WRITER
        for (i = 0; i < popup_limit; ++i)
            if (popups[i].window)
                mask |= 1UL << popups[i].window->UserPort->mp_SigBit;
#endif
        signals = Wait(mask);
        idle_wake = !armed && seen.revision && !(signals & SIGBREAKF_CTRL_C);
#ifdef AN_HISTORY_WRITER
        if (flush_pending(guard))
            break;
#endif
        if (signals & SIGBREAKF_CTRL_C)
            break;

        tick = armed && (signals & (1UL << timer.port->mp_SigBit));
        if (tick) {
            WaitIO(&timer.io->tr_node);
            timer.started = 0;
            armed = 0;
            retry = 0;
        }
        changes = 0;
        if (an_receive(&subscriber, &wake)) {
            if (wake.result == AN_UNAVAILABLE) {
                memset(&seen, 0, sizeof(seen));
#ifndef AN_HISTORY_WRITER
                for (i = 0; i < POPUPS; ++i)
                    check_popup(&popups[i], 1, 0);
#endif
            }
            if (wake.result != AN_OK) {
                retry = 1;
            } else {
                lost = 0;
#ifndef AN_HISTORY_WRITER
                if (seen.epoch != wake.status.epoch || seen.epoch_fraction != wake.status.epoch_fraction) {
                    for (i = 0; i < POPUPS; ++i)
                        check_popup(&popups[i], 1, 0);
                    popup_limit = an_option(AN_LOW_OPT) ? 1 : POPUPS;
                }
                manual_quiet = wake.count != 0;
#endif
                seen = wake.status;
                changes = seen.capabilities & AN_CAP_CHANGE_MASK ? wake.id : AN_CHANGE_ALL;
            }
        }
#ifdef AN_HISTORY_WRITER
        if (changes & AN_CHANGE_STORAGE_SETTINGS) {
            interest = watch_interest();
            if (!(interest & AN_CHANGE_HISTORY)) {
                if (seen.storage)
                    persist();
                dirty = 0;
                save_failed = 0;
            } else {
                dirty = 1;
            }
        }
        if (changes & interest & AN_CHANGE_HISTORY)
            dirty = 1;
        if ((changes & AN_CHANGE_MUTES) && changes != AN_CHANGE_ALL)
            mutes_dirty = 1;
        if (tick && mutes_dirty)
            mutes_dirty = !save_mutes();
        if (tick && dirty) {
            persist();
            save_failed = reply.result != AN_OK || reply.status.storage == 2;
            dirty = save_failed;
        }
#else
        if ((changes & interest) && !drain()) {
            seen.revision = 0;
            retry = 1;
        }
        visible = 0;
        for (i = 0; i < popup_limit; ++i) {
            check_popup(&popups[i], manual_quiet || (seen.dnd &&
                !(popups[i].event.presentation & AN_PRESENT_QUIET_OVERRIDE)), tick);
            visible |= popups[i].window != NULL;
        }
#endif
        if (idle_wake) {
            an_request(&request, AN_WORKER_WAKE);
#ifdef AN_HISTORY_WRITER
            request.value = 1;
#endif
            an_call(&client, &request, &reply, 10);
        }
    }
#ifndef AN_HISTORY_WRITER
    for (i = 0; i < popup_limit; ++i)
        check_popup(&popups[i], 1, 0);
#endif
    an_close(&subscriber);
    an_close(&client);
    an_clock_close(&timer);
    RemPort(guard);
#ifdef AN_HISTORY_WRITER
    flush_pending(guard);
#endif
    DeleteMsgPort(guard);
    return RETURN_OK;
}
