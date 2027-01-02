#include <config.h>

#include <devices/ahi.h>
#include <dos/dostags.h>
#include <exec/memory.h>
#include <libraries/ahi_sub.h>
#include <proto/ahi_sub.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "library.h"
#include "DriverData.h"
#include "android-bridge/android_audio.h"

#define dd ((struct AndroidData*) AudioCtrl->ahiac_DriverData)

void
SlaveEntry(void);

#ifdef PROCGW
PROCGW(static, void,  slaveentry, SlaveEntry);
#else
#define slaveentry SlaveEntry
#endif

/* Android accepts any of these and resamples if needed */
static const LONG frequencies[] = {
    8000,
    11025,
    16000,
    22050,
    32000,
    44100,
    48000
};

#define FREQUENCIES (sizeof frequencies / sizeof frequencies[ 0 ])

static LONG
FrequencyIndex(LONG freq)
{
    LONG i;

    for(i = 0; i < FREQUENCIES - 1; i++) {
        // Is it closer to this one than to the next one?
        if(freq - frequencies[ i ] < frequencies[ i + 1 ] - freq)
            break;
    }

    return i;
}

/******************************************************************************
** AHIsub_AllocAudio **********************************************************
******************************************************************************/

ULONG
_AHIsub_AllocAudio(struct TagItem         *taglist,
                   struct AHIAudioCtrlDrv *AudioCtrl,
                   struct DriverBase      *AHIsubBase)
{
    struct AndroidBase *AndroidBase = (struct AndroidBase *) AHIsubBase;
    BOOL busy;

    // AHIsub_FreeAudio() is called even if we fail
    AudioCtrl->ahiac_DriverData = NULL;

    Forbid();
    busy = AndroidBase->inuse || AndroidBase->broken;
    if(!busy)
        AndroidBase->inuse = TRUE;
    Permit();

    if(busy)
        return AHISF_ERROR;

    AudioCtrl->ahiac_DriverData = AllocVec(sizeof(struct AndroidData),
                                           MEMF_CLEAR | MEMF_PUBLIC);

    if(dd == NULL) {
        AndroidBase->inuse = FALSE;
        return AHISF_ERROR;
    }

    dd->slavesignal  = -1;
    dd->mastersignal = AllocSignal(-1);
    dd->mastertask   = (struct Process *) FindTask(NULL);
    dd->ahisubbase   = AndroidBase;

    if(dd->mastersignal == -1)
        return AHISF_ERROR;

    AudioCtrl->ahiac_MixFreq =
        frequencies[ FrequencyIndex(AudioCtrl->ahiac_MixFreq) ];

    return (AHISF_KNOWHIFI | AHISF_KNOWSTEREO | AHISF_MIXING | AHISF_TIMING);
}


/******************************************************************************
** AHIsub_FreeAudio ***********************************************************
******************************************************************************/

void
_AHIsub_FreeAudio(struct AHIAudioCtrlDrv *AudioCtrl,
                  struct DriverBase      *AHIsubBase)
{
    if(AudioCtrl->ahiac_DriverData != NULL) {
        dd->ahisubbase->inuse = FALSE;
        FreeSignal(dd->mastersignal);
        FreeVec(AudioCtrl->ahiac_DriverData);
        AudioCtrl->ahiac_DriverData = NULL;
    }
}


/******************************************************************************
** AHIsub_Disable *************************************************************
******************************************************************************/

void
_AHIsub_Disable(struct AHIAudioCtrlDrv *AudioCtrl,
                struct DriverBase      *AHIsubBase)
{
    // V6 drivers do not have to preserve all registers

    Forbid();
}


/******************************************************************************
** AHIsub_Enable **************************************************************
******************************************************************************/

void
_AHIsub_Enable(struct AHIAudioCtrlDrv *AudioCtrl,
               struct DriverBase      *AHIsubBase)
{
    // V6 drivers do not have to preserve all registers

    Permit();
}


/******************************************************************************
** AHIsub_Start ***************************************************************
******************************************************************************/

