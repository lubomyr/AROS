/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Socket options and IoctlSocket().
*/

#include <proto/exec.h>
#include <proto/hostlib.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <string.h>

#include "bsdsocket_intern.h"

struct option
{
    int level, name;    /* of AROS */
    int hlevel, hname;  /* of the host */
};

static const struct option options[] =
{
    { SOL_SOCKET, SO_DEBUG,           1, 1 },
    { SOL_SOCKET, SO_REUSEADDR,       1, 2 },
    { SOL_SOCKET, SO_TYPE,            1, 3 },
    { SOL_SOCKET, SO_DONTROUTE,       1, 5 },
    { SOL_SOCKET, SO_BROADCAST,       1, 6 },
    { SOL_SOCKET, SO_SNDBUF,          1, 7 },
    { SOL_SOCKET, SO_RCVBUF,          1, 8 },
    { SOL_SOCKET, SO_KEEPALIVE,       1, 9 },
    { SOL_SOCKET, SO_OOBINLINE,       1, 10 },
    { SOL_SOCKET, SO_REUSEPORT,       1, 15 },
    { SOL_SOCKET, SO_RCVLOWAT,        1, 18 },
    { SOL_SOCKET, SO_SNDLOWAT,        1, 19 },
    { SOL_SOCKET, SO_ACCEPTCONN,      1, 30 },
    { SOL_SOCKET, SO_PROTOCOL,        1, 38 },
    { IPPROTO_IP, IP_TOS,             0, 1 },
    { IPPROTO_IP, IP_TTL,             0, 2 },
    { IPPROTO_IP, IP_HDRINCL,         0, 3 },
    { IPPROTO_IP, IP_OPTIONS,         0, 4 },
    { IPPROTO_IP, IP_MULTICAST_IF,    0, 32 },
    { IPPROTO_IP, IP_MULTICAST_TTL,   0, 33 },
    { IPPROTO_IP, IP_MULTICAST_LOOP,  0, 34 },
    { IPPROTO_IP, IP_ADD_MEMBERSHIP,  0, 35 },
    { IPPROTO_IP, IP_DROP_MEMBERSHIP, 0, 36 },
    { IPPROTO_TCP, TCP_NODELAY,       6, 1 },
    { IPPROTO_TCP, TCP_MAXSEG,        6, 2 },
    { IPPROTO_TCP, TCP_NOPUSH,        6, 3 },
    { IPPROTO_TCP, TCP_KEEPIDLE,      6, 4 },
    { IPPROTO_TCP, TCP_KEEPINTVL,     6, 5 },
    { IPPROTO_TCP, TCP_KEEPCNT,       6, 6 },
};

static const struct option *find_option(int level, int name)
{
    int i;

    for (i = 0; i < sizeof(options) / sizeof(options[0]); i++)
        if (options[i].level == level && options[i].name == name)
            return &options[i];
    return NULL;
}

static int give(struct bsdsocketBase *SocketBase, void *val, socklen_t *len, const void *data, socklen_t size)
{
    if (!val || !len)
        return hs_fail(SocketBase, EFAULT);
    if (*len > size)
        *len = size;
    CopyMem(data, val, *len);
    return 0;
}

