/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: CacheClearE() - Clear the caches with extended control, AArch64 Linux-hosted.
*/

#include <exec/execbase.h>
#include <exec/types.h>
#include <aros/libcall.h>
#include <proto/exec.h>

/* See rom/exec/cachecleare.c for documentation */

/*
 * Linux lets user mode run the cache maintenance instructions below, and has no
 * cacheflush system call on AArch64.
 */
AROS_LH3(void, CacheClearE,
    AROS_LHA(APTR, address, A0),
    AROS_LHA(IPTR, length, D0),
    AROS_LHA(ULONG, caches, D1),
    struct ExecBase *, SysBase, 107, Exec)
{
    AROS_LIBFUNC_INIT

    IPTR start = (IPTR)address, end = start + length, p;
    UQUAD ctr;
    IPTR dline, iline;

    /*
     * Only making new code visible needs work here. The whole address space
     * (length of -1) can't be walked by address, there's no way to do it from
     * user mode.
     */
    if (!(caches & CACRF_ClearI) || length == 0 ||
        (ULONG)length == (ULONG)-1 || end < start)
        return;

    asm volatile("mrs %0, ctr_el0" : "=r"(ctr));
    dline = (IPTR)4 << ((ctr >> 16) & 15);
    iline = (IPTR)4 << (ctr & 15);

    for (p = start & ~(dline - 1); p < end; p += dline)
        asm volatile("dc cvau, %0" : : "r"(p) : "memory");
    asm volatile("dsb ish" : : : "memory");

    for (p = start & ~(iline - 1); p < end; p += iline)
        asm volatile("ic ivau, %0" : : "r"(p) : "memory");
    asm volatile("dsb ish\n\tisb" : : : "memory");

    AROS_LIBFUNC_EXIT
} /* CacheClearE */
