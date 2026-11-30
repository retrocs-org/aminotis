#include <stdio.h>
#include <string.h>
#include <devices/clipboard.h>
#include <intuition/intuition.h>
#include <workbench/workbench.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/icon.h>
#include <proto/intuition.h>
#include "clipboard.h"
#include "native.h"

static int ui_window(const char *title, int report_failure)
{
    struct Screen *screen = LockPubScreen(NULL);
    struct Window *window;
    ULONG lock;
    int found = 0;
    WORD width = 0, height = 0;
    if (screen) {
        lock = LockIBase(0);
        width = screen->Width;
        height = screen->Height;
        for (window = screen->FirstWindow; window; window = window->NextWindow) {
            if (window->Title && !strcmp((const char *)window->Title, title)) {
                found = window->MenuStrip && window->Width <= width && window->Height <= height ? 2 : 1;
                break;
            }
        }
        UnlockIBase(lock);
        UnlockPubScreen(NULL, screen);
    }
    if (found == 2 || report_failure)
        printf("%s %s on Workbench %dx%d (state %d)\n",
               found == 2 ? "PASS" : "FAIL", title, width, height, found);
    return found == 2;
}

static int check_window(const char *command, const char *title, const char *guard)
{
    struct MsgPort *port;
    unsigned i;
    int ok = 0;
    if (!an_launch(command))
        return 0;
    for (i = 0; i < 40; ++i) {
        ok = ui_window(title, i == 39);
        if (ok)
            break;
        Delay(10);
    }
    Forbid();
    port = FindPort((STRPTR)guard);
    if (port)
        Signal((struct Task *)port->mp_SigTask, SIGBREAKF_CTRL_C);
    Permit();
    Delay(30);
    return ok;
}

static int check_clipboard(void)
{
    static char data[4096];
    struct MsgPort *port = CreateMsgPort();
    struct IOClipReq *io = port ? (struct IOClipReq *)CreateIORequest(port, sizeof(*io)) : NULL;
    int ok = 0;
    if (io && !OpenDevice("clipboard.device", 0, (struct IORequest *)io, 0)) {
        io->io_Command = CMD_READ;
        io->io_Data = (STRPTR)data;
        io->io_Length = sizeof(data) - 1;
        io->io_Actual = 0;
        io->io_Offset = 0;
        io->io_ClipID = 0;
        if (!DoIO((struct IORequest *)io) && io->io_Actual >= 20 && io->io_Actual < sizeof(data)) {
            data[io->io_Actual] = 0;
            ok = !memcmp(data, "FORM", 4) && !memcmp(data + 8, "FTXTCHRS", 8) &&
                 strstr(data + 20, "AmiNotis diagnostics") != NULL &&
                 strstr(data + 20, "Private UI QA token") == NULL;
        }
        io->io_Data = NULL;
        io->io_Length = 0x7fffffffUL;
        DoIO((struct IORequest *)io);
        CloseDevice((struct IORequest *)io);
    }
    if (io)
        DeleteIORequest((struct IORequest *)io);
    if (port)
        DeleteMsgPort(port);
    return ok;
}

int main(void)
{
    struct DiskObject *logo = GetDiskObject("SYS:Prefs/AmiNotisPrefs");
    BPTR installed_dashboard, installed_prefs;
    int dashboard, preferences;
    if (!logo)
        logo = GetDiskObject("AmiNotis:AmiNotisPrefs");
    if (!logo || !logo->do_Gadget.GadgetRender) {
        puts("FAIL loading About icon");
        if (logo)
            FreeDiskObject(logo);
        return 20;
    }
    FreeDiskObject(logo);
    puts("PASS About icon loads from installed Workbench asset");
    if (!an_copy_status() || !check_clipboard()) {
        puts("FAIL diagnostics clipboard round trip");
        return 20;
    }
    puts("PASS clipboard FTXT round trip with notification content omitted");
    installed_dashboard = Lock("SYS:Utilities/AmiNotisDashboard", ACCESS_READ);
    installed_prefs = Lock("SYS:Prefs/AmiNotisPrefs", ACCESS_READ);
    if (installed_dashboard)
        UnLock(installed_dashboard);
    if (installed_prefs)
        UnLock(installed_prefs);
    dashboard = check_window(installed_dashboard ? "SYS:Utilities/AmiNotisDashboard" :
                             "AmiNotis:AmiNotisDashboard", "AmiNotis Dashboard", "AMINOTIS.DASHBOARD");
    preferences = check_window(installed_prefs ? "SYS:Prefs/AmiNotisPrefs" :
                               "AmiNotis:AmiNotisPrefs", "AmiNotis Preferences", "AMINOTIS.PREFS");
    return dashboard && preferences ? 0 : 20;
}
