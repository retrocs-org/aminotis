#include <stdio.h>
#include <exec/memory.h>
#include <string.h>
#include <intuition/intuition.h>
#include <intuition/gadgetclass.h>
#include <dos/var.h>
#include <libraries/gadtools.h>
#include <proto/intuition.h>
#include <proto/icon.h>
#include <proto/wb.h>
#include <workbench/workbench.h>
#include "clipboard.h"
#include "chooser.h"
#include "transfer.h"
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include "aminotis.h"
#include "native.h"
#include "settings.h"
#include "startup.h"

enum {
    G_LIST = 1, G_FILTER, G_SOURCE, G_DND, G_READ, G_READ_ALL,
    G_DISMISS, G_CLEAR, G_SHOW, G_MORE, G_PREFS, G_START, G_STOP, G_TEST, G_HOUR, G_BOOT, G_SAVE, G_APPLY, G_CLOSE, G_LOG, G_STATS, G_RULES, G_SEARCH,
    G_SEVERITY, G_GROUP, G_SNOOZE, G_MUTE, G_UNMUTE, G_DIAG, G_EXPAND, G_SNOOZED, G_UNSNOOZE, G_COPY_STATUS, G_LOW, G_ABOUT, G_MUTED, G_FOCUS_SEARCH, G_BULK_TOGGLE, G_BULK_READ, G_BULK_DISMISS, G_BULK_SNOOZE,
    G_UNDO, G_POLICY, G_ERASE_HISTORY, G_ADAPTERS, G_SIMULATE, G_PIN, G_PINNED,
    G_EXPORT, G_IMPORT, G_LEAVE_DIGEST, G_MUTE_SHORT, G_MUTE_TOMORROW, G_COMPLETED, G_COMPLETED_AGE, G_TOASTS, G_HELP, G_ICONIFY, G_DASHBOARD_RULE, G_DASHBOARD_RULES, G_EXPIRING
};
enum { VIEW_LIST = 1, VIEW_WATCH, VIEW_COMMAND, VIEW_SOURCES, VIEW_DIAG, VIEW_ACTION, VIEW_MUTE };

struct Dashboard {
    struct ANClient client;
    struct ANResponse response;
    struct ANStatus snapshot, incoming, seen, source_snapshot;
    struct ANEvent *entries, *staging;
    struct ANSource sources[AN_MAX_SOURCES];
    struct ANRule rules[AN_RULES];
    ULONG rule_count;
    struct Node nodes[AN_MAX_HISTORY];
    ULONG visible[AN_MAX_HISTORY], rows, expanded, bulk[AN_MAX_BATCH], bulk_count, digest_start, digest_end;
    char labels[AN_MAX_HISTORY][112];
    struct List list;
    struct Window *window;
    struct MsgPort *guard, *app_port;
    struct AppIcon *app_icon;
    struct DiskObject *app_image;
    struct Screen *screen;
    APTR visual;
    struct Gadget *gadgets, *tail, *listview, *search, *boot_check, *save_check, *low_check, *start_button, *stop_button;
    struct Menu *menu;
    struct ANClock clock;
    ULONG count, staged, selected_id, source_count, source_offset, shown_epoch, shown_fraction;
    unsigned width, height, step, line, origin_x, origin_y, pane_y, chars;
    unsigned detail_offset, detail_next;
    int request, unread, preferences, source, boot, save, reload_sources;
    ULONG deferred_refresh;
    int completed, iconify, close_requested, shown_running, measure_redraw;
    char notice[80], app[32], instance[32], query[81];
    int severity, grouped, snoozed, low, manual_quiet, batch_pending, pinned;
    int expiring, toasts;
    ULONG open_id, open_epoch, open_fraction, toast_visible_id;
};

struct ToastSelection {
    struct Message message;
    ULONG id, epoch, fraction;
};

static struct Dashboard dash;

static struct Gadget *gadget(ULONG kind, unsigned id, unsigned x, unsigned y,
                             unsigned width, unsigned height, const char *name,
                             struct TagItem *tags)
{
    struct NewGadget g;
    if (!dash.tail)
        return NULL;
    memset(&g, 0, sizeof(g));
    g.ng_LeftEdge = dash.origin_x + x;
    g.ng_TopEdge = dash.origin_y + y;
    g.ng_Width = width;
    g.ng_Height = height;
    g.ng_GadgetText = (STRPTR)name;
    g.ng_TextAttr = dash.screen->Font;
    g.ng_GadgetID = id;
    if (kind == CHECKBOX_KIND)
        g.ng_Flags = PLACETEXT_RIGHT;
    g.ng_VisualInfo = dash.visual;
    dash.tail = CreateGadgetA(kind, dash.tail, &g, tags);
    return dash.tail;
}

static void button(unsigned id, unsigned column, unsigned row, unsigned columns,
                   const char *label)
{
    unsigned cell = (dash.width - 12) / columns;
    gadget(BUTTON_KIND, id, 6 + cell * column, row, cell - 4, dash.step - 2, label, NULL);
}

static struct Gadget *checkbox(unsigned id, unsigned x, unsigned row, const char *label, int checked)
{
    struct TagItem tags[] = {{GTCB_Checked, checked}, {TAG_DONE, 0}};
    return gadget(CHECKBOX_KIND, id, x, row, 26, dash.step - 2, label, tags);
}

static void print_line(unsigned row, const char *s)
{
    struct RastPort *port = dash.window->RPort;
    unsigned length = strlen(s);
    unsigned width = dash.preferences && (row == 3 || row == dash.step * 7 + 2 || (row >= dash.step * 2 && row < dash.step * 5)) ?
                     dash.width / 2 : dash.width;
    if (length > dash.chars)
        length = dash.chars;
    while (length && TextLength(port, (STRPTR)s, length) > (LONG)(width - 14))
        --length;
    SetBPen(port, 0);
    SetDrMd(port, JAM2);
    SetAPen(port, 0);
    RectFill(port, dash.origin_x + 6, dash.origin_y + row,
             dash.origin_x + width - 7, dash.origin_y + row + dash.line - 1);
    SetAPen(port, 1);
    Move(port, dash.origin_x + 6, dash.origin_y + row + port->Font->tf_Baseline);
    Text(port, (STRPTR)s, length);
}

static struct ANEvent *selection(void)
{
    ULONG i;
    for (i = 0; i < dash.count; ++i)
        if (dash.entries[i].id == dash.selected_id)
            return &dash.entries[i];
    return NULL;
}

static const char *popup_reason(ULONG presentation)
{
    switch (presentation & AN_POPUP_REASON) {
    case AN_POPUP_DND: return "Popup suppressed by Do Not Disturb";
    case AN_POPUP_MUTED: return "Popup suppressed by source mute";
    case AN_POPUP_RULE: return "Source rules disable the popup";
    case AN_POPUP_QUEUE_FULL: return "Popup queue was full";
    case AN_POPUP_RATE_LIMIT: return "Source reached its attention limit";
    case AN_POPUP_UPDATE: return "Update did not request new attention";
    case AN_POPUP_SNOOZED: return "Notification is snoozed";
    case AN_POPUP_QUEUED: return "Popup was queued";
    case AN_POPUP_DISPLAY_FAILED: return "Presenter could not open a popup";
    case AN_POPUP_CLIENT_ONLY: return "No Workbench popup client was running";
    case AN_POPUP_MANUAL_RESTORE: return "Restored without a popup";
    default: return "Popup decision unavailable";
    }
}

static void draw(void)
{
    char line[160], detail[128];
    const struct ANEvent *event = selection();
    const struct ANSource *source = dash.source > 0 && (ULONG)dash.source <= dash.source_count ?
                                   &dash.sources[dash.source - 1] : NULL;
    const char *body, *end;
    unsigned row, length, body_rows;
    ULONG recorded, job, progress;

    if (!dash.window)
        return;
    if (dash.preferences) {
        strcpy(line, dash.seen.revision ? "Notification gateway running" : "Notification gateway stopped");
    } else if (!dash.seen.revision) {
        strcpy(line, "Service stopped or unavailable");
    } else {
        sprintf(line, "%lu unread / %lu events    DND %s", dash.seen.unread,
                dash.seen.count, dash.seen.dnd ? "on" : "off");
    }
    if (dash.seen.dropped)
        sprintf(line + strlen(line), "   %lu dropped", dash.seen.dropped);
    print_line(3, line);
    if (dash.preferences) {
        int running = dash.seen.revision != 0;
        if (dash.shown_running != running) {
            GT_SetGadgetAttrs(dash.start_button, dash.window, NULL, GA_Disabled, (ULONG)running, TAG_DONE);
            GT_SetGadgetAttrs(dash.stop_button, dash.window, NULL, GA_Disabled, (ULONG)!running, TAG_DONE);
            dash.shown_running = running;
        }
        sprintf(line, "Inbox %lu    Unread %lu", dash.seen.count, dash.seen.unread);
        print_line(dash.step * 2 + 2, line);
        sprintf(line, "Sources %lu    Dropped %lu", dash.seen.sources, dash.seen.dropped);
        print_line(dash.step * 3 + 2, line);
        print_line(dash.step * 4 + 2, dash.seen.storage == 2 ? "History write failed" :
                dash.seen.storage >= 3 ? "Saved history restored" :
                dash.seen.storage == 1 ? "History writer running" : "Session-only history");
        print_line(dash.step * 7 + 2, an_presenter_running() ? "Toast daemon running" : "Toast daemon stopped");
        print_line(dash.step * 8 + 2, dash.notice);
        return;
    }
    if (dash.completed)
        strcpy(line, "Completed jobs");
    else if (dash.digest_end)
        strcpy(line, "Quiet hours catch-up");
    else if (dash.pinned)
        strcpy(line, "Pinned notifications");
    else if (dash.snoozed)
        sprintf(line, "Snoozed   %s", source ? (source->name[0] ? source->name : source->app) : "All sources");
    else if (!source)
        sprintf(line, "%s events   All sources", dash.unread ? "Unread" : "All");
    else if (source->health == AN_ONLINE && source->count_known)
        sprintf(line, "%s   %lu app unread", source->name[0] ? source->name : source->app, source->unread);
    else
        sprintf(line, "%s   %s", source->name[0] ? source->name : source->app,
                source->health == AN_SOURCE_STALE ? "Stale" :
                source->health == AN_OFFLINE ? "Offline" : "App unread unavailable");
    if (dash.expiring)
        strcat(line, "   Expiring");
    print_line(dash.step * 3 + 1, line);
    print_line(dash.step * 4, dash.severity == 0 ? "  Time  Application  L Title" :
        dash.severity == 1 ? "  Time  Application  Info" :
        dash.severity == 2 ? "  Time  Application  Warning" :
        dash.severity == 3 ? "  Time  Application  Error" : "  Time  Application  Warning and error");

    if (event)
        sprintf(line, "%s%s", event->unread ? "* " : "", event->title);
    else
        strcpy(line, "Select a notification");
    print_line(dash.pane_y, line);
    body = event ? event->body : "";
    if (dash.detail_offset > strlen(body))
        dash.detail_offset = 0;
    body += dash.detail_offset;
    recorded = event ? (dash.snoozed ? event->attention : event->presentation) : 0;
    job = recorded & AN_JOB_STATE;
    progress = AN_EVENT_COUNTER(recorded);
    body_rows = job || dash.notice[0] ? 2 : 3;
    for (row = 1; row <= body_rows; ++row) {
        end = strchr(body, '\n');
        length = end ? (unsigned)(end - body) : (unsigned)strlen(body);
        if (length > dash.chars)
            length = dash.chars;
        while (length > 1 && TextLength(dash.window->RPort, (STRPTR)body, length) >
                             (LONG)(dash.width - 14))
            --length;
        memcpy(detail, body, length);
        detail[length] = 0;
        body += length;
        if (*body == '\n')
            ++body;
        print_line(dash.pane_y + row * dash.line, detail);
    }
    dash.detail_next = event && *body ? (unsigned)(body - event->body) : 0;
    if (body_rows == 2) {
        if (dash.notice[0])
            strcpy(line, dash.notice);
        else {
            strcpy(line, job == AN_JOB_RUNNING ? "Running" : job == AN_JOB_COMPLETE ? "Complete" : "Failed");
            if (progress <= 100)
                sprintf(line + strlen(line), "  %lu%%", progress);
        }
        print_line(dash.pane_y + 3 * dash.line, line);
    }
    if (dash.snoozed && event && event->presentation)
        sprintf(line, "%02lu:%02lu  %s", event->presentation / 3600 % 24,
                event->presentation / 60 % 60, popup_reason(recorded));
    else if ((recorded & AN_POPUP_REASON) == AN_POPUP_DND && (recorded & AN_EVENT_QUIET))
        strcpy(line, "Popup held during scheduled quiet hours");
    else if (recorded & AN_POPUP_REASON)
        strcpy(line, popup_reason(recorded));
    else
        line[0] = 0;
    if (event && event->expires) {
        ULONG now = an_wall_seconds();
        ULONG remaining = event->expires > now ? event->expires - now : 0;
        strcpy(detail, line);
        sprintf(line, "Expires in %lud %02luh %02lum %02lus%s%s",
                remaining / 86400, remaining / 3600 % 24,
                remaining / 60 % 60, remaining % 60, detail[0] ? "   " : "", detail);
    }
    print_line(dash.pane_y + 4 * dash.line, line);
}

