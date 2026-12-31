/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <config.h>

#include <devices/ahi.h>
#include <devices/timer.h>
#include <exec/execbase.h>
#include <libraries/ahi_sub.h>
#include <proto/timer.h>

#include <string.h>

#include "DriverData.h"
#include "library.h"
#include "android-bridge/android_audio.h"

#define dd ((struct AndroidData*) AudioCtrl->ahiac_DriverData)

/* The pipe holds more than 80 ms, so there's enough time to refill it */
#define POLL_DELAY 5000         /* microseconds */
#define MAX_POLLS  400          /* 2 seconds    */

/*
 * Android takes the sound from the pipe in bursts: AudioTrack wakes the application up
 * when about a half of its buffer is free, that can be 80 ms and more. If we mixed at
 * that pace, we would ask for several buffers in a row and then for none. Programs that
 * send short sounds in time, first of all audio.device, can't supply them. So we mix one
 * buffer per its duration, and what is in the pipe covers the bursts.
 *
 * The least amount of data in the pipe during a window tells if we are too fast or slow
 * for Android's clock.
 */
#define PREFILL_US 280000       /* AudioTrack's buffer, one burst and the reserve    */
#define RESERVE_US 40000        /* should always remain in the pipe                  */
#define SLACK_US   60000        /* more than that above the reserve is only a delay  */
#define WINDOW_US  400000
#define MAX_ADJUST 50           /* 1/50 of the duration                              */

struct Pace {
    struct timeval next;        /* when to mix the next buffer      */
    ULONG          elapsed;     /* duration of the current window   */
    LONG           least;       /* in the pipe during it, in us     */
    LONG           adjust;      /* for one second of sound, in us   */
    BOOL           running;
};

/******************************************************************************
** The slave process **********************************************************
******************************************************************************/

#undef SysBase

void Slave(struct ExecBase *SysBase);

#include <aros/asmcall.h>

AROS_UFH3(LONG, SlaveEntry,
          AROS_UFHA(STRPTR, argPtr, A0),
          AROS_UFHA(ULONG, argSize, D0),
          AROS_UFHA(struct ExecBase *, SysBase, A6))
{
    AROS_USERFUNC_INIT
    Slave(SysBase);
    return 0;
    AROS_USERFUNC_EXIT
}

/* A packet has to be written completely, otherwise the other side loses synchronization */
static BOOL
SendPacket(APTR packet, ULONG size, struct timerequest *timereq, struct ExecBase *SysBase)
{
    UBYTE *ptr = packet;
    ULONG  polls = 0;

    while(size > 0) {
        LONG written = ANDROIDA_Write(ptr, size);

        if(written > 0) {
            ptr  += written;
            size -= written;
            polls = 0;
        } else {
            if(++polls > MAX_POLLS)
                return FALSE;

            // The pipe is full. This is what sets our pace.
            timereq->tr_node.io_Command = TR_ADDREQUEST;
            timereq->tr_time.tv_secs    = 0;
            timereq->tr_time.tv_micro   = POLL_DELAY;
            DoIO((struct IORequest *) timereq);
        }
    }

    return TRUE;
}

/*
 * Make 100% volume here equal to 100% volume of other applications. This compensates
 * for (volume >> 1) in _AHI_SetVol(). Loud channels can add up to more than that.
 */
static void
Amplify(WORD *samples, ULONG count)
{
    while(count--) {
        LONG s = *samples * 2;

        if(s > 32767)
            s = 32767;
        else if(s < -32768)
            s = -32768;
        *samples++ = s;
    }
}

static BOOL
SendSilence(struct AndroidAudioPacket *packet, ULONG us, struct timerequest *timereq, struct ExecBase *SysBase)
{
    ULONG left = us / 1000 * packet->rate / 1000 * 2 * sizeof(WORD);
    ULONG size = packet->length;
    BOOL  ok   = TRUE;

    memset(packet + 1, 0, size);
    while(ok && left > 0) {
        packet->length = (left < size) ? left : size;
        left -= packet->length;
        ok = SendPacket(packet, sizeof(*packet) + packet->length, timereq, SysBase);
    }
    packet->length = size;

    return ok;
}

