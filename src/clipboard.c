#include <stdio.h>
#include <string.h>
#include <devices/clipboard.h>
#include <dos/datetime.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "aminotis.h"
#include "clipboard.h"

static struct ANResponse response;
static char text[2304];

static int clipboard_write(const char *value)
{
    static unsigned char packet[sizeof(text) + 22];
    ULONG length = strlen(value), padded = (length + 1) & ~1UL;
    ULONG form = padded + 12;
    struct MsgPort *port;
    struct IOClipReq *io;
    int ok = 0;

    memcpy(packet, "FORM", 4);
    memcpy(packet + 4, &form, sizeof(form));
    memcpy(packet + 8, "FTXTCHRS", 8);
    memcpy(packet + 16, &length, sizeof(length));
    memcpy(packet + 20, value, length);
    if (padded != length)
        packet[20 + length] = 0;
    port = CreateMsgPort();
    if (!port)
        return 0;
    io = (struct IOClipReq *)CreateIORequest(port, sizeof(*io));
    if (io && !OpenDevice("clipboard.device", 0, (struct IORequest *)io, 0)) {
        io->io_Command = CMD_WRITE;
        io->io_Data = (STRPTR)packet;
        io->io_Length = 20 + padded;
        io->io_Offset = 0;
        io->io_ClipID = 0;
        if (!DoIO((struct IORequest *)io) && io->io_Actual == 20 + padded) {
            io->io_Command = CMD_UPDATE;
            io->io_Data = NULL;
            io->io_Length = 0;
            ok = !DoIO((struct IORequest *)io);
        }
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(port);
    return ok;
}

static void name(char *out, const char *in)
{
    unsigned i;
    for (i = 0; i < 31 && in[i]; ++i) {
        unsigned char c = (unsigned char)in[i];
        out[i] = c < 32 || c == 127 ? '?' : c;
    }
    out[i] = 0;
}

int an_copy_status(void)
{
    struct ANClient client = {0};
    struct ANRequest request;
    struct ANStatus status;
    char *line = text;
    char app[32], source[32], remote[16], saved[44];
    const struct ANSource *item;
    struct DateTime date;
    char day[LEN_DATSTRING], time[LEN_DATSTRING];
    unsigned i;
    int result;

    an_request(&request, AN_DIAGNOSTICS);
    result = an_call(&client, &request, &response, 25);
    if (result != AN_OK) {
        an_close(&client);
        return clipboard_write("AmiNotis diagnostics\nService unavailable or diagnostics unsupported.\n");
    }
    status = response.status;
    strcpy(saved, "No recorded save");
    if (response.id) {
        memset(&date, 0, sizeof(date));
        date.dat_Stamp.ds_Days = response.id / 86400;
        date.dat_Stamp.ds_Minute = response.id / 60 % 1440;
        date.dat_Stamp.ds_Tick = response.id % 60 * TICKS_PER_SECOND;
        date.dat_Format = FORMAT_DOS;
        date.dat_StrDate = (STRPTR)day;
        date.dat_StrTime = (STRPTR)time;
        if (DateToStr(&date))
            sprintf(saved, "%s %s", day, time);
        else
            sprintf(saved, "%lu seconds since 1978-01-01", response.id);
    }
    line += sprintf(line, "AmiNotis diagnostics\nSDK %u  Capabilities 0x%lx\n"
        "History %lu/%lu  Unread %lu  Badge %lu  Popup limit %lu\n"
        "Dropped %lu  Presentation drops %lu  Replaced %lu\nDND %s  Storage state %lu\n"
        "Last successful history save: %s\n",
        AN_VERSION, status.capabilities, status.count, response.count, status.unread,
        status.badge, response.more, status.dropped, status.presentation_dropped,
        status.coalesced, status.dnd ? "On" : "Off", status.storage, saved);

    an_request(&request, AN_SOURCE_LIST);
    request.flags = AN_VIEW_SNAPSHOT;
    do {
        if (an_call(&client, &request, &response, 25) != AN_OK) {
            strcpy(line, "Source snapshot changed or was unavailable.\n");
            break;
        }
        request.epoch = response.status.epoch;
        request.epoch_fraction = response.status.epoch_fraction;
        request.revision = response.status.revision;
        for (i = 0; i < response.count && request.offset < AN_MAX_SOURCES; ++i) {
            item = &response.page.sources[i];
            name(app, item->app);
            name(source, item->source);
            if (item->count_known)
                sprintf(remote, "%lu", item->unread);
            else
                strcpy(remote, "unavailable");
            line += sprintf(line, "%s / %s: %s, remote unread %s\n", app,
                source[0] ? source : "default",
                item->health == AN_ONLINE ? "online" : item->health == AN_OFFLINE ? "offline" :
                item->health == AN_SOURCE_STALE ? "stale" : "unknown", remote);
            ++request.offset;
        }
    } while (response.more && request.offset < AN_MAX_SOURCES);
    an_close(&client);
    return clipboard_write(text);
}
