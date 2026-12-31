/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: UNIX-hosted clock and alarm.
*/

#include <aros/debug.h>
#include <exec/execbase.h>
#include <proto/exec.h>
#include <proto/hostlib.h>

#include "timer_intern.h"
#include "timer_macros.h"

#define timeval sys_timeval

#include <signal.h>
#include <sys/time.h>
#include <time.h>

#undef timeval

/* An alarm this close to a deadline will do, in microseconds */
#define ALARM_SLACK 100
#define ALARM_MIN   20

/* The host's monotonic clock, in microseconds. */
UQUAD HostNow(struct TimerBase *TimerBase)
{
    struct timespec ts;

    TimerBase->tb_Platform.clock_gettime(CLOCK_MONOTONIC, &ts);
    AROS_HOST_BARRIER
    return (UQUAD)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
}

/*
 * Advance the clocks by the time that went by on the host. Its monotonic
 * clock also counts the time when AROS was not running. Without
 * clock_gettime() only the periodic tick advances them.
 */
void EClockUpdate(struct TimerBase *TimerBase)
{
    struct PlatformTimer *pt = &TimerBase->tb_Platform;
    struct timeval delta;
    UQUAD now, d;

    if (!pt->clock_gettime || !pt->tb_HostLast)
        return;

    now = HostNow(TimerBase);
    if (now <= pt->tb_HostLast)
        return;
    d = now - pt->tb_HostLast;

    pt->tb_HostLast = now;
    delta.tv_secs  = d / 1000000;
    delta.tv_micro = d % 1000000;
    ADDTIME(&TimerBase->tb_CurrentTime, &delta);
    ADDTIME(&TimerBase->tb_Elapsed, &delta);
    pt->tb_HostElapsed += d;
    TimerBase->tb_ticks_total = pt->tb_HostElapsed / 1000000 * TimerBase->tb_eclock_rate +
                                pt->tb_HostElapsed % 1000000 * TimerBase->tb_eclock_rate / 1000000;
}

void EClockSet(struct TimerBase *TimerBase)
{
    /* The EClock does not depend on the system time */
}

/*
 * SIGALRM comes periodically. Let it come sooner if a precise request ends
 * before the next tick. Call this with interrupts disabled.
 */
void TimerSetAlarm(struct TimerBase *TimerBase)
{
    struct PlatformTimer *pt = &TimerBase->tb_Platform;
    ULONG period = pt->tb_VBlankTime.tv_micro;
    struct timerequest *tr;
    UQUAD now, deadline, ticks;
    struct itimerval interval;

    if (!pt->clock_gettime || !pt->tb_HostLast)
        return;

    TimerClockRead(TimerBase, TRUE, NULL, NULL);
    now = pt->tb_HostLast;
    deadline = pt->tb_NextTick;

    tr = (struct timerequest *)GetHead(&TimerBase->tb_Lists[TL_MICROHZ]);
    if (tr)
    {
        QUAD left = ((QUAD)tr->tr_time.tv_secs - (QUAD)TimerBase->tb_Elapsed.tv_secs) * 1000000 +
                    (QUAD)tr->tr_time.tv_micro - (QUAD)TimerBase->tb_Elapsed.tv_micro;

        if (left < 0)
            left = 0;
        if (now + left < deadline)
            deadline = now + left;
    }
    ticks = TimerEClockDelay(TimerBase, TimerBase->tb_ticks_total, TimerBase->tb_eclock_rate);
    ticks = (ticks * 1000000 + TimerBase->tb_eclock_rate - 1) / TimerBase->tb_eclock_rate;
    if (now + ticks < deadline)
        deadline = now + ticks;

    /* The host repeats the alarm by itself */
    if (pt->tb_Alarm <= now)
        pt->tb_Alarm += ((now - pt->tb_Alarm) / period + 1) * period;
    if (pt->tb_Alarm <= deadline + ALARM_SLACK)
        return;

    if (deadline < now + ALARM_MIN)
        deadline = now + ALARM_MIN;
    pt->tb_Alarm = deadline;
    interval.it_value.tv_sec  = (deadline - now) / 1000000;
    interval.it_value.tv_usec = (deadline - now) % 1000000;
    interval.it_interval.tv_sec  = 0;
    interval.it_interval.tv_usec = period;
    pt->setitimer(ITIMER_REAL, &interval, NULL);
    AROS_HOST_BARRIER
}
