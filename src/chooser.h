#ifndef AMINOTIS_CHOOSER_H
#define AMINOTIS_CHOOSER_H
#include "aminotis.h"
#define AN_CHOICES 8
struct ANChoice {
    char key[32], label[81];
};
int an_fetch_actions(const struct ANEvent *event, const struct ANStatus *status,
                     struct ANChoice *choices);
void an_action_target(struct ANRequest *request, const struct ANEvent *event,
                      const struct ANStatus *status, const char *key);
#endif
