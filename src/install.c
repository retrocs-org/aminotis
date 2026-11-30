#include <stdio.h>
#include <string.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/var.h>
#include <proto/intuition.h>
#include <workbench/workbench.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/icon.h>
#include "native.h"
#include "settings.h"
#include "startup.h"

static const char *const binaries[] = {
    "AmiNotisService", "AmiNotisNotify", "AmiNotisDashboard", "AmiNotisPrefs",
    "AmiNotisPresenter", "AmiNotisHistoryWriter", "AmiNotisExample"
};
static const char *const assets[] = {
    "Rexx/AmiNotisNotify.amirx", "Rexx/PostExample.rexx", "README.md",
    "CHANGELOG.md", "AmiNotisLogo.info", "docs/PROTOCOL.md", "docs/QA.md"
};
static struct ANResponse response;
static char buffer[4096];

static int path(char *dest, const char *dir, const char *part)
{
    if (strlen(dir) >= 510)
        return 0;
    strcpy(dest, dir);
    return AddPart(dest, (STRPTR)part, 512);
}

static int exists(const char *name)
{
    BPTR lock = Lock((STRPTR)name, ACCESS_READ);
    if (!lock)
        return 0;
    UnLock(lock);
    return 1;
}

/* Recognize bundled bells without replacing customized icons. */
static int recognized_file(const char *name, int icon)
{
    BPTR file;
    ULONG hash = 2166136261UL;
    LONG length, total = 0, i;
    unsigned known;
    file = Open((STRPTR)name, MODE_OLDFILE);
    if (!file)
        return 0;
    while ((length = Read(file, buffer, sizeof(buffer))) > 0 && total <= (icon ? 884 : 104000)) {
        for (i = 0; i < length; ++i)
            hash = (hash ^ (unsigned char)buffer[i]) * 16777619UL;
        total += length;
    }
    Close(file);
    if (length != 0)
        return 0;
    if (icon)
        return (total == 626 && (hash == 0x8fc90925UL || hash == 0x4246ac4cUL ||
                               hash == 0x9c5e7ed4UL || hash == 0x774cab71UL ||
                               hash == 0x983f76a5UL || hash == 0x3b4807e6UL)) ||
               (total == 654 && (hash == 0xb6a7b7c5UL || hash == 0x2cc15226UL)) ||
               (total == 884 && hash == 0x91540682UL);
    /* Size and fingerprint of Preferences binaries in previous bundles. */
    {
        static const struct { LONG size; ULONG hash; } previous[] = {
            {55760, 0xc6e98524UL}, {55492, 0xe7724b95UL}, {54812, 0x7a5c6d29UL},
            {54604, 0xc5f43493UL}, {54664, 0x22755535UL}, {55372, 0xc419a1c9UL},
            {55308, 0xb25dd3dbUL}, {39168, 0x6f8596aeUL}, {26668, 0xe90a60baUL},
            {42064, 0xc3e2302cUL}, {42072, 0x60127d6bUL}, {41984, 0xc164b930UL},
            {34468, 0x46361344UL}, {27084, 0xbc9570feUL}, {103372, 0xf94cf6b7UL},
            {48156, 0xc95b8eb3UL}, {38748, 0xbe7d0aebUL}, {42340, 0x25a02c26UL},
            {67280, 0x522e2bfeUL}
        };
        for (known = 0; known < sizeof(previous) / sizeof(previous[0]); ++known)
            if (total == previous[known].size && hash == previous[known].hash)
                return 1;
    }
    return 0;
}

static int replace_icon(const char *name)
{
    return !exists(name) || recognized_file(name, 1);
}

static int legacy_drawer(const char *drawer)
{
    BPTR old, prefs;
    int separate = 0;
    if (!drawer[0])
        return 0;
    old = Lock((STRPTR)drawer, ACCESS_READ);
    prefs = Lock("SYS:Prefs", ACCESS_READ);
    if (old && prefs)
        separate = SameLock(old, prefs) != LOCK_SAME;
    if (old)
        UnLock(old);
    if (prefs)
        UnLock(prefs);
    return separate;
}

static void clean_legacy_prefs(const char *drawer)
{
    char name[512];
    if (!legacy_drawer(drawer))
        return;
    if (path(name, drawer, "AmiNotisPrefs") && recognized_file(name, 0))
        DeleteFile(name);
    if (path(name, drawer, "AmiNotisPrefs.info") && recognized_file(name, 1))
        DeleteFile(name);
}

