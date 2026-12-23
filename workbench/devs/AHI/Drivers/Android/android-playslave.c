/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <config.h>

#include <devices/ahi.h>
#include <devices/timer.h>
#include <exec/execbase.h>
#include <libraries/ahi_sub.h>
#include <proto/timer.h>

#include "DriverData.h"
#include "library.h"
#include "android-bridge/android_audio.h"

#define dd ((struct AndroidData*) AudioCtrl->ahiac_DriverData)

/* The pipe holds more than 80 ms, so there's enough time to refill it */
#define POLL_DELAY 5000         /* microseconds */
#define MAX_POLLS  400          /* 2 seconds    */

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

void
Slave(struct ExecBase *SysBase)
{
    struct AHIAudioCtrlDrv    *AudioCtrl;
    struct DriverBase         *AHIsubBase;
    struct MsgPort            *timerport;
    struct timerequest        *timereq = NULL;
    struct AndroidAudioPacket *packet;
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

        while(ok && !(SetSignal(0L, 0L) & stop)) {
            // The first one can change ahiac_BuffSamples
            CallHookPkt(AudioCtrl->ahiac_PlayerFunc, AudioCtrl, NULL);
            CallHookPkt(AudioCtrl->ahiac_MixerFunc, AudioCtrl, packet + 1);

            Amplify((WORD *)(packet + 1), AudioCtrl->ahiac_BuffSamples * 2);

            packet->rate   = AudioCtrl->ahiac_MixFreq;
            packet->length = AudioCtrl->ahiac_BuffSamples * 2 * sizeof(WORD);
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
