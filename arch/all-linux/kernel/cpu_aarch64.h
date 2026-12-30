/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Macros to handle unix signals, Linux AArch64 version.
*/

#ifndef _SIGCORE_H
#define _SIGCORE_H

#include <exec/types.h>
#include <aros/aarch64/cpucontext.h>

#ifdef __AROS_EXEC_LIBRARY__

/* regs_t is a black box here */
struct ucontext;
typedef struct ucontext regs_t;

#else

#define SIGCORE_NEED_SA_SIGINFO 1

#include <signal.h>
#include <ucontext.h>

typedef ucontext_t regs_t;

/* name and type of the signal handler */
#define SIGHANDLER      linux_sighandler
typedef void (*SIGHANDLER_T)(int);

/*
 * Android uses x18 as a pointer to the shadow call stack: its libraries keep a
 * copy of return addresses there. In the AROS ABI it's a scratch register, and
 * the bootstrap sets it on every call to a host function (see hostcall.c there).
 * Our part is to tell which stack to use. Every task needs an own one, because
 * it can be preempted inside a host function. So do signal handlers, because
 * they can interrupt it, see SUPERVISOR_ENTER.
 */
#ifdef HOST_OS_android
extern APTR android_TaskShadow;
extern ULONG android_TaskShadowLevel;

/* The task may be inside a host function, exception handler must not reuse its stack */
#define PREPARE_EXCEPTION() (android_TaskShadowLevel++)
#endif

#define GLOBAL_SIGNAL_INIT(sighandler)                                  \
    static void sighandler ## _gate (int sig, siginfo_t *info, void *sc) \
    {                                                                   \
        sighandler(sig, sc);                                            \
    }

/* On AArch64 the signal mask is restored from uc_sigmask */
#define SC_DISABLE(sc)   (sc)->uc_sigmask = KernelBase->kb_PlatformData->sig_int_mask
#ifdef HOST_OS_android
#define SC_ENABLE(sc)    sigemptyset(&(sc)->uc_sigmask)
#else
#define SC_ENABLE(sc)                           \
do {                                            \
    pd->iface->SigEmptySet(&(sc)->uc_sigmask);  \
    AROS_HOST_BARRIER                           \
} while(0)
#endif

#define Xn(sc, n)       ((sc)->uc_mcontext.regs[(n)])
#define FP(sc)          Xn(sc, 29)
#define LR(sc)          Xn(sc, 30)
#define SP(sc)          ((sc)->uc_mcontext.sp)
#define PC(sc)          ((sc)->uc_mcontext.pc)
#define CPSR(sc)        ((sc)->uc_mcontext.pstate)

/* Also makes the shared trap handler dump the fault address and the GPRs */
#define FAULTADDR(sc)   ((sc)->uc_mcontext.fault_address)

/*
 * The FP/SIMD state is one of the tagged records the Linux kernel puts into
 * uc_mcontext.__reserved. The layout is fixed kernel ABI; it is described here
 * because <asm/sigcontext.h> can clash with the libc's own definitions.
 */
#define LINUX_FPSIMD_MAGIC 0x46508001

struct LinuxCtxRecord
{
    unsigned int magic;
    unsigned int size;                  /* Whole record, in bytes */
};

struct LinuxFPSIMDRecord
{
    struct LinuxCtxRecord head;
    unsigned int fpsr;
    unsigned int fpcr;
    __uint128_t  vregs[32];
};

#define AARCH64_FPSTATE_SIZE \
    (sizeof(struct LinuxFPSIMDRecord) - sizeof(struct LinuxCtxRecord))

struct AROSCPUContext;

/* Copy FP/SIMD and SVE state between the signal frame and the task context */
void linux_TransferFPState(struct AROSCPUContext *ctx, regs_t *sc, BOOL save);

/*
 * regs[31], sp and pc follow the same order as x[], fp, lr, sp and pc in struct
 * ExceptionContext. pstate is 64 bits wide on Linux, so it is copied separately
 * in order not to touch Flags.
 */
#define AARCH64_GPREGS_SIZE __builtin_offsetof(struct ExceptionContext, cpsr)

#define SAVEREGS(cc, sc)                                                    \
do {                                                                        \
    CopyMemQuick(&(sc)->uc_mcontext.regs[0], (cc)->regs.x,                  \
                 AARCH64_GPREGS_SIZE);                                      \
    (cc)->regs.cpsr = (ULONG)CPSR(sc);                                      \
    SAVE_SHADOW_STACK(cc);                                                  \
    linux_TransferFPState((cc), (sc), TRUE);                                \
} while(0)

