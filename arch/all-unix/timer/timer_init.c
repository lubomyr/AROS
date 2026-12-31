/*
    Copyright (C) 1995-2014, The AROS Development Team. All rights reserved.
*/

/*
 * UNIX-hosted timer driver.
 * Unix operating systems have only one usable timer, producing SIGALRM.
 * In this implementation we run the timer with a fixed frequency, which
 * is a multiple of VBlank frequency. If the host has clock_gettime(), the clocks
 * are read from it, and TimerSetAlarm() brings the signal forward for requests
 * to UNIT_MICROHZ and the EClock units that end between two ticks.
 */

#include <aros/bootloader.h>
#include <aros/debug.h>
#include <aros/symbolsets.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <hardware/intbits.h>
#include <proto/arossupport.h>
#include <proto/bootloader.h>
#include <proto/exec.h>
#include <proto/hostlib.h>
#include <proto/kernel.h>

#include "timer_intern.h"
#include "timer_macros.h"

#define timeval sys_timeval

#include <signal.h>
#include <sys/time.h>
#include <time.h>
#include <string.h>

#undef timeval

/* Android is not a true Linux ;-) */
#ifdef HOST_OS_android
#undef HOST_OS_linux
#endif

#ifdef HOST_OS_linux
#define LIBC_NAME "libc.so.6"
#endif

#ifdef HOST_OS_darwin
#define LIBC_NAME "libSystem.dylib"
#endif

#ifndef LIBC_NAME
#define LIBC_NAME "libc.so"
#endif

/*
 * In Linux stdlib.h #define's atoi() to something internal, causing link failure
 * because we link our kickstart binaries against AROS libraries, and not against
 * host OS ones.
 * Explicit prototype here avoids this.
 */
int atoi(const char *nptr);

/* The EClock of a PAL Amiga. Without clock_gettime() it counts the ticks. */
#define HOST_ECLOCK 709379

/* Handle the timer signal and drive exec VBlank */
static void TimerTick(struct TimerBase *TimerBase, struct ExecBase *SysBase)
{
    struct PlatformTimer *pt = &TimerBase->tb_Platform;

    if (pt->clock_gettime)
    {
        ULONG period = pt->tb_VBlankTime.tv_micro;

        TimerClockRead(TimerBase, TRUE, NULL, NULL);
        handleMicroHZ(TimerBase, SysBase);

        /* A signal that TimerSetAlarm() asked for may come between ticks */
        if (pt->tb_HostLast + period / 8 < pt->tb_NextTick)
        {
            TimerSetAlarm(TimerBase);
            return;
        }
        pt->tb_NextTick += period;
        if (pt->tb_NextTick <= pt->tb_HostLast)
            pt->tb_NextTick = pt->tb_HostLast + period;
        TimerSetAlarm(TimerBase);
    }
    else
    {
        ADDTIME(&TimerBase->tb_CurrentTime, &pt->tb_VBlankTime);
        ADDTIME(&TimerBase->tb_Elapsed, &pt->tb_VBlankTime);
        TimerBase->tb_ticks_total++;
        handleMicroHZ(TimerBase, SysBase);
    }

    /*
     * With the host clock the time no longer advances in steps that meet a
     * UNIT_VBLANK request's end on a VBlank, so a request checked only on
     * VBlanks waited one more: check them on every tick.
     */
    if (pt->clock_gettime)
        handleVBlank(TimerBase, SysBase);

    /* Now handle VBlank emulation via divisor */
    pt->tb_TimerCount++;
    if (pt->tb_TimerCount == pt->tb_VBlankTicks)
    {
        vblank_Cause(SysBase);
        if (!pt->clock_gettime)
            handleVBlank(TimerBase, SysBase);

        pt->tb_TimerCount = 0;
    }
}

#define KernelBase TimerBase->tb_KernelBase

