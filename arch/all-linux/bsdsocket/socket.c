/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Making, connecting and closing sockets.
*/

#include <proto/exec.h>
#include <proto/hostlib.h>

#include "bsdsocket_intern.h"

AROS_LH3(int, socket,
         AROS_LHA(int, domain, D0),
         AROS_LHA(int, type, D1),
         AROS_LHA(int, protocol, D2),
         struct bsdsocketBase *, SocketBase, 5, BSDSocket)
{
    AROS_LIBFUNC_INIT

    LONG flags = type & (SOCK_CLOEXEC | SOCK_NONBLOCK | SOCK_CLOFORK);
    LONG fd = -1, error;
    struct hsock *s;
    int h, e;

    type &= ~flags;
    if (domain != AF_INET)
        return hs_fail(SocketBase, EAFNOSUPPORT);
    if (type < SOCK_STREAM || type > SOCK_RAW)
        return hs_fail(SocketBase, ESOCKTNOSUPPORT);

    HOST(h, e, LibC->socket(H_AF_INET, type | H_SOCK_NONBLOCK | H_SOCK_CLOEXEC, protocol));
    if (h < 0)
        return hs_fail(SocketBase, hs_errno(e));

    s = hs_new(SocketBase, h, type, protocol);
    if (!s)
        return hs_fail(SocketBase, ENOBUFS);
    s->nonblock = (flags & SOCK_NONBLOCK) != 0;

    error = hs_allocfd(SocketBase, s, &fd);
    return error ? hs_fail(SocketBase, error) : fd;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, bind,
         AROS_LHA(int, fd, D0),
         AROS_LHA(const struct sockaddr *, name, A0),
         AROS_LHA(socklen_t, namelen, D1),
         struct bsdsocketBase *, SocketBase, 6, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    struct h_sockaddr_in ha;
    LONG error;
    int r, e;

    if (!s)
        return -1;
    if ((error = hs_addrin(name, namelen, &ha)))
        return hs_fail(SocketBase, error);
    ha.family = H_AF_INET;

    HOST(r, e, LibC->bind(s->fd, &ha, sizeof(ha)));
    return r < 0 ? hs_fail(SocketBase, hs_errno(e)) : 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH2(int, listen,
         AROS_LHA(int, fd, D0),
         AROS_LHA(int, backlog, D1),
         struct bsdsocketBase *, SocketBase, 7, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    int r, e;

    if (!s)
        return -1;

    HOST(r, e, LibC->listen(s->fd, backlog));
    if (r < 0)
        return hs_fail(SocketBase, hs_errno(e));
    s->state = SS_LISTENING;
    hs_rearm(s, FD_ACCEPT);
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, accept,
         AROS_LHA(int, fd, D0),
         AROS_LHA(struct sockaddr *, addr, A0),
         AROS_LHA(socklen_t *, addrlen, A1),
         struct bsdsocketBase *, SocketBase, 8, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd), *n;
    struct h_sockaddr_in ha;
    unsigned int len;
    LONG newfd = -1, error;
    int h, e;

    if (!s)
        return -1;

    for (;;)
    {
        len = sizeof(ha);
        HOST(h, e, LibC->accept4(s->fd, &ha, &len, H_SOCK_NONBLOCK | H_SOCK_CLOEXEC));
        if (h >= 0)
            break;
        if (e == H_EINTR)
            continue;
        if (e != H_EAGAIN)
            return hs_fail(SocketBase, hs_errno(e));
        hs_rearm(s, FD_ACCEPT);
        if (s->nonblock)
            return hs_fail(SocketBase, EWOULDBLOCK);
        if ((error = hs_waitsock(SocketBase, s, H_POLLIN, &s->rcvtimeo)))
            return hs_fail(SocketBase, error);
    }

    n = hs_new(SocketBase, h, s->type, s->protocol);
    if (!n)
        return hs_fail(SocketBase, ENOBUFS);
    /* As in BSD, these come from the listening socket */
    n->state = SS_CONNECTED;
    n->nonblock = s->nonblock;
    n->async = s->async;
    n->evmask = s->evmask;
    n->sndtimeo = s->sndtimeo;
    n->rcvtimeo = s->rcvtimeo;
    n->linger = s->linger;

