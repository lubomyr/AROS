/*
    Copyright (C) 1995-2026, The AROS Development Team. All rights reserved.

    Desc: Host-signal -> AROS/CPU trap translation table for hosted AArch64.
*/

#include "hostinterface.h"
#include "kernel_base.h"
#include "kernel_debug.h"
#include "kernel_globals.h"
#include "kernel_intern.h"
#include "kernel_unix.h"

#include <signal.h>

/*
 * AArch64 uses the same 6-entry exception model as ARM (see the darwin
 * cpu_aarch64.h, EXCEPTIONS_COUNT == 6). The host (Darwin/Linux) delivers CPU
 * faults as POSIX signals; map each to its exec trap (AmigaTrap) and CPU
 * exception (CPUTrap). All of these signals exist on Darwin; SIGSTKFLT is
 * Linux-only and stays guarded.
 */

struct SignalTranslation const sigs[] = {
    {SIGILL   ,  4,  5},
    {SIGTRAP  ,  9,  5},
    {SIGBUS   ,  2,  1},
    {SIGFPE   , 11,  1},
    {SIGSEGV  ,  2,  1},
#ifdef HOST_OS_linux
    {SIGSTKFLT, 14,  1},
#endif
    {-1       , -1, -1}
};

#if defined(HOST_OS_linux) || defined(HOST_OS_android)
#include <aros/symbolsets.h>
#include <proto/exec.h>

/*
 * Linux signal frame records holding the SVE state. This is fixed kernel ABI,
 * see Documentation/arch/arm64/sve.rst in the Linux source.
 */
#define LINUX_SVE_MAGIC   0x53564501
#define LINUX_EXTRA_MAGIC 0x45585401
#define LINUX_SVE_FLAG_SM 1

#define LINUX_AT_HWCAP    16
#define LINUX_HWCAP_SVE   (1UL << 22)

struct LinuxSVERecord
{
    struct LinuxCtxRecord head;
    UWORD vl;                   /* Vector length in bytes */
    UWORD flags;
    UWORD reserved[2];
    /* Z0-Z31 (vl bytes each), P0-P15 and FFR (vl / 8 bytes each) follow */
};

struct LinuxExtraRecord
{
    struct LinuxCtxRecord head;
    UQUAD data;                 /* Address of more records */
    ULONG size;
    ULONG reserved[3];
};

#define SVE_RECORD_SIZE(vl) \
    ((sizeof(struct LinuxSVERecord) + 32 * (vl) + 17 * ((vl) / 8) + 15) & ~15UL)

static ULONG sveCapacity;

#ifdef HOST_OS_android
/*
 * Only host libraries use shadow stacks, and these grow upwards. One level is
 * 128 nested calls. A task starts with level 0, exception handlers use the rest.
 */
#define SHADOW_LEVEL_SIZE  1024
#define SHADOW_TASK_LEVELS 4
#define SHADOW_STACK_SIZE  (SHADOW_LEVEL_SIZE * SHADOW_TASK_LEVELS)
#define SHADOW_IRQ_LEVELS  16

/* The variable in the bootstrap */
static APTR volatile *hostShadow;

static UBYTE irqShadow[SHADOW_IRQ_LEVELS][SHADOW_LEVEL_SIZE] __attribute__((aligned(16)));
static volatile ULONG irqLevel;

/* These belong to the running task */
APTR android_TaskShadow;
ULONG android_TaskShadowLevel;

/*
 * These two are called with SupervisorCount above zero. Another signal can
 * arrive at any point here, but it will not switch tasks, and its handler sets
 * the same value upon exit.
 */
static void setHostShadow(ULONG level)
{
    ULONG taskLevel = android_TaskShadowLevel;

    if (level)
    {
        if (level > SHADOW_IRQ_LEVELS)
            level = SHADOW_IRQ_LEVELS;
        *hostShadow = irqShadow[level - 1];
        return;
    }
    if (taskLevel >= SHADOW_TASK_LEVELS)
        taskLevel = SHADOW_TASK_LEVELS - 1;
    *hostShadow = (UBYTE *)android_TaskShadow + taskLevel * SHADOW_LEVEL_SIZE;
}

void android_EnterSignal(void)
{
    setHostShadow(++irqLevel);
}

void android_LeaveSignal(void)
{
    setHostShadow(--irqLevel);
}

void android_RestoreShadowStack(struct AROSCPUContext *ctx)
{
    /* A new task. The stack is placed behind the space reserved for SVE state. */
    if (!ctx->shadowStack)
        ctx->shadowStack = (UBYTE *)(ctx + 1) + sveCapacity;

    android_TaskShadow      = ctx->shadowStack;
    android_TaskShadowLevel = ctx->shadowLevel;
}
#endif

