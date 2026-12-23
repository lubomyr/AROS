/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Asking the host for names and addresses.

    The host's resolver waits for the network, so it runs in a thread of its
    own. The end of a pipe that closes tells when it is done, and we wait for
    that as for a socket.
*/

#include <proto/exec.h>
#include <proto/hostlib.h>

#include "bsdsocket_intern.h"

enum { RQ_RUNNING, RQ_DONE, RQ_ABANDONED };

/* Belongs to the thread and to the caller. Who comes last frees it. */
struct request
{
    int     state;
    int     wfd;
    BOOL    reverse;
    ULONG   addr;
    int     error;
    ULONG   count;
    ULONG   addrs[ADDRS_MAX];
    char    name[HOST_MAX];     /* question and answer */
};

/*
 * This is code of the host: nothing of AROS may be used here. All signals are
 * blocked, so that those for AROS go to its own thread.
 */
static void *resolver_thread(void *arg)
{
    struct request *rq = arg;
    int wfd = rq->wfd;
    int i;

    if (rq->reverse)
    {
        struct h_sockaddr_in ha;

        ha.family = H_AF_INET;
        ha.port = 0;
        ha.addr = rq->addr;
        for (i = 0; i < 8; i++)
            ((volatile UBYTE *)ha.zero)[i] = 0;
        rq->error = LibC->getnameinfo(&ha, sizeof(ha), rq->name, HOST_MAX, NULL, 0,
#ifdef HOST_OS_android
                                      H_NI_NAMEREQD_BIONIC);
#else
                                      H_NI_NAMEREQD_GLIBC);
#endif
    }
    else
    {
        struct h_addrinfo *hints = LibC->calloc(1, sizeof(*hints));
        struct h_addrinfo *res = NULL, *ai;

        if (!hints)
            rq->error = 3;
        else
        {
            hints->flags = H_AI_CANONNAME;
            hints->family = H_AF_INET;
            hints->socktype = SOCK_STREAM;
            rq->error = LibC->getaddrinfo(rq->name, NULL, hints, &res);
            LibC->free(hints);
        }
        if (!rq->error)
        {
            if (res && res->canonname)
            {
                for (i = 0; i < HOST_MAX - 1 && res->canonname[i]; i++)
                    ((volatile char *)rq->name)[i] = res->canonname[i];
                rq->name[i] = 0;
            }
            for (ai = res; ai && rq->count < ADDRS_MAX; ai = ai->next)
                if (ai->family == H_AF_INET && ai->addr)
                    rq->addrs[rq->count++] = ai->addr->addr;
            if (res)
                LibC->freeaddrinfo(res);
        }
    }

    if (__atomic_exchange_n(&rq->state, RQ_DONE, __ATOMIC_ACQ_REL) == RQ_ABANDONED)
        LibC->free(rq);
    LibC->close(wfd);
    return NULL;
}

static int herr_in(int error)
{
#ifdef HOST_OS_android
    switch (error)
    {
    case 0:                     return NETDB_SUCCESS;
    case 2:                     return TRY_AGAIN;
    case 7: case 8:             return HOST_NOT_FOUND;
    }
#else
    switch (error)
    {
    case 0:                     return NETDB_SUCCESS;
    case -3:                    return TRY_AGAIN;
    case -2: case -5:           return HOST_NOT_FOUND;
    }
#endif
    return NO_RECOVERY;
}

static BOOL is_localhost(const char *s)
{
    const char *l = "localhost";

    while (*l && (*s | 0x20) == *l)
        s++, l++;
    return !*l && !*s;
}

static LONG no_name(struct hs_answer *ans)
{
    ans->herr = HOST_NOT_FOUND;
    return 0;
}

/*
 * The addresses of a name, or if name is NULL, the name of an address. 0 if
 * ans->herr tells what came of it, or an error.
 */
LONG hs_resolve(struct bsdsocketBase *SocketBase, const char *name, ULONG addr, struct hs_answer *ans)
{
    struct request *rq;
    struct h_sigset all, old;
    struct h_pollfd p;
    unsigned long thread;
    int fds[2], r, e, i;
    LONG ready, error = 0;

    ans->herr = NETDB_SUCCESS;
    ans->count = 0;
    if (name)
    {
        for (i = 0; name[i]; i++)
        {
            if (i == HOST_MAX - 1)
                return no_name(ans);
            ans->name[i] = name[i];
        }
        ans->name[i] = 0;
        if (!i)
            return no_name(ans);

        /* These need no one to be asked */
        if (hs_aton(name, &ans->addrs[0]) || (is_localhost(name) && hs_aton("127.0.0.1", &ans->addrs[0])))
        {
            ans->count = 1;
            return 0;
        }
    }

    HOST(r, e, LibC->pipe2(fds, H_O_CLOEXEC));
    if (r < 0)
        return hs_errno(e);
    HOST(rq, e, LibC->calloc(1, sizeof(*rq)));
    if (!rq)
    {
        HOST(r, e, LibC->close(fds[0]));
        HOST(r, e, LibC->close(fds[1]));
        return ENOMEM;
    }

    rq->state = RQ_RUNNING;
    rq->wfd = fds[1];
    rq->reverse = !name;
    rq->addr = addr;
    if (name)
        CopyMem(ans->name, rq->name, HOST_MAX);
    for (i = 0; i < sizeof(all.bits) / sizeof(all.bits[0]); i++)
        all.bits[i] = ~0UL;

    HostLib_Lock();
    LibC->fcntl(fds[0], H_F_SETOWN, LibC->getpid());
    LibC->fcntl(fds[0], H_F_SETFL, H_O_NONBLOCK | H_O_ASYNC);
    /* The thread gets the signal mask of its maker */
    LibC->sigprocmask(H_SIG_SETMASK, &all, &old);
    r = PThread->pthread_create(&thread, NULL, resolver_thread, rq);
    if (!r)
        PThread->pthread_detach(thread);
    LibC->sigprocmask(H_SIG_SETMASK, &old, NULL);
    HOST_BARRIER
    HostLib_Unlock();

    if (r)
    {
        HOST(i, e, LibC->close(fds[0]));
        HOST(i, e, LibC->close(fds[1]));
        HostLib_Lock();
        LibC->free(rq);
        HOST_BARRIER
        HostLib_Unlock();
        return hs_errno(r);
    }

    p.fd = fds[0];
    p.events = H_POLLIN;
    ready = hs_poll(SocketBase, &p, 1, NULL, 0, &error);

    if (__atomic_exchange_n(&rq->state, RQ_ABANDONED, __ATOMIC_ACQ_REL) == RQ_DONE)
    {
        if (ready > 0)
        {
            ans->herr = herr_in(rq->error);
            ans->count = rq->count;
            CopyMem(rq->addrs, ans->addrs, sizeof(ans->addrs));
            CopyMem(rq->name, ans->name, HOST_MAX);
            if (!ans->herr && name && !ans->count)
                ans->herr = NO_DATA;
        }
        HostLib_Lock();
        LibC->free(rq);
        HOST_BARRIER
        HostLib_Unlock();
    }
    HOST(r, e, LibC->close(fds[0]));

    return ready > 0 ? 0 : error;
}