static int same_group(const struct ANEvent *a, const struct ANEvent *b)
{
    return a->group[0] && !strcmp(a->group, b->group) && !strcmp(a->app, b->app) &&
           !strcmp(a->source, b->source);
}

static int bulk_index(ULONG id)
{
    ULONG i;
    for (i = 0; i < dash.bulk_count; ++i)
        if (dash.bulk[i] == id)
            return (int)i;
    return -1;
}

static int visible_severity(const struct ANEvent *event)
{
    ULONG i, mode = 0;
    for (i = 0; i < dash.rule_count; ++i) {
        const struct ANRule *rule = &dash.rules[i];
        if (strcmp(rule->app, event->app))
            continue;
        if (!strcmp(rule->source, "*"))
            mode = rule->flags;
        else if (!strcmp(rule->source, event->source)) {
            mode = rule->flags;
            break;
        }
    }
    if (mode == 2 || (mode == 1 && event->severity < AN_WARNING))
        return 0;
    return dash.severity != 4 || event->severity >= AN_WARNING;
}

static void fill_list(ULONG top)
{
    const struct ANEvent *event;
    ULONG i, j, n, chosen = 65535;
    const struct ANEvent *expanded = NULL;
    ULONG seconds;
    UBYTE shown[AN_MAX_HISTORY];
    struct timeval before, after;
    int measure = dash.clock.io && dash.measure_redraw;
    if (!dash.listview)
        return;
    if (measure)
        GetSysTime(&before);
    GT_SetGadgetAttrs(dash.listview, dash.window, NULL, GTLV_Labels, ~0UL, TAG_DONE);
    dash.list.lh_Head = (struct Node *)&dash.list.lh_Tail;
    dash.list.lh_Tail = NULL;
    dash.list.lh_TailPred = (struct Node *)&dash.list.lh_Head;
    dash.rows = 0;
    for (i = 0; i < dash.count; ++i) {
        shown[i] = (dash.toast_visible_id && dash.entries[i].id == dash.toast_visible_id) ||
                   ((!dash.expiring || dash.entries[i].expires) && visible_severity(&dash.entries[i]));
        if (dash.entries[i].id == dash.expanded && shown[i])
            expanded = &dash.entries[i];
    }
    for (i = 0; i < dash.count; ++i) {
        event = &dash.entries[i];
        if (!shown[i])
            continue;
        n = AN_GROUP_COUNT(dash.snoozed ? event->attention : event->presentation);
        if (!n)
            n = 1;
        if (dash.grouped && event->group[0] && !(expanded && same_group(event, expanded))) {
            for (j = 0; j < i; ++j)
                if (shown[j] && same_group(event, &dash.entries[j]))
                    break;
            if (j < i)
                continue;
            for (j = i + 1; j < dash.count; ++j)
                if (shown[j] && same_group(event, &dash.entries[j])) {
                    ULONG grouped = AN_GROUP_COUNT(dash.snoozed ? dash.entries[j].attention : dash.entries[j].presentation);
                    n += grouped ? grouped : 1;
                }
        }
        dash.visible[dash.rows] = i;
        seconds = event->created % 86400UL;
        sprintf(dash.labels[i], "%c %02lu:%02lu %-10.10s %c %.72s",
                bulk_index(event->id) >= 0 ? '+' :
                ((dash.snoozed ? event->attention : event->presentation) & AN_EVENT_PIN) ? 'P' :
                event->unread ? '*' : ' ', seconds / 3600, seconds / 60 % 60,
                event->name[0] ? event->name : event->app,
                event->severity == AN_ERROR ? 'E' : event->severity == AN_WARNING ? 'W' : 'I',
                event->title);
        if (n > 1)
            sprintf(dash.labels[i] + strlen(dash.labels[i]), " [%lu]", n);
        dash.nodes[i].ln_Name = dash.labels[i];
        AddTail(&dash.list, &dash.nodes[i]);
        if (event->id == dash.selected_id)
            chosen = dash.rows;
        ++dash.rows;
    }
    if (chosen == 65535) {
        dash.selected_id = 0;
        dash.detail_offset = 0;
    }
    if (top >= dash.rows)
        top = dash.rows ? dash.rows - 1 : 0;
    if (chosen != 65535 && dash.open_id)
        top = chosen;
    GT_SetGadgetAttrs(dash.listview, dash.window, NULL, GTLV_Labels, (ULONG)&dash.list,
                      GTLV_Selected, chosen, GTLV_Top, top, TAG_DONE);
    if (measure && dash.rows) {
        BPTR log;
        LONG elapsed;
        GetSysTime(&after);
        elapsed = (after.tv_secs - before.tv_secs) * 1000000UL + after.tv_micro - before.tv_micro;
        log = Open("RAM:AmiNotis-redraw.log", MODE_NEWFILE);
        if (log) {
            FPrintf(log, (CONST_STRPTR)"rows=%lu redraw-us=%ld\n", dash.rows, elapsed);
            Close(log);
        }
    }
}

static int send(struct ANRequest *request, int type)
{
    int result = an_submit(&dash.client, request);
    if (result == AN_OK) {
        dash.request = type;
        return 1;
    }
    dash.request = 0;
    if (result == AN_UNAVAILABLE) {
        memset(&dash.snapshot, 0, sizeof(dash.snapshot));
        memset(&dash.seen, 0, sizeof(dash.seen));
        dash.count = 0;
        dash.source_count = 0;
        dash.source = 0;
        dash.app[0] = 0;
        dash.instance[0] = 0;
        fill_list(0);
    }
    return 0;
}

static void watch(void)
{
    struct ANRequest request;
    an_request(&request, AN_WATCH);
    an_use_cursor(&request, &dash.seen);
    if (dash.seen.capabilities & AN_CAP_CHANGE_MASK)
        request.value = dash.preferences ? AN_CHANGE_HISTORY | AN_CHANGE_UNREAD |
                        AN_CHANGE_DND | AN_CHANGE_DIAGNOSTICS :
                        AN_CHANGE_HISTORY | AN_CHANGE_UNREAD | AN_CHANGE_DND | AN_CHANGE_SOURCES | AN_CHANGE_DIAGNOSTICS;
    send(&request, VIEW_WATCH);
}

static void list_page(void)
{
    struct ANRequest request;
    an_request(&request, AN_LIST);
    an_use_cursor(&request, &dash.incoming);
    request.offset = dash.staged;
    request.flags = dash.unread && !dash.completed ? AN_UNREAD_ONLY : 0;
    if (dash.seen.capabilities & AN_CAP_COMPLETED_JOBS) {
        if (dash.completed)
            request.flags |= AN_ONLY_COMPLETED;
        else if (!dash.snoozed && !dash.pinned && !dash.digest_end)
            request.flags |= AN_HIDE_COMPLETED;
    }
    if (dash.seen.capabilities & AN_CAP_CHANGE_MASK)
        request.flags |= AN_VIEW_SNAPSHOT;
    if (dash.source && strcmp(dash.instance, "*"))
        request.flags |= AN_SOURCE_FILTER;
    if (dash.snoozed) {
        request.flags &= ~AN_UNREAD_ONLY;
        request.flags |= AN_ONLY_SNOOZED;
    }
    if (dash.pinned) {
        request.flags &= ~AN_UNREAD_ONLY;
        request.flags |= AN_ONLY_PINNED | AN_INCLUDE_SNOOZED;
    }
    if (dash.digest_end) {
        request.flags |= AN_QUIET_WINDOW;
        request.value = dash.digest_start;
        request.event.updated = dash.digest_end;
    }
    if (dash.seen.capabilities & AN_CAP_INBOX_TOOLS) {
        strcpy(request.event.title, dash.query);
        if (dash.severity && dash.severity < 4) {
            request.flags |= AN_SEVERITY_FILTER;
            request.event.severity = dash.severity - 1;
        }
    }
    strcpy(request.event.app, dash.app);
    if (strcmp(dash.instance, "*"))
        strcpy(request.event.source, dash.instance);
    send(&request, VIEW_LIST);
}

static void source_page(void)
{
    struct ANRequest request;
    an_request(&request, AN_SOURCE_LIST);
    request.offset = dash.source_offset;
    if (dash.seen.capabilities & AN_CAP_CHANGE_MASK)
        request.flags = AN_VIEW_SNAPSHOT;
    an_use_cursor(&request, &dash.source_snapshot);
    send(&request, VIEW_SOURCES);
}

static void refresh_sources(void)
{
    dash.source_offset = 0;
    memset(&dash.source_snapshot, 0, sizeof(dash.source_snapshot));
    source_page();
}

static void refresh(void)
{
    dash.staged = 0;
    memset(&dash.incoming, 0, sizeof(dash.incoming));
    list_page();
}

