#include <config.h>

#include <proto/exec.h>

#include "library.h"
#include "DriverData.h"
#include "android-bridge/android_audio.h"

/******************************************************************************
** Custom driver init *********************************************************
******************************************************************************/

BOOL
DriverInit(struct DriverBase *AHIsubBase)
{
    struct AndroidBase *AndroidBase = (struct AndroidBase *) AHIsubBase;

    AndroidBase->inuse  = FALSE;
    AndroidBase->broken = FALSE;

    AndroidBase->dosbase = (struct DosLibrary *) OpenLibrary(DOSNAME, 37);

    if(AndroidBase->dosbase == NULL) {
        Req("Unable to open 'dos.library' version 37.\n");
        return FALSE;
    }

    return ANDROIDA_Init();
}


/******************************************************************************
** Custom driver clean-up *****************************************************
******************************************************************************/

VOID
DriverCleanup(struct DriverBase *AHIsubBase)
{
    struct AndroidBase *AndroidBase = (struct AndroidBase *) AHIsubBase;

    ANDROIDA_Cleanup();

    CloseLibrary((struct Library *) DOSBase);
}