static void remove_legacy_pair(const char *dest, const char *drawer, const char *file)
{
    char name[512], icon[512];
    BPTR old = Lock((STRPTR)dest, ACCESS_READ), current = Lock((STRPTR)drawer, ACCESS_READ);
    if (old && current && SameLock(old, current) != LOCK_SAME &&
        path(name, dest, file) && strlen(name) + sizeof(".info") <= sizeof(icon)) {
        strcpy(icon, name);
        strcat(icon, ".info");
        if (recognized_file(icon, 1) && (!exists(name) || DeleteFile(name)))
            DeleteFile(icon);
    }
    if (old)
        UnLock(old);
    if (current)
        UnLock(current);
}

static int ensure_dir(const char *name)
{
    BPTR lock = CreateDir((STRPTR)name);
    if (!lock)
        return exists(name);
    UnLock(lock);
    return 1;
}

#define AN_INSTALL_FILES 29
struct FilePlan {
    const char *name;
    const char *drawer;
    const char *input;
    int executable, staged, had_previous, installed, selected, drawer_icon;
};
static struct FilePlan plan[AN_INSTALL_FILES];
static unsigned planned;

static int drawer_icon_path(char *target, const char *drawer)
{
    size_t length = strlen(drawer);
    while (length && drawer[length - 1] == '/')
        --length;
    if (!length || length + sizeof(".info") > 512 || drawer[length - 1] == ':')
        return 0;
    memcpy(target, drawer, length);
    strcpy(target + length, ".info");
    return 1;
}

static int plan_target(char *target, const char *dest, const struct FilePlan *file)
{
    return file->drawer_icon ? drawer_icon_path(target, dest) :
           path(target, file->drawer ? file->drawer : dest, file->name);
}

static int paths(const char *dest, const struct FilePlan *file, char *target, char *stage, char *backup)
{
    if (!plan_target(target, dest, file))
        return 0;
    sprintf(stage, "%s.an-stage", target);
    sprintf(backup, "%s.an-prev", target);
    return 1;
}

#define JOURNAL "AmiNotis.install-state"
#define COMMIT_MARK "AmiNotis.install-commit"
#define VERIFIED_MARK "AmiNotis.install-verified"
#define JOURNAL_MAGIC 0x414e4a31UL
struct Journal {
    ULONG magic, selected, previous, boot, running;
    char previous_assign[512], previous_path[512];
};
static struct Journal journal;

static int marker(const char *dest, const char *name, int create)
{
    char file_name[512];
    BPTR file;
    if (!path(file_name, dest, name))
        return 0;
    if (!create)
        return exists(file_name);
    file = Open(file_name, MODE_NEWFILE);
    return file && Close(file);
}

static int journal_io(const char *dest, int write_mode)
{
    char name[512];
    BPTR file;
    LONG bytes;
    int closed;
    if (!path(name, dest, JOURNAL))
        return 0;
    file = Open(name, write_mode ? MODE_NEWFILE : MODE_OLDFILE);
    if (!file)
        return 0;
    bytes = write_mode ? Write(file, &journal, sizeof(journal)) : Read(file, &journal, sizeof(journal));
    closed = Close(file);
    return closed && bytes == sizeof(journal) && journal.magic == JOURNAL_MAGIC &&
           journal.selected && journal.selected < (1UL << planned) &&
           !(journal.previous & ~journal.selected) && journal.boot <= 1 && journal.running <= 1 &&
           memchr(journal.previous_assign, 0, sizeof(journal.previous_assign)) &&
           memchr(journal.previous_path, 0, sizeof(journal.previous_path));
}

static void remove_marker(const char *dest, const char *which)
{
    char name[512];
    if (path(name, dest, which))
        DeleteFile(name);
}

static void remove_journal(const char *dest)
{
    remove_marker(dest, JOURNAL);
    if (!marker(dest, JOURNAL, 0)) {
        remove_marker(dest, COMMIT_MARK);
        remove_marker(dest, VERIFIED_MARK);
    }
}