static void reply(void)
{
    struct ANResponse *m = &dash.response;
    ULONG top = 0, top_id = 0, i, changes;
    int type = dash.request;
    if (!an_receive(&dash.client, m))
        return;
    dash.request = 0;
    if (dash.batch_pending) {
        if (m->result == AN_OK) {
            dash.bulk_count = 0;
            fill_list(0);
            sprintf(dash.notice, "%lu selected entries updated", m->count);
        }
        dash.batch_pending = 0;
    }
    if (m->result != AN_OK && m->result != AN_REPLACED) {
        if (type == VIEW_ACTION)
            strcpy(dash.notice, m->result == AN_NOT_FOUND ? "Action expired. Open Actions to refresh." :
                m->result == AN_BUSY ? "App has a pending action. Try again." :
                m->result == AN_UNAVAILABLE ? "Source app is unavailable. Try again after it starts." :
                "Action could not be delivered; refresh available actions.");
        else if (type == VIEW_COMMAND || type == VIEW_DIAG || type == VIEW_MUTE)
            sprintf(dash.notice, "Request failed (%lu)", m->result);
        if (m->result == AN_UNAVAILABLE) {
            memset(&dash.snapshot, 0, sizeof(dash.snapshot));
            memset(&dash.seen, 0, sizeof(dash.seen));
        } else if (type == VIEW_LIST || type == VIEW_SOURCES) {
            /* Reconcile again from the last watch rather than skipping a
               partially fetched view when its snapshot becomes stale. */
            memset(&dash.seen, 0, sizeof(dash.seen));
        }
    } else if (type == VIEW_LIST) {
        if (m->count > AN_PAGE || m->count > AN_MAX_HISTORY - dash.staged ||
            (m->more && !m->count)) {
            memset(&dash.seen, 0, sizeof(dash.seen));
            watch();
            return;
        }
        dash.incoming = m->status;
        memcpy(&dash.staging[dash.staged], m->page.events,
               m->count * sizeof(m->page.events[0]));
        dash.staged += m->count;
        if (m->more) {
            list_page();
        } else {
            if (dash.shown_epoch != m->status.epoch || dash.shown_fraction != m->status.epoch_fraction) {
                dash.selected_id = 0;
                dash.toast_visible_id = 0;
                dash.bulk_count = 0;
            } else if (dash.listview) {
                GT_GetGadgetAttrs(dash.listview, dash.window, NULL, GTLV_Top, &top, TAG_DONE);
                if (top < dash.rows)
                    top_id = dash.entries[dash.visible[top]].id;
            }
            dash.shown_epoch = m->status.epoch;
            dash.shown_fraction = m->status.epoch_fraction;
            dash.snapshot = m->status;
            dash.count = dash.staged;
            memcpy(dash.entries, dash.staging, dash.count * sizeof(dash.entries[0]));
            if (dash.open_id) {
                if (dash.open_epoch == m->status.epoch && dash.open_fraction == m->status.epoch_fraction) {
                    dash.toast_visible_id = dash.selected_id = dash.open_id;
                    top_id = 0;
                }
            }
            fill_list(top);
            dash.open_id = 0;
            for (i = 0; top_id && i < dash.rows; ++i) {
                if (dash.entries[dash.visible[i]].id == top_id) {
                    GT_SetGadgetAttrs(dash.listview, dash.window, NULL, GTLV_Top, i, TAG_DONE);
                    break;
                }
            }
            if (dash.reload_sources)
                refresh_sources();
            else
                watch();
        }
    } else if (type == VIEW_SOURCES) {
        if (m->count > AN_PAGE || m->count > AN_MAX_SOURCES - dash.source_offset ||
            (m->more && !m->count)) {
            memset(&dash.seen, 0, sizeof(dash.seen));
            watch();
            return;
        }
        dash.source_snapshot = m->status;
        memcpy(&dash.sources[dash.source_offset], m->page.sources,
               m->count * sizeof(m->page.sources[0]));
        dash.source_offset += m->count;
        if (m->more) {
            source_page();
        } else {
            dash.source_count = dash.source_offset;
            dash.reload_sources = 0;
            if (dash.source) {
                for (i = 0; i < dash.source_count; ++i) {
                    if (!strcmp(dash.sources[i].app, dash.app) &&
                        !strcmp(dash.sources[i].source, dash.instance))
                        break;
                }
                if (i == dash.source_count) {
                    dash.source = 0;
                    dash.app[0] = 0;
                    dash.instance[0] = 0;
                    refresh();
                    draw();
                    return;
                }
                dash.source = i + 1;
            }
            watch();
        }
    } else if (type == VIEW_DIAG) {
        struct EasyStruct alert = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Source diagnostics", (CONST_STRPTR)"%s", (CONST_STRPTR)"Close"};
        const struct ANSource *source = &m->page.sources[0];
        char report[250], count[48];
        if (source->count_known)
            sprintf(count, "%lu", source->unread);
        else
            strcpy(count, "Unavailable");
        sprintf(report, "%s / %s\nHealth: %s\nRemote unread: %s\nLast observation: %02lu:%02lu\nDropped: %lu   Replaced: %lu\nPresentation: %s",
                source->app, source->source[0] ? source->source : "default",
                source->health == AN_ONLINE ? "Online" : source->health == AN_OFFLINE ? "Offline" :
                source->health == AN_SOURCE_STALE ? "Stale" : "Unknown", count,
                source->updated / 3600 % 24, source->updated / 60 % 60,
                m->count, m->more, m->id ? "Muted" : "Enabled");
        EasyRequest(dash.window, &alert, NULL, report);
        watch();
    } else if (type == VIEW_MUTE) {
        if (m->id)
            sprintf(dash.notice, "Source paused until %02lu:%02lu", m->id / 3600 % 24, m->id / 60 % 60);
        else
            strcpy(dash.notice, "Source resumed");
        watch();
    } else if (type == VIEW_WATCH) {
        /* The service accumulates the affected categories across revisions. */
        changes = m->status.capabilities & AN_CAP_CHANGE_MASK ? m->id : AN_CHANGE_ALL;
        dash.seen = m->status;
        dash.manual_quiet = m->count != 0;
        if (dash.preferences) {
            dash.snapshot = dash.seen;
            watch();
        } else if (changes & (AN_CHANGE_HISTORY | AN_CHANGE_SOURCES)) {
            dash.deferred_refresh |= changes;
        } else {
            watch();
        }
    } else {
        watch();
    }
    draw();
}

/* Modal picker uses the same native list view on planar and RTG screens. */
static int pick(const char *title, const char *accept, char labels[][96], unsigned count)
{
    struct TagItem tags[] = {{GTLV_Labels, 0}, {GTLV_ShowSelected, 0}, {TAG_DONE, 0}};
    struct Node rows[AN_RULES > AN_MAX_SOURCES + 1 ? AN_RULES : AN_MAX_SOURCES + 1];
    struct List list;
    struct Gadget *context = NULL, *tail;
    struct NewGadget g;
    struct Window *window;
    struct IntuiMessage *message;
    ULONG kind;
    UWORD code, id;
    unsigned i, width = dash.width > 460 ? 460 : dash.width - 12;
    unsigned height = dash.height > 200 ? 200 : dash.height - 8;
    int selected = 0, result = -1, done = 0;

    if (!count || count > sizeof(rows) / sizeof(rows[0]))
        return -1;
    list.lh_Head = (struct Node *)&list.lh_Tail;
    list.lh_Tail = NULL;
    list.lh_TailPred = (struct Node *)&list.lh_Head;
    memset(rows, 0, sizeof(rows));
    for (i = 0; i < count; ++i) {
        rows[i].ln_Name = labels[i];
        AddTail(&list, &rows[i]);
    }
    tags[0].ti_Data = (ULONG)&list;
    tail = CreateContext(&context);
    if (!tail)
        return -1;
    memset(&g, 0, sizeof(g));
    g.ng_TextAttr = dash.screen->Font;
    g.ng_VisualInfo = dash.visual;
    g.ng_LeftEdge = 10;
    g.ng_TopEdge = dash.origin_y + 4;
    g.ng_Width = width - 20;
    g.ng_Height = height - g.ng_TopEdge - dash.step - 8;
    g.ng_GadgetID = 1;
    tail = CreateGadgetA(LISTVIEW_KIND, tail, &g, tags);
    g.ng_TopEdge = height - dash.step - 4;
    g.ng_Height = dash.step - 2;
    g.ng_Width = width / 2 - 16;
    g.ng_GadgetText = (STRPTR)accept;
    g.ng_GadgetID = 2;
    if (tail)
        tail = CreateGadget(BUTTON_KIND, tail, &g, TAG_DONE);
    g.ng_LeftEdge = width / 2 + 4;
    g.ng_GadgetText = (STRPTR)"Cancel";
    g.ng_GadgetID = 3;
    if (tail)
        tail = CreateGadget(BUTTON_KIND, tail, &g, TAG_DONE);
    if (!tail) {
        FreeGadgets(context);
        return -1;
    }
    window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)dash.screen, WA_Title, (ULONG)title,
        WA_Left, 8UL, WA_Top, 16UL, WA_Width, (ULONG)width, WA_Height, (ULONG)height,
        WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_Activate, TRUE, WA_SmartRefresh, TRUE,
        WA_Gadgets, (ULONG)context, WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW |
        IDCMP_VANILLAKEY | LISTVIEWIDCMP | BUTTONIDCMP, TAG_DONE);
    if (window) {
        GT_RefreshWindow(window, NULL);
        while (!done) {
            WaitPort(window->UserPort);
            while ((message = GT_GetIMsg(window->UserPort)) != NULL) {
                kind = message->Class;
                code = message->Code;
                id = kind == IDCMP_GADGETUP ? ((struct Gadget *)message->IAddress)->GadgetID : 0;
                GT_ReplyIMsg(message);
                if (kind == IDCMP_REFRESHWINDOW) {
                    GT_BeginRefresh(window);
                    GT_EndRefresh(window, TRUE);
                } else if (kind == IDCMP_CLOSEWINDOW || id == 3 ||
                           (kind == IDCMP_VANILLAKEY && code == 27)) {
                    done = 1;
                } else if (id == 1 && code < count) {
                    selected = code;
                } else if (id == 2 || (kind == IDCMP_VANILLAKEY && code == 13)) {
                    result = selected;
                    done = 1;
                }
            }
        }
        CloseWindow(window);
    }
    FreeGadgets(context);
    return result;
}

static int filter_source(void)
{
    char labels[AN_MAX_SOURCES + 1][96];
    unsigned i;
    int result;
    strcpy(labels[0], "All sources");
    for (i = 0; i < dash.source_count; ++i)
        sprintf(labels[i + 1], "%.46s / %.31s",
                dash.sources[i].name[0] ? dash.sources[i].name : dash.sources[i].app,
                dash.sources[i].source[0] ? dash.sources[i].source : "default");
    result = pick("Choose a source", "Filter", labels, dash.source_count + 1);
    if (result < 0)
        return 0;
    dash.app[0] = 0;
    dash.instance[0] = 0;
    dash.source = result;
    if (dash.source) {
        strcpy(dash.app, dash.sources[dash.source - 1].app);
        strcpy(dash.instance, dash.sources[dash.source - 1].source);
    }
    return 1;
}

static void muted_sources(void)
{
    static struct ANResponse response;
    struct ANClient client = {0};
    struct ANRequest request;
    struct ANSource muted[AN_MAX_SOURCES];
    char labels[AN_MAX_SOURCES + 1][96];
    ULONG count = 0, i, until;
    int result;
    an_request(&request, AN_MUTE_LIST);
    do {
        if (an_call(&client, &request, &response, 25) != AN_OK ||
            response.count > AN_PAGE || count + response.count > AN_MAX_SOURCES) {
            strcpy(dash.notice, "Could not list muted sources");
            an_close(&client);
            return;
        }
        memcpy(&muted[count], response.page.sources, response.count * sizeof(muted[0]));
        count += response.count;
        request.offset = response.id;
    } while (response.more);
    if (!count) {
        strcpy(dash.notice, "No muted sources");
    } else {
        for (i = 0; i < count; ++i) {
            until = muted[i].updated;
            sprintf(labels[i], "%.30s / %.30s   until %02lu:%02lu", muted[i].app,
                    !strcmp(muted[i].source, "*") ? "all instances" :
                    muted[i].source[0] ? muted[i].source : "default", until / 3600 % 24, until / 60 % 60);
        }
        result = pick("Muted sources", "Unmute selected", labels, count);
        if (result >= 0) {
            an_request(&request, AN_MUTE_SOURCE);
            strcpy(request.event.app, muted[result].app);
            strcpy(request.event.source, muted[result].source);
            strcpy(dash.notice, an_call(&client, &request, &response, 25) == AN_OK ?
                   "Source unmuted" : "Could not unmute source");
        }
    }
    an_close(&client);
}

