#ifndef AHI_Drivers_Android_DriverData_h
#define AHI_Drivers_Android_DriverData_h

#include <exec/libraries.h>
#include <dos/dos.h>
#include <proto/dos.h>

#include "DriverBase.h"

struct AndroidBase {
    struct DriverBase    driverbase;
    struct DosLibrary   *dosbase;
    BOOL                 inuse;         /* There is only one pipe */
    BOOL                 broken;        /* The application doesn't read the pipe */
};

#define DRIVERBASE_SIZEOF (sizeof (struct AndroidBase))

#define DOSBase (*(struct DosLibrary**) &AndroidBase->dosbase)

struct AndroidData {
    struct DriverData    driverdata;
    BYTE                 mastersignal;
    BYTE                 slavesignal;
    struct Process      *mastertask;
    struct Process      *slavetask;
    struct AndroidBase  *ahisubbase;
    APTR                 packet;        /* Header, followed by the mixing buffer */
};

#endif /* AHI_Drivers_Android_DriverData_h */
