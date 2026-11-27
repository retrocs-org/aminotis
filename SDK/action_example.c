/* Runs a small interactive publisher until Ctrl-C. Retry is a demonstration
   job, and Open log prints its in-memory log in the publisher's Shell. */
#include <stdio.h>
#include <string.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "aminotis.h"

static struct ANClient client;
static struct ANResponse reply;
static struct ANStatus session;
static ANNumber tokens[2];
static const char *const keys[] = {"retry", "log"};
static const char *const labels[] = {"Retry", "Open log"};
static ANNumber state = AN_JOB_FAILED;
static const char *log_entry = "Demo backup failed.";

static void event_request(struct ANRequest *request, enum ANOperation op)
{
    an_request(request, op);
    strcpy(request->event.app, "BackupActionDemo");
    strcpy(request->event.source, "Example");
}

static int action_call(enum ANOperation op, unsigned action, struct ANRequest *request)
{
    event_request(request, op);
    an_use_cursor(request, &session);
    request->value = tokens[action];
    strcpy(request->event.action, keys[action]);
    strcpy(request->event.title, labels[action]);
    return an_call(&client, request, &reply, 50);
}

static void card(ANNumber state, ANNumber percent)
{
    struct ANRequest request;
    event_request(&request, AN_POST);
    request.flags = AN_JOB;
    request.value = percent;
    request.event.presentation = state;
    request.event.severity = state == AN_JOB_FAILED ? AN_ERROR : AN_INFO;
    strcpy(request.event.event, "nightly");
    strcpy(request.event.action, "retry");
    strcpy(request.event.item, "nightly");
    strcpy(request.event.title, state == AN_JOB_RUNNING ? "Retrying backup" :
           state == AN_JOB_COMPLETE ? "Backup complete" : "Backup failed");
    strcpy(request.event.body, log_entry);
    if (an_call(&client, &request, &reply, 50) != AN_OK && reply.result != AN_REPLACED)
        puts("Could not publish the demo job.");
}

int main(void)
{
    struct ANRequest request;
    unsigned i, retry_ticks = 0;
    int running = 0;
    puts("Open the demo job's Actions menu in AmiNotis. Ctrl-C quits.");
    while (!(SetSignal(0, 0) & SIGBREAKF_CTRL_C)) {
        for (i = 0; i < 2; ++i) {
            if (!tokens[i]) {
                if (action_call(AN_ACTION_REGISTER, i, &request) != AN_OK)
                    continue;
                session = reply.status;
                tokens[i] = reply.id;
            }
            if (action_call(AN_ACTION_TAKE, i, &request) != AN_OK) {
                tokens[i] = 0;
                continue;
            }
            if (reply.count && !strcmp(reply.page.events[0].item, "nightly")) {
                if (i == 0) {
                    log_entry = "Retry started.";
                    state = AN_JOB_RUNNING;
                    card(state, 35);
                    retry_ticks = 2;
                } else {
                    printf("Backup log: %s\n", log_entry);
                    fflush(stdout);
                }
            }
        }
        if (!tokens[0] || !tokens[1]) {
            running = 0;
        } else if (!running) {
            running = 1;
            card(state, state == AN_JOB_RUNNING ? 35 : state == AN_JOB_COMPLETE ? 100 : AN_JOB_UNKNOWN);
        } else if (retry_ticks && !--retry_ticks) {
            log_entry = "Demo retry succeeded.";
            state = AN_JOB_COMPLETE;
            card(state, 100);
        }
        Delay(50);
    }
    for (i = 0; i < 2; ++i)
        if (tokens[i])
            action_call(AN_ACTION_REMOVE, i, &request);
    an_close(&client);
    return 0;
}