static void about(void)
{
    struct DiskObject *logo;
    struct Window *window;
    struct IntuiMessage *message;
    struct RastPort *port;
    unsigned row;
    int done = 0;
    const char *lines[] = {"AmiNotis " AN_RELEASE_VERSION, "Notification service for Classic AmigaOS", "Dashboard, preferences and local SDK"};
    logo = GetDiskObject("SYS:Prefs/AmiNotisPrefs");
    if (!logo)
        logo = GetDiskObject("AmiNotis:AmiNotisPrefs");
    window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)dash.screen,
        WA_Title, (ULONG)"About AmiNotis", WA_InnerWidth, (ULONG)(dash.width < 410 ? dash.width - 12 : 410),
        WA_InnerHeight, (ULONG)(dash.step * 3 + 16), WA_CloseGadget, TRUE,
        WA_DragBar, TRUE, WA_Activate, TRUE, WA_IDCMP,
        IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW, WA_SmartRefresh, TRUE, TAG_DONE);
    if (window) {
        port = window->RPort;
        SetFont(port, dash.screen->RastPort.Font);
        do {
            if (logo && logo->do_Gadget.GadgetRender)
                DrawImage(port, (struct Image *)logo->do_Gadget.GadgetRender,
                          window->BorderLeft + 7, window->BorderTop + 6);
            SetAPen(port, 1);
            for (row = 0; row < sizeof(lines) / sizeof(lines[0]); ++row) {
                unsigned n = strlen(lines[row]);
                while (n && TextLength(port, (STRPTR)lines[row], n) > window->Width - 73)
                    --n;
                Move(port, 64, window->BorderTop + 7 + port->Font->tf_Baseline + row * dash.step);
                Text(port, (STRPTR)lines[row], n);
            }
            WaitPort(window->UserPort);
            while ((message = (struct IntuiMessage *)GetMsg(window->UserPort)) != NULL) {
                if (message->Class == IDCMP_CLOSEWINDOW)
                    done = 1;
                ReplyMsg(&message->ExecMessage);
            }
        } while (!done);
        CloseWindow(window);
    }
    if (logo)
        FreeDiskObject(logo);
}

static int follow_digest(void)
{
    static struct ANResponse response;
    struct ANClient client = {0};
    struct ANRequest request;
    int found;
    an_request(&request, AN_DIGEST_VIEW);
    found = an_call(&client, &request, &response, 25) == AN_OK && response.more;
    an_close(&client);
    if (found) {
        dash.digest_start = response.id;
        dash.completed = 0;
        dash.digest_end = response.more;
        dash.pinned = dash.snoozed = dash.unread = dash.source = dash.severity = 0;
        dash.app[0] = dash.instance[0] = dash.query[0] = 0;
        if (dash.search)
            GT_SetGadgetAttrs(dash.search, dash.window, NULL, GTST_String, "", TAG_DONE);
        an_close(&dash.client);
        dash.request = 0;
        dash.reload_sources = 1;
        refresh();
    }
    return found;
}

static void simulator(void);
static void rule_editor(void);
static void policy_editor(void);

static void adapter_panel(void)
{
    static struct ANResponse response;
    struct ANClient client = {0};
    struct ANRequest request;
    struct EasyStruct prompt = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Adapter diagnostics",
        (CONST_STRPTR)"%s", (CONST_STRPTR)"Test AmIRC hook|Refresh|Close"};
    char line[310], result[55] = "";
    const struct ANSource *rocket, *irc;
    LONG choice;
    do {
        an_request(&request, AN_ADAPTER_STATUS);
        if (an_call(&client, &request, &response, 25) != AN_OK) {
            struct EasyStruct unavailable = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Adapter diagnostics",
                (CONST_STRPTR)"AmiNotis service unavailable", (CONST_STRPTR)"Close"};
            EasyRequest(dash.window, &unavailable, NULL);
            break;
        }
        rocket = &response.page.sources[0];
        irc = &response.page.sources[1];
        sprintf(line, "AmiRocket %.31s   %s\nPort %s; last reply %02lu:%02lu\n"
            "AmIRC %.31s   last hook %02lu:%02lu\nLast test reply %02lu:%02lu, RC %lu\n%.54s",
            rocket->source[0] ? rocket->source : "AUTO",
            response.id == 2 ? "Subscription + fallback" : response.id ? "Polling" : "Disabled",
            rocket->health == AN_ONLINE ? "present" : "absent",
            rocket->updated / 3600 % 24, rocket->updated / 60 % 60,
            irc->source, response.more / 3600 % 24, response.more / 60 % 60,
            irc->updated / 3600 % 24, irc->updated / 60 % 60, irc->unread, result);
        choice = EasyRequest(dash.window, &prompt, NULL, line);
        if (choice == 1) {
            an_request(&request, AN_TEST_HOOK);
            if (dash.app[0] && !strcmp(dash.app, "AmIRC"))
                strcpy(request.event.source, dash.instance);
            strcpy(result, an_call(&client, &request, &response, 25) == AN_OK ?
                   "Test sent. Refresh to check the hook." : "No available AmIRC port for the test.");
        }
    } while (choice);
    an_close(&client);
}


