/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: BeginIO - Start up a timer.device request, UNIX-hosted version.
*/

#include <aros/libcall.h>
#include <devices/timer.h>
#include <proto/exec.h>

#include "timer_intern.h"

/* See rom/timer/beginio.c for documentation */

AROS_LH1(void, BeginIO,
         AROS_LHA(struct timerequest *, timereq, A1),
         struct TimerBase *, TimerBase, 5, Timer)
{
    AROS_LIBFUNC_INIT

    if (common_BeginIO(timereq, TimerBase))
    {
        /* The request is now the first of its queue */
        Disable();
        TimerSetAlarm(TimerBase);
        Enable();
    }

    AROS_LIBFUNC_EXIT
}