ULONG
_AHIsub_Start(ULONG                   flags,
              struct AHIAudioCtrlDrv *AudioCtrl,
              struct DriverBase      *AHIsubBase)
{
    struct AndroidBase *AndroidBase = (struct AndroidBase *) AHIsubBase;

    AHIsub_Stop(flags, AudioCtrl);

    if(flags & AHISF_PLAY) {
        struct TagItem proctags[] = {
            { NP_Entry,     (IPTR) &slaveentry },
            { NP_Name,      (IPTR) LibName     },
            { NP_Priority,  127                },
            { TAG_DONE,     0                  }
        };

        dd->packet = AllocVec(sizeof(struct AndroidAudioPacket) + AudioCtrl->ahiac_BuffSize,
                              MEMF_ANY | MEMF_PUBLIC);

        if(dd->packet == NULL) return AHIE_NOMEM;

        Forbid();

        dd->slavetask = CreateNewProc(proctags);

        if(dd->slavetask != NULL) {
            dd->slavetask->pr_Task.tc_UserData = AudioCtrl;
        }

        Permit();

        if(dd->slavetask != NULL) {
            Wait(1L << dd->mastersignal);    // Wait for slave to come alive

            if(dd->slavetask == NULL) {      // Is slave alive or dead?
                return AHIE_UNKNOWN;
            }
        } else {
            return AHIE_NOMEM;
        }
    }

    if(flags & AHISF_RECORD) {
        return AHIE_UNKNOWN;
    }

    return AHIE_OK;
}


/******************************************************************************
** AHIsub_Update **************************************************************
******************************************************************************/

void
_AHIsub_Update(ULONG                   flags,
               struct AHIAudioCtrlDrv *AudioCtrl,
               struct DriverBase      *AHIsubBase)
{
    // Empty function
}


/******************************************************************************
** AHIsub_Stop ****************************************************************
******************************************************************************/

void
_AHIsub_Stop(ULONG                   flags,
             struct AHIAudioCtrlDrv *AudioCtrl,
             struct DriverBase      *AHIsubBase)
{
    if(flags & AHISF_PLAY) {
        if(dd->slavetask != NULL) {
            if(dd->slavesignal != -1) {
                Signal((struct Task *) dd->slavetask,
                       1L << dd->slavesignal);          // Kill him!
            }

            Wait(1L << dd->mastersignal);              // Wait for slave to die
        }

        FreeVec(dd->packet);
        dd->packet = NULL;
    }
}


/******************************************************************************
** AHIsub_GetAttr *************************************************************
******************************************************************************/

IPTR
_AHIsub_GetAttr(ULONG                   attribute,
                LONG                    argument,
                IPTR                    def,
                struct TagItem         *taglist,
                struct AHIAudioCtrlDrv *AudioCtrl,
                struct DriverBase      *AHIsubBase)
{
    switch(attribute) {
    case AHIDB_Bits:
        return 16;

    case AHIDB_Frequencies:
        return FREQUENCIES;

    case AHIDB_Frequency: // Index->Frequency
        return (LONG) frequencies[ argument ];

    case AHIDB_Index: // Frequency->Index
        return FrequencyIndex(argument);

    case AHIDB_Author:
        return (IPTR) "The AROS Dev Team";

    case AHIDB_Copyright:
        return (IPTR) "APL";

    case AHIDB_Version:
        return (IPTR) LibIDString;

    case AHIDB_Record:
        return FALSE;

    case AHIDB_Realtime:
        return TRUE;

    case AHIDB_Outputs:
        return 1;

    case AHIDB_Output:
        return (IPTR) "Android";    // We have only one "output"!

    default:
        return def;
    }
}


/******************************************************************************
** AHIsub_HardwareControl *****************************************************
******************************************************************************/

ULONG
_AHIsub_HardwareControl(ULONG                   attribute,
                        LONG                    argument,
                        struct AHIAudioCtrlDrv *AudioCtrl,
                        struct DriverBase      *AHIsubBase)
{
    // Volume is controlled by Android
    return 0;
}
