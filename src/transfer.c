#include <stdio.h>
#include <string.h>
#include <libraries/asl.h>
#include <dos/var.h>
#include <proto/asl.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include "settings.h"
#include "transfer.h"

#define TRANSFER_HEADER "AMINOTIS SETTINGS 1"
#define CONFIG_KEYS 3
static const char *const keys[CONFIG_KEYS] = {
    "AmiNotis/AmIRC", "AmiNotis/AmiRocket", "AmiNotis/Policy"
};
struct Config {
    char value[CONFIG_KEYS][64];
    char rules[AN_RULES * 72 + 1];
};
static struct Config current, incoming;

static int capture(struct Config *config)
{
    unsigned i;
    BPTR file;
    LONG length;
    char extra;
    int closed;
    memset(config, 0, sizeof(*config));
    for (i = 0; i < CONFIG_KEYS; ++i)
        if (GetVar((STRPTR)keys[i], (STRPTR)config->value[i], sizeof(config->value[i]),
                   GVF_GLOBAL_ONLY) < 0)
            strcpy(config->value[i], i == 0 ? "AUTO" : i == 1 ? "OFF" : "0 0 0 0 0");
    file = Open("ENV:AmiNotis/Rules", MODE_OLDFILE);
    if (!file)
        return IoErr() == ERROR_OBJECT_NOT_FOUND || IoErr() == ERROR_DIR_NOT_FOUND;
    length = Read(file, config->rules, sizeof(config->rules) - 1);
    closed = length >= 0 && Read(file, &extra, 1) == 0;
    return Close(file) && closed;
}

static int put_line(BPTR file, const char *value)
{
    LONG len = strlen(value);
    return Write(file, (APTR)value, len) == len && Write(file, "\n", 1) == 1;
}

static int export_file(const char *path, const struct Config *config)
{
    char stage[530], backup[530];
    BPTR file, lock;
    unsigned i;
    int good, previous = 0;
    sprintf(stage, "%s.an-new", path);
    sprintf(backup, "%s.an-old", path);
    lock = Lock(backup, ACCESS_READ);
    if (lock) {
        UnLock(lock);
        return 0;
    }
    lock = Lock(stage, ACCESS_READ);
    if (lock) {
        UnLock(lock);
        return 0;
    }
    file = Open(stage, MODE_NEWFILE);
    if (!file)
        return 0;
    good = put_line(file, TRANSFER_HEADER);
    for (i = 0; good && i < CONFIG_KEYS; ++i)
        good = put_line(file, config->value[i]);
    if (good) {
        LONG length = strlen(config->rules);
        good = Write(file, (APTR)config->rules, length) == length;
    }
    if (!Close(file) || !good) {
        DeleteFile(stage);
        return 0;
    }
    lock = Lock((STRPTR)path, ACCESS_READ);
    if (lock) {
        UnLock(lock);
        if (!Rename((STRPTR)path, backup)) {
            DeleteFile(stage);
            return 0;
        }
        previous = 1;
    }
    if (!Rename(stage, (STRPTR)path)) {
        if (previous)
            Rename(backup, (STRPTR)path);
        return 0;
    }
    if (previous)
        DeleteFile(backup);
    return 1;
}

static int port_valid(const char *value, const char *base)
{
    size_t n = strlen(base);
    if (!strcmp(value, "AUTO") || !strcmp(value, "OFF") || !strcmp(value, base))
        return 1;
    return strlen(value) < 32 && !strncmp(value, base, n) && value[n] == '.' &&
           value[n + 1] && strspn(value + n + 1, "0123456789") == strlen(value + n + 1);
}

static int line_from(BPTR file, char *line, unsigned size)
{
    char *end;
    SetIoErr(0);
    if (!FGets(file, (STRPTR)line, size))
        return 0;
    end = strchr(line, '\n');
    if (!end && strlen(line) == size - 1)
        return -1;
    if (end)
        *end = 0;
    end = strchr(line, '\r');
    if (end)
        *end = 0;
    return 1;
}

