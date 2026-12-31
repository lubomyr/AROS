/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.
*/

#include <aros/debug.h>

#include <proto/exec.h>
#include <proto/hostlib.h>

#include "android_audio.h"

#define BOOTSTRAP_SOFILE "libAROSBootstrap.so"
#define LIBC_SOFILE      "libc.so"

/* The same for all Linux targets, except for MIPS, SPARC and PowerPC */
#define HOST_FIONREAD    0x541B

APTR HostLibBase;
static void *libchandle;
static SIPTR (*host_write)(int fd, const void *buf, IPTR count);
static int (*host_ioctl)(int fd, unsigned long request, ...);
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
    if(libchandle) {
        host_write = HostLib_GetPointer(libchandle, "write", NULL);
        host_ioctl = HostLib_GetPointer(libchandle, "ioctl", NULL);
    }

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

LONG ANDROIDA_Pending(void)
{
    int bytes = -1;

    if(!host_ioctl)
        return -1;

    HostLib_Lock();
    if(host_ioctl(AudioPipe, HOST_FIONREAD, &bytes) < 0)
        bytes = -1;
    HostLib_Unlock();

    return bytes;
}
