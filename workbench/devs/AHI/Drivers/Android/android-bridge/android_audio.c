/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <aros/debug.h>

#include <proto/exec.h>
#include <proto/hostlib.h>

#include "android_audio.h"

#define BOOTSTRAP_SOFILE "libAROSBootstrap.so"
#define LIBC_SOFILE      "libc.so"

APTR HostLibBase;
static void *libchandle;
static SIPTR (*host_write)(int fd, const void *buf, IPTR count);
static int AudioPipe = -1;

BOOL ANDROIDA_Init(void)
{
    void *bootstrap;
    int *pipe = NULL;

    HostLibBase = OpenResource("hostlib.resource");
    if(!HostLibBase)
        return FALSE;

    /* The pipe is created by the bootstrap */
    bootstrap = HostLib_Open(BOOTSTRAP_SOFILE, NULL);
    if(bootstrap) {
        pipe = HostLib_GetPointer(bootstrap, "AudioPipe", NULL);
        if(pipe)
            AudioPipe = *pipe;
        HostLib_Close(bootstrap, NULL);
    }

    libchandle = HostLib_Open(LIBC_SOFILE, NULL);
    if(libchandle)
        host_write = HostLib_GetPointer(libchandle, "write", NULL);

    D(bug("[Android audio] pipe %d, write() 0x%p\n", AudioPipe, host_write));

    return (AudioPipe != -1) && host_write;
}

VOID ANDROIDA_Cleanup(void)
{
    if(libchandle) {
        HostLib_Close(libchandle, NULL);
        libchandle = NULL;
    }
}

LONG ANDROIDA_Write(APTR buffer, ULONG size)
{
    LONG res;

    HostLib_Lock();
    res = host_write(AudioPipe, buffer, size);
    HostLib_Unlock();

    return res;
}
