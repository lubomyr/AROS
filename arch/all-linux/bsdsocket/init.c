/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Library start up, and what every program gets with its base.
*/

#include <aros/symbolsets.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/hostlib.h>

#include "bsdsocket_intern.h"

#ifdef HOST_OS_android
#define LIBC_NAME       "libc.so"
#define ERRNO_NAME      "__errno"
#else
#define LIBC_NAME       "libc.so.6"
#define PTHREAD_NAME    "libpthread.so.0"
#define ERRNO_NAME      "__errno_location"
#endif

APTR HostLibBase;
struct LibCInterface *LibC;
struct LibPThreadInterface *PThread;
int *HostErrno;
struct SignalSemaphore SockLock;

/* The order is that of struct LibCInterface */
static const char *libc_symbols[] =
{
    "socket", "bind", "listen", "accept4", "connect", "sendto", "recvfrom",
    "sendmsg", "recvmsg", "shutdown", "setsockopt", "getsockopt", "getsockname",
    "getpeername", "ioctl", "fcntl", "poll", "close", "pipe2", "write", "getpid",
    "gethostname", "getaddrinfo", "freeaddrinfo", "getnameinfo", "calloc", "free",
    "sigprocmask", ERRNO_NAME, NULL
};

static const char *pthread_symbols[] =
{
    "pthread_create", "pthread_detach", NULL
};

static int Init(struct bsdsocketBase *SocketBase)
{
    APTR libc;
    ULONG missing = 0;

    HostLibBase = OpenResource("hostlib.resource");
    if (!HostLibBase)
        return FALSE;

    libc = HostLib_Open(LIBC_NAME, NULL);
    if (!libc)
        return FALSE;
    LibC = (struct LibCInterface *)HostLib_GetInterface(libc, libc_symbols, &missing);
    if (!LibC || missing)
        return FALSE;

    missing = 0;
    PThread = (struct LibPThreadInterface *)HostLib_GetInterface(libc, pthread_symbols, &missing);
#ifdef PTHREAD_NAME
    if (!PThread || missing)
    {
        APTR lib = HostLib_Open(PTHREAD_NAME, NULL);

        missing = 0;
        PThread = lib ? (struct LibPThreadInterface *)HostLib_GetInterface(lib, pthread_symbols, &missing) : NULL;
    }
#endif
    if (!PThread || missing)
        return FALSE;

    HostLib_Lock();
    HostErrno = LibC->errno_location();
    HOST_BARRIER
    HostLib_Unlock();

    InitSemaphore(&SockLock);
    return hs_waitinit();
}

static int Open(struct bsdsocketBase *SocketBase)
{
    /* The base is a copy of the library's own, which no one has written to */
    SocketBase->task = FindTask(NULL);
    SocketBase->errnoPtr = &SocketBase->errnoVal;
    SocketBase->errnoSize = sizeof(SocketBase->errnoVal);
    SocketBase->herrnoPtr = &SocketBase->herrnoVal;
    SocketBase->sigintr = SIGBREAKF_CTRL_C;
    SocketBase->logfacility = 1 << 3;   /* LOG_USER */
    SocketBase->logmask = 0xFF;

    return hs_setsize(SocketBase, DTABLE_DEFAULT);
}

static int Close(struct bsdsocketBase *SocketBase)
{
    ULONG i;

    for (i = 0; i < SocketBase->tsize; i++)
    {
        struct hsock *s = SocketBase->table[i];

        if (s)
        {
            SocketBase->table[i] = NULL;
            hs_disown(SocketBase, s);
            hs_unref(s);
        }
    }
    FreeVec(SocketBase->table);
    SocketBase->table = NULL;
    SocketBase->tsize = 0;

    return TRUE;
}

ADD2INITLIB(Init, 0)
ADD2OPENLIB(Open, 0)
ADD2CLOSELIB(Close, 0)
