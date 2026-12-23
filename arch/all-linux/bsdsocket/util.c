/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Descriptors, and translation between AROS and the host.
*/

#include <aros/asmcall.h>
#include <aros/macros.h>
#include <proto/exec.h>
#include <proto/hostlib.h>
#include <string.h>

#include "bsdsocket_intern.h"

/* Up to ERANGE the numbers are the same, but for EDEADLK, which no call here gives */
static const UBYTE errnos[] =
{
    [11] = EAGAIN, [36] = ENAMETOOLONG, [38] = ENOSYS, [40] = ELOOP,
    [71] = EPROTONOSUPPORT, [75] = EMSGSIZE, [88] = ENOTSOCK, [89] = EDESTADDRREQ, [90] = EMSGSIZE,
    [91] = EPROTOTYPE, [92] = ENOPROTOOPT, [93] = EPROTONOSUPPORT, [94] = ESOCKTNOSUPPORT,
    [95] = EOPNOTSUPP, [96] = EPFNOSUPPORT, [97] = EAFNOSUPPORT, [98] = EADDRINUSE,
    [99] = EADDRNOTAVAIL, [100] = ENETDOWN, [101] = ENETUNREACH, [102] = ENETRESET,
    [103] = ECONNABORTED, [104] = ECONNRESET, [105] = ENOBUFS, [106] = EISCONN, [107] = ENOTCONN,
    [108] = ESHUTDOWN, [109] = ETOOMANYREFS, [110] = ETIMEDOUT, [111] = ECONNREFUSED,
    [112] = EHOSTDOWN, [113] = EHOSTUNREACH, [114] = EALREADY, [115] = EINPROGRESS
};

LONG hs_errno(int e)
{
    if (e >= 0 && e < sizeof(errnos) && errnos[e])
        return errnos[e];
    if (e >= 0 && e <= ERANGE)
        return e;
    return EIO;
}

int hs_fail(struct bsdsocketBase *SocketBase, LONG error)
{
    if (SocketBase->errnoPtr)
    {
        switch (SocketBase->errnoSize)
        {
        case 1:
            *(BYTE *)SocketBase->errnoPtr = error;
            break;
        case 2:
            *(WORD *)SocketBase->errnoPtr = error;
            break;
        default:
            *(LONG *)SocketBase->errnoPtr = error;
        }
    }
    return -1;
}

struct hsock *hs_get(struct bsdsocketBase *SocketBase, int fd)
{
    struct hsock *s = (fd >= 0 && fd < SocketBase->tsize) ? SocketBase->table[fd] : NULL;

    if (!s)
        hs_fail(SocketBase, EBADF);
    return s;
}

/* Takes over a non-blocking descriptor of the host */
struct hsock *hs_new(struct bsdsocketBase *SocketBase, int hostfd, LONG type, LONG protocol)
{
    struct hsock *s = AllocMem(sizeof(*s), MEMF_PUBLIC | MEMF_CLEAR);
    int r, e;

    if (!s)
    {
        HOST(r, e, LibC->close(hostfd));
        return NULL;
    }

    HostLib_Lock();
    LibC->fcntl(hostfd, H_F_SETOWN, LibC->getpid());
    LibC->fcntl(hostfd, H_F_SETFL, H_O_NONBLOCK | H_O_ASYNC);
    HOST_BARRIER
    HostLib_Unlock();

    s->fd = hostfd;
    s->refs = 1;
    s->type = type;
    s->protocol = protocol;
    s->owner = SocketBase;
    s->state = type == SOCK_STREAM ? SS_NEW : SS_CONNECTED;
    return s;
}

void hs_unref(struct hsock *s)
{
    int r, e;
    BOOL last;

    ObtainSemaphore(&SockLock);
    last = --s->refs == 0;
    ReleaseSemaphore(&SockLock);
    if (!last)
        return;

    s->owner = NULL;
    hs_setnotify(s);
    HOST(r, e, LibC->close(s->fd));
    FreeMem(s, sizeof(*s));
}

/* No more signals to this program for a socket that others may still have */
void hs_disown(struct bsdsocketBase *SocketBase, struct hsock *s)
{
    if (s->owner == SocketBase)
    {
        Disable();
        s->owner = NULL;
        Enable();
        hs_setnotify(s);
    }
}

BOOL hs_setsize(struct bsdsocketBase *SocketBase, ULONG size)
{
    struct hsock **table;

    if (size <= SocketBase->tsize)
        return TRUE;            /* never shrinks: descriptors may be in use */
    if (size > DTABLE_MAX)
        return FALSE;

    table = AllocVec(size * sizeof(*table), MEMF_PUBLIC | MEMF_CLEAR);
    if (!table)
        return FALSE;
    if (SocketBase->table)
    {
        CopyMem(SocketBase->table, table, SocketBase->tsize * sizeof(*table));
        FreeVec(SocketBase->table);
    }
    SocketBase->table = table;
    SocketBase->tsize = size;
    return TRUE;
}

