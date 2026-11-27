#include <string.h>
#include <workbench/workbench.h>
#include <proto/icon.h>
#include <proto/dos.h>
#include "settings.h"
#include "startup.h"

#define SHORTCUT "SYS:WBStartup/AmiNotisService"

void an_tool_icon(const char *name)
{
    struct DiskObject *icon = GetDiskObject((STRPTR)name);
    if (!icon) {
        icon = GetDefDiskObject(WBTOOL);
        if (icon) {
            icon->do_StackSize = 32768;
            PutDiskObject((STRPTR)name, icon);
        }
    }
    if (icon)
        FreeDiskObject(icon);
}

int an_set_boot(int on)
{
    char program[512];
    struct DiskObject *icon;
    STRPTR previous, *previous_types;
    STRPTR tool_types[] = {(STRPTR)"DONOTWAIT", NULL};
    BPTR lock, file;
    int ok;

    if (!on) {
        lock = Lock(SHORTCUT ".info", ACCESS_READ);
        if (lock) {
            UnLock(lock);
            if (!DeleteDiskObject(SHORTCUT))
                return 0;
        }
        lock = Lock(SHORTCUT, ACCESS_READ);
        if (lock) {
            UnLock(lock);
            if (!DeleteFile(SHORTCUT))
                return 0;
        }
        return an_set_option(AN_BOOT_OPT, 0);
    }
    lock = Lock("AmiNotis:", ACCESS_READ);
    if (!lock)
        return 0;
    ok = NameFromLock(lock, program, sizeof(program));
    UnLock(lock);
    if (!ok || !AddPart(program, "AmiNotisService", sizeof(program)))
        return 0;
    icon = GetDefDiskObject(WBPROJECT);
    if (!icon)
        return 0;
    file = Open(SHORTCUT, MODE_NEWFILE);
    if (!file) {
        FreeDiskObject(icon);
        return 0;
    }
    Close(file);
    previous = icon->do_DefaultTool;
    previous_types = icon->do_ToolTypes;
    icon->do_DefaultTool = (STRPTR)program;
    icon->do_ToolTypes = tool_types;
    icon->do_StackSize = 32768;
    ok = PutDiskObject(SHORTCUT, icon);
    icon->do_DefaultTool = previous;
    icon->do_ToolTypes = previous_types;
    FreeDiskObject(icon);
    return ok && an_set_option(AN_BOOT_OPT, 1);
}