static void action(unsigned id)
{
    struct ANRequest request;
    struct ANEvent *event = selection();
    struct ANChoice choices[AN_CHOICES];
    char labels[AN_CHOICES][96];
    int selected, count, i;
    dash.notice[0] = 0;
    dash.toast_visible_id = 0;
    if (id == G_EXPIRING) {
        dash.expiring = !dash.expiring;
        dash.bulk_count = 0;
        fill_list(0);
        return;
    }
    if (id == G_DASHBOARD_RULE || id == G_DASHBOARD_RULES) {
        const char *app = event ? event->app : dash.app;
        const char *instance = event ? event->source : dash.instance;
        int saved;
        if (id == G_DASHBOARD_RULES) {
            char rules[AN_RULES][96];
            if (!dash.rule_count) {
                strcpy(dash.notice, "No Dashboard source rules saved");
                return;
            }
            for (i = 0; (ULONG)i < dash.rule_count; ++i) {
                const struct ANRule *rule = &dash.rules[i];
                sprintf(rules[i], "%s / %s: %s", rule->app,
                        rule->source[0] ? rule->source : "default",
                        rule->flags == 2 ? "Mute" : rule->flags == 1 ? "Warnings and errors" : "All");
            }
            selected = pick("Saved Dashboard source rules", "Edit", rules, dash.rule_count);
            if (selected < 0)
                return;
            app = dash.rules[selected].app;
            instance = dash.rules[selected].source;
        }
        if (!app[0]) {
            strcpy(dash.notice, "Select a notification or choose its source first");
            return;
        }
        strcpy(labels[0], "All notifications");
        strcpy(labels[1], "Warnings and errors");
        strcpy(labels[2], "Mute in Dashboard");
        strcpy(labels[3], "Remove saved rule");
        selected = pick("Dashboard source visibility", "Apply", labels, id == G_DASHBOARD_RULES ? 4 : 3);
        if (selected >= 0) {
            saved = selected == 3 ? an_remove_dashboard_rule(app, instance) :
                                   an_save_dashboard_rule(app, instance, selected);
            if (saved) {
                dash.rule_count = an_load_dashboard_rules(dash.rules);
                dash.bulk_count = 0;
                fill_list(0);
                strcpy(dash.notice, selected == 3 ? "Dashboard source rule removed" : "Dashboard source rule saved");
            } else {
                strcpy(dash.notice, "Could not save Dashboard source rule");
            }
        }
        return;
    }
    if (id == G_COMPLETED_AGE) {
        static const char *const minutes[] = {"0", "15", "60", "1440"};
        strcpy(labels[0], "Off");
        strcpy(labels[1], "After 15 minutes");
        strcpy(labels[2], "After one hour");
        strcpy(labels[3], "After one day");
        selected = pick("Move successful jobs to Completed", "Save", labels, 4);
        if (selected >= 0) {
            if (!an_set_text(AN_COMPLETED_OPT, minutes[selected])) {
                strcpy(dash.notice, "Could not save completed-job interval");
                return;
            }
            an_close(&dash.client);
            an_request(&request, AN_RELOAD_RULES);
            if (!send(&request, VIEW_COMMAND))
                strcpy(dash.notice, "Saved for the next service start");
        }
        return;
    }
    if (id == G_SIMULATE) {
        simulator();
        return;
    }
    if (id == G_EXPORT || id == G_IMPORT) {
        int result = an_transfer_settings(dash.window, id == G_IMPORT);
        if (result < 0)
            strcpy(dash.notice, result == -2 ? "Import failed; settings rollback incomplete" :
                   id == G_IMPORT ? "Settings import failed" : "Settings export failed");
        else if (result && id == G_IMPORT) {
            an_close(&dash.client);
            an_request(&request, AN_RELOAD_RULES);
            send(&request, VIEW_COMMAND);
            strcpy(dash.notice, "Imported. Restart to apply adapter port changes.");
        } else if (result) {
            strcpy(dash.notice, "Settings exported");
        }
        return;
    }
    if (id == G_POLICY) {
        policy_editor();
        return;
    }
    if (id == G_ADAPTERS) {
        adapter_panel();
        return;
    }
    if (id == G_BULK_TOGGLE) {
        if (!event)
            return;
        selected = bulk_index(event->id);
        if (selected >= 0) {
            --dash.bulk_count;
            memmove(&dash.bulk[selected], &dash.bulk[selected + 1],
                    (dash.bulk_count - selected) * sizeof(dash.bulk[0]));
        } else if (dash.bulk_count < AN_MAX_BATCH) {
            dash.bulk[dash.bulk_count++] = event->id;
        } else {
            strcpy(dash.notice, "Batch is full (8 entries)");
            return;
        }
        fill_list(0);
        sprintf(dash.notice, "%lu selected for bulk actions", dash.bulk_count);
        return;
    }
    if (id == G_FOCUS_SEARCH) {
        if (dash.search)
            ActivateGadget(dash.search, dash.window, NULL);
        return;
    }
    if (id == G_MUTED) {
        muted_sources();
        return;
    }
    if (id == G_HELP) {
        BPTR installed = Lock("HELP:AmiNotis.guide", ACCESS_READ);
        int launched = an_launch(installed ? "SYS:Utilities/MultiView HELP:AmiNotis.guide" :
                                           "SYS:Utilities/MultiView AmiNotis:AmiNotis.guide");
        if (installed)
            UnLock(installed);
        if (!launched)
            strcpy(dash.notice, "Could not open AmiNotis Help");
        return;
    }
    if (id == G_ABOUT) {
        about();
        return;
    }
    if (id == G_COPY_STATUS) {
        strcpy(dash.notice, an_copy_status() ? "Diagnostics copied to clipboard" : "Clipboard copy failed");
        return;
    }
    if (id == G_LOG) {
        BPTR log = Lock(AN_SERVICE_LOG, ACCESS_READ);
        if (!log) {
            strcpy(dash.notice, "Start the service to create its session log");
        } else {
            UnLock(log);
            if (!an_launch("SYS:Utilities/MultiView " AN_SERVICE_LOG))
                strcpy(dash.notice, "Could not open service log");
        }
        return;
    }
    if (id == G_STATS) {
        struct ANClient admin = {0};
        static struct ANResponse status;
        struct EasyStruct info = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"AmiNotis diagnostics",
                                  (CONST_STRPTR)"%s", (CONST_STRPTR)"Close"};
        char report[260];
        an_request(&request, AN_DIAGNOSTICS);
        if (an_call(&admin, &request, &status, 50) == AN_OK)
            sprintf(report, "Inbox: %lu of %lu\nUnread: %lu\nSources: %lu\nReplacements: %lu\nDropped: %lu\nRevision: %lu",
                    status.status.count, status.count, status.status.unread,
                    status.status.sources, status.status.coalesced, status.status.dropped, status.status.revision);
        else
            strcpy(report, "The service is stopped or unavailable.");
        an_close(&admin);
        EasyRequest(dash.window, &info, NULL, report);
        return;
    }
    if (id == G_CLOSE) {
        dash.close_requested = 1;
        return;
    }
    if (id == G_APPLY) {
        int old_boot = an_option(AN_BOOT_OPT), old_low = an_option(AN_LOW_OPT);
        int old_save = an_option(AN_HISTORY_OPT), old_toasts = an_option(AN_TOAST_OPT);
        if ((old_boot != dash.boot && !an_set_boot(dash.boot)) ||
            (old_low != dash.low && !an_set_option(AN_LOW_OPT, dash.low)) ||
            (old_save != dash.save && !an_set_option(AN_HISTORY_OPT, dash.save)) ||
            (old_toasts != dash.toasts && !an_set_option(AN_TOAST_OPT, dash.toasts))) {
            strcpy(dash.notice, "Could not save all preferences");
            return;
        }
        if (old_save != dash.save && dash.seen.revision) {
            an_close(&dash.client);
            an_request(&request, AN_STORAGE_WAKE);
            send(&request, VIEW_COMMAND);
        }
        strcpy(dash.notice, old_low != dash.low && dash.seen.revision ?
               "Saved. Stop and start to apply the memory mode." : "Preferences saved");
        if (!dash.toasts)
            an_stop_presenter();
        else if (!an_presenter_running() && !an_launch("AmiNotis:AmiNotisPresenter MANAGED"))
            strcpy(dash.notice, "Saved, but could not start the toast daemon");
        return;
    }
    if (id == G_BOOT || id == G_LOW || id == G_SAVE || id == G_TOASTS) {
        if (id == G_BOOT) dash.boot = !dash.boot;
        if (id == G_LOW) dash.low = !dash.low;
        if (id == G_SAVE) dash.save = !dash.save;
        if (id == G_TOASTS) dash.toasts = !dash.toasts;
        return;
    }
    if (id == G_RULES) {
        rule_editor();
        return;
    }
    if (id == G_GROUP || id == G_EXPAND) {
        if (id == G_GROUP)
            dash.grouped = !dash.grouped;
        else
            dash.expanded = event && dash.expanded != event->id ? event->id : 0;
        fill_list(0);
        return;
    }
    if (id == G_MORE) {
        dash.detail_offset = dash.detail_next;
        return;
    }
    if (id == G_PREFS || id == G_START) {
        const char *program = "AmiNotis:AmiNotisService";
        if (id == G_PREFS) {
            BPTR installed = Lock("SYS:Prefs/AmiNotisPrefs", ACCESS_READ);
            program = installed ? "SYS:Prefs/AmiNotisPrefs" : "AmiNotis:AmiNotisPrefs";
            if (installed)
                UnLock(installed);
        }
        if (!an_launch(program))
            strcpy(dash.notice, "Could not launch AmiNotis tool");
        return;
    }
    if (id == G_ICONIFY) {
        dash.iconify = 1;
        return;
    }
    if (id == G_TEST && !an_presenter_running()) {
        strcpy(dash.notice, "Enable Workbench toasts in Preferences first");
        return;
    }
    an_close(&dash.client);
    dash.request = 0;
    dash.batch_pending = 0;
    if (id == G_FILTER || id == G_SOURCE || id == G_SEARCH || id == G_SEVERITY || id == G_SNOOZED || id == G_PINNED || id == G_LEAVE_DIGEST || id == G_COMPLETED) {
        if (id == G_COMPLETED) {
            dash.completed = !dash.completed;
            dash.snoozed = dash.pinned = 0;
            dash.digest_end = 0;
        } else if (id == G_LEAVE_DIGEST) {
            dash.digest_end = 0;
            dash.completed = 0;
        } else if (id == G_PINNED) {
            dash.completed = 0;
            dash.pinned = !dash.pinned;
            dash.snoozed = 0;
            dash.digest_end = 0;
        } else if (id == G_SNOOZED) {
            dash.completed = 0;
            dash.snoozed = !dash.snoozed;
            dash.pinned = 0;
            dash.digest_end = 0;
        }
        else if (id == G_FILTER)
            dash.unread = !dash.unread;
        else if (id == G_SOURCE) {
            if (!filter_source()) {
                watch();
                return;
            }
        }
        else if (id == G_SEVERITY)
            dash.severity = (dash.severity + 1) % 5;
        else
            strcpy(dash.query, (const char *)((struct StringInfo *)dash.search->SpecialInfo)->Buffer);
        refresh();
        return;
    }
    an_request(&request, AN_STATUS);
    an_use_cursor(&request, &dash.snapshot);
    switch (id) {
    case G_BULK_READ:
    case G_BULK_DISMISS:
    case G_BULK_SNOOZE:
        if (!dash.bulk_count)
            return;
        request.operation = AN_BATCH;
        request.flags = id == G_BULK_READ ? AN_READ : id == G_BULK_DISMISS ? AN_DISMISS : AN_SNOOZE;
        request.limit = dash.bulk_count;
        request.value = 900;
        memcpy(request.event.body, dash.bulk, dash.bulk_count * sizeof(dash.bulk[0]));
        break;
    case G_UNDO:
        request.operation = AN_UNDO;
        break;
    case G_PIN:
        if (!event)
            return;
        request.operation = AN_PIN;
        request.id = event->id;
        request.value = !((dash.snoozed ? event->attention : event->presentation) & AN_EVENT_PIN);
        break;
    case G_ERASE_HISTORY: {
        struct EasyStruct confirm = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Erase history",
            (CONST_STRPTR)"Erase the current inbox and saved history, including its recovery copy?",
            (CONST_STRPTR)"Erase|Cancel"};
        if (!EasyRequest(dash.window, &confirm, NULL))
            return;
        an_use_cursor(&request, &dash.seen);
        request.operation = AN_ERASE_HISTORY;
        break;
    }
    case G_DND:
    case G_HOUR:
        request.operation = AN_SET_DND;
        request.value = id == G_HOUR ? 3600 : dash.manual_quiet ? 0 : (ANNumber)~0UL;
        break;
    case G_READ:
    case G_DISMISS:
    case G_SHOW:
        if (!event)
            return;
        request.operation = id == G_READ ? AN_READ : id == G_SHOW ? AN_OPEN_SOURCE : AN_DISMISS;
        request.id = event->id;
        if (id == G_SHOW && (dash.seen.capabilities & AN_CAP_ADVANCED)) {
            count = an_fetch_actions(event, &dash.snapshot, choices);
            if (count > 0) {
                for (i = 0; i < count; ++i)
                    strcpy(labels[i], choices[i].label);
                selected = pick("Notification actions", "Run action", labels, count);
                if (selected < 0)
                    return;
                strcpy(request.event.action, choices[selected].key);
            }
        }
        break;
    case G_READ_ALL:
    case G_CLEAR:
        request.operation = id == G_CLEAR ? AN_CLEAR : AN_READ_ALL;
        break;
    case G_UNSNOOZE:
    case G_SNOOZE:
        if (!event)
            return;
        request.operation = id == G_UNSNOOZE ? AN_UNSNOOZE : AN_SNOOZE;
        request.id = event->id;
        request.value = 900;
        break;
    case G_MUTE:
    case G_MUTE_SHORT:
    case G_MUTE_TOMORROW:
    case G_UNMUTE:
    case G_DIAG:
        if (!event && !dash.source)
            return;
        request.operation = id == G_DIAG ? AN_SOURCE_DIAGNOSTICS : AN_MUTE_SOURCE;
        request.value = id == G_MUTE ? 3600 : id == G_MUTE_SHORT ? 900 :
                        id == G_MUTE_TOMORROW ? 86400UL - an_wall_seconds() % 86400UL : 0;
        strcpy(request.event.app, event ? event->app : dash.app);
        strcpy(request.event.source, event ? event->source : dash.instance);
        if (id != G_DIAG && strcmp(request.event.source, "*")) {
            strcpy(labels[0], "This source instance");
            strcpy(labels[1], "All instances of this app");
            selected = pick("Choose the scope", "Apply", labels, 2);
            if (selected < 0) {
                watch();
                return;
            }
            if (selected == 1)
                strcpy(request.event.source, "*");
        }
        break;
    case G_STOP:
        request.operation = AN_STOP;
        break;
    case G_TEST:
        request.operation = AN_POST;
        strcpy(request.event.app, "aminotis");
        strcpy(request.event.name, "AmiNotis");
        strcpy(request.event.title, "Test notification");
        strcpy(request.event.body, "The notification service accepted this event.");
        break;
    default:
        return;
    }
    if (!send(&request, id == G_DIAG ? VIEW_DIAG : id == G_SHOW ? VIEW_ACTION : request.operation == AN_MUTE_SOURCE ? VIEW_MUTE : VIEW_COMMAND)) {
        strcpy(dash.notice, "Service request could not be sent");
    } else if (request.operation == AN_BATCH) {
        dash.batch_pending = 1;
    } else if (id == G_ERASE_HISTORY) {
        strcpy(dash.notice, "History erase queued");
    }
}

