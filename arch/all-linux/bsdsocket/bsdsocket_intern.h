#ifndef BSDSOCKET_INTERN_H
#define BSDSOCKET_INTERN_H
/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: bsdsocket.library on top of the sockets of the host.
*/

#include <exec/libraries.h>
#include <exec/lists.h>
#include <exec/semaphores.h>
#include <exec/tasks.h>
#include <devices/timer.h>
#include <utility/tagitem.h>
#include <aros/libcall.h>

#include <sys/types.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/errno.h>
#include <netinet/in.h>
#define KERNEL                  /* no inline calls into this very library */
#include <netdb.h>
#undef KERNEL
#include <bsdsocket/socketbasetags.h>

#include "host.h"

#define DTABLE_DEFAULT  64      /* what an fd_set holds */
#define DTABLE_MAX      1024
#define FD_FIRST        3       /* 0 to 2 are taken for the standard streams by many programs */
#define HOST_MAX        256
#define ADDRS_MAX       16
#define IOV_MAX_NATIVE  1024

enum { SS_NEW, SS_CONNECTING, SS_CONNECTED, SS_LISTENING };

/* A socket. Descriptors of one or more programs refer to it. */
struct hsock
{
    struct MinNode  node;       /* in NotifyList, while notify is set */
    struct bsdsocketBase *owner; /* gets the signals */
    int             fd;         /* the host's */
    ULONG           refs;
    LONG            type;
    LONG            protocol;
    UBYTE           state;
    UBYTE           notify;
    UBYTE           nonblock;
    UBYTE           async;      /* FIOASYNC */
    WORD            seen;       /* readiness that SIGIO or SIGURG was already sent for */
    ULONG           evmask;     /* SO_EVENTMASK */
    ULONG           evdone;     /* reported, and not to be reported again until rearmed */
    ULONG           evpend;     /* for GetSocketEvents() */
    struct timeval  sndtimeo;
    struct timeval  rcvtimeo;
    struct linger   linger;
};

/* One per program */
struct bsdsocketBase
{
    struct Library  lib;
    struct hsock  **table;
    ULONG           tsize;
    struct Task    *task;

    APTR            errnoPtr;
    UBYTE           errnoSize;
    LONG            errnoVal;
    int            *herrnoPtr;
    int             herrnoVal;

    ULONG           sigintr;
    ULONG           sigio;
    ULONG           sigurg;
    ULONG           sigevent;
    ULONG           sigother[3]; /* kept for the program, never sent */
    APTR            fdcallback;
    IPTR            logstat;
    IPTR            logtag;
    IPTR            logfacility;
    IPTR            logmask;
    APTR            errorhook;

    /* What the resolver functions return */
    char            ntoa[16];
    struct hostent  he;
    char           *he_aliases[1];
    char           *he_list[ADDRS_MAX + 1];
    ULONG           he_addrs[ADDRS_MAX];
    char            he_name[HOST_MAX];
    struct servent  se;
    char           *se_aliases[2];
    struct protoent pe;
    char           *pe_aliases[2];
    ULONG           servpos;
    ULONG           protopos;
};

extern APTR HostLibBase;
extern struct LibCInterface *LibC;
extern struct LibPThreadInterface *PThread;
extern int *HostErrno;
extern struct SignalSemaphore SockLock;     /* reference counts, released sockets */

#ifdef __GNUC__
#define HOST_BARRIER asm volatile("":::"memory");
#endif

/* r = call to the host, e = its errno */
#define HOST(r, e, call)            \
    do {                            \
        HostLib_Lock();             \
        r = (call);                 \
        HOST_BARRIER                \
        e = *HostErrno;             \
        HostLib_Unlock();           \
    } while (0)

/* wait.c */
#define HP_READY(p) (((p)->revents & (p)->events) || \
    (((p)->revents & (H_POLLERR | H_POLLHUP)) && ((p)->events & (H_POLLIN | H_POLLOUT))))
LONG hs_poll(struct bsdsocketBase *SocketBase, struct h_pollfd *pfd, ULONG n, const struct timeval *tv, ULONG usersigs, LONG *error);
LONG hs_waitsock(struct bsdsocketBase *SocketBase, struct hsock *s, WORD events, const struct timeval *tv);
void hs_setnotify(struct hsock *s);
void hs_rearm(struct hsock *s, ULONG events);
BOOL hs_waitinit(void);

/* util.c */
LONG hs_errno(int hosterr);
int hs_fail(struct bsdsocketBase *SocketBase, LONG error);
struct hsock *hs_get(struct bsdsocketBase *SocketBase, int fd);
struct hsock *hs_new(struct bsdsocketBase *SocketBase, int hostfd, LONG type, LONG protocol);
void hs_unref(struct hsock *s);
LONG hs_allocfd(struct bsdsocketBase *SocketBase, struct hsock *s, LONG *fd);
LONG hs_freefd(struct bsdsocketBase *SocketBase, int fd);
BOOL hs_setsize(struct bsdsocketBase *SocketBase, ULONG size);
void hs_disown(struct bsdsocketBase *SocketBase, struct hsock *s);
LONG hs_addrin(const struct sockaddr *sa, ULONG len, struct h_sockaddr_in *h);
void hs_addrout(const struct h_sockaddr_in *h, ULONG hlen, struct sockaddr *sa, socklen_t *len);
BOOL hs_aton(const char *s, ULONG *addr);
void hs_ntoa(ULONG addr, char *buf);

/* resolver.c */
struct hs_answer
{
    int     herr;
    ULONG   count;
    ULONG   addrs[ADDRS_MAX];
    char    name[HOST_MAX];
};
LONG hs_resolve(struct bsdsocketBase *SocketBase, const char *name, ULONG addr, struct hs_answer *ans);

#endif
