/*
    Copyright (C) 1995-2027, The AROS Development Team. All rights reserved.
*/

#include <stdlib.h>
#include <unistd.h>
#include <sys/mman.h>

#include <aros/cpu.h> // for __WORDSIZE

#include "bootstrap.h"

#ifndef MAP_32BIT
#define MAP_32BIT 0
/* Only x86-64 has this flag. On other 64-bit CPUs we have to look for low memory ourselves. */
#if defined(__linux__) && (__WORDSIZE == 64)
#define FIND_LOW_MEMORY
#endif
#endif

#ifdef FIND_LOW_MEMORY
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#define LOWMEM_START 0x10000000UL
#define LOWMEM_END   0x80000000UL
#define LOWMEM_STEP  0x00200000UL
#endif

static void *data = NULL;
static void *code = NULL;
static size_t code_len = 0;

static void *RAM32  = NULL;
static size_t RAM32_len  = 0;

#if (__WORDSIZE == 64)
static void *RAM  = NULL;
static size_t RAM_len  = 0;
#endif

/*
 * Allocate memory for kickstart's .code and .rodata. We allocate it as writable
 * because we will load the kickstart into it. We will enable execution later in SetRO().
 * We have to use mmap() and not posix_memalign() here because posix_memalign()
 * does not pad the allocated memory up to next page boundary. As a result, setting
 * it read-only will affect the whole page, but the page will still have some unallocated
 * space which can be reused by malloc().
 * This causes DisplayError() function to crash on iOS. This also may cause similar effects
 * on other systems.
 */
 
 void *doMMap(void **addr_store, size_t *size_store, size_t len, int prot, int flags)
 {
    /* There's no sense to set MAP_SHARED for ROM */
    void *ret = mmap(NULL, len, prot, flags, -1, 0);

    if (ret == MAP_FAILED)
        ret = NULL;
    else
    {
        if (addr_store)
            *addr_store = ret;
        if (size_store)
            *size_store = len;
    }
    return ret;
 }

/*
 * Host mmap policy. On Apple Silicon / hardened macOS:
 *  - a one-shot RWX anonymous mmap is refused (EACCES) even with the allow-jit /
 *    allow-unsigned-executable-memory entitlements (W^X enforcement), and
 *  - MAP_32BIT fails (ENOMEM) because the low 4GB is unavailable.
 * A 64-bit target needs neither: map the AROS RAM pool RW (early boot executes
 * from the kickstart RO region, mprotect'd RX, not from this pool) and drop
 * MAP_32BIT. SHARED+EXEC anonymous memory is also refused, so use MAP_PRIVATE.
 * (Executing code loaded *into* the pool via LoadSeg needs the W^X-aware path,
 * like the existing iOS handling.)
 */
#if defined(HOST_OS_darwin) || defined(__APPLE__)
#define AROS_RAM_MAPSHARING MAP_PRIVATE
#define AROS_RAM_PROT       (PROT_READ|PROT_WRITE)
#define AROS_MAP_32BIT      0
#else
#define AROS_RAM_MAPSHARING MAP_SHARED
#define AROS_RAM_PROT       (PROT_READ|PROT_WRITE|PROT_EXEC)
#define AROS_MAP_32BIT      MAP_32BIT
#endif

void *AllocateRO(size_t len)
{
    /* There's no sense to set MAP_SHARED for ROM */
    return doMMap(&code, &code_len, len, PROT_READ|PROT_WRITE, MAP_ANON|MAP_PRIVATE|AROS_MAP_32BIT);
}

/*
 * Disable write and enable execution.
 * We actually have to do this in two steps because some systems
 * (Apple iOS) do not allow read-write-execute permissions.
 */
int SetRO(void *addr, size_t len)
{
    return mprotect(addr, len, PROT_READ|PROT_EXEC);
}

/*
 * Allocate kickstart's .data and .bss. Nothing is executed from there, so we
 * don't have to take some special care about it. Simple malloc() is enough here.
 */
void *AllocateRW(size_t len)
{
    data = malloc(len);
    return data;
}

/*
 * These routines allocate memory usable as AROS RAM. This means they
 * need to have full permissions.
 * Yes, iOS will silently mask out PROT_EXEC here. This is bad.
 * Well, iOS will be a little bit special story in InternalLoadSeg()...
 */

#ifdef FIND_LOW_MEMORY
/*
 * Allocate memory below 2GB. AROS can work without it, but it's the only place
 * for things which need MEMF_31BIT, like m68k programs.
 */
static void *AllocateLow(size_t len)
{
    unsigned long addr;

    if (len > LOWMEM_END - LOWMEM_START)
        return NULL;

    for (addr = (LOWMEM_END - len) & ~(LOWMEM_STEP - 1); addr >= LOWMEM_START; addr -= LOWMEM_STEP)
    {
        void *ret = mmap((void *)addr, len, AROS_RAM_PROT, MAP_ANON|AROS_RAM_MAPSHARING|MAP_FIXED_NOREPLACE, -1, 0);

        if (ret == (void *)addr)
            return ret;
        /* Linux older than 4.17 doesn't know the flag and may choose another address */
        if (ret != MAP_FAILED)
            munmap(ret, len);
    }

    return NULL;
}
#endif

/*
 * An Android application has some of its own memory below 2GB, so there can be
 * no room for everything the user wants. Less memory is better than none there.
 */
size_t FindRAM32(size_t len, size_t minimum)
{
#ifdef FIND_LOW_MEMORY
    size_t size;

    for (size = len; size >= minimum; size -= 0x01000000UL)
    {
        void *ret = AllocateLow(size);

        if (ret)
        {
            munmap(ret, size);
            return size;
        }
    }
#endif
    return len;
}

void *AllocateRAM32(size_t len)
{
#ifdef FIND_LOW_MEMORY
    RAM32 = AllocateLow(len);
    if (RAM32)
    {
        RAM32_len = len;
        return RAM32;
    }
#endif
    return doMMap(&RAM32, &RAM32_len, len, AROS_RAM_PROT, MAP_ANON|AROS_RAM_MAPSHARING|AROS_MAP_32BIT);
}

#if (__WORDSIZE == 64)
void *AllocateRAM(size_t len)
{
    return doMMap(&RAM, &RAM_len, len, AROS_RAM_PROT, MAP_ANON|AROS_RAM_MAPSHARING);
}
#endif

void Host_FreeMem(void)
{
    munmap(code, code_len);
    free(data);
#if (__WORDSIZE == 64)
    if (RAM)
        munmap(RAM, RAM_len);
#endif
    munmap(RAM32, RAM32_len);

    free(SystemVersion);
    if (KernelArgs)
        free(KernelArgs);
}
