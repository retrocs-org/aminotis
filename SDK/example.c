#include <stdio.h>
#include <string.h>
#include "aminotis.h"

static struct ANResponse response;

int main(void)
{
    struct ANClient client = {0};
    struct ANRequest request;
    int result;

    an_request(&request, AN_POST);
    strcpy(request.event.app, "MyBackup");
    strcpy(request.event.name, "My Backup");
    strcpy(request.event.source, "Workbench");
    strcpy(request.event.event, "nightly");
    strcpy(request.event.title, "Backup complete");
    strcpy(request.event.body, "12 files copied.");
    result = an_call(&client, &request, &response, 100);
    an_close(&client);
    if (result != AN_OK && result != AN_REPLACED) {
        printf("AmiNotis returned %d\n", result);
        return 10;
    }
    printf("Event %lu, %lu unread\n", response.id, response.status.unread);
    return 0;
}
