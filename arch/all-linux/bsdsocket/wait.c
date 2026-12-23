/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Waiting for the network.

    All of AROS is one process of the host, so no call to the host may wait:
    every socket is non-blocking there, and SIGIO tells when something happened
    to one. SIGIO is an interrupt of AROS. It wakes the tasks that wait here,
    and they look for themselves.
*/

#define __KERNEL_NOLIBBASE__

#include <devices/timer.h>
#include <exec/interrupts.h>
#include <proto/exec.h>
#include <proto/hostlib.h>
#include <proto/kernel.h>

#include "bsdsocket_intern.h"

struct waiter
{
    struct MinNode   node;
    struct Task     *task;
    ULONG            sigs;
    struct h_pollfd *pfd;
    ULONG            n;
};

static struct MinList WaitList;         /* both changed under Disable() */
static struct MinList NotifyList;
static struct timerequest TimerReq;     /* an open timer.device to copy from */

/*
 * What has happened to a socket whose program wants signals: called from the
 * interrupt, or with interrupts off.
 */
static void check_socket(struct hsock *s)
{
    struct bsdsocketBase *owner = s->owner;
    struct h_pollfd p = { s->fd, H_POLLIN | H_POLLPRI | H_POLLOUT, 0 };
    ULONG ev = 0;
    WORD fresh;

    if (LibC->poll(&p, 1, 0) <= 0)
        p.revents = 0;

    /* A new TCP socket counts as hung up */
    if (s->state == SS_NEW && s->type == SOCK_STREAM)
        return;

    fresh = p.revents & ~s->seen;
    s->seen = p.revents;

    if (owner && s->async)
    {
        if (owner->sigio && ((p.revents & (H_POLLIN | H_POLLERR | H_POLLHUP)) || (fresh & H_POLLOUT)))
            Signal(owner->task, owner->sigio);
    }
    if (owner && owner->sigurg && (fresh & H_POLLPRI))
        Signal(owner->task, owner->sigurg);

    if (!s->evmask)
        return;

    if (s->state == SS_LISTENING)
    {
        if (p.revents & H_POLLIN)
            ev = FD_ACCEPT;
    }
    else if (s->state == SS_CONNECTING)
    {
        if (p.revents & (H_POLLERR | H_POLLHUP))
            ev = FD_ERROR;
        else if (p.revents & H_POLLOUT)
        {
            s->state = SS_CONNECTED;
            ev = FD_CONNECT | FD_WRITE;
        }
    }
    else
    {
        if (p.revents & H_POLLERR)
            ev |= FD_ERROR;
        if (p.revents & H_POLLPRI)
            ev |= FD_OOB;
        if (p.revents & H_POLLOUT)
            ev |= FD_WRITE;
        if (p.revents & H_POLLHUP)
            ev |= FD_CLOSE;
        if (p.revents & H_POLLIN)
        {
            UBYTE c;

            if (s->type == SOCK_STREAM &&
                LibC->recvfrom(s->fd, &c, 1, H_MSG_PEEK | H_MSG_DONTWAIT, NULL, NULL) == 0)
                ev |= FD_CLOSE;
            else
                ev |= FD_READ;
        }
    }

    ev &= s->evmask & ~s->evdone;
    if (ev)
    {
        s->evdone |= ev;
        s->evpend |= ev;
        if (owner && owner->sigevent)
            Signal(owner->task, owner->sigevent);
    }
}

static void sigio_handler(void *unused1, void *unused2)
{
    struct waiter *w;
    struct hsock *s;

    ForeachNode(&WaitList, w)
    {
        if (LibC->poll(w->pfd, w->n, 0) != 0)
            Signal(w->task, w->sigs);
    }
    ForeachNode(&NotifyList, s)
        check_socket(s);
}

BOOL hs_waitinit(void)
{
    APTR KernelBase = OpenResource("kernel.resource");

    NEWLIST(&WaitList);
    NEWLIST(&NotifyList);

    if (!KernelBase)
        return FALSE;
    if (OpenDevice("timer.device", UNIT_MICROHZ, &TimerReq.tr_node, 0))
        return FALSE;

    return KrnAddIRQHandler(H_SIGIO, sigio_handler, NULL, NULL) != NULL;
}

