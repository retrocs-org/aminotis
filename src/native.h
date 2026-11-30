#ifndef AMINOTIS_NATIVE_H
#define AMINOTIS_NATIVE_H
#include <devices/timer.h>

struct ANClock {
    struct MsgPort *port;
    struct timerequest *io;
    int started;
};

int an_clock_open(struct ANClock *clock);
void an_clock_arm(struct ANClock *clock, ULONG seconds, ULONG micros);
void an_clock_close(struct ANClock *clock);
void an_install_assign(void);
int an_launch(const char *program);
int an_presenter_running(void);
void an_stop_presenter(void);
#endif
