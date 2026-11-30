#include <dos/var.h>
#include <string.h>
#include <exec/io.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include "native.h"
#include "aminotis.h"

struct Device *TimerBase;

int an_clock_open(struct ANClock *clock)
{
    memset(clock, 0, sizeof(*clock));
    clock->port = CreateMsgPort();
    if (clock->port) {
        clock->io = (struct timerequest *)CreateIORequest(clock->port, sizeof(*clock->io));
        if (clock->io && !OpenDevice(TIMERNAME, UNIT_VBLANK, &clock->io->tr_node, 0)) {
            TimerBase = clock->io->tr_node.io_Device;
            return 1;
        }
        if (clock->io)
            DeleteIORequest(&clock->io->tr_node);
        DeleteMsgPort(clock->port);
    }
    return 0;
}

void an_clock_arm(struct ANClock *clock, ULONG seconds, ULONG micros)
{
    clock->io->tr_node.io_Command = TR_ADDREQUEST;
    clock->io->tr_time.tv_secs = seconds;
    clock->io->tr_time.tv_micro = micros;
    clock->started = 1;
    SendIO(&clock->io->tr_node);
}

void an_clock_close(struct ANClock *clock)
{
    if (clock->started) {
        if (!CheckIO(&clock->io->tr_node))
            AbortIO(&clock->io->tr_node);
        WaitIO(&clock->io->tr_node);
    }
    CloseDevice(&clock->io->tr_node);
    DeleteIORequest(&clock->io->tr_node);
    DeleteMsgPort(clock->port);
}

int an_launch(const char *program)
{
    BPTR input, output;
    LONG result;
    input = Open("NIL:", MODE_OLDFILE);
    if (!input)
        return 0;
    output = Open("NIL:", MODE_NEWFILE);
    if (!output) {
        Close(input);
        return 0;
    }
    result = SystemTags((STRPTR)program, SYS_Input, input, SYS_Output, output,
                        SYS_Asynch, TRUE, NP_StackSize, 32768UL, TAG_DONE);
    if (result < 0) {
        Close(input);
        Close(output);
        return 0;
    }
    return 1;
}

int an_presenter_running(void)
{
    int running;
    Forbid();
    running = FindPort(AN_PRESENTER_PORT) != NULL;
    Permit();
    return running;
}

void an_stop_presenter(void)
{
    struct MsgPort *port;
    Forbid();
    port = FindPort(AN_PRESENTER_PORT);
    if (port)
        Signal((struct Task *)port->mp_SigTask, SIGBREAKF_CTRL_C);
    Permit();
}

void an_install_assign(void)
{
    struct Process *process = (struct Process *)FindTask(NULL);
    APTR old = process->pr_WindowPtr;
    BPTR lock, service;
    char installed[512];
    LONG length;
    process->pr_WindowPtr = (APTR)-1;
    lock = Lock("AmiNotis:", ACCESS_READ);
    if (lock) {
        process->pr_WindowPtr = old;
        UnLock(lock);
        return;
    }
    if (GetProgramDir()) {
        service = Lock("PROGDIR:AmiNotisService", ACCESS_READ);
        if (service) {
            UnLock(service);
            lock = DupLock(GetProgramDir());
        }
    }
    if (!lock) {
        length = GetVar("AmiNotis/InstallPath", installed, sizeof(installed), GVF_GLOBAL_ONLY);
        if (length > 0 && length < (LONG)sizeof(installed) - 1)
            lock = Lock(installed, ACCESS_READ);
    }
    process->pr_WindowPtr = old;
    if (lock && !AssignLock("AmiNotis", lock))
        UnLock(lock);
}