/* Reserve space for SVE registers before Exec creates its bootstrap task. */
static int linux_InitFPContext(struct KernelBase *KernelBase)
{
    unsigned long (*getauxval)(unsigned long) = NULL;
    unsigned long hwcap = 0;
    void *libc = HostIFace->hostlib_Open(LIBC_NAME, NULL);

    AROS_HOST_BARRIER
    if (libc)
    {
        getauxval = HostIFace->hostlib_GetPointer(libc, "getauxval", NULL);
        AROS_HOST_BARRIER
        /* Don't read ID registers directly, kernels before 4.11 don't emulate this */
        if (getauxval)
            hwcap = getauxval(LINUX_AT_HWCAP);
        AROS_HOST_BARRIER
        HostIFace->hostlib_Close(libc, NULL);
        AROS_HOST_BARRIER
    }

    if (hwcap & LINUX_HWCAP_SVE)
    {
        register UQUAD vl asm("x0");

        asm volatile(".inst 0x04bf5020" : "=r"(vl));    /* rdvl x0, #1 */
        sveCapacity = SVE_RECORD_SIZE(vl);
        KernelBase->kb_ContextSize = sizeof(struct AROSCPUContext) + sveCapacity;
    }
#ifdef HOST_OS_android
    {
        void *bootstrap = HostIFace->hostlib_Open("libAROSBootstrap.so", NULL);

        if (bootstrap)
            hostShadow = HostIFace->hostlib_GetPointer(bootstrap, "AROS_ShadowStack", NULL);
        if (!hostShadow)
        {
            krnPanic(KernelBase, "The bootstrap is too old");
            return FALSE;
        }
        android_TaskShadow = *hostShadow;
    }
    KernelBase->kb_ContextSize = sizeof(struct AROSCPUContext) + sveCapacity + SHADOW_STACK_SIZE;
#endif
    return TRUE;
}
ADD2INITLIB(linux_InitFPContext, 11);

struct FrameRecords
{
    struct LinuxFPSIMDRecord *fp;
    struct LinuxSVERecord    *sve;
    UBYTE                    *sveTail;  /* What follows the SVE record */
    UBYTE                    *tailEnd;  /* End of its list, after the terminator */
    UBYTE                    *limit;    /* End of the available space */
};

static void linux_ScanRecords(struct FrameRecords *r, UBYTE *p, UBYTE *end)
{
    struct LinuxExtraRecord *extra = NULL;
    BOOL here = FALSE;

    while (p + sizeof(struct LinuxCtxRecord) <= end)
    {
        struct LinuxCtxRecord *rec = (struct LinuxCtxRecord *)p;

        /* A zero magic terminates the list */
        if (rec->magic == 0 || rec->size < sizeof(*rec) || rec->size > end - p)
            break;

        switch (rec->magic)
        {
        case LINUX_FPSIMD_MAGIC:
            r->fp = (struct LinuxFPSIMDRecord *)rec;
            break;
        case LINUX_SVE_MAGIC:
            r->sve = (struct LinuxSVERecord *)rec;
            r->sveTail = p + rec->size;
            here = TRUE;
            break;
        case LINUX_EXTRA_MAGIC:
            extra = (struct LinuxExtraRecord *)rec;
            break;
        }
        p += rec->size;
    }

    if (here)
    {
        r->tailEnd = p + sizeof(struct LinuxCtxRecord);
        r->limit = end;
    }
    /* Long vectors don't fit into the fixed area. The kernel doesn't nest these. */
    if (extra)
        linux_ScanRecords(r, (UBYTE *)(IPTR)extra->data,
                          (UBYTE *)(IPTR)extra->data + extra->size);
}

/*
 * Called from signal handlers. A frame contains either a full SVE record or, if
 * the interrupted code had no live SVE state, only the header of it. The task
 * we switch to may need the other kind.
 * SME (streaming mode and ZA) is not handled.
 */
void linux_TransferFPState(struct AROSCPUContext *ctx, regs_t *sc, BOOL save)
{
    struct FrameRecords r = { NULL, NULL, NULL, NULL, NULL };
    UBYTE *saved = (UBYTE *)(ctx + 1);
    ULONG full, i;

    /* Temporary contexts have no space for the FP state */
    if (!ctx->regs.fpuContext || (!save && !(ctx->regs.Flags & ECF_FPU)))
        return;

    linux_ScanRecords(&r, (UBYTE *)sc->uc_mcontext.__reserved,
        (UBYTE *)sc->uc_mcontext.__reserved + sizeof(sc->uc_mcontext.__reserved));
    if (!r.fp)
        return;

    if (r.sve && (r.sve->flags & LINUX_SVE_FLAG_SM))
        r.sve = NULL;

    if (save)
    {
        CopyMem(&r.fp->fpsr, ctx->regs.fpuContext, AARCH64_FPSTATE_SIZE);
        ctx->regs.Flags |= ECF_FPU;
        ctx->sveSize = 0;
        if (r.sve && r.sve->head.size > sizeof(*r.sve) && r.sve->head.size <= sveCapacity)
        {
            CopyMem(r.sve, saved, r.sve->head.size);
            ctx->sveSize = r.sve->head.size;
        }
        return;
    }

    CopyMem(ctx->regs.fpuContext, &r.fp->fpsr, AARCH64_FPSTATE_SIZE);
    if (!r.sve)
        return;

    full = r.sve->head.size;
    if (ctx->sveSize && full < ctx->sveSize)
    {
        /* Only a header here. Make space by moving the following records up. */
        ULONG delta = ctx->sveSize - full;
        UBYTE *p = r.tailEnd;

        if (r.tailEnd + delta > r.limit)
            return;
        while (p > r.sveTail)
        {
            p--;
            p[delta] = *p;
        }
        full = ctx->sveSize;
    }

    if (ctx->sveSize == full)
        CopyMem(saved, r.sve, full);
    else if (full > sizeof(*r.sve))
    {
        /*
         * The other task's SVE state is in the frame, ours is not live. Clear it.
         * The low 128 bits of Z registers are the V registers. Linux takes them
         * from the FP/SIMD record, but QEMU's user mode emulation from here.
         */
        UBYTE *z = (UBYTE *)(r.sve + 1);

        for (i = 0; i < full - sizeof(*r.sve); i++)
            z[i] = 0;
        for (i = 0; i < 32; i++)
            CopyMem(&r.fp->vregs[i], z + i * r.sve->vl, 16);
    }
}
#endif