AROS_LH5(int, setsockopt,
         AROS_LHA(int, fd, D0),
         AROS_LHA(int, level, D1),
         AROS_LHA(int, name, D2),
         AROS_LHA(const void *, val, A0),
         AROS_LHA(socklen_t, len, D3),
         struct bsdsocketBase *, SocketBase, 15, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    const struct option *o;
    int r, e;

    if (!s)
        return -1;
    if (!val)
        return hs_fail(SocketBase, EFAULT);

    if (level == SOL_SOCKET)
    {
        switch (name)
        {
        case SO_SNDTIMEO:
        case SO_RCVTIMEO:
            /* The host's sockets never wait, so it is for us to keep the time */
            {
                struct timeval tv;

                if (len < sizeof(tv))
                    return hs_fail(SocketBase, EINVAL);
                CopyMem(val, &tv, sizeof(tv));
                if ((ULONG)tv.tv_usec >= 1000000)
                    return hs_fail(SocketBase, EDOM);
                *(name == SO_SNDTIMEO ? &s->sndtimeo : &s->rcvtimeo) = tv;
            }
            return 0;

        case SO_LINGER:
            {
                struct linger l;

                if (len < sizeof(l))
                    return hs_fail(SocketBase, EINVAL);
                CopyMem(val, &l, sizeof(l));
                s->linger = l;
                /* To linger is to wait, even in a non-blocking close(). Only
                   "drop the connection" is for the host. */
                if (l.l_linger)
                    l.l_onoff = 0;
                HOST(r, e, LibC->setsockopt(s->fd, 1, 13, &l, sizeof(l)));
                return r < 0 ? hs_fail(SocketBase, hs_errno(e)) : 0;
            }

        case SO_EVENTMASK:
            if (len < sizeof(ULONG))
                return hs_fail(SocketBase, EINVAL);
            Disable();
            CopyMem(val, &s->evmask, sizeof(ULONG));
            s->evdone = 0;
            s->evpend &= s->evmask;
            Enable();
            hs_setnotify(s);
            return 0;

        case SO_NOSIGPIPE:      /* there is none */
        case SO_USELOOPBACK:
            return 0;
        }
    }

    o = find_option(level, name);
    if (!o)
        return hs_fail(SocketBase, ENOPROTOOPT);

    HOST(r, e, LibC->setsockopt(s->fd, o->hlevel, o->hname, val, len));
    return r < 0 ? hs_fail(SocketBase, hs_errno(e)) : 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH5(int, getsockopt,
         AROS_LHA(int, fd, D0),
         AROS_LHA(int, level, D1),
         AROS_LHA(int, name, D2),
         AROS_LHA(void *, val, A0),
         AROS_LHA(socklen_t *, len, A1),
         struct bsdsocketBase *, SocketBase, 16, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    const struct option *o;
    unsigned int hlen;
    int r, e, v = 0;

    if (!s)
        return -1;
    if (!val || !len)
        return hs_fail(SocketBase, EFAULT);

    if (level == SOL_SOCKET)
    {
        switch (name)
        {
        case SO_SNDTIMEO:
            return give(SocketBase, val, len, &s->sndtimeo, sizeof(s->sndtimeo));
        case SO_RCVTIMEO:
            return give(SocketBase, val, len, &s->rcvtimeo, sizeof(s->rcvtimeo));
        case SO_LINGER:
            return give(SocketBase, val, len, &s->linger, sizeof(s->linger));
        case SO_EVENTMASK:
            return give(SocketBase, val, len, &s->evmask, sizeof(s->evmask));
        case SO_DOMAIN:
            v = AF_INET;
            return give(SocketBase, val, len, &v, sizeof(v));
        case SO_NOSIGPIPE:
            v = 1;
            return give(SocketBase, val, len, &v, sizeof(v));
        case SO_USELOOPBACK:
            return give(SocketBase, val, len, &v, sizeof(v));

        case SO_ERROR:
            hlen = sizeof(v);
            HOST(r, e, LibC->getsockopt(s->fd, H_SOL_SOCKET, H_SO_ERROR, &v, &hlen));
            if (r < 0)
                return hs_fail(SocketBase, hs_errno(e));
            v = v ? hs_errno(v) : 0;
            return give(SocketBase, val, len, &v, sizeof(v));

        case SO_SNDBUF:
        case SO_RCVBUF:
            /* Linux gives twice the size that was asked for */
            hlen = sizeof(v);
            HOST(r, e, LibC->getsockopt(s->fd, 1, name == SO_SNDBUF ? 7 : 8, &v, &hlen));
            if (r < 0)
                return hs_fail(SocketBase, hs_errno(e));
            v /= 2;
            return give(SocketBase, val, len, &v, sizeof(v));
        }
    }

    o = find_option(level, name);
    if (!o)
        return hs_fail(SocketBase, ENOPROTOOPT);

    hlen = *len;
    HOST(r, e, LibC->getsockopt(s->fd, o->hlevel, o->hname, val, &hlen));
    if (r < 0)
        return hs_fail(SocketBase, hs_errno(e));
    *len = hlen;
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, IoctlSocket,
         AROS_LHA(int, fd, D0),
         AROS_LHA(unsigned long, request, D1),
         AROS_LHA(char *, argp, A0),
         struct bsdsocketBase *, SocketBase, 19, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    ULONG group = (request >> 8) & 0xFF, number = request & 0xFF;
    int r, e, v = 0;

    if (!s)
        return -1;

    /*
     * The argument is a long to some and an int to others, and the size is in
     * the number of the request.
     */
#define ARGSIZE ((request >> 16) & 0x1FFF)
#define GETARG  (ARGSIZE == 8 ? *(QUAD *)argp != 0 : *(LONG *)argp != 0)
#define PUTARG(x) do { if (ARGSIZE == 8) *(QUAD *)argp = (x); else *(LONG *)argp = (x); } while (0)

    if (group == 'f')
    {
        switch (number)
        {
        case 1:     /* FIOCLEX */
        case 2:     /* FIONCLEX */
            return 0;
        case 127:   /* FIONREAD */
            HOST(r, e, LibC->ioctl(s->fd, H_FIONREAD, &v));
            if (r < 0)
                return hs_fail(SocketBase, hs_errno(e));
            PUTARG(v);
            return 0;
        case 126:   /* FIONBIO */
            s->nonblock = GETARG;
            return 0;
        case 125:   /* FIOASYNC */
            s->async = GETARG;
            s->seen = 0;
            hs_setnotify(s);
            return 0;
        case 124:   /* FIOSETOWN: signals go to who opened the library */
            return 0;
        case 123:   /* FIOGETOWN */
            if (ARGSIZE == sizeof(APTR))
                *(APTR *)argp = s->owner ? s->owner->task : NULL;
            else
                *(LONG *)argp = 0;
            return 0;
        }
    }
    else if (group == 's' && number == 7)   /* SIOCATMARK */
    {
        HOST(r, e, LibC->ioctl(s->fd, H_SIOCATMARK, &v));
        /*
         * Android does not let applications ask this. Those who do ask throw
         * away what comes before the mark, so "at the mark" keeps the data.
         */
        if (r < 0 && e == H_EACCES)
            v = 1;
        else if (r < 0)
            return hs_fail(SocketBase, hs_errno(e));
        PUTARG(v);
        return 0;
    }

    return hs_fail(SocketBase, EINVAL);

    AROS_LIBFUNC_EXIT
}