static int open_ui(void)
{
    static struct NewMenu menus[] = {
        {NM_TITLE, (CONST_STRPTR)"View", NULL, 0, 0, NULL},
        {NM_ITEM, (CONST_STRPTR)"Iconify Dashboard", (CONST_STRPTR)"I", 0, 0, (APTR)G_ICONIFY},
        {NM_ITEM, (CONST_STRPTR)"Focus search", (CONST_STRPTR)"F", 0, 0, (APTR)G_FOCUS_SEARCH},
        {NM_ITEM, (CONST_STRPTR)"Choose source", (CONST_STRPTR)"G", 0, 0, (APTR)G_SOURCE},
        {NM_ITEM, (CONST_STRPTR)"Cycle severity", NULL, 0, 0, (APTR)G_SEVERITY},
        {NM_ITEM, (CONST_STRPTR)"Show / hide expiring notifications", NULL, 0, 0, (APTR)G_EXPIRING},
        {NM_ITEM, (CONST_STRPTR)"Toggle grouping", NULL, 0, 0, (APTR)G_GROUP},
        {NM_ITEM, (CONST_STRPTR)"Expand / collapse group", NULL, 0, 0, (APTR)G_EXPAND},
        {NM_ITEM, (CONST_STRPTR)"Show / hide Completed jobs", NULL, 0, 0, (APTR)G_COMPLETED},
        {NM_ITEM, (CONST_STRPTR)"Completed jobs interval...", NULL, 0, 0, (APTR)G_COMPLETED_AGE},
        {NM_ITEM, (CONST_STRPTR)"Show / hide Pinned", NULL, 0, 0, (APTR)G_PINNED},
        {NM_ITEM, (CONST_STRPTR)"Leave quiet-hours catch-up", NULL, 0, 0, (APTR)G_LEAVE_DIGEST},
        {NM_ITEM, (CONST_STRPTR)"Show / hide Snoozed", NULL, 0, 0, (APTR)G_SNOOZED},
        {NM_TITLE, (CONST_STRPTR)"Inbox", NULL, 0, 0, NULL},
        {NM_ITEM, (CONST_STRPTR)"Pin / unpin selected", (CONST_STRPTR)"P", 0, 0, (APTR)G_PIN},
        {NM_ITEM, (CONST_STRPTR)"Mark read", (CONST_STRPTR)"R", 0, 0, (APTR)G_READ},
        {NM_ITEM, (CONST_STRPTR)"Snooze 15 minutes", (CONST_STRPTR)"S", 0, 0, (APTR)G_SNOOZE},
        {NM_ITEM, (CONST_STRPTR)"Pause source for 15 minutes", NULL, 0, 0, (APTR)G_MUTE_SHORT},
        {NM_ITEM, (CONST_STRPTR)"Pause source until tomorrow", NULL, 0, 0, (APTR)G_MUTE_TOMORROW},
        {NM_ITEM, (CONST_STRPTR)"Pause source for an hour", NULL, 0, 0, (APTR)G_MUTE},
        {NM_ITEM, (CONST_STRPTR)"Unmute source", NULL, 0, 0, (APTR)G_UNMUTE},
        {NM_ITEM, (CONST_STRPTR)"Muted sources...", NULL, 0, 0, (APTR)G_MUTED},
        {NM_ITEM, (CONST_STRPTR)"Source diagnostics", NULL, 0, 0, (APTR)G_DIAG},
        {NM_ITEM, (CONST_STRPTR)"Source settings", NULL, 0, 0, (APTR)G_RULES},
        {NM_ITEM, (CONST_STRPTR)"Dashboard source visibility...", NULL, 0, 0, (APTR)G_DASHBOARD_RULE},
        {NM_ITEM, (CONST_STRPTR)"Manage Dashboard source rules...", NULL, 0, 0, (APTR)G_DASHBOARD_RULES},
        {NM_ITEM, (CONST_STRPTR)"Restore snoozed now", (CONST_STRPTR)"U", 0, 0, (APTR)G_UNSNOOZE},
        {NM_TITLE, (CONST_STRPTR)"Bulk", NULL, 0, 0, NULL},
        {NM_ITEM, (CONST_STRPTR)"Toggle selection", (CONST_STRPTR)"B", 0, 0, (APTR)G_BULK_TOGGLE},
        {NM_ITEM, (CONST_STRPTR)"Mark selected read", NULL, 0, 0, (APTR)G_BULK_READ},
        {NM_ITEM, (CONST_STRPTR)"Dismiss selected", NULL, 0, 0, (APTR)G_BULK_DISMISS},
        {NM_ITEM, (CONST_STRPTR)"Snooze selected", NULL, 0, 0, (APTR)G_BULK_SNOOZE},
        {NM_ITEM, (CONST_STRPTR)"Undo dismiss or snooze", (CONST_STRPTR)"Z", 0, 0, (APTR)G_UNDO},
        {NM_TITLE, (CONST_STRPTR)"Presentation", NULL, 0, 0, NULL},
        {NM_ITEM, (CONST_STRPTR)"Quiet for one hour", NULL, 0, 0, (APTR)G_HOUR},
        {NM_ITEM, (CONST_STRPTR)"Quiet hours and retention", NULL, 0, 0, (APTR)G_POLICY},
        {NM_ITEM, (CONST_STRPTR)"Simulate a presentation rule...", NULL, 0, 0, (APTR)G_SIMULATE},
        {NM_ITEM, (CONST_STRPTR)"Test toast", NULL, 0, 0, (APTR)G_TEST},
        {NM_ITEM, (CONST_STRPTR)"Export settings...", NULL, 0, 0, (APTR)G_EXPORT},
        {NM_ITEM, (CONST_STRPTR)"Import settings...", NULL, 0, 0, (APTR)G_IMPORT},
        {NM_TITLE, (CONST_STRPTR)"Gateway", NULL, 0, 0, NULL},
        {NM_ITEM, (CONST_STRPTR)"Adapter diagnostics", NULL, 0, 0, (APTR)G_ADAPTERS},
        {NM_ITEM, (CONST_STRPTR)"Erase saved history...", NULL, 0, 0, (APTR)G_ERASE_HISTORY},
        {NM_ITEM, (CONST_STRPTR)"Copy diagnostics", NULL, 0, 0, (APTR)G_COPY_STATUS},
        {NM_ITEM, (CONST_STRPTR)"AmiNotis Help", (CONST_STRPTR)"H", 0, 0, (APTR)G_HELP},
        {NM_ITEM, (CONST_STRPTR)"About AmiNotis", NULL, 0, 0, (APTR)G_ABOUT},
        {NM_END, NULL, NULL, 0, 0, NULL}
    };
    struct TagItem search[] = {{GTST_MaxChars, 80}, {GTST_String, (ULONG)dash.query}, {TAG_DONE, 0}};
    struct TagItem lv[] = {{GTLV_Labels, 0}, {GTLV_ShowSelected, 0}, {TAG_DONE, 0}};
    unsigned list_y, row;
    dash.screen = LockPubScreen(NULL);
    if (!dash.screen)
        return 0;
    dash.visual = GetVisualInfo(dash.screen, TAG_DONE);
    if (!dash.visual)
        return 0;

    dash.origin_x = dash.screen->WBorLeft;
    dash.origin_y = dash.screen->WBorTop + dash.screen->Font->ta_YSize + 1;
    dash.line = dash.screen->Font->ta_YSize + 1;
    dash.step = dash.line + 5;
    dash.width = dash.screen->Width - dash.origin_x - dash.screen->WBorRight - 4;
    dash.height = dash.screen->Height - dash.origin_y - dash.screen->WBorBottom - 15;
    if (dash.width > 780)
        dash.width = 780;
    if (dash.height > 494)
        dash.height = 494;
    if (dash.preferences && dash.height > dash.step * 11)
        dash.height = dash.step * 11;
    if (dash.width < 300 || dash.height < (dash.preferences ? dash.step * 11 : dash.step * 6 + dash.line * 6 + 4))
        return 0;
    dash.chars = 119;
    dash.tail = CreateContext(&dash.gadgets);

    if (dash.preferences) {
        unsigned half = dash.width / 2, cell = (half - 16) / 2;
        struct TagItem disabled[] = {{GA_Disabled, TRUE}, {TAG_DONE, 0}};
        dash.shown_running = -1;
        dash.start_button = gadget(BUTTON_KIND, G_START, half, 2, cell, dash.step - 2, "Start", NULL);
        dash.stop_button = gadget(BUTTON_KIND, G_STOP, half + cell + 4, 2, cell, dash.step - 2, "Stop", disabled);
        dash.boot_check = checkbox(G_BOOT, half, dash.step * 2, "Start at system boot", dash.boot);
        dash.save_check = checkbox(G_SAVE, half, dash.step * 3, "Save history", dash.save);
        dash.low_check = checkbox(G_LOW, half, dash.step * 4, "Low-memory mode", dash.low);
        gadget(BUTTON_KIND, G_LOG, half, dash.step * 5, half - 12, dash.step - 2, "Show service log", NULL);
        gadget(BUTTON_KIND, G_ABOUT, half, dash.step * 6, cell, dash.step - 2, "About", NULL);
        gadget(BUTTON_KIND, G_STATS, half + cell + 4, dash.step * 6, cell, dash.step - 2, "Diagnostics", NULL);
        checkbox(G_TOASTS, half, dash.step * 7, "Workbench toasts", dash.toasts);
        button(G_HELP, 0, dash.step * 10, 3, "Help");
        button(G_APPLY, 1, dash.step * 10, 3, "Save");
        button(G_CLOSE, 2, dash.step * 10, 3, "Close");
    } else {
        button(G_FILTER, 0, dash.step, 5, "Filter");
        button(G_SOURCE, 1, dash.step, 5, "Source");
        button(G_DND, 2, dash.step, 5, "Quiet");
        button(G_PREFS, 3, dash.step, 5, "Settings");
        button(G_ICONIFY, 4, dash.step, 5, "Iconify");
        dash.search = gadget(STRING_KIND, G_SEARCH, 64, dash.step * 2,
                             dash.width - 70, dash.step - 2, "Search", search);
        list_y = dash.step * 4 + dash.line;
        row = dash.height - dash.step;
        dash.pane_y = row - dash.line * 5 - 2;
        gadget(LISTVIEW_KIND, G_LIST, 6, list_y, dash.width - 12,
               dash.pane_y - list_y - 2, NULL, lv);
        dash.listview = dash.tail;
        button(G_SHOW, 0, row, 6, "Open");
        button(G_READ, 1, row, 6, "Read");
        button(G_READ_ALL, 2, row, 6, "Read all");
        button(G_DISMISS, 3, row, 6, "Dismiss");
        button(G_CLEAR, 4, row, 6, "Clear");
        button(G_MORE, 5, row, 6, "More");
    }
    if (!dash.tail)
        return 0;
    dash.window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)dash.screen,
        WA_Title, (ULONG)(dash.preferences ? "AmiNotis Preferences" : "AmiNotis Dashboard"),
        WA_Left, 0UL, WA_Top, 13UL, WA_InnerWidth, (ULONG)dash.width,
        WA_InnerHeight, (ULONG)dash.height, WA_Activate, TRUE, WA_DragBar, TRUE,
        WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Gadgets, (ULONG)dash.gadgets,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_MENUPICK | STRINGIDCMP | BUTTONIDCMP | LISTVIEWIDCMP | CHECKBOXIDCMP,
        WA_SmartRefresh, TRUE, TAG_DONE);
    if (!dash.window)
        return 0;
    {
        struct NewMenu *menu = menus;
        if (dash.preferences)
            while (menu->nm_Type != NM_TITLE ||
                   strcmp((const char *)menu->nm_Label, "Gateway"))
                ++menu;
        dash.menu = CreateMenus(menu, TAG_DONE);
        if (dash.menu && LayoutMenus(dash.menu, dash.visual, TAG_DONE))
            SetMenuStrip(dash.window, dash.menu);
    }
    SetFont(dash.window->RPort, dash.screen->RastPort.Font);
    GT_RefreshWindow(dash.window, NULL);
    return 1;
}

static void close_ui(void)
{
    if (dash.window) {
        if (dash.menu)
            ClearMenuStrip(dash.window);
        CloseWindow(dash.window);
    }
    if (dash.menu)
        FreeMenus(dash.menu);
    if (dash.gadgets)
        FreeGadgets(dash.gadgets);
    if (dash.visual)
        FreeVisualInfo(dash.visual);
    if (dash.screen)
        UnlockPubScreen(NULL, dash.screen);
    dash.window = NULL;
    dash.menu = NULL;
    dash.gadgets = dash.tail = dash.listview = dash.search = NULL;
    dash.visual = NULL;
    dash.screen = NULL;
}

static int read_app_messages(void)
{
    struct AppMessage *message;
    int open = 0;
    while (dash.app_port &&
           (message = (struct AppMessage *)GetMsg(dash.app_port)) != NULL) {
        if (message->am_Type == AMTYPE_APPICON && message->am_Class == AMCLASSICON_Open &&
            !message->am_NumArgs)
            open = 1;
        ReplyMsg(&message->am_Message);
    }
    return open;
}

static void release_app_icon(void)
{
    if (dash.app_icon) {
        RemoveAppIcon(dash.app_icon);
        dash.app_icon = NULL;
    }
    read_app_messages();
    if (dash.app_image) {
        FreeDiskObject(dash.app_image);
        dash.app_image = NULL;
    }
}

static void iconify_dashboard(void)
{
    if (!dash.app_port)
        dash.app_port = CreateMsgPort();
    if (dash.app_port) {
        dash.app_image = GetDiskObject("SYS:Utilities/AmiNotisDashboard");
        if (!dash.app_image)
            dash.app_image = GetDiskObject("AmiNotis:AmiNotisDashboard");
    }
    if (dash.app_image) {
        dash.app_image->do_CurrentX = NO_ICON_POSITION;
        dash.app_image->do_CurrentY = NO_ICON_POSITION;
        dash.app_icon = AddAppIconA(0, 0, "AmiNotis Dashboard", dash.app_port,
                                  0, dash.app_image, NULL);
    }
    if (dash.app_icon) {
        close_ui();
    } else {
        release_app_icon();
        strcpy(dash.notice, "Could not create a Workbench icon");
        draw();
    }
}

static void restore_dashboard(void)
{
    if (dash.window || !dash.app_icon)
        return;
    if (!open_ui()) {
        close_ui();
        return;
    }
    release_app_icon();
    fill_list(0);
    draw();
}

static int claim_window(void)
{
    struct MsgPort *other;
    struct ToastSelection *selection = dash.open_id ?
        AllocVec(sizeof(*selection), MEMF_PUBLIC | MEMF_CLEAR) : NULL;
    dash.guard = CreateMsgPort();
    if (!dash.guard) {
        if (selection)
            FreeVec(selection);
        return 0;
    }
    dash.guard->mp_Node.ln_Name = dash.preferences ? "AMINOTIS.PREFS" : "AMINOTIS.DASHBOARD";
    Forbid();
    other = FindPort(dash.guard->mp_Node.ln_Name);
    if (other) {
        if (selection) {
            selection->message.mn_Length = sizeof(*selection);
            selection->id = dash.open_id;
            selection->epoch = dash.open_epoch;
            selection->fraction = dash.open_fraction;
            PutMsg(other, &selection->message);
        } else {
            Signal((struct Task *)other->mp_SigTask, 1UL << other->mp_SigBit);
        }
        Permit();
        DeleteMsgPort(dash.guard);
        return 0;
    }
    AddPort(dash.guard);
    Permit();
    if (selection)
        FreeVec(selection);
    return 1;
}