/* Wait until it's time to mix the next buffer. The packet's header describes it. */
static BOOL
KeepPace(struct Pace *pace, struct AndroidAudioPacket *packet, struct timerequest *timereq, struct ExecBase *SysBase)
{
    struct Device *TimerBase = timereq->tr_node.io_Device;
    ULONG          bytes     = packet->rate * 2 * sizeof(WORD); /* per second */
    ULONG          duration  = (UQUAD)packet->length * 1000000 / bytes;
    LONG           pending   = ANDROIDA_Pending();
    struct timeval now, step;

    /* Then only the full pipe sets our pace */
    if(pending < 0)
        return TRUE;

    GetUpTime(&now);

    if(!pace->running) {
        pace->running = TRUE;
        pace->next    = now;
        pace->elapsed = 0;
        pace->least   = 0x7FFFFFFF;
        pace->adjust  = 0;
        if(!SendSilence(packet, PREFILL_US, timereq, SysBase))
            return FALSE;
    } else {
        pending = (UQUAD)pending * 1000000 / bytes;
        if(pending < pace->least)
            pace->least = pending;
        pace->elapsed += duration;

        if(pace->elapsed >= WINDOW_US) {
            LONG error = 0;

            if(pace->least < RESERVE_US)
                error = pace->least - RESERVE_US;
            else if(pace->least > RESERVE_US + SLACK_US)
                error = pace->least - RESERVE_US - SLACK_US;

            /* Android has played everything we had. A pause is there already, use it. */
            if(pace->least == 0) {
                if(!SendSilence(packet, RESERVE_US, timereq, SysBase))
                    return FALSE;
                error = 0;
            }

            pace->adjust = error;
            if(pace->adjust > 1000000 / MAX_ADJUST)
                pace->adjust = 1000000 / MAX_ADJUST;
            else if(pace->adjust < -1000000 / MAX_ADJUST)
                pace->adjust = -1000000 / MAX_ADJUST;
            pace->elapsed = 0;
            pace->least   = 0x7FFFFFFF;
        }
    }

    step.tv_secs  = 0;
    step.tv_micro = duration + (LONG)(duration / 1000) * pace->adjust / 1000;
    while(step.tv_micro >= 1000000) {
        step.tv_secs++;
        step.tv_micro -= 1000000;
    }
    AddTime(&pace->next, &step);

    step = pace->next;
    if(CmpTime(&step, &now) < 0) {
        /* step is later than now */
        SubTime(&step, &now);
        timereq->tr_node.io_Command = TR_ADDREQUEST;
        timereq->tr_time            = step;
        DoIO((struct IORequest *) timereq);
    } else {
        SubTime(&now, &step);
        /* Too late to make up for it, the pipe tells how much is missing */
        if(now.tv_secs > 0 || now.tv_micro > RESERVE_US)
            GetUpTime(&pace->next);
    }

    return TRUE;
}

void
Slave(struct ExecBase *SysBase)
{
    struct AHIAudioCtrlDrv    *AudioCtrl;
    struct DriverBase         *AHIsubBase;
    struct MsgPort            *timerport;
    struct timerequest        *timereq = NULL;
    struct AndroidAudioPacket *packet;
    struct Pace                pace;
    BOOL                       timer = FALSE;

    AudioCtrl  = (struct AHIAudioCtrlDrv *) FindTask(NULL)->tc_UserData;
    AHIsubBase = (struct DriverBase *) dd->ahisubbase;

    dd->slavesignal = AllocSignal(-1);

    timerport = CreateMsgPort();
    if(timerport != NULL)
        timereq = (struct timerequest *) CreateIORequest(timerport, sizeof(struct timerequest));
    if(timereq != NULL)
        timer = !OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest *) timereq, 0);

    if(dd->slavesignal != -1 && timer) {
        ULONG stop = SIGBREAKF_CTRL_C | (1UL << dd->slavesignal);
        BOOL  ok   = TRUE;

        // Everything set up. Tell Master we're alive and healthy.
        Signal((struct Task *) dd->mastertask, 1L << dd->mastersignal);

        packet = dd->packet;
        pace.running = FALSE;

        while(ok && !(SetSignal(0L, 0L) & stop)) {
            // The first one can change ahiac_BuffSamples
            CallHookPkt(AudioCtrl->ahiac_PlayerFunc, AudioCtrl, NULL);

            packet->rate   = AudioCtrl->ahiac_MixFreq;
            packet->length = AudioCtrl->ahiac_BuffSamples * 2 * sizeof(WORD);
            if(!KeepPace(&pace, packet, timereq, SysBase)) {
                ok = FALSE;
                break;
            }

            CallHookPkt(AudioCtrl->ahiac_MixerFunc, AudioCtrl, packet + 1);

            Amplify((WORD *)(packet + 1), AudioCtrl->ahiac_BuffSamples * 2);

            ok = SendPacket(packet, sizeof(*packet) + packet->length, timereq, SysBase);
        }

        if(ok) {
            // Let Android turn the sound off
            packet->rate   = 0;
            packet->length = 0;
            ok = SendPacket(packet, sizeof(*packet), timereq, SysBase);
        }

        if(!ok) {
            dd->ahisubbase->broken = TRUE;
            // The controller still owns the buffers and stop handshake
            Wait(stop);
        }
    }

    if(timer)
        CloseDevice((struct IORequest *) timereq);
    DeleteIORequest((struct IORequest *) timereq);
    DeleteMsgPort(timerport);

    FreeSignal(dd->slavesignal);
    dd->slavesignal = -1;

    Forbid();

    // Tell the Master we're dying

    Signal((struct Task *) dd->mastertask, 1L << dd->mastersignal);

    dd->slavetask = NULL;

    // Multitaking will resume when we are dead.
}