static int import_file(const char *path, struct Config *config)
{
    BPTR file = Open((STRPTR)path, MODE_OLDFILE);
    struct ANPolicy policy;
    char line[144], app[32], source[32], extra, *out = config->rules;
    ULONG flags;
    int i, got, count = 0;
    if (!file)
        return -1;
    memset(config, 0, sizeof(*config));
    if (line_from(file, line, sizeof(line)) != 1 || strcmp(line, TRANSFER_HEADER))
        goto invalid;
    for (i = 0; i < CONFIG_KEYS; ++i)
        if (line_from(file, config->value[i], sizeof(config->value[i])) != 1)
            goto invalid;
    if (!port_valid(config->value[0], "AMIRC") || !port_valid(config->value[1], "AMIROCKET") ||
        sscanf(config->value[2], "%lu %lu %lu %lu %lu %c", &policy.enabled, &policy.start,
               &policy.end, &policy.read_days, &policy.unread_days, &extra) != 5 ||
        policy.enabled > 1 || policy.start >= 1440 || policy.end >= 1440 ||
        (policy.enabled && policy.start == policy.end) ||
        policy.read_days > 3650 || policy.unread_days > 3650)
        goto invalid;
    while ((got = line_from(file, line, sizeof(line))) == 1) {
        if (!line[0] || line[0] == '#')
            continue;
        if (count >= AN_RULES ||
            sscanf(line, " %31s %31s %lu %c", app, source, &flags, &extra) != 3 ||
            flags > 127)
            goto invalid;
        out += sprintf(out, "%s %s %lu\n", app, source, flags);
        ++count;
    }
    if (got < 0 || IoErr())
        goto invalid;
    Close(file);
    return count;

invalid:
    Close(file);
    return -1;
}

static int install_config(const struct Config *config)
{
    unsigned i;
    for (i = 0; i < CONFIG_KEYS; ++i)
        if (!an_set_text(keys[i], config->value[i]))
            return 0;
    return an_set_text("AmiNotis/Rules", config->rules);
}

int an_transfer_settings(struct Window *window, int importing)
{
    struct FileRequester *request;
    struct EasyStruct confirm = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"AmiNotis settings",
                                  (CONST_STRPTR)"%s", (CONST_STRPTR)"Continue|Cancel"};
    char path[512], summary[280];
    BPTR old;
    int count, ok = 0;
    request = AllocAslRequestTags(ASL_FileRequest, ASLFR_Window, (ULONG)window,
        ASLFR_TitleText, importing ? "Import AmiNotis settings" : "Export AmiNotis settings",
        ASLFR_InitialDrawer, "RAM:", ASLFR_InitialFile, "AmiNotis-settings.txt",
        ASLFR_DoSaveMode, !importing, TAG_DONE);
    if (!request)
        return -1;
    if (!AslRequest(request, NULL))
        goto done;
    if (!request->fr_File[0] || strlen((const char *)request->fr_Drawer) >= sizeof(path)) {
        ok = -1;
        goto done;
    }
    strcpy(path, (const char *)request->fr_Drawer);
    if (!AddPart(path, request->fr_File, sizeof(path))) {
        ok = -1;
        goto done;
    }
    if (!capture(&current)) {
        ok = -1;
        goto done;
    }
    if (!importing) {
        old = Lock(path, ACCESS_READ);
        if (old) {
            UnLock(old);
            if (!EasyRequest(window, &confirm, NULL, "Replace the selected settings file?"))
                goto done;
        }
        ok = export_file(path, &current) ? 1 : -1;
        goto done;
    }
    count = import_file(path, &incoming);
    if (count < 0) {
        ok = -1;
        goto done;
    }
    sprintf(summary, "Preview: %d source rules\nAmIRC %.31s to %.31s\nAmiRocket %.31s to %.31s\n"
            "Quiet hours and retention: %s\nApply these settings?",
            count, current.value[0], incoming.value[0], current.value[1], incoming.value[1],
            strcmp(current.value[2], incoming.value[2]) ? "changed" : "unchanged");
    if (EasyRequest(window, &confirm, NULL, summary)) {
        if (install_config(&incoming))
            ok = 1;
        else
            ok = install_config(&current) ? -1 : -2;
    }
done:
    FreeAslRequest(request);
    return ok;
}

#ifdef AN_TRANSFER_QA
int an_transfer_config_check(const char *path)
{
    if (!capture(&current))
        return -1;
    if (!export_file(path, &current))
        return -2;
    if (import_file(path, &incoming) < 0)
        return -3;
    if (memcmp(current.value, incoming.value, sizeof(current.value)) ||
        strcmp(current.rules, incoming.rules))
        return -4;
    return install_config(&incoming) ? 1 : -5;
}
#endif
