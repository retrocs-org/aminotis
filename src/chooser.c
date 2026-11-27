#include <string.h>
#include "chooser.h"

void an_action_target(struct ANRequest *request, const struct ANEvent *event,
                      const struct ANStatus *status, const char *key)
{
    an_request(request, AN_OPEN_SOURCE);
    request->id = event->id;
    request->epoch = status->epoch;
    request->epoch_fraction = status->epoch_fraction;
    if (key)
        strcpy(request->event.action, key);
}

int an_fetch_actions(const struct ANEvent *event, const struct ANStatus *status,
                     struct ANChoice *choices)
{
    static struct ANResponse response;
    struct ANClient client = {0};
    struct ANRequest request;
    int count = 0;
    unsigned i;
    an_action_target(&request, event, status, NULL);
    request.operation = AN_ACTION_LIST;
    do {
        if (an_call(&client, &request, &response, 25) != AN_OK ||
            response.count > AN_PAGE || response.id > AN_CHOICES ||
            (response.more && response.id <= request.offset)) {
            count = -1;
            break;
        }
        for (i = 0; i < response.count && count < AN_CHOICES; ++i) {
            strcpy(choices[count].key, response.page.events[i].action);
            strcpy(choices[count++].label, response.page.events[i].title);
        }
        request.offset = response.id;
    } while (response.more && count < AN_CHOICES);
    an_close(&client);
    return count;
}
