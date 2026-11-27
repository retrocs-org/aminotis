/* Smoke test the two real applications in an offline guest. */
#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "aminotis.h"

static struct ANClient client;
static struct ANResponse reply;

int main(void)
{
    struct ANRequest request;
    unsigned i, j;
    int irc = 0, rocket = 0, summary = 0;
    for (i = 0; i < 40 && (!irc || !rocket); ++i) {
        Forbid();
        irc = FindPort("AMIRC") != NULL;
        rocket = FindPort("AMIROCKET") != NULL;
        Permit();
        if (!irc || !rocket)
            Delay(25);
    }
    printf("Real ports: AMIRC=%d AMIROCKET=%d\n", irc, rocket);
    if (rocket) {
        for (i = 0; i < 40 && !summary; ++i) {
            an_request(&request, AN_SOURCE_LIST);
            if (an_call(&client, &request, &reply, 50) == AN_OK)
                for (j = 0; j < reply.count; ++j)
                    if (!strcmp(reply.page.sources[j].app, "AmiRocket") &&
                        (reply.page.sources[j].health == AN_ONLINE ||
                         reply.page.sources[j].health == AN_OFFLINE))
                        summary = 1;
            if (!summary)
                Delay(25);
        }
        puts(summary ? "PASS real AmiRocket DOCKSTATUS consumed" : "FAIL real AmiRocket DOCKSTATUS");
    }
    if (irc) {
        an_request(&request, AN_POST);
        strcpy(request.event.app, "AmIRC");
        strcpy(request.event.source, "AMIRC");
        strcpy(request.event.title, "Open-source QA");
        if (an_call(&client, &request, &reply, 50) == AN_OK) {
            an_request(&request, AN_OPEN_SOURCE);
            request.id = reply.id;
            request.epoch = reply.status.epoch;
            request.epoch_fraction = reply.status.epoch_fraction;
            irc = an_call(&client, &request, &reply, 50) == AN_OK;
        } else {
            irc = 0;
        }
        puts(irc ? "PASS real AmIRC accepted as a SHOW destination" : "FAIL real AmIRC SHOW dispatch");
    }
    an_close(&client);
    return irc && rocket && summary ? 0 : 20;
}