    if ((error = hs_allocfd(SocketBase, n, &newfd)))
        return hs_fail(SocketBase, error);
    hs_addrout(&ha, len, addr, addrlen);
    if (n->async || n->evmask)
        hs_setnotify(n);
    hs_rearm(s, FD_ACCEPT);
    return newfd;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, connect,
         AROS_LHA(int, fd, D0),
         AROS_LHA(const struct sockaddr *, name, A0),
         AROS_LHA(socklen_t, namelen, D1),
         struct bsdsocketBase *, SocketBase, 9, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    struct h_sockaddr_in ha;
    unsigned int len;
    LONG error;
    int r, e;

    if (!s)
        return -1;
    if ((error = hs_addrin(name, namelen, &ha)))
        return hs_fail(SocketBase, error);

    if (s->state == SS_NEW)
        s->state = SS_CONNECTING;
    do
        HOST(r, e, LibC->connect(s->fd, &ha, sizeof(ha)));
    while (r < 0 && e == H_EINTR);

    if (r < 0 && e == H_EINPROGRESS)
    {
        hs_rearm(s, FD_CONNECT | FD_ERROR);
        if (s->nonblock)
            return hs_fail(SocketBase, EINPROGRESS);
        if ((error = hs_waitsock(SocketBase, s, H_POLLOUT, &s->sndtimeo)))
            return hs_fail(SocketBase, error);

        len = sizeof(e);
        r = 0;
        HostLib_Lock();
        LibC->getsockopt(s->fd, H_SOL_SOCKET, H_SO_ERROR, &r, &len);
        HOST_BARRIER
        HostLib_Unlock();
        e = r;
    }
    if (r)
    {
        if (s->state == SS_CONNECTING && hs_errno(e) != EALREADY)
            s->state = SS_NEW;
        return hs_fail(SocketBase, hs_errno(e));
    }

