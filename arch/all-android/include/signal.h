/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Signal set functions for host side of AROS modules.
*/

/* bionic's <signal.h> can include itself through other headers */
#ifndef AROS_ANDROID_SIGNAL_H
#define AROS_ANDROID_SIGNAL_H

#include_next <signal.h>

/*
 * AROS code can't be linked against bionic. In old NDKs signal set functions
 * are inlined and AROS relies on that. In current ones they are real functions.
 */
#if defined(__AROS__) && defined(__LP64__)

/* On 64-bit systems sigset_t is always a single 64-bit mask */
#define __AROS_SIGSET(set) (*(unsigned long *)(set))

#define sigemptyset(set)      (__AROS_SIGSET(set) = 0UL, 0)
#define sigfillset(set)       (__AROS_SIGSET(set) = ~0UL, 0)
#define sigaddset(set, sig)   (__AROS_SIGSET(set) |= 1UL << ((sig) - 1), 0)
#define sigdelset(set, sig)   (__AROS_SIGSET(set) &= ~(1UL << ((sig) - 1)), 0)
#define sigismember(set, sig) ((int)((__AROS_SIGSET(set) >> ((sig) - 1)) & 1))

#endif

#endif /* AROS_ANDROID_SIGNAL_H */
