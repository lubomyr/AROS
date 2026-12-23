/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Makes headers of the current Android NDK usable with GCC.
*/

/*
 * The NDK supports only clang, and its headers use clang's extensions. The
 * host side of AROS modules is compiled by the AROS compiler, which can be GCC.
 * All bionic headers include <sys/cdefs.h> first, so adjust things here.
 */
#ifndef __clang__

/* These are keywords in clang */
#define _Nonnull
#define _Nullable
#define _Null_unspecified

/* Avoid an overloaded declaration of ioctl() */
#define BIONIC_IOCTL_NO_SIGNEDNESS_OVERLOAD

#endif

#include_next <sys/cdefs.h>

#ifndef __clang__
#undef __BIONIC_AVAILABILITY
#define __BIONIC_AVAILABILITY(...)
/* GCC doesn't allow an attribute before __RENAME() */
#undef __strftimelike
#define __strftimelike(...)
#endif
