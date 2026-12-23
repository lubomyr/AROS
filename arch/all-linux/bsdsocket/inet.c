/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Internet addresses as numbers and as text.
*/

#include <aros/macros.h>
#include <proto/exec.h>
#include <string.h>

#include "bsdsocket_intern.h"

/* The network part of an address in the order of this machine, by its class */
static ULONG netmask(ULONG a)
{
    return !(a & 0x80000000) ? 0xFF000000 : !(a & 0x40000000) ? 0xFFFF0000 : 0xFFFFFF00;
}

static int netshift(ULONG a)
{
    return !(a & 0x80000000) ? 24 : !(a & 0x40000000) ? 16 : 8;
}

AROS_LH1(char *, Inet_NtoA,
         AROS_LHA(ULONG, in, D0),
         struct bsdsocketBase *, SocketBase, 29, BSDSocket)
{
    AROS_LIBFUNC_INIT
    hs_ntoa(in, SocketBase->ntoa);
    return SocketBase->ntoa;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(ULONG, inet_addr,
         AROS_LHA(const char *, cp, A0),
         struct bsdsocketBase *, SocketBase, 30, BSDSocket)
{
    AROS_LIBFUNC_INIT
    ULONG a;
    return cp && hs_aton(cp, &a) ? a : 0xFFFFFFFF;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(ULONG, Inet_LnaOf,
         AROS_LHA(ULONG, in, D0),
         struct bsdsocketBase *, SocketBase, 31, BSDSocket)
{
    AROS_LIBFUNC_INIT
    ULONG a = AROS_BE2LONG(in);
    return a & ~netmask(a);
    AROS_LIBFUNC_EXIT
}

AROS_LH1(ULONG, Inet_NetOf,
         AROS_LHA(ULONG, in, D0),
         struct bsdsocketBase *, SocketBase, 32, BSDSocket)
{
    AROS_LIBFUNC_INIT
    ULONG a = AROS_BE2LONG(in);
    return (a & netmask(a)) >> netshift(a);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(ULONG, Inet_MakeAddr,
         AROS_LHA(ULONG, net, D0),
         AROS_LHA(ULONG, lna, D1),
         struct bsdsocketBase *, SocketBase, 33, BSDSocket)
{
    AROS_LIBFUNC_INIT
    ULONG a = net < 128 ? (net << 24) | (lna & 0xFFFFFF) :
              net < 65536 ? (net << 16) | (lna & 0xFFFF) :
              net < 16777216 ? (net << 8) | (lna & 0xFF) : net | lna;
    return AROS_LONG2BE(a);
    AROS_LIBFUNC_EXIT
}

/* A network number: unlike in an address, "a.b" is not a.0.0.b */
AROS_LH1(ULONG, inet_network,
         AROS_LHA(const char *, cp, A0),
         struct bsdsocketBase *, SocketBase, 34, BSDSocket)
{
    AROS_LIBFUNC_INIT

    ULONG val = 0, a;
    int dots = 0, i;

    if (!cp || !hs_aton(cp, &a))
        return 0xFFFFFFFF;
    for (i = 0; cp[i]; i++)
        if (cp[i] == '.')
            dots++;
    a = AROS_BE2LONG(a);
    if (!dots)
        return a;
    /* All parts but the last are in place, the last one is at the end */
    for (i = 0; i < dots; i++)
        val = (val << 8) | ((a >> (24 - 8 * i)) & 0xFF);
    a &= 0xFFFFFFFF >> (8 * dots);
    return a > 255 ? 0xFFFFFFFF : (val << 8) | a;

    AROS_LIBFUNC_EXIT
}

AROS_LH2(LONG, inet_aton,
         AROS_LHA(const char *, cp, A0),
         AROS_LHA(ULONG *, addr, A1),
         struct bsdsocketBase *, SocketBase, 99, BSDSocket)
{
    AROS_LIBFUNC_INIT
    ULONG a;
    if (!cp || !hs_aton(cp, &a))
        return 0;
    if (addr)
        *addr = a;
    return 1;
    AROS_LIBFUNC_EXIT
}

AROS_LH4(STRPTR, RS_inet_ntop,
         AROS_LHA(LONG, af, D0),
         AROS_LHA(const void *, src, A0),
         AROS_LHA(char *, dst, A1),
         AROS_LHA(LONG, size, D1),
         struct bsdsocketBase *, SocketBase, 100, BSDSocket)
{
    AROS_LIBFUNC_INIT

    char buf[16];
    ULONG a;

    if (af != AF_INET)
    {
        hs_fail(SocketBase, EAFNOSUPPORT);
        return NULL;
    }
    CopyMem(src, &a, 4);
    hs_ntoa(a, buf);
    if (size < 0 || strlen(buf) >= size)
    {
        hs_fail(SocketBase, ENOSPC);
        return NULL;
    }
    return strcpy(dst, buf);

    AROS_LIBFUNC_EXIT
}

AROS_LH3(LONG, RS_inet_pton,
         AROS_LHA(LONG, af, D0),
         AROS_LHA(const char *, src, A0),
         AROS_LHA(void *, dst, A1),
         struct bsdsocketBase *, SocketBase, 101, BSDSocket)
{
    AROS_LIBFUNC_INIT

    UBYTE part[4];
    int i;

    if (af != AF_INET)
        return hs_fail(SocketBase, EAFNOSUPPORT);

    /* Only a.b.c.d, and only decimal */
    for (i = 0; i < 4; i++)
    {
        int v = 0, digits = 0;

        for (; *src >= '0' && *src <= '9'; src++, digits++)
        {
            if (digits && !v)
                return 0;
            v = v * 10 + *src - '0';
            if (v > 255)
                return 0;
        }
        if (!digits || *src != (i < 3 ? '.' : 0))
            return 0;
        src++;
        part[i] = v;
    }
    CopyMem(part, dst, 4);
    return 1;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, In_LocalAddr,
         AROS_LHA(ULONG, address, D0),
         struct bsdsocketBase *, SocketBase, 102, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return AROS_BE2LONG(address) >> 24 == 127;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, In_CanForward,
         AROS_LHA(ULONG, address, D0),
         struct bsdsocketBase *, SocketBase, 103, BSDSocket)
{
    AROS_LIBFUNC_INIT

    ULONG a = AROS_BE2LONG(address), net = a >> 24;

    return net != 0 && net != 127 && net < 224 && (a >> 16) != 0xA9FE;

    AROS_LIBFUNC_EXIT
}
