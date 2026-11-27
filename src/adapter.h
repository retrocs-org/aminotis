#ifndef AMINOTIS_ADAPTER_H
#define AMINOTIS_ADAPTER_H
#include "store.h"

void an_adapter_report(struct ANResponse *response);
int an_adapter_test(const char *source);
void an_adapter_open(void);
void an_adapter_tick(struct ANStore *store, ULONG now);
void an_adapter_close(void);
ULONG an_adapter_signals(void);
int an_adapter_show(const char *app, const char *source);
int an_adapter_amirc_accept(const char *source);
int an_amirc_port(const char *port);
#endif
