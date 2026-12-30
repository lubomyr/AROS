/* Things declared here do not depend on host OS includes */

struct HostInterface;

extern unsigned int SupervisorCount;
extern struct HostInterface *HostIFace;

unsigned int krnGetPageSize(void *libc);
int core_Start(void *libc);

/* Our own add-ons to KernelBase */
struct UnixKernelBase
{
    struct KernelBase kb;
    unsigned int      SupervisorCount;
};

#define UKB(base) ((struct UnixKernelBase *)base)

/* Signal handlers need own shadow call stack for host functions, see cpu_aarch64.h */
#if defined(HOST_OS_android) && defined(__aarch64__)
void android_EnterSignal(void);
void android_LeaveSignal(void);
#else
#define android_EnterSignal() do { } while(0)
#define android_LeaveSignal() do { } while(0)
#endif

#ifdef AROS_NO_ATOMIC_OPERATIONS

#define SUPERVISOR_ENTER do { UKB(KernelBase)->SupervisorCount++; android_EnterSignal(); } while(0)
#define SUPERVISOR_LEAVE do { android_LeaveSignal(); UKB(KernelBase)->SupervisorCount--; } while(0)

#else

#define SUPERVISOR_ENTER do { AROS_ATOMIC_INC(UKB(KernelBase)->SupervisorCount); android_EnterSignal(); } while(0)
#define SUPERVISOR_LEAVE do { android_LeaveSignal(); AROS_ATOMIC_DEC(UKB(KernelBase)->SupervisorCount); } while(0)

#endif