/*
 * Wait until one of the sockets is ready, for at most tv (NULL: for ever), or
 * for one of usersigs. Returns how many are ready, 0 if time is up or a signal
 * came, or -1 and an error. The signals are left set for the program to see.
 */
LONG hs_poll(struct bsdsocketBase *SocketBase, struct h_pollfd *pfd, ULONG n, const struct timeval *tv, ULONG usersigs, LONG *error)
{
    struct waiter w;
    struct MsgPort port;
    struct timerequest treq;
    ULONG brk = SocketBase->sigintr & ~usersigs;
    LONG ready, r, e;
    BYTE sigbit;
    ULONG i;

#define POLL()                                          \
    do {                                                \
        HOST(r, e, LibC->poll(pfd, n, 0));              \
        for (i = 0, ready = 0; r > 0 && i < n; i++)     \
            if (HP_READY(&pfd[i]))                      \
                ready++;                                \
    } while (r < 0 && e == H_EINTR)

    POLL();
    if (ready || (tv && !tv->tv_sec && !tv->tv_usec))
        return ready;

    sigbit = AllocSignal(-1);
    if (sigbit == -1)
    {
        *error = ENOBUFS;
        return -1;
    }

    w.task = FindTask(NULL);
    w.sigs = 1UL << sigbit;
    w.pfd = pfd;
    w.n = n;
    Disable();
    AddTail((struct List *)&WaitList, (struct Node *)&w.node);
    Enable();

    if (tv)
    {
        port.mp_Node.ln_Type = NT_MSGPORT;
        port.mp_Node.ln_Name = NULL;
        port.mp_Node.ln_Pri = 0;
        port.mp_Flags = PA_SIGNAL;
        port.mp_SigBit = sigbit;
        port.mp_SigTask = w.task;
        NEWLIST(&port.mp_MsgList);

        treq = TimerReq;
        treq.tr_node.io_Message.mn_ReplyPort = &port;
        treq.tr_node.io_Command = TR_ADDREQUEST;
        treq.tr_time.tv_secs = tv->tv_sec;
        treq.tr_time.tv_micro = tv->tv_usec;
        SendIO(&treq.tr_node);
    }

    for (;;)
    {
        ULONG sigs;

        POLL();
        if (ready)
            break;
        if (tv && CheckIO(&treq.tr_node))
            break;

        sigs = Wait(w.sigs | usersigs | brk);
        if (sigs & (usersigs | brk))
        {
            SetSignal(sigs & (usersigs | brk), sigs & (usersigs | brk));
            if (sigs & brk)
            {
                *error = EINTR;
                ready = -1;
            }
            break;
        }
    }

    if (tv)
    {
        if (!CheckIO(&treq.tr_node))
            AbortIO(&treq.tr_node);
        WaitIO(&treq.tr_node);
    }
    Disable();
    Remove((struct Node *)&w.node);
    Enable();
    FreeSignal(sigbit);

    return ready;
}

/* Wait for one socket. 0, or EINTR, or EWOULDBLOCK if tv, unless zero, is up. */
LONG hs_waitsock(struct bsdsocketBase *SocketBase, struct hsock *s, WORD events, const struct timeval *tv)
{
    struct h_pollfd p = { s->fd, events, 0 };
    LONG error = 0;
    LONG r = hs_poll(SocketBase, &p, 1, (tv->tv_sec || tv->tv_usec) ? tv : NULL, 0, &error);

    return r > 0 ? 0 : r < 0 ? error : EWOULDBLOCK;
}

/* Put a socket on the list of those whose program wants signals, or take it off */
void hs_setnotify(struct hsock *s)
{
    BOOL want = s->owner && (s->async || s->evmask || s->owner->sigurg);

    Disable();
    if (want && !s->notify)
        AddTail((struct List *)&NotifyList, (struct Node *)&s->node);
    else if (!want && s->notify)
        Remove((struct Node *)&s->node);
    s->notify = want;
    if (want)
        check_socket(s);
    Enable();
}

/* The program did what the events ask for: they may be reported again */
void hs_rearm(struct hsock *s, ULONG events)
{
    if (!s->notify)
        return;

    Disable();
    s->evdone &= ~events;
    if (s->evmask)
        check_socket(s);
    Enable();
}
