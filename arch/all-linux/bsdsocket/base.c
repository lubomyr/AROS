/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: What a program sets up in its base, and error texts.
*/

#include <proto/exec.h>
#include <proto/hostlib.h>
#include <string.h>

#include "bsdsocket_intern.h"

static const char *const errtexts[] =
{
    "Undefined error: 0", "Operation not permitted", "No such file or directory", "No such process",
    "Interrupted system call", "Input/output error", "Device not configured", "Argument list too long",
    "Exec format error", "Bad file descriptor", "No child processes", "Resource deadlock avoided",
    "Cannot allocate memory", "Permission denied", "Bad address", "Block device required", "Device busy",
    "File exists", "Cross-device link", "Operation not supported by device", "Not a directory",
    "Is a directory", "Invalid argument", "Too many open files in system", "Too many open files",
    "Inappropriate ioctl for device", "Text file busy", "File too large", "No space left on device",
    "Illegal seek", "Read-only file system", "Too many links", "Broken pipe",
    "Numerical argument out of domain", "Result too large", "Resource temporarily unavailable",
    "Operation now in progress", "Operation already in progress", "Socket operation on non-socket",
    "Destination address required", "Message too long", "Protocol wrong type for socket",
    "Protocol not available", "Protocol not supported", "Socket type not supported",
    "Operation not supported on socket", "Protocol family not supported",
    "Address family not supported by protocol family", "Address already in use",
    "Can't assign requested address", "Network is down", "Network is unreachable",
    "Network dropped connection on reset", "Software caused connection abort", "Connection reset by peer",
    "No buffer space available", "Socket is already connected", "Socket is not connected",
    "Can't send after socket shutdown", "Too many references: can't splice", "Connection timed out",
    "Connection refused", "Too many levels of symbolic links", "File name too long", "Host is down",
    "No route to host", "Directory not empty", "Too many processes", "Too many users",
    "Disc quota exceeded", "Stale NFS file handle", "Too many levels of remote in path",
    "RPC struct is bad", "RPC version wrong", "RPC prog. not avail", "Program version wrong",
    "Bad procedure for program", "No locks available", "Function not implemented",
    "Inappropriate file type or format"
};

static const char *const herrtexts[] =
{
    "Resolver Error 0 (no error)", "Unknown host", "Host name lookup failure", "Unknown server error",
    "No address associated with name"
};

static const char *const ioerrtexts[] =
{
    "Unknown error", "Device or unit failed to open", "Request aborted", "Command not supported by device",
    "Not a valid length", "Invalid address", "Device opens ok, but requested unit is busy",
    "Hardware failed self-test"
};

/* No SANA-II device is ours */
static const char *const s2errtexts[] = { "No error" };

#define TEXT(table, n) ((IPTR)((n) < sizeof(table) / sizeof(table[0]) ? table[n] : "Errlist lookup error"))

static BOOL set_errnoptr(struct bsdsocketBase *SocketBase, APTR ptr, int size)
{
    if ((size == 1 || size == 2 || size == 4) && !((IPTR)ptr & (size - 1)))
    {
        SocketBase->errnoPtr = ptr;
        SocketBase->errnoSize = size;
        return TRUE;
    }
    hs_fail(SocketBase, EINVAL);
    return FALSE;
}

static LONG get_errno(struct bsdsocketBase *SocketBase)
{
    if (!SocketBase->errnoPtr)
        return 0;
    return SocketBase->errnoSize == 1 ? *(BYTE *)SocketBase->errnoPtr :
           SocketBase->errnoSize == 2 ? *(WORD *)SocketBase->errnoPtr : *(LONG *)SocketBase->errnoPtr;
}

static void set_sigurg(struct bsdsocketBase *SocketBase, ULONG mask)
{
    ULONG i;

    SocketBase->sigurg = mask;
    for (i = 0; i < SocketBase->tsize; i++)
        if (SocketBase->table[i])
            hs_setnotify(SocketBase->table[i]);
}

AROS_LH3(void, SetSocketSignals,
         AROS_LHA(ULONG, intrmask, D0),
         AROS_LHA(ULONG, iomask, D1),
         AROS_LHA(ULONG, urgmask, D2),
         struct bsdsocketBase *, SocketBase, 22, BSDSocket)
{
    AROS_LIBFUNC_INIT

    SocketBase->sigintr = intrmask;
    SocketBase->sigio = iomask;
    set_sigurg(SocketBase, urgmask);

    AROS_LIBFUNC_EXIT
}

