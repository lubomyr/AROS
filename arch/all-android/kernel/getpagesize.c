/*
    Copyright (C) 2011, The AROS Development Team. All rights reserved.

    Desc: Query Android host OS for memory page size
*/

#include <aros/cpu.h>

#include "hostinterface.h"
#include "kernel_base.h"
#include "kernel_debug.h"
#include "kernel_unix.h"

unsigned int krnGetPageSize(void *hostlib)
{
#if (__WORDSIZE == 64)
    /* 64-bit bionic has only the function. The size can be 4 KB or 16 KB. */
    int (*getpagesize)(void);
    char *errstr;

    getpagesize = HostIFace->hostlib_GetPointer(hostlib, "getpagesize", &errstr);

    if (!getpagesize)
    {
        krnPanic(NULL, "Failed to obtain memory page size\n"
                       "%s", errstr);
        return 0;
    }

    return getpagesize();
#else
    unsigned int *__page_size;
    char *errstr;

    __page_size = HostIFace->hostlib_GetPointer(hostlib, "__page_size", &errstr);

    if (!__page_size)
    {
        krnPanic(NULL, "Failed to obtain memory page size\n"
                       "%s", errstr);
        return 0;
    }

    return *__page_size;
#endif
}
