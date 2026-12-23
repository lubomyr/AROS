#ifndef BSDSOCKET_HOST_H
#define BSDSOCKET_HOST_H
/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: The host's side of the socket interface: Linux and Android.

    The headers of the host can't be used together with those of AROS, which
    define the same names with other values. What is needed from them is spelled
    out here. The numbers are those of all Linux ports but alpha, mips, parisc
    and sparc.
*/

#include <exec/types.h>
#include <stddef.h>

#define H_AF_INET               2

#define H_SOCK_NONBLOCK         0x800
#define H_SOCK_CLOEXEC          0x80000

#define H_SOL_SOCKET            1
#define H_SO_ERROR              4

#define H_MSG_OOB               0x01
#define H_MSG_PEEK              0x02
#define H_MSG_DONTROUTE         0x04
#define H_MSG_CTRUNC            0x08
#define H_MSG_TRUNC             0x20
#define H_MSG_DONTWAIT          0x40
#define H_MSG_EOR               0x80
#define H_MSG_NOSIGNAL          0x4000

#define H_F_SETFL               4
#define H_F_SETOWN              8
#define H_O_NONBLOCK            0x800
#define H_O_ASYNC               0x2000
#define H_O_CLOEXEC             0x80000

#define H_FIONREAD              0x541B
#define H_SIOCATMARK            0x8905

#define H_POLLIN                0x01
#define H_POLLPRI               0x02
#define H_POLLOUT               0x04
#define H_POLLERR               0x08
#define H_POLLHUP               0x10
#define H_POLLNVAL              0x20

#define H_SIGIO                 29
#define H_SIG_BLOCK             0
#define H_SIG_SETMASK           2

#define H_EACCES        13
#define H_EINTR                 4
#define H_EAGAIN                11
#define H_EINPROGRESS           115

#define H_NI_NAMEREQD_GLIBC     8
#define H_NI_NAMEREQD_BIONIC    4
#define H_AI_CANONNAME          2

struct h_sockaddr_in
{
    UWORD   family;
    UWORD   port;
    ULONG   addr;
    UBYTE   zero[8];
};

struct h_pollfd
{
    int     fd;
    short   events;
    short   revents;
};

struct h_iovec
{
    void   *base;
    size_t  len;
};

struct h_msghdr
{
    void           *name;
    unsigned int    namelen;
    struct h_iovec *iov;
    size_t          iovlen;     /* int in Android's own header, but the kernel's is this */
    void           *control;
    size_t          controllen;
    int             flags;
};

struct h_addrinfo
{
    int     flags;
    int     family;
    int     socktype;
    int     protocol;
    unsigned int addrlen;
#ifdef HOST_OS_android
    char   *canonname;
    struct h_sockaddr_in *addr;
#else
    struct h_sockaddr_in *addr;
    char   *canonname;
#endif
    struct h_addrinfo *next;
};

/* Big enough for a signal set of any libc */
struct h_sigset
{
    unsigned long bits[128 / sizeof(unsigned long)];
};

/* The order is that of libc_symbols[] in init.c */
struct LibCInterface
{
    int     (*socket)(int domain, int type, int protocol);
    int     (*bind)(int fd, const struct h_sockaddr_in *addr, unsigned int len);
    int     (*listen)(int fd, int backlog);
    int     (*accept4)(int fd, struct h_sockaddr_in *addr, unsigned int *len, int flags);
    int     (*connect)(int fd, const struct h_sockaddr_in *addr, unsigned int len);
    ssize_t (*sendto)(int fd, const void *buf, size_t len, int flags, const struct h_sockaddr_in *to, unsigned int tolen);
    ssize_t (*recvfrom)(int fd, void *buf, size_t len, int flags, struct h_sockaddr_in *from, unsigned int *fromlen);
    ssize_t (*sendmsg)(int fd, const struct h_msghdr *msg, int flags);
    ssize_t (*recvmsg)(int fd, struct h_msghdr *msg, int flags);
    int     (*shutdown)(int fd, int how);
    int     (*setsockopt)(int fd, int level, int name, const void *val, unsigned int len);
    int     (*getsockopt)(int fd, int level, int name, void *val, unsigned int *len);
    int     (*getsockname)(int fd, struct h_sockaddr_in *addr, unsigned int *len);
    int     (*getpeername)(int fd, struct h_sockaddr_in *addr, unsigned int *len);
    int     (*ioctl)(int fd, unsigned long request, ...);
    int     (*fcntl)(int fd, int cmd, ...);
    int     (*poll)(struct h_pollfd *fds, unsigned long n, int timeout);
    int     (*close)(int fd);
    int     (*pipe2)(int *fds, int flags);
    ssize_t (*write)(int fd, const void *buf, size_t len);
    int     (*getpid)(void);
    int     (*gethostname)(char *name, size_t len);
    int     (*getaddrinfo)(const char *node, const char *service, const struct h_addrinfo *hints, struct h_addrinfo **res);
    void    (*freeaddrinfo)(struct h_addrinfo *res);
    int     (*getnameinfo)(const struct h_sockaddr_in *addr, unsigned int len, char *host, size_t hostlen, char *serv, size_t servlen, int flags);
    void   *(*calloc)(size_t n, size_t size);
    void    (*free)(void *ptr);
    int     (*sigprocmask)(int how, const struct h_sigset *set, struct h_sigset *old);
    int    *(*errno_location)(void);
};

/* Separate, as before glibc 2.34 these were in a library of their own */
struct LibPThreadInterface
{
    int     (*pthread_create)(unsigned long *thread, const void *attr, void *(*start)(void *), void *arg);
    int     (*pthread_detach)(unsigned long thread);
};

#endif