#ifdef HOST_OS_android
#define SAVE_SHADOW_STACK(cc)                                               \
do {                                                                        \
    (cc)->shadowStack = android_TaskShadow;                                 \
    (cc)->shadowLevel = android_TaskShadowLevel;                            \
} while(0)
void android_RestoreShadowStack(struct AROSCPUContext *ctx);
#define RESTORE_SHADOW_STACK(cc) android_RestoreShadowStack(cc)
#else
#define SAVE_SHADOW_STACK(cc)    do { } while(0)
#define RESTORE_SHADOW_STACK(cc) do { } while(0)
#endif

#define RESTOREREGS(cc, sc)                                                 \
do {                                                                        \
    RESTORE_SHADOW_STACK(cc);                                               \
    CopyMemQuick((cc)->regs.x, &(sc)->uc_mcontext.regs[0],                  \
                 AARCH64_GPREGS_SIZE);                                      \
    CPSR(sc) = (cc)->regs.cpsr;                                             \
    linux_TransferFPState((cc), (sc), FALSE);                               \
} while(0)

/* Print signal context. Used in crash handler. */
#define __XR(sc, n) ((unsigned long long)Xn(sc, n))
#define PRINT_SC(sc)                                                        \
    bug ("    X0 =%016llX X1 =%016llX X2 =%016llX X3 =%016llX\n"            \
         "    X4 =%016llX X5 =%016llX X6 =%016llX X7 =%016llX\n"            \
         "    X8 =%016llX X9 =%016llX X10=%016llX X11=%016llX\n"            \
         "    X12=%016llX X13=%016llX X14=%016llX X15=%016llX\n"            \
         "    X16=%016llX X17=%016llX X18=%016llX X19=%016llX\n"            \
         "    X20=%016llX X21=%016llX X22=%016llX X23=%016llX\n"            \
         "    X24=%016llX X25=%016llX X26=%016llX X27=%016llX\n"            \
         "    X28=%016llX FP =%016llX LR =%016llX SP =%016llX\n"            \
         "    PC =%016llX CPSR=%08X\n"                                      \
         , __XR(sc, 0),  __XR(sc, 1),  __XR(sc, 2),  __XR(sc, 3)            \
         , __XR(sc, 4),  __XR(sc, 5),  __XR(sc, 6),  __XR(sc, 7)            \
         , __XR(sc, 8),  __XR(sc, 9),  __XR(sc, 10), __XR(sc, 11)           \
         , __XR(sc, 12), __XR(sc, 13), __XR(sc, 14), __XR(sc, 15)           \
         , __XR(sc, 16), __XR(sc, 17), __XR(sc, 18), __XR(sc, 19)           \
         , __XR(sc, 20), __XR(sc, 21), __XR(sc, 22), __XR(sc, 23)           \
         , __XR(sc, 24), __XR(sc, 25), __XR(sc, 26), __XR(sc, 27)           \
         , __XR(sc, 28), __XR(sc, 29), __XR(sc, 30)                         \
         , (unsigned long long)SP(sc), (unsigned long long)PC(sc)           \
         , (unsigned int)CPSR(sc))

#endif /* __AROS_EXEC_LIBRARY__ */

/* We emulate 6 exceptions of ARM CPU (all but softint) */
#define EXCEPTIONS_COUNT 6

/* fpsr, fpcr and v0-v31. Checked against the real record below. */
#define AARCH64_FPU_AREA_SIZE 528

struct AROSCPUContext
{
    struct ExceptionContext regs;
    int errno_backup;
    ULONG shadowLevel;                  /* These two are used only on Android */
    APTR shadowStack;
    /*
     * regs.fpuContext points here in task contexts (see PREPARE_INITIAL_CONTEXT).
     * It stays NULL in the temporary context of core_TrapHandler(), which
     * leaves the FP state alone.
     */
    unsigned char fpu[AARCH64_FPU_AREA_SIZE] __attribute__((aligned(16)));
    /*
     * Size of the SVE signal frame record saved right behind this structure,
     * 0 if the task had no live SVE state. The space for it is reserved by
     * enlarging kb_ContextSize, see arch/all-unix/kernel/cpu_aarch64.c.
     */
    ULONG sveSize __attribute__((aligned(16)));
};

#define PREPARE_INITIAL_CONTEXT(ctx) ((ctx)->regs.fpuContext = (ctx)->fpu)

#ifndef __AROS_EXEC_LIBRARY__
typedef char __aarch64_fpu_area_fits[(AARCH64_FPU_AREA_SIZE >= (int)AARCH64_FPSTATE_SIZE) ? 1 : -1];
#endif

#endif /* _SIGCORE_H */