static void read_toast_selections(void)
{
    struct Message *message;
    while ((message = GetMsg(dash.guard)) != NULL) {
        if (message->mn_Length == sizeof(struct ToastSelection) && !message->mn_ReplyPort) {
            const struct ToastSelection *selected = (const struct ToastSelection *)message;
            dash.open_id = selected->id;
            dash.open_epoch = selected->epoch;
            dash.open_fraction = selected->fraction;
            FreeVec(message);
        } else if (message->mn_ReplyPort) {
            ReplyMsg(message);
        }
    }
}

int main(int argc, char **argv)
{
    struct IntuiMessage *msg;
    ULONG signals, mask, kind;
    unsigned code, id;
    struct MenuItem *item;
    int closed = 0;

#ifdef AN_PREFS
    (void)argc;
    (void)argv;
    dash.preferences = 1;
    dash.boot = an_option(AN_BOOT_OPT);
    dash.save = an_option(AN_HISTORY_OPT);
    dash.low = an_option(AN_LOW_OPT);
    dash.toasts = an_option(AN_TOAST_OPT);
#else
    if (argc == 5 && !strcmp(argv[1], "TOAST") &&
        (sscanf(argv[2], "%lu", &dash.open_id) != 1 ||
         sscanf(argv[3], "%lu", &dash.open_epoch) != 1 ||
         sscanf(argv[4], "%lu", &dash.open_fraction) != 1))
        dash.open_id = 0;
#endif
    if (!claim_window())
        return RETURN_WARN;
    an_install_assign();
    if (!dash.preferences) {
        dash.measure_redraw = an_option("AmiNotis/MeasureRedraw");
        dash.rule_count = an_load_dashboard_rules(dash.rules);
        dash.entries = AllocVec(AN_MAX_HISTORY * sizeof(dash.entries[0]), MEMF_CLEAR);
        dash.staging = AllocVec(AN_MAX_HISTORY * sizeof(dash.staging[0]), MEMF_CLEAR);
        if (!dash.entries || !dash.staging) {
            if (dash.entries)
                FreeVec(dash.entries);
            if (dash.staging)
                FreeVec(dash.staging);
            RemPort(dash.guard);
            DeleteMsgPort(dash.guard);
            return RETURN_FAIL;
        }
    }
    if (open_ui() && an_clock_open(&dash.clock)) {
        an_clock_arm(&dash.clock, 0, 500000);
        if (dash.preferences || dash.open_id || !follow_digest())
            watch();
        draw();
        while (!closed && !dash.close_requested) {
            mask = (1UL << dash.clock.port->mp_SigBit) |
                   (1UL << dash.guard->mp_SigBit) | SIGBREAKF_CTRL_C;
            if (dash.window)
                mask |= 1UL << dash.window->UserPort->mp_SigBit;
            if (dash.app_port)
                mask |= 1UL << dash.app_port->mp_SigBit;
            if (dash.client.reply)
                mask |= 1UL << dash.client.reply->mp_SigBit;
            signals = Wait(mask);
            if (signals & SIGBREAKF_CTRL_C)
                break;
            if (dash.app_port && (signals & (1UL << dash.app_port->mp_SigBit)) && read_app_messages())
                restore_dashboard();
            if (signals & (1UL << dash.guard->mp_SigBit)) {
                read_toast_selections();
                restore_dashboard();
                if (dash.window) {
                    WindowToFront(dash.window);
                    ActivateWindow(dash.window);
                }
                if (dash.open_id && !dash.preferences) {
                    dash.app[0] = dash.instance[0] = dash.query[0] = 0;
                    dash.source = dash.pinned = dash.snoozed = dash.unread = dash.severity = 0;
                    dash.completed = dash.expiring = dash.digest_end = 0;
                    dash.grouped = 0;
                    if (dash.search && dash.window)
                        GT_SetGadgetAttrs(dash.search, dash.window, NULL, GTST_String, (ULONG)dash.query, TAG_DONE);
                    an_close(&dash.client);
                    refresh();
                } else if (!dash.preferences)
                    follow_digest();
            }
            if (signals & (1UL << dash.clock.port->mp_SigBit)) {
                WaitIO(&dash.clock.io->tr_node);
                an_clock_arm(&dash.clock, 0, 500000);
                if (!dash.client.pending) {
                    ULONG changes = dash.deferred_refresh;
                    dash.deferred_refresh = 0;
                    if (changes & AN_CHANGE_HISTORY) {
                        dash.reload_sources |= (changes & AN_CHANGE_SOURCES) != 0;
                        refresh();
                    } else if (changes & AN_CHANGE_SOURCES) {
                        refresh_sources();
                    } else {
                        watch();
                    }
                }
                draw();
            }
            reply();
            while (dash.window && (msg = GT_GetIMsg(dash.window->UserPort)) != NULL) {
                kind = msg->Class;
                code = msg->Code;
                id = kind == IDCMP_GADGETUP ? ((struct Gadget *)msg->IAddress)->GadgetID : 0;
                GT_ReplyIMsg(msg);
                if (kind == IDCMP_CLOSEWINDOW) {
                    closed = 1;
                } else if (kind == IDCMP_REFRESHWINDOW) {
                    GT_BeginRefresh(dash.window);
                    draw();
                    GT_EndRefresh(dash.window, TRUE);
                } else if (kind == IDCMP_MENUPICK && dash.menu) {
                    while (code != MENUNULL && (item = ItemAddress(dash.menu, code)) != NULL) {
                        action((unsigned)(ULONG)GTMENUITEM_USERDATA(item));
                        code = item->NextSelect;
                    }
                    draw();
                } else if (id == G_LIST && code < dash.rows) {
                    ULONG index = dash.visible[code];
                    if (dash.selected_id != dash.entries[index].id)
                        dash.detail_offset = 0;
                    dash.selected_id = dash.entries[index].id;
                    draw();
                } else if (id && id != G_LIST) {
                    action(id);
                    draw();
                }
            }
            if (dash.iconify && !closed) {
                dash.iconify = 0;
                iconify_dashboard();
            }
        }
        an_clock_close(&dash.clock);
    }
    an_close(&dash.client);
    release_app_icon();
    if (dash.app_port)
        DeleteMsgPort(dash.app_port);
    close_ui();
    if (dash.entries)
        FreeVec(dash.entries);
    if (dash.staging)
        FreeVec(dash.staging);
    RemPort(dash.guard);
    read_toast_selections();
    DeleteMsgPort(dash.guard);
    return RETURN_OK;
}

enum RuleGadget { R_APP = 200, R_INSTANCE, R_ROCKET, R_IRC, R_LOAD, R_SAVE, R_FLAG = 220 };

static struct Gadget *rule_gadget(struct Gadget *prior, ULONG kind, WORD id, WORD x, WORD y,
                                  WORD width, const char *label, ULONG tag, ULONG value)
{
    struct NewGadget item;
    memset(&item, 0, sizeof(item));
    item.ng_LeftEdge = x;
    item.ng_TopEdge = y;
    item.ng_Width = width;
    item.ng_Height = dash.step - 2;
    item.ng_GadgetText = (STRPTR)label;
    item.ng_TextAttr = dash.screen->Font;
    item.ng_VisualInfo = dash.visual;
    item.ng_GadgetID = id;
    return prior ? CreateGadget(kind, prior, &item, tag, value, TAG_DONE) : NULL;
}

static const char *field_text(const struct Gadget *field)
{
    return (const char *)((struct StringInfo *)field->SpecialInfo)->Buffer;
}

static int valid_port_option(const char *option, const char *base)
{
    unsigned n = strlen(base);
    if (!strcmp(option, "AUTO") || !strcmp(option, "OFF") || !strcmp(option, base))
        return 1;
    if (strncmp(option, base, n) || option[n] != '.' || !option[n + 1])
        return 0;
    return strspn(option + n + 1, "0123456789") == strlen(option + n + 1);
}

static void rule_editor(void)
{
    static const char *const labels[] = {"Enabled", "Store", "Popup", "Sound", "Badge", "Group", "Critical bypass"};
    struct Gadget *gadgets = NULL, *tail, *app, *source, *rocket, *irc, *flags[7];
    struct Window *window;
    struct IntuiMessage *message;
    struct ANRequest request;
    struct EasyStruct alert = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Source settings", (CONST_STRPTR)"%s", (CONST_STRPTR)"OK"};
    ULONG kind, mask, bit;
    unsigned id, i, y, start, width;
    char rocket_value[32] = "OFF", irc_value[32] = "AUTO";
    const char *pattern, *instance;
    int done = 0;

    if (GetVar("AmiNotis/AmiRocket", (STRPTR)rocket_value, sizeof(rocket_value), GVF_GLOBAL_ONLY) < 0)
        strcpy(rocket_value, "OFF");
    if (GetVar("AmiNotis/AmIRC", (STRPTR)irc_value, sizeof(irc_value), GVF_GLOBAL_ONLY) < 0)
        strcpy(irc_value, "AUTO");
    tail = CreateContext(&gadgets);
    start = dash.origin_y + 6;
    width = dash.width > 560 ? 560 : dash.width;
    y = start;
    app = tail = rule_gadget(tail, STRING_KIND, R_APP, 104, y, width - 115, "Application", GTST_MaxChars, 31);
    y += dash.step;
    source = tail = rule_gadget(tail, STRING_KIND, R_INSTANCE, 104, y, width - 115, "Instance", GTST_MaxChars, 31);
    y += dash.step;
    irc = tail = rule_gadget(tail, STRING_KIND, R_IRC, 104, y, width - 115, "AmIRC port", GTST_MaxChars, 31);
    y += dash.step;
    rocket = tail = rule_gadget(tail, STRING_KIND, R_ROCKET, 104, y, width - 115, "Rocket port", GTST_MaxChars, 31);
    y += dash.step + 3;
    for (i = 0; i < 7; ++i)
        flags[i] = tail = rule_gadget(tail, CHECKBOX_KIND, R_FLAG + i,
            8 + (i % 3) * ((width - 12) / 3), y + (i / 3) * dash.step, 24, labels[i],
            GTCB_Checked, (AN_RULE_DEFAULT & (1UL << i)) != 0);
    y += 3 * dash.step;
    tail = rule_gadget(tail, BUTTON_KIND, R_LOAD, 8, y, (width / 2) - 12, "Load rule", TAG_IGNORE, 0);
    tail = rule_gadget(tail, BUTTON_KIND, R_SAVE, 8 + width / 2, y, (width / 2) - 12,
                       "Save settings", TAG_IGNORE, 0);
    if (!tail) {
        FreeGadgets(gadgets);
        return;
    }

    window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)dash.screen, WA_Title, (ULONG)"AmiNotis Source Settings",
              WA_Left, 4UL, WA_Top, 13UL, WA_InnerWidth, width,
              WA_Height, y + dash.step + 6, WA_Activate, TRUE, WA_DragBar, TRUE,
              WA_DepthGadget, TRUE, WA_CloseGadget, TRUE, WA_Gadgets, (ULONG)gadgets,
              WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | BUTTONIDCMP | STRINGIDCMP |
                        CHECKBOXIDCMP, WA_SmartRefresh, TRUE, TAG_DONE);
    if (!window) {
        FreeGadgets(gadgets);
        return;
    }
    GT_SetGadgetAttrs(app, window, NULL, GTST_String, dash.app[0] ? dash.app : "*", TAG_DONE);
    GT_SetGadgetAttrs(source, window, NULL, GTST_String, dash.app[0] ? dash.instance : "*", TAG_DONE);
    GT_SetGadgetAttrs(rocket, window, NULL, GTST_String, rocket_value, TAG_DONE);
    GT_SetGadgetAttrs(irc, window, NULL, GTST_String, irc_value, TAG_DONE);
    mask = an_get_rule(field_text(app), field_text(source));
    for (i = 0; i < 7; ++i)
        GT_SetGadgetAttrs(flags[i], window, NULL, GTCB_Checked, (mask & (1UL << i)) != 0, TAG_DONE);
    GT_RefreshWindow(window, NULL);
    while (!done) {
        WaitPort(window->UserPort);
        while ((message = GT_GetIMsg(window->UserPort)) != NULL) {
            kind = message->Class;
            id = kind == IDCMP_GADGETUP ? ((struct Gadget *)message->IAddress)->GadgetID : 0;
            GT_ReplyIMsg(message);
            if (kind == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (kind == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(window);
                GT_EndRefresh(window, TRUE);
            } else if (id == R_LOAD) {
                mask = an_get_rule(field_text(app), field_text(source));
                for (i = 0; i < 7; ++i)
                    GT_SetGadgetAttrs(flags[i], window, NULL, GTCB_Checked, (mask & (1UL << i)) != 0, TAG_DONE);
            } else if (id == R_SAVE) {
                pattern = field_text(app);
                instance = field_text(source);
                mask = 0;
                for (i = 0; i < 7; ++i) {
                    bit = 0;
                    GT_GetGadgetAttrs(flags[i], window, NULL, GTCB_Checked, &bit, TAG_DONE);
                    if (bit)
                        mask |= 1UL << i;
                }
                if (!valid_port_option(field_text(rocket), "AMIROCKET") ||
                    !valid_port_option(field_text(irc), "AMIRC")) {
                    EasyRequest(window, &alert, NULL, "Use AUTO, OFF or an exact uppercase ARexx port.");
                } else if (!an_save_rule(pattern, instance, mask) ||
                           !an_set_text("AmiNotis/AmiRocket", field_text(rocket)) ||
                           !an_set_text("AmiNotis/AmIRC", field_text(irc))) {
                    EasyRequest(window, &alert, NULL, "Could not save all settings. Check the source names and settings volume.");
                } else {
                    an_close(&dash.client);
                    an_request(&request, AN_RELOAD_RULES);
                    send(&request, VIEW_COMMAND);
                    strcpy(dash.notice, "Saved. Restart to apply adapter port changes.");
                    done = 1;
                }
            }
        }
    }
    CloseWindow(window);
    FreeGadgets(gadgets);
}