/* The link library of the program may share the numbers with its files */
static LONG fdcallback(struct bsdsocketBase *SocketBase, int fd, int action)
{
    if (!SocketBase->fdcallback)
        return 0;

    return AROS_UFC2(int, SocketBase->fdcallback,
                     AROS_UFCA(int, fd, D0),
                     AROS_UFCA(int, action, D1));
}

/* *fd is the number wanted, or -1 for a free one. Takes over the reference to s. */
LONG hs_allocfd(struct bsdsocketBase *SocketBase, struct hsock *s, LONG *fd)
{
    LONG error;
    LONG i = *fd;

    if (i < 0)
    {
        for (i = FD_FIRST; i < SocketBase->tsize; i++)
            if (!SocketBase->table[i] && !fdcallback(SocketBase, i, FDCB_CHECK))
                break;
        if (i >= SocketBase->tsize)
        {
            hs_unref(s);
            return EMFILE;
        }
    }
    else if ((error = fdcallback(SocketBase, i, FDCB_CHECK)))
    {
        hs_unref(s);
        return error;
    }

    if ((error = fdcallback(SocketBase, i, FDCB_ALLOC)))
    {
        hs_unref(s);
        return error;
    }

    SocketBase->table[i] = s;
    *fd = i;
    if (SocketBase->sigurg)
        hs_setnotify(s);
    return 0;
}

/* Empties the slot. What was in it is up to the caller. */
LONG hs_freefd(struct bsdsocketBase *SocketBase, int fd)
{
    LONG error = fdcallback(SocketBase, fd, FDCB_FREE);

    if (!error)
        SocketBase->table[fd] = NULL;
    return error;
}

LONG hs_addrin(const struct sockaddr *sa, ULONG len, struct h_sockaddr_in *h)
{
    const struct sockaddr_in *in = (const struct sockaddr_in *)sa;

    if (!sa)
        return EFAULT;
    if (len < 8)
        return EINVAL;
    /* Old programs have a 16-bit family, or leave sin_len alone. Unspecified undoes connect(). */
    if (in->sin_family != AF_INET && in->sin_family != AF_UNSPEC)
        return EAFNOSUPPORT;

    memset(h, 0, sizeof(*h));
    h->family = in->sin_family;
    h->port = in->sin_port;
    h->addr = in->sin_addr.s_addr;
    return 0;
}

void hs_addrout(const struct h_sockaddr_in *h, ULONG hlen, struct sockaddr *sa, socklen_t *len)
{
    struct sockaddr_in in;

    if (!sa || !len)
        return;
    if (hlen < 8)               /* a peer without a name, or no peer */
    {
        *len = 0;
        return;
    }

    memset(&in, 0, sizeof(in));
    in.sin_len = sizeof(in);
    in.sin_family = AF_INET;
    in.sin_port = h->port;
    in.sin_addr.s_addr = h->addr;
    if (*len > sizeof(in))
        *len = sizeof(in);
    CopyMem(&in, sa, *len);
}

/* An address in numbers: a.b.c.d, a.b.c, a.b or a, each decimal, octal or hexadecimal */
BOOL hs_aton(const char *s, ULONG *addr)
{
    ULONG part[4], val;
    int n = 0;

    for (;;)
    {
        ULONG base = 10;
        int digits = 0;
        UQUAD v = 0;

        if (*s < '0' || *s > '9')
            return FALSE;
        if (*s == '0')
        {
            s++;
            digits++;
            base = 8;
            if (*s == 'x' || *s == 'X')
            {
                s++;
                digits = 0;
                base = 16;
            }
        }
        for (;; s++, digits++)
        {
            int d = (*s >= '0' && *s <= '9') ? *s - '0' :
                    (*s >= 'a' && *s <= 'f') ? *s - 'a' + 10 :
                    (*s >= 'A' && *s <= 'F') ? *s - 'A' + 10 : 99;

            if (d >= base)
                break;
            v = v * base + d;
            if (v > 0xFFFFFFFFULL)
                return FALSE;
        }
        if (!digits)
            return FALSE;
        part[n++] = v;
        if (*s != '.')
            break;
        if (n == 4)
            return FALSE;
        s++;
    }
    if (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '\r')
        return FALSE;

    val = part[n - 1];
    if (n > 1)
    {
        int i;

        if (val >> (8 * (5 - n)))
            return FALSE;
        for (i = 0; i < n - 1; i++)
        {
            if (part[i] > 255)
                return FALSE;
            val |= part[i] << (24 - 8 * i);
        }
    }
    *addr = AROS_LONG2BE(val);
    return TRUE;
}

void hs_ntoa(ULONG addr, char *buf)
{
    const UBYTE *b = (const UBYTE *)&addr;
    int i;

    for (i = 0; i < 4; i++)
    {
        if (b[i] >= 100)
            *buf++ = '0' + b[i] / 100;
        if (b[i] >= 10)
            *buf++ = '0' + b[i] / 10 % 10;
        *buf++ = '0' + b[i] % 10;
        *buf++ = i < 3 ? '.' : 0;
    }
}
