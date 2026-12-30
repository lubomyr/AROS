/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Calls from AROS to host functions, AArch64 Android version.
*/

/*
 * On Android x18 points to the shadow call stack, where system libraries keep a
 * copy of their return addresses. In the AROS ABI x18 is an ordinary scratch
 * register, so AROS code leaves garbage there.
 *
 * AROS obtains all host functions from the host interface. We replace each of
 * them with a small stub which loads x18 and jumps to the function. The stub
 * leaves the stack and argument registers alone, so it doesn't need to know
 * the prototype.
 *
 * AROS never relies on x18 after a call, so there's nothing to restore.
 */

#ifdef __aarch64__

#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>

#include "hostcall.h"
#include "../../all-unix/kernel/hostinterface.h"

/* Both numbers are used by the assembler code below */
#define MAX_STUBS   2048
#define MAX_THREADS 32

#define STR_(x) #x
#define STR(x)  STR_(x)

/* In 8-byte entries */
#define SHADOW_STACK_LEN 512

struct ThreadSlot
{
    uintptr_t  tp;          /* Thread pointer, 0 if the slot isn't in use */
    uint64_t  *shadow;
    void    *(*entry)(void *);
    void      *arg;
    int        busy;
};

__attribute__((used, visibility("hidden"))) void *HostCall_Targets[MAX_STUBS];
__attribute__((used, visibility("hidden"))) struct ThreadSlot HostCall_Threads[MAX_THREADS];
__attribute__((used, visibility("hidden"))) uintptr_t HostCall_MainTP;

/* Used until the first task switch */
static uint64_t bootShadowStack[SHADOW_STACK_LEN];

/*
 * Shadow stack for host functions called by AROS thread. The kernel changes it
 * when it switches tasks and enters signal handlers.
 */
void *AROS_ShadowStack = bootShadowStack;

extern char HostCall_Stubs[] __attribute__((visibility("hidden")));
extern void *HostCall_Enter(void *(*func)(void *), void *arg) __attribute__((visibility("hidden")));

_Static_assert(sizeof(struct ThreadSlot) == 40, "Fix the assembler code");

/*
 * Only x9-x17 and flags are changed here. x0-x7 hold arguments, x8 is the
 * address of a returned structure.
 */
asm(
"       .text\n"
"       .balign 16\n"
"       .hidden HostCall_Stubs\n"
"       .globl  HostCall_Stubs\n"
"HostCall_Stubs:\n"
"       .rept   " STR(MAX_STUBS) "\n"
"       adr     x16, .\n"
"       b       1f\n"
"       .endr\n"

/* A stub is as large as a pointer, so its offset is also an offset in the table */
"1:     adrp    x9, HostCall_Stubs\n"
"       add     x9, x9, :lo12:HostCall_Stubs\n"
"       sub     x16, x16, x9\n"
"       adrp    x17, HostCall_Targets\n"
"       add     x17, x17, :lo12:HostCall_Targets\n"
"       ldr     x16, [x17, x16]\n"
"       mrs     x9, tpidr_el0\n"
"       adrp    x17, HostCall_MainTP\n"
"       ldr     x17, [x17, :lo12:HostCall_MainTP]\n"
"       cmp     x9, x17\n"
"       b.ne    2f\n"
"       adrp    x17, :got:AROS_ShadowStack\n"
"       ldr     x17, [x17, :got_lo12:AROS_ShadowStack]\n"
"       ldr     x18, [x17]\n"
"       br      x16\n"

/* Some other thread, started by AROS code using pthread_create() */
"2:     adrp    x17, HostCall_Threads\n"
"       add     x17, x17, :lo12:HostCall_Threads\n"
"       mov     w10, #" STR(MAX_THREADS) "\n"
"3:     ldr     x11, [x17]\n"
"       cmp     x11, x9\n"
"       b.eq    4f\n"
"       add     x17, x17, #40\n"
"       subs    w10, w10, #1\n"
"       b.ne    3b\n"
/* Not ours. This is host code, x18 is already correct. */
"       br      x16\n"
"4:     ldr     x18, [x17, #8]\n"
"       br      x16\n"

/* Call AROS function from host code, which needs x18 to be preserved */
"       .hidden HostCall_Enter\n"
"       .globl  HostCall_Enter\n"
"       .type   HostCall_Enter, %function\n"
"HostCall_Enter:\n"
"       stp     x29, x30, [sp, #-32]!\n"
"       mov     x29, sp\n"
"       str     x18, [sp, #16]\n"
"       mov     x9, x0\n"
"       mov     x0, x1\n"
"       blr     x9\n"
"       ldr     x18, [sp, #16]\n"
"       ldp     x29, x30, [sp], #32\n"
"       ret\n"
);

