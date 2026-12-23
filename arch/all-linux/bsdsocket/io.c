/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Sending and receiving.
*/

#include <proto/exec.h>
#include <proto/hostlib.h>

#include "bsdsocket_intern.h"

static int flags_in(int flags)
{
    int h = flags & (MSG_OOB | MSG_PEEK | MSG_DONTROUTE);   /* the same */

    if (flags & MSG_EOR)
        h |= H_MSG_EOR;
    return h;
}

static LONG do_send(struct bsdsocketBase *SocketBase, int fd, const void *buf, LONG len, int flags,
                    const struct sockaddr *to, socklen_t tolen)
{
    struct hsock *s = hs_get(SocketBase, fd);
    struct h_sockaddr_in ha;
    LONG done = 0, error;
    BOOL nonblock;
    int e;
    ssize_t r;

    if (!s)
        return -1;
    if (len < 0)
        return hs_fail(SocketBase, EINVAL);
    if (to && (error = hs_addrin(to, tolen, &ha)))
        return hs_fail(SocketBase, error);
    if (s->type == SOCK_STREAM)
        to = NULL;
    nonblock = s->nonblock || (flags & MSG_DONTWAIT);

    for (;;)
    {
        HOST(r, e, LibC->sendto(s->fd, (const UBYTE *)buf + done, len - done, flags_in(flags) | H_MSG_NOSIGNAL,
                                to ? &ha : NULL, to ? sizeof(ha) : 0));
        if (r >= 0)
        {
            done += r;
            /* A blocking send() of BSD takes everything */
            if (s->type != SOCK_STREAM || done >= len)
                return done;
            continue;
        }
        if (e == H_EINTR)
            continue;
        if (e != H_EAGAIN)
            error = hs_errno(e);
        else
        {
            hs_rearm(s, FD_WRITE);
            error = nonblock ? EWOULDBLOCK : hs_waitsock(SocketBase, s, H_POLLOUT, &s->sndtimeo);
        }
        if (error)
            return done ? done : hs_fail(SocketBase, error);
    }
}

static LONG do_recv(struct bsdsocketBase *SocketBase, int fd, void *buf, LONG len, int flags,
                    struct sockaddr *from, socklen_t *fromlen)
{
    struct hsock *s = hs_get(SocketBase, fd);
    struct h_sockaddr_in ha;
    unsigned int halen;
    LONG done = 0, error;
    BOOL nonblock, all;
    int e;
    ssize_t r;

    if (!s)
        return -1;
    if (len < 0)
        return hs_fail(SocketBase, EINVAL);
    nonblock = s->nonblock || (flags & MSG_DONTWAIT);
    all = (flags & MSG_WAITALL) && !(flags & (MSG_PEEK | MSG_OOB)) && s->type == SOCK_STREAM && !nonblock;

    for (;;)
    {
        halen = sizeof(ha);
        HOST(r, e, LibC->recvfrom(s->fd, (UBYTE *)buf + done, len - done, flags_in(flags), &ha, &halen));
        if (r >= 0)
        {
            done += r;
            if (all && r > 0 && done < len)
                continue;
            if (from)
                hs_addrout(&ha, halen, from, fromlen);
            hs_rearm(s, FD_READ | FD_OOB);
            return done;
        }
        if (e == H_EINTR)
            continue;
        if (e != H_EAGAIN || (flags & MSG_OOB))
            error = hs_errno(e);
        else
        {
            hs_rearm(s, FD_READ | FD_OOB);
            error = nonblock ? EWOULDBLOCK : hs_waitsock(SocketBase, s, H_POLLIN, &s->rcvtimeo);
        }
        if (error)
            return done ? done : hs_fail(SocketBase, error);
    }
}

AROS_LH6(int, sendto,
         AROS_LHA(int, fd, D0),
         AROS_LHA(const void *, msg, A0),
         AROS_LHA(int, len, D1),
         AROS_LHA(int, flags, D2),
         AROS_LHA(const struct sockaddr *, to, A1),
         AROS_LHA(socklen_t, tolen, D3),
         struct bsdsocketBase *, SocketBase, 10, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return do_send(SocketBase, fd, msg, len, flags, to, tolen);
    AROS_LIBFUNC_EXIT
}

AROS_LH4(int, send,
         AROS_LHA(int, fd, D0),
         AROS_LHA(const void *, msg, A0),
         AROS_LHA(int, len, D1),
         AROS_LHA(int, flags, D2),
         struct bsdsocketBase *, SocketBase, 11, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return do_send(SocketBase, fd, msg, len, flags, NULL, 0);
    AROS_LIBFUNC_EXIT
}

AROS_LH6(int, recvfrom,
         AROS_LHA(int, fd, D0),
         AROS_LHA(void *, buf, A0),
         AROS_LHA(int, len, D1),
         AROS_LHA(int, flags, D2),
         AROS_LHA(struct sockaddr *, from, A1),
         AROS_LHA(socklen_t *, fromlen, A2),
         struct bsdsocketBase *, SocketBase, 12, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return do_recv(SocketBase, fd, buf, len, flags, from, fromlen);
    AROS_LIBFUNC_EXIT
}