static int Timer_Init(struct TimerBase *TimerBase)
{
    APTR BootLoaderBase;
    struct itimerval interval;
    ULONG tickrate;
    int ret;

    HostLibBase = OpenResource("hostlib.resource");
    if (!HostLibBase)
        return FALSE;

    TimerBase->tb_Platform.libcHandle = HostLib_Open(LIBC_NAME, NULL);
    if (!TimerBase->tb_Platform.libcHandle)
        return FALSE;

    TimerBase->tb_Platform.setitimer = HostLib_GetPointer(TimerBase->tb_Platform.libcHandle, "setitimer", NULL);
    if (!TimerBase->tb_Platform.setitimer)
        return FALSE;
    /* optional: without it a tick counts as its period */
    TimerBase->tb_Platform.clock_gettime = HostLib_GetPointer(TimerBase->tb_Platform.libcHandle, "clock_gettime", NULL);

    /* Install timer IRQ handler */
    TimerBase->tb_TimerIRQHandle = KrnAddIRQHandler(SIGALRM, TimerTick, TimerBase, SysBase);
    if (!TimerBase->tb_TimerIRQHandle)
        return FALSE;

    /* Our defaults: 50 Hz VBlank and 4x timer rate. 1x gives very poor results. */
    SysBase->VBlankFrequency = 50;
    TimerBase->tb_Platform.tb_VBlankTicks = 4;

    /*
     * Since we are software-driven, we can just ask the user which
     * frequencies he wishes to use.
     */
    BootLoaderBase = OpenResource("bootloader.resource");
    if (BootLoaderBase)
    {
        struct List *args = GetBootInfo(BL_Args);

        if (args)
        {
            struct Node *node;

            for (node = args->lh_Head; node->ln_Succ; node = node->ln_Succ)
            {
                if (strncasecmp(node->ln_Name, "vblank=", 7) == 0)
                    SysBase->VBlankFrequency = atoi(&node->ln_Name[7]);
                else if (strncasecmp(node->ln_Name, "tickrate=", 9) == 0)
                    TimerBase->tb_Platform.tb_VBlankTicks = atoi(&node->ln_Name[9]);
            }
        }
    }

    /* Calculate timer period in us */
    tickrate = SysBase->VBlankFrequency * TimerBase->tb_Platform.tb_VBlankTicks;
    TimerBase->tb_Platform.tb_VBlankTime.tv_secs  = 0;
    TimerBase->tb_Platform.tb_VBlankTime.tv_micro = 1000000 / tickrate;

    /* Set EClock frequency, also in ExecBase public field. */
    TimerBase->tb_eclock_rate = TimerBase->tb_Platform.clock_gettime ? HOST_ECLOCK : tickrate;
    SysBase->ex_EClockFrequency = TimerBase->tb_eclock_rate;
    D(bug("[Timer_Init] Tick rate is %d, EClock is %d Hz\n", tickrate, TimerBase->tb_eclock_rate));

    /* Start up our system timer. */
    if (TimerBase->tb_Platform.clock_gettime)
    {
        UQUAD now = HostNow(TimerBase);

        TimerBase->tb_Platform.tb_NextTick = now + TimerBase->tb_Platform.tb_VBlankTime.tv_micro;
        TimerBase->tb_Platform.tb_Alarm = TimerBase->tb_Platform.tb_NextTick;
        TimerBase->tb_Platform.tb_HostLast = now;
    }
    interval.it_interval.tv_sec  = interval.it_value.tv_sec  = 0;
    interval.it_interval.tv_usec = interval.it_value.tv_usec = TimerBase->tb_Platform.tb_VBlankTime.tv_micro;

    HostLib_Lock();

    ret = TimerBase->tb_Platform.setitimer(ITIMER_REAL, &interval, NULL);
    AROS_HOST_BARRIER

    HostLib_Unlock();

    D(bug("[Timer_Init] setitimer() returned %d\n", ret));
    return !ret;
}

static int Timer_Expunge(struct TimerBase *TimerBase)
{
    if (!HostLibBase)
        return TRUE;

    if (TimerBase->tb_TimerIRQHandle)
        KrnRemIRQHandler(TimerBase->tb_TimerIRQHandle);

    if (TimerBase->tb_Platform.libcHandle)
        HostLib_Close(TimerBase->tb_Platform.libcHandle, NULL);

    return TRUE;
}

ADD2INITLIB(Timer_Init, 0)
ADD2EXPUNGELIB(Timer_Expunge, 0)
