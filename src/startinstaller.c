#include <string.h>
#include <stdio.h>
#include <dos/dostags.h>
#include <proto/dos.h>
#include <proto/intuition.h>

static void problem(const char *text)
{
    struct EasyStruct request = {
        sizeof(struct EasyStruct), 0, (CONST_STRPTR)"AmiNotis Installer",
        (CONST_STRPTR)"%s", (CONST_STRPTR)"OK"
    };
    EasyRequest(NULL, &request, NULL, text);
}

static int exists(const char *path)
{
    BPTR lock = Lock((STRPTR)path, ACCESS_READ);
    if (!lock)
        return 0;
    UnLock(lock);
    return 1;
}

int main(void)
{
    static char drawer[512], script[512], escaped[1030], command[1200];
    const char *installer, *p;
    char *out = escaped;
    BPTR current, input, output;
    LONG result;
    if (!NameFromLock(GetProgramDir(), drawer, sizeof(drawer))) {
        problem("Cannot find the package drawer.");
        return RETURN_FAIL;
    }
    strcpy(script, drawer);
    if (!AddPart(script, "Install", sizeof(script)) || !exists(script)) {
        problem("Cannot find the Install script beside this program.");
        return RETURN_FAIL;
    }
    installer = exists("SYS:System/Installer") ? "SYS:System/Installer" : "C:Installer";
    if (!exists(installer)) {
        problem("Install the system Installer in SYS:System or C:. You can also run AmiNotisInstall from Shell.");
        return RETURN_FAIL;
    }
    for (p = script; *p; ++p) {
        if ((unsigned char)*p < 32)
            return RETURN_FAIL;
        if (*p == '"' || *p == '*')
            *out++ = '*';
        *out++ = *p;
    }
    *out = 0;
    sprintf(command, "\"%s\" \"%s\" APPNAME AmiNotis MINUSER NOVICE DEFUSER NOVICE LOGFILE T:AmiNotis-Install.log",
            installer, escaped);
    input = Open("NIL:", MODE_OLDFILE);
    output = Open("NIL:", MODE_NEWFILE);
    current = DupLock(GetProgramDir());
    if (!input || !output || !current) {
        if (input)
            Close(input);
        if (output)
            Close(output);
        if (current)
            UnLock(current);
        return RETURN_FAIL;
    }
    result = SystemTags((STRPTR)command, SYS_Input, input, SYS_Output, output,
                        NP_CurrentDir, current, NP_StackSize, 65536UL, TAG_DONE);
    Close(input);
    Close(output);
    if (result < 0) {
        UnLock(current);
        problem("Could not start the system Installer.");
        return RETURN_FAIL;
    }
    return result;
}
