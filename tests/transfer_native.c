/* Uses the same parser and writer as the Workbench requester. */
#include <stdio.h>
#include <proto/dos.h>
#include "settings.h"

int an_transfer_config_check(const char *path);

int main(void)
{
    int ok;
    if (!an_set_text("AmiNotis/Rules", "Backup * 23\n") ||
        !an_set_text("AmiNotis/AmIRC", "AUTO") ||
        !an_set_text("AmiNotis/AmiRocket", "AMIROCKET.2") ||
        !an_set_text("AmiNotis/Policy", "1 1380 420 15 20"))
        return 20;
    ok = an_transfer_config_check("RAM:AmiNotis-settings-qa.txt");
    DeleteFile("RAM:AmiNotis-settings-qa.txt");
    if (ok == 1)
        puts("PASS readable settings export/import round trip");
    else
        printf("FAIL settings export/import stage %d\n", ok);
    return ok == 1 ? 0 : 20;
}