AROS_LH4(int, recv,
         AROS_LHA(int, fd, D0),
         AROS_LHA(void *, buf, A0),
         AROS_LHA(int, len, D1),
         AROS_LHA(int, flags, D2),
         struct bsdsocketBase *, SocketBase, 13, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return do_recv(SocketBase, fd, buf, len, flags, NULL, NULL);
    AROS_LIBFUNC_EXIT
}

/* struct iovec is the same as the host's. Control data is not passed on. */
static LONG iov_length(const struct msghdr *msg)
{
    IPTR total = 0;
    int i;

    if (msg->msg_iovlen < 0 || msg->msg_iovlen > IOV_MAX_NATIVE)
        return -1;
    for (i = 0; i < msg->msg_iovlen; i++)
    {
        total += msg->msg_iov[i].iov_len;
        if (total > 0x7FFFFFFF)
            return -1;
    }
    return total;
}

AROS_LH3(int, sendmsg,
         AROS_LHA(int, fd, D0),
         AROS_LHA(const struct msghdr *, msg, A0),
         AROS_LHA(int, flags, D1),
         struct bsdsocketBase *, SocketBase, 45, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);
    LONG done = 0;
    int i;

    if (!s)
        return -1;
    if (iov_length(msg) < 0)
        return hs_fail(SocketBase, EMSGSIZE);

    if (s->type == SOCK_STREAM)
    {
        /* No boundaries to keep, so piece by piece */
        for (i = 0; i < msg->msg_iovlen; i++)
        {
            LONG len = msg->msg_iov[i].iov_len, r;

            if (!len)
                continue;
            r = do_send(SocketBase, fd, msg->msg_iov[i].iov_base, len, flags, NULL, 0);
            if (r < 0)
                return done ? done : -1;
            done += r;
            if (r < len)
                break;
        }
        return done;
    }

    for (;;)
    {
        struct h_sockaddr_in ha;
        struct h_msghdr h = { 0 };
        LONG error;
        ssize_t r;
        int e;

        if (msg->msg_name && msg->msg_namelen)
        {
            if ((error = hs_addrin(msg->msg_name, msg->msg_namelen, &ha)))
                return hs_fail(SocketBase, error);
            h.name = &ha;
            h.namelen = sizeof(ha);
        }
        h.iov = (struct h_iovec *)msg->msg_iov;
        h.iovlen = msg->msg_iovlen;

        HOST(r, e, LibC->sendmsg(s->fd, &h, flags_in(flags) | H_MSG_NOSIGNAL));
        if (r >= 0)
            return r;
        if (e == H_EINTR)
            continue;
        if (e != H_EAGAIN)
            return hs_fail(SocketBase, hs_errno(e));
        hs_rearm(s, FD_WRITE);
        if (s->nonblock || (flags & MSG_DONTWAIT))
            return hs_fail(SocketBase, EWOULDBLOCK);
        if ((error = hs_waitsock(SocketBase, s, H_POLLOUT, &s->sndtimeo)))
            return hs_fail(SocketBase, error);
    }

    AROS_LIBFUNC_EXIT
}

AROS_LH3(int, recvmsg,
         AROS_LHA(int, fd, D0),
         AROS_LHA(struct msghdr *, msg, A0),
         AROS_LHA(int, flags, D1),
         struct bsdsocketBase *, SocketBase, 46, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hsock *s = hs_get(SocketBase, fd);

    if (!s)
        return -1;
    if (iov_length(msg) < 0)
        return hs_fail(SocketBase, EMSGSIZE);

    for (;;)
    {
        struct h_sockaddr_in ha;
        struct h_msghdr h = { 0 };
        LONG error;
        ssize_t r;
        int e;

        h.name = &ha;
        h.namelen = sizeof(ha);
        h.iov = (struct h_iovec *)msg->msg_iov;
        h.iovlen = msg->msg_iovlen;

        HOST(r, e, LibC->recvmsg(s->fd, &h, flags_in(flags)));
        if (r >= 0)
        {
            if (msg->msg_name)
                hs_addrout(&ha, h.namelen, msg->msg_name, &msg->msg_namelen);
            msg->msg_controllen = 0;
            msg->msg_flags = (h.flags & H_MSG_OOB ? MSG_OOB : 0) | (h.flags & H_MSG_EOR ? MSG_EOR : 0) |
                             (h.flags & H_MSG_TRUNC ? MSG_TRUNC : 0) | (h.flags & H_MSG_CTRUNC ? MSG_CTRUNC : 0);
            hs_rearm(s, FD_READ | FD_OOB);
            return r;
        }
        if (e == H_EINTR)
            continue;
        if (e != H_EAGAIN || (flags & MSG_OOB))
            return hs_fail(SocketBase, hs_errno(e));
        hs_rearm(s, FD_READ | FD_OOB);
        if (s->nonblock || (flags & MSG_DONTWAIT))
            return hs_fail(SocketBase, EWOULDBLOCK);
        if ((error = hs_waitsock(SocketBase, s, H_POLLIN, &s->rcvtimeo)))
            return hs_fail(SocketBase, error);
    }

    AROS_LIBFUNC_EXIT
}