static int stage_file(const char *source, const char *dest, struct FilePlan *file)
{
    static char from[512], target[512], stage[524], backup[524];
    static const unsigned char hunk[] = {0, 0, 3, 243};
    BPTR in, out;
    LONG length;
    int ok = 1;
    if (!(file->drawer_icon ? drawer_icon_path(from, source) :
          path(from, file->input ? file->input : source, file->name)) ||
        !paths(dest, file, target, stage, backup) ||
        exists(backup) || exists(stage))
        return 0;
    in = Open(from, MODE_OLDFILE);
    if (!in)
        return 0;
    out = Open(stage, MODE_NEWFILE);
    if (!out) {
        Close(in);
        return 0;
    }
    file->staged = 1;
    length = Read(in, buffer, sizeof(buffer));
    if (length <= 0 || (file->executable && (length < 4 || memcmp(buffer, hunk, 4))))
        ok = 0;
    while (ok && length > 0) {
        if (Write(out, buffer, length) != length) {
            ok = 0;
            break;
        }
        length = Read(in, buffer, sizeof(buffer));
    }
    Close(in);
    return Close(out) && ok && length == 0;
}

static int commit_file(const char *dest, struct FilePlan *file)
{
    char target[512], stage[524], backup[524];
    if (!paths(dest, file, target, stage, backup))
        return 0;
    if (exists(target)) {
        if (!Rename(target, backup))
            return 0;
        file->had_previous = 1;
    }
    if (!Rename(stage, target))
        return 0;
    file->staged = 0;
    file->installed = 1;
    return 1;
}

static int finish_files(const char *dest, int rollback)
{
    char target[512], stage[524], backup[524];
    unsigned i = planned;
    int ok = 1;
    while (i) {
        struct FilePlan *file = &plan[--i];
        if (!paths(dest, file, target, stage, backup))
            continue;
        if (rollback) {
            if (file->installed && !DeleteFile(target))
                ok = 0;
            if (file->had_previous && !Rename(backup, target))
                ok = 0;
        } else if (file->had_previous && !DeleteFile(backup)) {
            ok = 0;
        }
        if (file->staged && !DeleteFile(stage))
            ok = 0;
    }
    return ok;
}

static int launch_and_probe(void)
{
    struct ANClient client = {0};
    struct ANRequest request;
    unsigned i;
    int found = 0;
    if (!an_launch("AmiNotis:AmiNotisService"))
        return 0;
    an_request(&request, AN_STATUS);
    for (i = 0; i < 40; ++i) {
        if (an_call(&client, &request, &response, 10) == AN_OK &&
            (response.status.capabilities & AN_CAP_HISTORY)) {
            found = 1;
            break;
        }
        Delay(10);
    }
    an_close(&client);
    return found;
}

static int stop_service(int *was_running)
{
    struct ANClient client = {0};
    struct ANRequest request;
    int result, i;
    an_request(&request, AN_STOP);
    result = an_call(&client, &request, &response, 100);
    an_close(&client);
    *was_running = result == AN_OK;
    if (result != AN_OK && result != AN_UNAVAILABLE)
        return 0;
    /* A managed presenter can wait for the gateway indefinitely. */
    an_stop_presenter();
    for (i = 0; i < 50; ++i) {
        Forbid();
        result = FindPort(AN_PORT) != NULL || FindPort(AN_PRESENTER_PORT) != NULL ||
                 FindPort(AN_HISTORY_PORT) != NULL;
        Permit();
        if (!result)
            return 1;
        Delay(5);
    }
    return 0;
}

