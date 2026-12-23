/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Functions of the Roadshow interface that are the host's business.

    They fail in the way each of them is documented to. The arguments are left
    out, as none of them is looked at.
*/

#include "bsdsocket_intern.h"

#define FAIL(name, lvo)                                             \
AROS_LH0(LONG, name, struct bsdsocketBase *, SocketBase, lvo, BSDSocket) \
{                                                                   \
    AROS_LIBFUNC_INIT                                               \
    return hs_fail(SocketBase, EOPNOTSUPP);                         \
    AROS_LIBFUNC_EXIT                                               \
}

#define NOTHING(name, lvo)                                          \
AROS_LH0(APTR, name, struct bsdsocketBase *, SocketBase, lvo, BSDSocket) \
{                                                                   \
    AROS_LIBFUNC_INIT                                               \
    hs_fail(SocketBase, EOPNOTSUPP);                                \
    return NULL;                                                    \
    AROS_LIBFUNC_EXIT                                               \
}

#define EMPTY(name, lvo)                                            \
AROS_LH0(void, name, struct bsdsocketBase *, SocketBase, lvo, BSDSocket) \
{                                                                   \
    AROS_LIBFUNC_INIT                                               \
    AROS_LIBFUNC_EXIT                                               \
}

FAIL(bpf_open, 61)
FAIL(bpf_close, 62)
FAIL(bpf_read, 63)
FAIL(bpf_write, 64)
FAIL(bpf_set_notify_mask, 65)
FAIL(bpf_set_interrupt_mask, 66)
FAIL(bpf_ioctl, 67)
FAIL(bpf_data_waiting, 68)
FAIL(AddRouteTagList, 69)
FAIL(DeleteRouteTagList, 70)
FAIL(ChangeRouteTagList, 71)
EMPTY(FreeRouteInfo, 72)
NOTHING(GetRouteInfo, 73)
FAIL(AddInterfaceTagList, 74)
FAIL(ConfigureInterfaceTagList, 75)
EMPTY(ReleaseInterfaceList, 76)
NOTHING(ObtainInterfaceList, 77)
FAIL(QueryInterfaceTagList, 78)
FAIL(CreateAddrAllocMessageA, 79)
EMPTY(DeleteAddrAllocMessage, 80)
EMPTY(BeginInterfaceConfig, 81)
EMPTY(AbortInterfaceConfig, 82)
FAIL(AddNetMonitorHookTagList, 83)
EMPTY(RemoveNetMonitorHook, 84)
FAIL(GetNetworkStatistics, 85)
FAIL(AddDomainNameServer, 86)
FAIL(RemoveDomainNameServer, 87)
EMPTY(ReleaseDomainNameServerList, 88)
NOTHING(ObtainDomainNameServerList, 89)
EMPTY(setnetent, 90)
EMPTY(endnetent, 91)
NOTHING(getnetent, 92)
NOTHING(mbuf_copym, 104)
FAIL(mbuf_copydata, 105)
FAIL(mbuf_copyback, 106)
NOTHING(mbuf_free, 107)
EMPTY(mbuf_freem, 108)
NOTHING(mbuf_get, 109)
NOTHING(mbuf_gethdr, 110)
NOTHING(mbuf_prepend, 111)
FAIL(mbuf_adj, 112)
FAIL(mbuf_cat, 113)
NOTHING(mbuf_pullup, 114)
FAIL(ObtainServerSocket, 116)
EMPTY(SetDefaultDomainName, 118)
NOTHING(ObtainRoadshowData, 119)
EMPTY(ReleaseRoadshowData, 120)
FAIL(RemoveInterface, 122)
FAIL(ipf_open, 128)
FAIL(ipf_close, 129)
FAIL(ipf_read, 130)
FAIL(ipf_write, 131)
FAIL(ipf_ioctl, 132)
FAIL(ipf_set_notify_mask, 133)
FAIL(ipf_set_interrupt_mask, 134)

/* These two return a boolean */
AROS_LH0(LONG, ProcessIsServer, struct bsdsocketBase *, SocketBase, 115, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return FALSE;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(LONG, ChangeRoadshowData, struct bsdsocketBase *, SocketBase, 121, BSDSocket)
{
    AROS_LIBFUNC_INIT
    hs_fail(SocketBase, EOPNOTSUPP);
    return FALSE;
    AROS_LIBFUNC_EXIT
}

AROS_LH2(LONG, GetDefaultDomainName,
         AROS_LHA(STRPTR, buffer, A0),
         AROS_LHA(LONG, size, D0),
         struct bsdsocketBase *, SocketBase, 117, BSDSocket)
{
    AROS_LIBFUNC_INIT
    if (buffer && size > 0)
        buffer[0] = 0;
    return FALSE;
    AROS_LIBFUNC_EXIT
}