    if (!s->evmask)             /* else it is for the interrupt to tell */
        s->state = SS_CONNECTED;
    hs_rearm(s, FD_CONNECT);
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH2(int, shutdown,
         AROS_LHA(int, fd, D0),
         AROS_LHA(int, how, D1),
         struct bsdsocketBase *, SocketBase, 14, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    int r, e;

    if (!s)
        return -1;
    HOST(r, e, LibC->shutdown(s->fd, how));
    return r < 0 ? hs_fail(SocketBase, hs_errno(e)) : 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, getsockname,
         AROS_LHA(int, fd, D0),
         AROS_LHA(struct sockaddr *, name, A0),
         AROS_LHA(socklen_t *, namelen, A1),
         struct bsdsocketBase *, SocketBase, 17, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    struct h_sockaddr_in ha;
    unsigned int len = sizeof(ha);
    int r, e;

    if (!s)
        return -1;
    HOST(r, e, LibC->getsockname(s->fd, &ha, &len));
    if (r < 0)
        return hs_fail(SocketBase, hs_errno(e));
    hs_addrout(&ha, len, name, namelen);
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, getpeername,
         AROS_LHA(int, fd, D0),
         AROS_LHA(struct sockaddr *, name, A0),
         AROS_LHA(socklen_t *, namelen, A1),
         struct bsdsocketBase *, SocketBase, 18, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    struct h_sockaddr_in ha;
    unsigned int len = sizeof(ha);
    int r, e;

    if (!s)
        return -1;
    HOST(r, e, LibC->getpeername(s->fd, &ha, &len));
    if (r < 0)
        return hs_fail(SocketBase, hs_errno(e));
    hs_addrout(&ha, len, name, namelen);
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(int, CloseSocket,
         AROS_LHA(int, fd, D0),
         struct bsdsocketBase *, SocketBase, 20, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    LONG error;

    if (!s)
        return -1;
    if ((error = hs_freefd(SocketBase, fd)))
        return hs_fail(SocketBase, error);

    /* Data not sent yet is still delivered by the host, so no need to wait for SO_LINGER */
    hs_unref(s);
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH6(int, WaitSelect,
         AROS_LHA(int, nfds, D0),
         AROS_LHA(fd_set *, readfds, A0),
         AROS_LHA(fd_set *, writefds, A1),
         AROS_LHA(fd_set *, exceptfds, A2),
         AROS_LHA(struct timeval *, timeout, A3),
         AROS_LHA(ULONG *, sigmask, D1),
         struct bsdsocketBase *, SocketBase, 21, BSDSocket)
{
    AROS_LIBFUNC_INIT

    ULONG usersigs = sigmask ? *sigmask : 0;
    struct h_pollfd few[16], *pfd = few;
    LONG r, count = 0, error = 0;
    ULONG n = 0;
    int i;

    if (nfds < 0 || (timeout && (timeout->tv_sec > 100000000 || (ULONG)timeout->tv_usec >= 1000000)))
        return hs_fail(SocketBase, EINVAL);
    if (nfds > SocketBase->tsize)
        nfds = SocketBase->tsize;

    if (nfds > 16)
    {
        pfd = AllocVec(nfds * sizeof(*pfd), MEMF_PUBLIC);
        if (!pfd)
            return hs_fail(SocketBase, ENOMEM);
    }

    for (i = 0; i < nfds; i++)
    {
        WORD events = 0;

        if (readfds && FD_ISSET(i, readfds))
            events |= H_POLLIN;
        if (writefds && FD_ISSET(i, writefds))
            events |= H_POLLOUT;
        if (exceptfds && FD_ISSET(i, exceptfds))
            events |= H_POLLPRI;
        if (events)
        {
            struct hsock *s = SocketBase->table[i];

            if (!s)
            {
                error = EBADF;
                break;
            }
            pfd[n].fd = s->fd;
            pfd[n].events = events;
            pfd[n].revents = 0;
            n++;
        }
    }

    if (!error)
    {
        r = hs_poll(SocketBase, pfd, n, timeout, usersigs, &error);
        if (r >= 0)
        {
            for (i = 0, n = 0; i < nfds; i++)
            {
                BOOL rd = readfds && FD_ISSET(i, readfds);
                BOOL wr = writefds && FD_ISSET(i, writefds);
                BOOL ex = exceptfds && FD_ISSET(i, exceptfds);
                WORD revents;

                if (!rd && !wr && !ex)
                    continue;
                revents = r ? pfd[n].revents : 0;
                n++;

                if (rd && (revents & (H_POLLIN | H_POLLHUP | H_POLLERR)))
                    count++;
                else if (rd)
                    FD_CLR(i, readfds);
                if (wr && (revents & (H_POLLOUT | H_POLLERR)))
                    count++;
                else if (wr)
                    FD_CLR(i, writefds);
                if (ex && (revents & H_POLLPRI))
                    count++;
                else if (ex)
                    FD_CLR(i, exceptfds);
            }
            /* The signals that came are the program's now */
            if (sigmask)
                *sigmask &= SetSignal(0, usersigs);
        }
    }

    if (pfd != few)
        FreeVec(pfd);
    return error ? hs_fail(SocketBase, error) : count;

    AROS_LIBFUNC_EXIT
}

/* Sockets on their way from one program to another */
struct released
{
    struct MinNode  node;
    LONG            id;
    struct hsock   *s;
};

static struct MinList Released = { (struct MinNode *)&Released.mlh_Tail, NULL, (struct MinNode *)&Released.mlh_Head };
static LONG NextId = 0x10000;       /* below are the numbers that programs agree on */

static LONG release(struct bsdsocketBase *SocketBase, LONG fd, LONG id, BOOL copy)
{
    struct hsock *s = hs_get(SocketBase, fd);
    struct released *rel, *other;
    LONG error = 0;

    if (!s)
        return -1;
    rel = AllocMem(sizeof(*rel), MEMF_PUBLIC | MEMF_CLEAR);
    if (!rel)
        return hs_fail(SocketBase, ENOMEM);

    ObtainSemaphore(&SockLock);
    if (id == -1)
    {
        id = NextId++;
        if (NextId < 0)
            NextId = 0x10000;
    }
    else if (id < 0 || id > 0xFFFF)
    {
        /* A unique number, so it can be there but once */
        ForeachNode(&Released, other)
            if (other->id == id)
                error = EINVAL;
    }
    if (!error && copy)
        s->refs++;
    ReleaseSemaphore(&SockLock);

    if (!error && !copy)
        error = hs_freefd(SocketBase, fd);
    if (error)
    {
        FreeMem(rel, sizeof(*rel));
        return hs_fail(SocketBase, error);
    }

    if (!copy)
        hs_disown(SocketBase, s);
    rel->id = id;
    rel->s = s;
    ObtainSemaphore(&SockLock);
    AddTail((struct List *)&Released, (struct Node *)&rel->node);
    ReleaseSemaphore(&SockLock);
    return id;
}

AROS_LH2(LONG, ReleaseSocket,
         AROS_LHA(LONG, sd, D0),
         AROS_LHA(LONG, id, D1),
         struct bsdsocketBase *, SocketBase, 25, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return release(SocketBase, sd, id, FALSE);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(LONG, ReleaseCopyOfSocket,
         AROS_LHA(LONG, sd, D0),
         AROS_LHA(LONG, id, D1),
         struct bsdsocketBase *, SocketBase, 26, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return release(SocketBase, sd, id, TRUE);
    AROS_LIBFUNC_EXIT
}

AROS_LH4(LONG, ObtainSocket,
         AROS_LHA(LONG, id, D0),
         AROS_LHA(LONG, domain, D1),
         AROS_LHA(LONG, type, D2),
         AROS_LHA(LONG, protocol, D3),
         struct bsdsocketBase *, SocketBase, 24, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct released *rel, *found = NULL;
    struct hsock *s;
    LONG fd = -1, error;

    ObtainSemaphore(&SockLock);
    ForeachNode(&Released, rel)
    {
        /* Domain 0 takes any protocol */
        if (rel->id == id && (!domain || (domain == AF_INET && type == rel->s->type &&
            (!protocol || !rel->s->protocol || protocol == rel->s->protocol))))
        {
            Remove((struct Node *)&rel->node);
            found = rel;
            break;
        }
    }
    ReleaseSemaphore(&SockLock);
    if (!found)
        return hs_fail(SocketBase, EWOULDBLOCK);

    s = found->s;
    FreeMem(found, sizeof(*found));
    Disable();
    if (!s->owner)
        s->owner = SocketBase;
    Enable();
    if ((error = hs_allocfd(SocketBase, s, &fd)))
        return hs_fail(SocketBase, error);
    hs_setnotify(s);
    return fd;

    AROS_LIBFUNC_EXIT
}

AROS_LH2(int, Dup2Socket,
         AROS_LHA(int, fd1, D0),
         AROS_LHA(int, fd2, D1),
         struct bsdsocketBase *, SocketBase, 44, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s, *old;
    LONG fd = fd2, error;

    if (!(s = hs_get(SocketBase, fd1)))
        return -1;
    if (fd2 < -1 || (fd2 >= 0 && fd2 >= SocketBase->tsize))
        return hs_fail(SocketBase, EBADF);
    if (fd1 == fd2)
        return fd2;

    if (fd2 >= 0 && (old = SocketBase->table[fd2]))
    {
        if ((error = hs_freefd(SocketBase, fd2)))
            return hs_fail(SocketBase, error);
        hs_unref(old);
    }

    ObtainSemaphore(&SockLock);
    s->refs++;
    ReleaseSemaphore(&SockLock);
    if ((error = hs_allocfd(SocketBase, s, &fd)))
        return hs_fail(SocketBase, error);
    return fd;

    AROS_LIBFUNC_EXIT
}