static int recover(const char *dest, int mode)
{
    char target[512], stage[524], backup[524];
    struct EasyStruct ask = {sizeof(struct EasyStruct), 0, (CONST_STRPTR)"AmiNotis upgrade recovery",
        (CONST_STRPTR)"An earlier installation was interrupted. Restore it or resume with this package?",
        (CONST_STRPTR)"Restore|Resume|Cancel"};
    unsigned i;
    int committed, verified, stopped, good = 1;
    BPTR lock;
    if (!marker(dest, JOURNAL, 0)) {
        remove_marker(dest, COMMIT_MARK);
        remove_marker(dest, VERIFIED_MARK);
        return mode == 1 ? 1 : 2;
    }
    if (!journal_io(dest, 0)) {
        puts("Installer recovery state is damaged. Keep the .an-prev and .an-stage files.");
        return 0;
    }
    verified = marker(dest, VERIFIED_MARK, 0);
    committed = marker(dest, COMMIT_MARK, 0);
    if (!mode && !verified)
        mode = EasyRequest(NULL, &ask, NULL);
    if (!mode && !verified)
        return 0;
    if (committed && !verified && !stop_service(&stopped)) {
        puts("Could not stop the service for recovery.");
        return 0;
    }

    for (i = 0; i < planned; ++i) {
        if (!(journal.selected & (1UL << i)) ||
            !paths(dest, &plan[i], target, stage, backup))
            continue;
        if (exists(backup)) {
            if (verified) {
                if (!DeleteFile(backup))
                    good = 0;
            } else if ((exists(target) && !DeleteFile(target)) || !Rename(backup, target)) {
                good = 0;
            }
        } else if (committed && !verified && !(journal.previous & (1UL << i)) &&
                   !exists(stage) && exists(target) && !DeleteFile(target)) {
            good = 0;
        }
        if (exists(stage) && !DeleteFile(stage))
            good = 0;
    }

    if (good && committed && !verified) {
        if (journal.previous_assign[0]) {
            lock = Lock(journal.previous_assign, ACCESS_READ);
            good = lock && AssignLock("AmiNotis", lock);
            if (!good && lock)
                UnLock(lock);
        } else {
            AssignLock("AmiNotis", 0);
        }
        if (good)
            good = an_set_boot(journal.boot != 0) &&
                   an_set_text("AmiNotis/InstallPath", journal.previous_path);
        if (good && journal.running)
            good = launch_and_probe();
    }
    if (!good) {
        puts("Recovery incomplete. Keep the installer recovery files and retry.");
        return 0;
    }
    remove_journal(dest);
    if (marker(dest, JOURNAL, 0))
        return 0;
    puts(verified ? "Cleaned up an already verified upgrade." : "Recovered the previous installation.");
    return mode == 1 ? 1 : 2;
}

static void preview_legacy(const char *drawer)
{
    static const char *const names[] = {"AmiNotisPrefs", "AmiNotisPrefs.info"};
    char target[512];
    unsigned i;
    if (!legacy_drawer(drawer))
        return;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (path(target, drawer, names[i]) && exists(target))
            printf("%s %s\n", recognized_file(target, i != 0) ? "Remove legacy" : "Preserve customized",
                   target);
}

static int show_preview(const char *dest, int boot, int gui, const char *previous,
                        unsigned dashboard_icon, unsigned prefs_icon)
{
    struct EasyStruct ask = {
        sizeof(struct EasyStruct), 0, (CONST_STRPTR)"AmiNotis installation preview",
        (CONST_STRPTR)"%s", (CONST_STRPTR)"Next|Cancel"
    };
    char target[512], report[1024], line[600];
    unsigned i, rows = 0;
    report[0] = 0;
    for (i = 0; i < planned; ++i) {
        const struct FilePlan *file = &plan[i];
        if (!file->selected && (!file->drawer && !file->drawer_icon && strcmp(file->name, "AmiNotisDashboard.info")))
            continue;
        if (!plan_target(target, dest, file))
            return RETURN_FAIL;
        sprintf(line, "%s %s", !file->selected ? "Preserve" :
                file->input ? "Migrate custom icon to" : exists(target) ? "Replace" : "Install", target);
        puts(line);
        if (gui) {
            sprintf(report + strlen(report), "%.70s\n", line);
            if (++rows == 6) {
                if (!EasyRequest(NULL, &ask, NULL, report))
                    return RETURN_ERROR;
                report[0] = 0;
                rows = 0;
            }
        }
    }
    if (gui && rows && !EasyRequest(NULL, &ask, NULL, report))
        return RETURN_ERROR;
    printf("%s SYS:WBStartup/AmiNotisService and its icon.\n",
           boot ? "Install or refresh" : "Remove the managed shortcut, if present, from");
    preview_legacy(dest);
    if (previous[0] && strcmp(dest, previous))
        preview_legacy(previous);
    puts("Preserve ENVARC:AmiNotis.");
    if (marker(dest, JOURNAL, 0))
        puts("Incomplete upgrade found. Recovery runs before installation.");
    if (gui) {
        ask.es_GadgetFormat = (CONST_STRPTR)"Continue|Cancel";
        sprintf(report, "Application drawer: %.160s\nExisting application files will be replaced.\nSYS:Prefs/AmiNotisPrefs will be installed.\nPreferences icon: %s\nDashboard icon: %s\nWorkbench startup: %s\nRecognized legacy Preferences copies will be cleaned up.\nCustom files and saved settings are preserved.",
                dest, !plan[prefs_icon].selected ? "preserve" :
                plan[prefs_icon].input ? "migrate custom icon" : "install bundled icon",
                plan[dashboard_icon].selected ? "install bundled icon" : "preserve",
                boot ? "install or refresh shortcut" : "remove managed shortcut if present");
        return EasyRequest(NULL, &ask, NULL, report) ? RETURN_OK : RETURN_ERROR;
    }
    return RETURN_OK;
}