struct CodeSearch
{
    uintptr_t addr;
    int       found;
};

static int findCode(struct dl_phdr_info *info, size_t size __attribute__((unused)), void *data)
{
    struct CodeSearch *s = data;
    int i;

    for (i = 0; i < info->dlpi_phnum; i++)
    {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];

        if (ph->p_type == PT_LOAD && s->addr - (info->dlpi_addr + ph->p_vaddr) < ph->p_memsz)
        {
            s->found = (ph->p_flags & PF_X) != 0;
            return 1;
        }
    }
    return 0;
}

static void *getStub(void *func)
{
    int i;

    for (i = 0; i < MAX_STUBS; i++)
    {
        if (!HostCall_Targets[i])
            HostCall_Targets[i] = func;
        if (HostCall_Targets[i] == func)
            return HostCall_Stubs + i * sizeof(void *);
    }
    return NULL;
}

static void *threadEntry(void *data)
{
    struct ThreadSlot *slot = data;
    uint64_t shadow[SHADOW_STACK_LEN];
    void *ret;

    slot->shadow = shadow;
    slot->tp = (uintptr_t)__builtin_thread_pointer();

    ret = HostCall_Enter(slot->entry, slot->arg);

    slot->tp = 0;
    __atomic_store_n(&slot->busy, 0, __ATOMIC_RELEASE);
    return ret;
}

static int createThread(pthread_t *thread, const pthread_attr_t *attr, void *(*entry)(void *), void *arg)
{
    int i;

    for (i = 0; i < MAX_THREADS; i++)
    {
        struct ThreadSlot *slot = &HostCall_Threads[i];

        if (!__atomic_exchange_n(&slot->busy, 1, __ATOMIC_ACQUIRE))
        {
            int ret;

            slot->entry = entry;
            slot->arg   = arg;
            ret = pthread_create(thread, attr, threadEntry, slot);
            if (ret)
                __atomic_store_n(&slot->busy, 0, __ATOMIC_RELEASE);
            return ret;
        }
    }
    return EAGAIN;
}

/*
 * Symbols can also be variables, these are returned as they are.
 * Returns NULL if there are no free stubs.
 */
void *HostCall_Wrap(const char *symbol, void *ptr)
{
    struct CodeSearch s = { (uintptr_t)ptr, 0 };

    if (!strcmp(symbol, "pthread_create"))
        return getStub(createThread);

    dl_iterate_phdr(findCode, &s);
    return s.found ? getStub(ptr) : ptr;
}

/* This must be called by the thread which is going to run AROS */
void HostCall_Init(struct HostInterface *iface)
{
    HostCall_MainTP = (uintptr_t)__builtin_thread_pointer();

    iface->hostlib_Open       = getStub(iface->hostlib_Open);
    iface->hostlib_Close      = getStub(iface->hostlib_Close);
    iface->hostlib_GetPointer = getStub(iface->hostlib_GetPointer);
    iface->KPutC              = getStub(iface->KPutC);
    iface->host_GetTime       = getStub(iface->host_GetTime);
}

#endif