static int parse_clock(const char *value, ULONG *minutes)
{
    ULONG h, m;
    char extra;
    if (sscanf(value, "%lu:%lu%c", &h, &m, &extra) != 2 || h >= 24 || m >= 60)
        return 0;
    *minutes = h * 60 + m;
    return 1;
}

static int parse_days(const char *value, ULONG *days)
{
    char extra;
    return sscanf(value, "%lu%c", days, &extra) == 1 && *days <= 3650;
}

static void policy_editor(void)
{
    static struct ANResponse response;
    struct ANPolicy policy;
    struct ANClient client = {0};
    struct ANRequest request;
    struct Gadget *head = NULL, *tail, *fields[4];
    struct Window *window;
    struct IntuiMessage *message;
    struct EasyStruct alert = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Quiet hours",
        (CONST_STRPTR)"%s", (CONST_STRPTR)"OK"};
    const char *labels[] = {"Start / OFF", "End", "Read days", "Unread days"};
    char values[4][16], title[62];
    unsigned i, y = dash.origin_y + 5, width = dash.width > 420 ? 420 : dash.width;
    int done = 0;
    ULONG kind;
    unsigned id;

    an_load_policy(&policy);
    an_request(&request, AN_POLICY);
    strcpy(title, "Quiet hours and retention");
    if (an_call(&client, &request, &response, 20) == AN_OK && response.id)
        sprintf(title, "Quiet hours and retention - next %02lu:%02lu",
                response.id / 3600 % 24, response.id / 60 % 60);
    an_close(&client);
    if (policy.enabled)
        sprintf(values[0], "%02lu:%02lu", policy.start / 60, policy.start % 60);
    else
        strcpy(values[0], "OFF");
    sprintf(values[1], "%02lu:%02lu", policy.end / 60, policy.end % 60);
    sprintf(values[2], "%lu", policy.read_days);
    sprintf(values[3], "%lu", policy.unread_days);

    tail = CreateContext(&head);
    for (i = 0; i < 4; ++i, y += dash.step)
        fields[i] = tail = rule_gadget(tail, STRING_KIND, 1 + i, 114, y,
            width - 126, labels[i], GTST_MaxChars, 10);
    tail = rule_gadget(tail, BUTTON_KIND, 10, 10, y, width - 20, "Save policy", TAG_IGNORE, 0);
    if (!tail) {
        FreeGadgets(head);
        return;
    }
    window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)dash.screen, WA_Title, (ULONG)title,
        WA_Left, 4UL, WA_Top, 13UL, WA_InnerWidth, (ULONG)width,
        WA_Height, (ULONG)(y + dash.step + 5), WA_Activate, TRUE, WA_DragBar, TRUE,
        WA_CloseGadget, TRUE, WA_Gadgets, (ULONG)head,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | BUTTONIDCMP | STRINGIDCMP,
        WA_SmartRefresh, TRUE, TAG_DONE);
    if (!window) {
        FreeGadgets(head);
        return;
    }
    for (i = 0; i < 4; ++i)
        GT_SetGadgetAttrs(fields[i], window, NULL, GTST_String, values[i], TAG_DONE);
    GT_RefreshWindow(window, NULL);
    while (!done) {
        WaitPort(window->UserPort);
        while ((message = GT_GetIMsg(window->UserPort)) != NULL) {
            kind = message->Class;
            id = kind == IDCMP_GADGETUP ? ((struct Gadget *)message->IAddress)->GadgetID : 0;
            GT_ReplyIMsg(message);
            if (kind == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (kind == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(window);
                GT_EndRefresh(window, TRUE);
            } else if (id == 10) {
                policy.enabled = strcmp(field_text(fields[0]), "OFF") != 0;
                if ((policy.enabled && !parse_clock(field_text(fields[0]), &policy.start)) ||
                    !parse_clock(field_text(fields[1]), &policy.end) ||
                    !parse_days(field_text(fields[2]), &policy.read_days) ||
                    !parse_days(field_text(fields[3]), &policy.unread_days) ||
                    !an_set_policy(&policy)) {
                    EasyRequest(window, &alert, NULL,
                        "Use HH:MM or OFF for Start. Start and End must differ. Enter 0 days to keep indefinitely.");
                } else {
                    an_close(&dash.client);
                    an_request(&request, AN_RELOAD_RULES);
                    send(&request, VIEW_COMMAND);
                    strcpy(dash.notice, "Quiet hours and retention saved");
                    done = 1;
                }
            }
        }
    }
    CloseWindow(window);
    FreeGadgets(head);
}

static void simulator(void)
{
    static struct ANResponse response;
    struct ANClient client = {0};
    struct ANRequest request;
    struct Gadget *head = NULL, *tail, *fields[4];
    struct Window *window;
    struct IntuiMessage *message;
    struct EasyStruct alert = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"Rule preview",
        (CONST_STRPTR)"%s", (CONST_STRPTR)"OK"};
    const char *labels[] = {"Application", "Instance", "Severity 0-2", "Time HH:MM"};
    char time[12], report[270], extra;
    ULONG now = an_wall_seconds(), severity, at, kind;
    unsigned i, id, y = dash.origin_y + 5, width = dash.width > 460 ? 460 : dash.width;
    int done = 0;
    tail = CreateContext(&head);
    for (i = 0; i < 4; ++i, y += dash.step)
        fields[i] = tail = rule_gadget(tail, STRING_KIND, i + 1, 122, y, width - 134,
                                      labels[i], GTST_MaxChars, i < 2 ? 31 : 7);
    tail = rule_gadget(tail, BUTTON_KIND, 10, 10, y, width - 20, "Preview", TAG_IGNORE, 0);
    if (!tail) {
        FreeGadgets(head);
        return;
    }
    window = OpenWindowTags(NULL, WA_PubScreen, (ULONG)dash.screen, WA_Title, (ULONG)"Rules simulator",
        WA_Left, 4UL, WA_Top, 13UL, WA_InnerWidth, (ULONG)width,
        WA_Height, (ULONG)(y + dash.step + 5), WA_Activate, TRUE, WA_DragBar, TRUE,
        WA_CloseGadget, TRUE, WA_Gadgets, (ULONG)head,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | BUTTONIDCMP | STRINGIDCMP,
        WA_SmartRefresh, TRUE, TAG_DONE);
    if (!window) {
        FreeGadgets(head);
        return;
    }
    sprintf(time, "%02lu:%02lu", now / 3600 % 24, now / 60 % 60);
    GT_SetGadgetAttrs(fields[0], window, NULL, GTST_String, dash.app, TAG_DONE);
    GT_SetGadgetAttrs(fields[1], window, NULL, GTST_String, dash.instance, TAG_DONE);
    GT_SetGadgetAttrs(fields[2], window, NULL, GTST_String, "0", TAG_DONE);
    GT_SetGadgetAttrs(fields[3], window, NULL, GTST_String, time, TAG_DONE);
    GT_RefreshWindow(window, NULL);
    while (!done) {
        WaitPort(window->UserPort);
        while ((message = GT_GetIMsg(window->UserPort)) != NULL) {
            kind = message->Class;
            id = kind == IDCMP_GADGETUP ? ((struct Gadget *)message->IAddress)->GadgetID : 0;
            GT_ReplyIMsg(message);
            if (kind == IDCMP_CLOSEWINDOW) {
                done = 1;
            } else if (kind == IDCMP_REFRESHWINDOW) {
                GT_BeginRefresh(window);
                GT_EndRefresh(window, TRUE);
            } else if (id == 10) {
                if (!field_text(fields[0])[0] || !parse_clock(field_text(fields[3]), &at) ||
                    sscanf(field_text(fields[2]), "%lu%c", &severity, &extra) != 1 ||
                    severity > AN_ERROR) {
                    EasyRequest(window, &alert, NULL,
                        "Enter an application, HH:MM, and severity 0 info, 1 warning, or 2 error.");
                    continue;
                }
                an_request(&request, AN_SIMULATE);
                strcpy(request.event.app, field_text(fields[0]));
                strcpy(request.event.source, field_text(fields[1]));
                request.event.severity = severity;
                request.value = at;
                if (an_call(&client, &request, &response, 25) != AN_OK) {
                    strcpy(report, "Start AmiNotis to preview the active rules.");
                } else {
                    ULONG rule = response.id, flags = response.more;
                    sprintf(report, "Stored: %s   Badge: %s\nPopup: %s   Sound: %s\n%s\n%lu matching rule(s)%s",
                        (rule & (AN_RULE_ENABLED | AN_RULE_STORE)) == (AN_RULE_ENABLED | AN_RULE_STORE) ? "yes" : "no",
                        (rule & (AN_RULE_ENABLED | AN_RULE_STORE | AN_RULE_BADGE)) ==
                            (AN_RULE_ENABLED | AN_RULE_STORE | AN_RULE_BADGE) ? "yes" : "no",
                        flags & AN_PRESENT_POPUP ? "yes" : "no",
                        flags & AN_PRESENT_SOUND ? "yes" : "no",
                        !(rule & AN_RULE_ENABLED) ? "Source disabled" :
                        flags & AN_PRESENT_POPUP ? "Eligible under the rules; queue limits still apply" :
                        popup_reason(flags), response.count, response.count > 1 ? " (overlapping rules)" : "");
                }
                EasyRequest(window, &alert, NULL, report);
            }
        }
    }
    an_close(&client);
    CloseWindow(window);
    FreeGadgets(head);
}