static int uninstall(const char *dest)
{
    char name[512], icon[512];
    unsigned i = planned;
    int was_running;
    if (!path(name, dest, "AmiNotisService") || !exists(name)) {
        puts("No AmiNotis service found in the selected installation drawer.");
        return RETURN_ERROR;
    }
    if (!stop_service(&was_running) || !an_set_boot(0))
        return RETURN_FAIL;
    while (i > 1) {
        const struct FilePlan *file = &plan[--i];
        size_t length = strlen(file->name);
        if (file->drawer_icon || !plan_target(name, dest, file) || !exists(name))
            continue;
        if (length >= 5 && !strcmp(file->name + length - 5, ".info") && !recognized_file(name, 1))
            continue;
        if (!DeleteFile(name)) {
            printf("Could not remove %s. Close the tool and retry.\n", name);
            return RETURN_WARN;
        }
    }
    if (!path(name, dest, "AmiNotisService") || !DeleteFile(name))
        return RETURN_WARN;
    AssignLock("AmiNotis", 0);
    an_set_text("AmiNotis/InstallPath", "");
    if (path(name, dest, "Rexx"))
        DeleteFile(name);
    if (path(name, dest, "docs"))
        DeleteFile(name);
    if (DeleteFile((STRPTR)dest) && drawer_icon_path(icon, dest) && recognized_file(icon, 1))
        DeleteFile(icon);
    puts("AmiNotis removed. Settings and history in ENVARC:AmiNotis were kept.");
    return RETURN_OK;
}