AROS_LH0(int, getdtablesize,
         struct bsdsocketBase *, SocketBase, 23, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return SocketBase->tsize;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(LONG, Errno,
         struct bsdsocketBase *, SocketBase, 27, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return get_errno(SocketBase);
    AROS_LIBFUNC_EXIT
}

AROS_LH2(void, SetErrnoPtr,
         AROS_LHA(void *, ptr, A0),
         AROS_LHA(int, size, D0),
         struct bsdsocketBase *, SocketBase, 28, BSDSocket)
{
    AROS_LIBFUNC_INIT
    set_errnoptr(SocketBase, ptr, size);
    AROS_LIBFUNC_EXIT
}

AROS_LH3(void, vsyslog,
         AROS_LHA(int, level, D0),
         AROS_LHA(const char *, format, A0),
         AROS_LHA(IPTR *, args, A1),
         struct bsdsocketBase *, SocketBase, 43, BSDSocket)
{
    AROS_LIBFUNC_INIT
    /* There is no system log to write to */
    AROS_LIBFUNC_EXIT
}

AROS_LH1(LONG, GetSocketEvents,
         AROS_LHA(ULONG *, eventsp, A0),
         struct bsdsocketBase *, SocketBase, 50, BSDSocket)
{
    AROS_LIBFUNC_INIT

    ULONG i;

    for (i = 0; i < SocketBase->tsize; i++)
    {
        struct hsock *s = SocketBase->table[i];

        if (s && s->evpend && s->owner == SocketBase)
        {
            Disable();
            *eventsp = s->evpend;
            s->evpend = 0;
            Enable();
            return i;
        }
    }
    *eventsp = 0;
    return -1;

    AROS_LIBFUNC_EXIT
}

/* A value the program can both get and set */
#define FIELD(code, field, type)                \
    case (code) << SBTB_CODE:                   \
        *data = (IPTR)SocketBase->field;        \
        break;                                  \
    case ((code) << SBTB_CODE) | SBTF_SET:      \
        SocketBase->field = (type)*data;        \
        break;

/* A text for a number, in the place of that number */
#define ERRTEXT(code, table)                    \
    case (code) << SBTB_CODE:                   \
        *data = TEXT(table, (UWORD)*data);      \
        break;

/* What this library does not have */
#define NONE(code)                              \
    case (code) << SBTB_CODE:                   \
        *data = 0;                              \
        break;

AROS_LH1(ULONG, SocketBaseTagList,
         AROS_LHA(struct TagItem *, tags, A0),
         struct bsdsocketBase *, SocketBase, 49, BSDSocket)
{
    AROS_LIBFUNC_INIT

    ULONG index = 1;

    for (; tags->ti_Tag != TAG_END; tags++, index++)
    {
        ULONG tag = tags->ti_Tag;
        IPTR *data;

        if (!(tag & TAG_USER))
        {
            switch (tag)
            {
            case TAG_IGNORE:
                break;
            case TAG_MORE:
                tags = (struct TagItem *)tags->ti_Data;
                tags--;
                break;
            case TAG_SKIP:
                tags += tags->ti_Data;
                break;
            default:
                return index;
            }
            continue;
        }

        data = (tag & SBTF_REF) ? (IPTR *)tags->ti_Data : &tags->ti_Data;
        if (!data)
            return index;

        switch ((UWORD)tag & ~SBTF_REF)
        {
        FIELD(SBTC_BREAKMASK, sigintr, ULONG)
        FIELD(SBTC_SIGIOMASK, sigio, ULONG)
        FIELD(SBTC_SIGEVENTMASK, sigevent, ULONG)
        FIELD(SBTC_SIG_ADDRESS_CHANGE_MASK, sigother[0], ULONG)
        FIELD(SBTC_SIG_RECONFIG_MASK, sigother[1], ULONG)
        FIELD(SBTC_SIG_HOSTNAME_CHANGE_MASK, sigother[2], ULONG)
        FIELD(SBTC_FDCALLBACK, fdcallback, APTR)
        FIELD(SBTC_LOGSTAT, logstat, UBYTE)
        FIELD(SBTC_LOGTAGPTR, logtag, IPTR)
        FIELD(SBTC_LOGFACILITY, logfacility, UWORD)
        FIELD(SBTC_LOGMASK, logmask, UBYTE)
        FIELD(68 /* SBTC_ERROR_HOOK */, errorhook, APTR)

        case SBTC_SIGURGMASK << SBTB_CODE:
            *data = SocketBase->sigurg;
            break;
        case (SBTC_SIGURGMASK << SBTB_CODE) | SBTF_SET:
            set_sigurg(SocketBase, *data);
            break;

        case SBTC_ERRNO << SBTB_CODE:
            *data = get_errno(SocketBase);
            break;
        case (SBTC_ERRNO << SBTB_CODE) | SBTF_SET:
            hs_fail(SocketBase, *data);
            break;
        case SBTC_HERRNO << SBTB_CODE:
            *data = *SocketBase->herrnoPtr;
            break;
        case (SBTC_HERRNO << SBTB_CODE) | SBTF_SET:
            *SocketBase->herrnoPtr = *data;
            break;

        case SBTC_DTABLESIZE << SBTB_CODE:
            *data = SocketBase->tsize;
            break;
        case (SBTC_DTABLESIZE << SBTB_CODE) | SBTF_SET:
            if ((WORD)*data > 0)
                hs_setsize(SocketBase, (UWORD)*data);
            break;

        ERRTEXT(SBTC_ERRNOSTRPTR, errtexts)
        ERRTEXT(SBTC_HERRNOSTRPTR, herrtexts)
        ERRTEXT(SBTC_IOERRNOSTRPTR, ioerrtexts)
        ERRTEXT(SBTC_S2ERRNOSTRPTR, s2errtexts)
        ERRTEXT(SBTC_S2WERRNOSTRPTR, s2errtexts)

        case (SBTC_ERRNOBYTEPTR << SBTB_CODE) | SBTF_SET:
            if (!set_errnoptr(SocketBase, (APTR)*data, 1))
                return index;
            break;
        case (SBTC_ERRNOWORDPTR << SBTB_CODE) | SBTF_SET:
            if (!set_errnoptr(SocketBase, (APTR)*data, 2))
                return index;
            break;
        case (SBTC_ERRNOLONGPTR << SBTB_CODE) | SBTF_SET:
            if (!set_errnoptr(SocketBase, (APTR)*data, 4))
                return index;
            break;

        case SBTC_HERRNOLONGPTR << SBTB_CODE:
            *data = (IPTR)SocketBase->herrnoPtr;
            break;
        case (SBTC_HERRNOLONGPTR << SBTB_CODE) | SBTF_SET:
            SocketBase->herrnoPtr = *data ? (int *)*data : &SocketBase->herrnoVal;
            break;

        case SBTC_RELEASESTRPTR << SBTB_CODE:
            *data = (IPTR)"bsdsocket.library 4.1 (sockets of the host)";
            break;

        NONE(40)    /* packet filter channels */
        NONE(41)    /* routing */
        NONE(47)    /* interfaces */
        NONE(50)    /* monitoring */
        NONE(51)    /* sharing of bases */
        NONE(53)    /* statistics */
        NONE(54)    /* list of name servers */
        NONE(58)    /* IP filter */
        NONE(61)    /* mbufs */
        NONE(63)    /* servers */
        NONE(SBTC_RECONFIG_STATE)
        NONE(SBTC_RECONFIG_GENERATION)
        case (SBTC_RECONFIG_ACK << SBTB_CODE) | SBTF_SET:
            break;
        case 59 << SBTB_CODE:       /* getservent() and such */
        case 60 << SBTB_CODE:       /* inet_ntop() and such */
            *data = 1;
            break;

        default:
            return index;
        }
    }
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH2(int, gethostname,
         AROS_LHA(char *, name, A0),
         AROS_LHA(size_t, namelen, D0),
         struct bsdsocketBase *, SocketBase, 47, BSDSocket)
{
    AROS_LIBFUNC_INIT

    int r, e;

    if (!name || !namelen)
        return hs_fail(SocketBase, EINVAL);
    HOST(r, e, LibC->gethostname(name, namelen));
    name[namelen - 1] = 0;
    return r < 0 ? hs_fail(SocketBase, hs_errno(e)) : 0;

    AROS_LIBFUNC_EXIT
}

/* The address of this machine, as the way out to the network has it */
AROS_LH0(long, gethostid,
         struct bsdsocketBase *, SocketBase, 48, BSDSocket)
{
    AROS_LIBFUNC_INIT

    /* An address for documentation (RFC 5737). Connecting UDP sends nothing. */
    struct h_sockaddr_in ha = { H_AF_INET, 0x0900, 0 };
    unsigned int len = sizeof(ha);
    ULONG addr = 0;
    int h, e;

    hs_aton("192.0.2.1", &ha.addr);
    HOST(h, e, LibC->socket(H_AF_INET, SOCK_DGRAM | H_SOCK_NONBLOCK | H_SOCK_CLOEXEC, 0));
    if (h >= 0)
    {
        HostLib_Lock();
        if (LibC->connect(h, &ha, sizeof(ha)) == 0 && LibC->getsockname(h, &ha, &len) == 0)
            addr = ha.addr;
        LibC->close(h);
        HOST_BARRIER
        HostLib_Unlock();
    }
    if (!addr)
        hs_aton("127.0.0.1", &addr);
    return addr;

    AROS_LIBFUNC_EXIT
}