static int install(void)
{
    struct RDArgs *parsed;
    LONG arguments[8] = {0};
    static char dest[512], source[512], name[512];
    const char *target;
    BPTR lock, old_assign;
    unsigned i, dashboard_icon, prefs_icon, drawer_icon, help_icon;
    int boot, was_running, stopped, old_boot, rollback_ok, assigned = 0, boot_attempted = 0, recovery_mode, preview, gui, removing;

    parsed = ReadArgs("DEST/K,BOOT/S,NOBOOT/S,RECOVER/S,RESUME/S,PREVIEW/S,GUI/S,UNINSTALL/S", arguments, NULL);
    if (!parsed) {
        PrintFault(IoErr(), "AmiNotisInstall");
        return RETURN_ERROR;
    }
    target = arguments[0] ? (const char *)arguments[0] : "SYS:AmiNotis";
    boot = arguments[1] || (!arguments[2] && an_option(AN_BOOT_OPT));
    recovery_mode = arguments[3] ? 1 : arguments[4] ? 2 : 0;
    if (strlen(target) >= sizeof(dest) || (arguments[1] && arguments[2]) || (arguments[3] && arguments[4])) {
        FreeArgs(parsed);
        return RETURN_ERROR;
    }
    preview = arguments[5] != 0;
    gui = arguments[6] != 0;
    removing = arguments[7] != 0;
    strcpy(dest, target);
    FreeArgs(parsed);
    if (!NameFromLock(GetProgramDir(), source, sizeof(source)) || (!preview && !removing && !ensure_dir(dest)))
        return RETURN_FAIL;
    lock = Lock(dest, ACCESS_READ);
    if (!lock && !preview)
        return RETURN_FAIL;
    i = lock && SameLock(lock, GetProgramDir()) == LOCK_SAME;
    if (lock)
        UnLock(lock);
    if (i) {
        puts("Extract the package into a separate drawer before installing.");
        return RETURN_ERROR;
    }
    if (!preview && !removing && (!path(name, dest, "Rexx") || !ensure_dir(name) ||
        !path(name, dest, "docs") || !ensure_dir(name)))
        return RETURN_FAIL;

    for (i = 0; i < sizeof(binaries) / sizeof(binaries[0]); ++i) {
        plan[planned].name = binaries[i];
        plan[planned].selected = strcmp(binaries[i], "AmiNotisPrefs") && strcmp(binaries[i], "AmiNotisDashboard");
        plan[planned++].executable = 1;
    }
    for (i = 0; i < sizeof(assets) / sizeof(assets[0]); ++i) {
        plan[planned].selected = strcmp(assets[i], "AmiNotisLogo.info") != 0;
        plan[planned++].name = assets[i];
    }
    plan[planned++].name = "AmiNotisPrefs.info";
    plan[planned++].name = "AmiNotisDashboard.info";
    /* Append so existing recovery journals keep their original file indexes. */
    plan[planned].name = "AmiNotisSubscriber";
    plan[planned].executable = 1;
    plan[planned++].selected = 1;
    plan[planned].name = "AmiNotisPrefs";
    plan[planned].drawer = "SYS:Prefs";
    plan[planned].executable = 1;
    plan[planned++].selected = 1;
    prefs_icon = planned;
    plan[planned].drawer = "SYS:Prefs";
    plan[planned++].name = "AmiNotisPrefs.info";
    plan[planned].name = "AmiNotisActionExample";
    plan[planned].executable = 1;
    plan[planned++].selected = 1;
    plan[planned++].name = "AmiNotis.guide";
    plan[planned++].name = "AmiNotis.guide.info";
    plan[planned++].name = "docs/AMIHASS-INSTALLER-LICENSE.txt";
    plan[planned - 1].selected = 1;
    drawer_icon = planned;
    plan[planned].drawer_icon = 1;
    plan[planned++].name = "AmiNotis.info";
    plan[planned].name = "AmiNotisLog";
    plan[planned].executable = 1;
    plan[planned++].selected = 1;
    plan[planned].drawer = "SYS:Utilities";
    plan[planned].name = "AmiNotisDashboard";
    plan[planned].executable = 1;
    plan[planned++].selected = 1;
    dashboard_icon = planned;
    plan[planned].drawer = "SYS:Utilities";
    plan[planned++].name = "AmiNotisDashboard.info";
    plan[planned].drawer = "HELP:";
    plan[planned].name = "AmiNotis.guide";
    plan[planned++].selected = 1;
    help_icon = planned;
    plan[planned].drawer = "HELP:";
    plan[planned++].name = "AmiNotis.guide.info";
    stopped = preview ? 2 : recover(dest, recovery_mode);
    if (stopped != 2)
        return stopped == 1 ? RETURN_OK : RETURN_FAIL;
    if (removing && !preview)
        return uninstall(dest);
    if (!arguments[1] && !arguments[2])
        boot = an_option(AN_BOOT_OPT);
    if (!preview && !ensure_dir("SYS:Prefs"))
        return RETURN_FAIL;
    plan[dashboard_icon].selected = replace_icon("SYS:Utilities/AmiNotisDashboard.info");
    plan[help_icon].selected = replace_icon("HELP:AmiNotis.guide.info");
    plan[prefs_icon].selected = replace_icon("SYS:Prefs/AmiNotisPrefs.info");
    plan[drawer_icon].selected = drawer_icon_path(name, source) && exists(name) &&
                                 drawer_icon_path(name, dest) && !exists(name);

    {
        struct Process *self = (struct Process *)FindTask(NULL);
        APTR saved = self->pr_WindowPtr;
        self->pr_WindowPtr = (APTR)-1;
        old_assign = Lock("AmiNotis:", ACCESS_READ);
        self->pr_WindowPtr = saved;
    }
    old_boot = an_option(AN_BOOT_OPT);
    memset(&journal, 0, sizeof(journal));
    journal.magic = JOURNAL_MAGIC;
    journal.boot = old_boot;
    Forbid();
    journal.running = FindPort(AN_PORT) != NULL;
    Permit();
    if (old_assign && !NameFromLock(old_assign, journal.previous_assign, sizeof(journal.previous_assign))) {
        UnLock(old_assign);
        return RETURN_FAIL;
    }
    if (GetVar("AmiNotis/InstallPath", (STRPTR)journal.previous_path, sizeof(journal.previous_path),
               GVF_GLOBAL_ONLY) < 0)
        journal.previous_path[0] = 0;
    if (!exists("SYS:Prefs/AmiNotisPrefs.info")) {
        if (legacy_drawer(journal.previous_path) &&
            path(name, journal.previous_path, "AmiNotisPrefs.info") && exists(name) &&
            !recognized_file(name, 1))
            plan[prefs_icon].input = journal.previous_path;
        else if (legacy_drawer(dest) && path(name, dest, "AmiNotisPrefs.info") &&
                 exists(name) && !recognized_file(name, 1))
            plan[prefs_icon].input = dest;
    }
    if (preview) {
        if (old_assign)
            UnLock(old_assign);
        return show_preview(dest, boot, gui, journal.previous_path, dashboard_icon, prefs_icon);
    }
    for (i = 0; i < planned; ++i) {
        if (plan[i].selected) {
            journal.selected |= 1UL << i;
            if (plan_target(name, dest, &plan[i]) && exists(name))
                journal.previous |= 1UL << i;
        }
    }
    if (!journal_io(dest, 1)) {
        remove_journal(dest);
        if (old_assign)
            UnLock(old_assign);
        puts("Could not save installer recovery state.");
        return RETURN_FAIL;
    }
    for (i = 0; i < planned; ++i) {
        if (plan[i].selected && !stage_file(source, dest, &plan[i])) {
            if (finish_files(dest, 1))
                remove_journal(dest);
            if (old_assign)
                UnLock(old_assign);
            printf("Could not stage %s. Existing installation was kept.\n", plan[i].name);
            return RETURN_FAIL;
        }
    }
    if (!marker(dest, COMMIT_MARK, 1)) {
        if (finish_files(dest, 1))
            remove_journal(dest);
        if (old_assign)
            UnLock(old_assign);
        return RETURN_FAIL;
    }
    if (!stop_service(&was_running)) {
        if (finish_files(dest, 1))
            remove_journal(dest);
        if (old_assign)
            UnLock(old_assign);
        puts("AmiNotis did not stop. Application files were kept.");
        return RETURN_ERROR;
    }
    for (i = 0; i < planned; ++i)
        if (plan[i].selected && !commit_file(dest, &plan[i]))
            goto rollback;
    lock = Lock(dest, ACCESS_READ);
    if (!lock || !AssignLock("AmiNotis", lock)) {
        if (lock)
            UnLock(lock);
        goto rollback;
    }
    assigned = 1;
    if (!launch_and_probe() || (!was_running && !stop_service(&stopped)))
        goto rollback;
    boot_attempted = 1;
    if (!an_set_boot(boot) || !an_set_text("AmiNotis/InstallPath", dest) ||
        !marker(dest, VERIFIED_MARK, 1))
        goto rollback;
    if (old_assign)
        UnLock(old_assign);
    if (!finish_files(dest, 0)) {
        puts("AmiNotis installed. One or more rollback files could not be removed.");
        return RETURN_WARN;
    }
    clean_legacy_prefs(dest);
    clean_legacy_prefs(journal.previous_path);
    remove_legacy_pair(dest, "SYS:Utilities", "AmiNotisDashboard");
    remove_legacy_pair(dest, "HELP:", "AmiNotis.guide");
    if (path(name, dest, "AmiNotisLogo.info") && recognized_file(name, 1))
        DeleteFile(name);
    remove_journal(dest);
    puts("AmiNotis installed and service probe passed.");
    return RETURN_OK;

rollback:
    stopped = stop_service(&rollback_ok);
    rollback_ok = stopped && finish_files(dest, 1);
    if (!assigned) {
        if (old_assign)
            UnLock(old_assign);
    } else if (old_assign) {
        if (!AssignLock("AmiNotis", old_assign)) {
            UnLock(old_assign);
            rollback_ok = 0;
        }
    } else if (!AssignLock("AmiNotis", 0)) {
        rollback_ok = 0;
    }
    if (boot_attempted && (!an_set_boot(old_boot) ||
        !an_set_text("AmiNotis/InstallPath", journal.previous_path)))
        rollback_ok = 0;
    if (was_running && stopped && !launch_and_probe())
        rollback_ok = 0;
    if (rollback_ok)
        remove_journal(dest);
    puts(rollback_ok ? "Upgrade failed. Previous files and startup settings restored." :
         "Upgrade failed. Rollback incomplete. Keep the .an-prev files for recovery.");
    return RETURN_FAIL;
}

int main(void)
{
    struct MsgPort *guard = CreateMsgPort();
    int result;
    if (!guard)
        return RETURN_FAIL;
    guard->mp_Node.ln_Name = "AMINOTIS.INSTALL";
    Forbid();
    if (FindPort(guard->mp_Node.ln_Name)) {
        Permit();
        DeleteMsgPort(guard);
        puts("Another AmiNotis installer is running.");
        return RETURN_ERROR;
    }
    AddPort(guard);
    Permit();
    result = install();
    RemPort(guard);
    DeleteMsgPort(guard);
    return result;
}
