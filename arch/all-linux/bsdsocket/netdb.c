/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Names of hosts, services and protocols.
*/

#include <aros/macros.h>
#include <proto/exec.h>
#include <proto/hostlib.h>
#include <string.h>

#include "bsdsocket_intern.h"

struct service
{
    const char *name;
    const char *alias;
    UWORD       port;
    UBYTE       proto;  /* 1 TCP, 2 UDP, 3 both */
};

/* The ones that programs ask for. Not the host's list: Android has none that may be read. */
static const struct service services[] =
{
    { "echo", NULL, 7, 3 }, { "discard", "sink", 9, 3 }, { "daytime", NULL, 13, 3 },
    { "chargen", "ttytst", 19, 3 }, { "ftp-data", NULL, 20, 1 }, { "ftp", NULL, 21, 1 },
    { "ssh", NULL, 22, 1 }, { "telnet", NULL, 23, 1 }, { "smtp", "mail", 25, 1 },
    { "time", "timserver", 37, 3 }, { "whois", "nicname", 43, 1 }, { "domain", "nameserver", 53, 3 },
    { "bootps", NULL, 67, 2 }, { "bootpc", NULL, 68, 2 }, { "tftp", NULL, 69, 2 },
    { "gopher", NULL, 70, 1 }, { "finger", NULL, 79, 1 }, { "http", "www", 80, 1 },
    { "kerberos", NULL, 88, 3 }, { "pop2", "postoffice", 109, 1 }, { "pop3", "pop-3", 110, 1 },
    { "sunrpc", "portmapper", 111, 3 }, { "auth", "ident", 113, 1 }, { "nntp", "readnews", 119, 1 },
    { "ntp", NULL, 123, 2 }, { "netbios-ns", NULL, 137, 3 }, { "netbios-dgm", NULL, 138, 3 },
    { "netbios-ssn", NULL, 139, 1 }, { "imap", "imap2", 143, 1 }, { "snmp", NULL, 161, 2 },
    { "snmp-trap", "snmptrap", 162, 2 }, { "irc", NULL, 194, 1 }, { "ldap", NULL, 389, 1 },
    { "https", NULL, 443, 1 }, { "microsoft-ds", NULL, 445, 1 }, { "submissions", "smtps", 465, 1 },
    { "exec", NULL, 512, 1 }, { "login", NULL, 513, 1 }, { "shell", "cmd", 514, 1 },
    { "syslog", NULL, 514, 2 }, { "printer", "spooler", 515, 1 }, { "submission", NULL, 587, 1 },
    { "ldaps", NULL, 636, 1 }, { "rsync", NULL, 873, 1 }, { "ftps", NULL, 990, 1 },
    { "imaps", NULL, 993, 1 }, { "pop3s", NULL, 995, 1 }, { "socks", NULL, 1080, 1 },
    { "nfs", NULL, 2049, 3 }, { "mysql", NULL, 3306, 1 }, { "rfb", "vnc", 5900, 1 },
    { "ircd", NULL, 6667, 1 }, { "http-alt", "webcache", 8080, 1 }
};

static const struct
{
    const char *name;
    const char *alias;
    int         proto;
} protocols[] =
{
    { "ip", "IP", 0 }, { "icmp", "ICMP", 1 }, { "igmp", "IGMP", 2 }, { "tcp", "TCP", 6 }, { "udp", "UDP", 17 },
    { "gre", "GRE", 47 }
};

#define NSERVICES   (sizeof(services) / sizeof(services[0]))
#define NPROTOCOLS  (sizeof(protocols) / sizeof(protocols[0]))

static BOOL same(const char *a, const char *b)
{
    return a && b && !strcmp(a, b);
}

static int proto_mask(const char *proto)
{
    return !proto ? 3 : same(proto, "tcp") ? 1 : same(proto, "udp") ? 2 : 0;
}

static struct servent *give_service(struct bsdsocketBase *SocketBase, const struct service *sv, int mask)
{
    struct servent *se = &SocketBase->se;

    SocketBase->se_aliases[0] = (char *)sv->alias;
    SocketBase->se_aliases[1] = NULL;
    se->s_name = (char *)sv->name;
    se->s_aliases = SocketBase->se_aliases;
    se->s_port = AROS_WORD2BE(sv->port);
    se->s_proto = (sv->proto & mask & 1) ? "tcp" : "udp";
    return se;
}

static const struct service *find_service(const char *name, int port, int mask)
{
    int i;

    for (i = 0; i < NSERVICES; i++)
        if ((services[i].proto & mask) &&
            (name ? same(name, services[i].name) || same(name, services[i].alias) : port == services[i].port))
            return &services[i];
    return NULL;
}

static struct protoent *give_protocol(struct bsdsocketBase *SocketBase, int i)
{
    struct protoent *pe = &SocketBase->pe;

    SocketBase->pe_aliases[0] = (char *)protocols[i].alias;
    SocketBase->pe_aliases[1] = NULL;
    pe->p_name = (char *)protocols[i].name;
    pe->p_aliases = SocketBase->pe_aliases;
    pe->p_proto = protocols[i].proto;
    return pe;
}

/*
 * An answer as struct hostent. buf NULL: in the base. Else all of it is in
 * buf, and NULL is returned if it does not fit.
 */
static struct hostent *give_host(struct bsdsocketBase *SocketBase, const struct hs_answer *ans,
                                 struct hostent *he, char *buf, LONG buflen)
{
    char **aliases = SocketBase->he_aliases;
    char **list = SocketBase->he_list;
    ULONG *addrs = SocketBase->he_addrs;
    char *name = SocketBase->he_name;
    ULONG i;

    if (buf)
    {
        IPTR skip = -(IPTR)buf & (sizeof(APTR) - 1);
        ULONG need = skip + (ans->count + 2) * sizeof(APTR) + ans->count * 4 + strlen(ans->name) + 1;

        if (buflen < 0 || need > buflen)
            return NULL;
        buf += skip;
        aliases = (char **)buf;
        list = aliases + 1;
        addrs = (ULONG *)(list + ans->count + 1);
        name = (char *)(addrs + ans->count);
    }
    else
        he = &SocketBase->he;

    aliases[0] = NULL;
    for (i = 0; i < ans->count; i++)
    {
        addrs[i] = ans->addrs[i];
        list[i] = (char *)&addrs[i];
    }
    list[i] = NULL;
    strcpy(name, ans->name);

    he->h_name = name;
    he->h_aliases = aliases;
    he->h_addrtype = AF_INET;
    he->h_length = 4;
    he->h_addr_list = list;
    return he;
}

/* A question for a name (or NULL) or an address, and the answer in ans. FALSE if there is none. */
static BOOL ask(struct bsdsocketBase *SocketBase, const char *name, const void *addr, LONG len, LONG type,
                struct hs_answer *ans, LONG *herr)
{
    ULONG a = 0;
    LONG error;

    if (!name)
    {
        if (type != AF_INET || len != 4 || !addr)
        {
            hs_fail(SocketBase, type != AF_INET ? EAFNOSUPPORT : EINVAL);
            *herr = NETDB_INTERNAL;
            return FALSE;
        }
        CopyMem(addr, &a, 4);
    }

    error = hs_resolve(SocketBase, name, a, ans);
    if (error)
    {
        hs_fail(SocketBase, error);
        *herr = NETDB_INTERNAL;
        return FALSE;
    }
    *herr = ans->herr;
    if (ans->herr)
        return FALSE;

    if (!name)
    {
        ans->addrs[0] = a;
        ans->count = 1;
    }
    return TRUE;
}

AROS_LH1(struct hostent *, gethostbyname,
         AROS_LHA(const char *, name, A0),
         struct bsdsocketBase *, SocketBase, 35, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hs_answer ans;
    LONG herr = HOST_NOT_FOUND;
    BOOL ok = name && ask(SocketBase, name, NULL, 0, 0, &ans, &herr);

    *SocketBase->herrnoPtr = herr;
    return ok ? give_host(SocketBase, &ans, NULL, NULL, 0) : NULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH3(struct hostent *, gethostbyaddr,
         AROS_LHA(const void *, addr, A0),
         AROS_LHA(int, len, D0),
         AROS_LHA(int, type, D1),
         struct bsdsocketBase *, SocketBase, 36, BSDSocket)
{
    AROS_LIBFUNC_INIT

    struct hs_answer ans;
    LONG herr;
    BOOL ok = ask(SocketBase, NULL, addr, len, type, &ans, &herr);

    *SocketBase->herrnoPtr = herr;
    return ok ? give_host(SocketBase, &ans, NULL, NULL, 0) : NULL;

    AROS_LIBFUNC_EXIT
}

static struct hostent *ask_r(struct bsdsocketBase *SocketBase, const char *name, const void *addr, LONG len, LONG type,
                             struct hostent *result, char *buf, LONG buflen, LONG *h_errnop)
{
    struct hs_answer ans;
    LONG herr = HOST_NOT_FOUND;
    struct hostent *he = NULL;

    if (!result || !buf)
    {
        hs_fail(SocketBase, EFAULT);
        herr = NETDB_INTERNAL;
    }
    else if (ask(SocketBase, name, addr, len, type, &ans, &herr))
    {
        he = give_host(SocketBase, &ans, result, buf, buflen);
        if (!he)
        {
            hs_fail(SocketBase, ERANGE);
            herr = NETDB_INTERNAL;
        }
    }
    if (h_errnop)
        *h_errnop = herr;
    return he;
}

AROS_LH5(struct hostent *, RS_gethostbyname_r,
         AROS_LHA(const char *, name, A0),
         AROS_LHA(struct hostent *, result, A1),
         AROS_LHA(char *, buf, A2),
         AROS_LHA(LONG, buflen, D0),
         AROS_LHA(LONG *, h_errnop, A3),
         struct bsdsocketBase *, SocketBase, 123, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return ask_r(SocketBase, name ? name : "", NULL, 0, 0, result, buf, buflen, h_errnop);
    AROS_LIBFUNC_EXIT
}

AROS_LH7(struct hostent *, RS_gethostbyaddr_r,
         AROS_LHA(const char *, addr, A0),
         AROS_LHA(LONG, len, D0),
         AROS_LHA(LONG, type, D1),
         AROS_LHA(struct hostent *, result, A1),
         AROS_LHA(char *, buf, A2),
         AROS_LHA(LONG, buflen, D2),
         AROS_LHA(LONG *, h_errnop, A3),
         struct bsdsocketBase *, SocketBase, 124, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return ask_r(SocketBase, NULL, addr, len, type, result, buf, buflen, h_errnop);
    AROS_LIBFUNC_EXIT
}

/* Networks have had no names for a long time */
AROS_LH1(struct netent *, getnetbyname,
         AROS_LHA(const char *, name, A0),
         struct bsdsocketBase *, SocketBase, 37, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return NULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH2(struct netent *, getnetbyaddr,
         AROS_LHA(long, net, D0),
         AROS_LHA(int, type, D1),
         struct bsdsocketBase *, SocketBase, 38, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return NULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH2(struct servent *, getservbyname,
         AROS_LHA(const char *, name, A0),
         AROS_LHA(const char *, proto, A1),
         struct bsdsocketBase *, SocketBase, 39, BSDSocket)
{
    AROS_LIBFUNC_INIT

    int mask = proto_mask(proto);
    const struct service *sv = name ? find_service(name, 0, mask) : NULL;

    return sv ? give_service(SocketBase, sv, mask) : NULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH2(struct servent *, getservbyport,
         AROS_LHA(int, port, D0),
         AROS_LHA(const char *, proto, A0),
         struct bsdsocketBase *, SocketBase, 40, BSDSocket)
{
    AROS_LIBFUNC_INIT

    int mask = proto_mask(proto);
    const struct service *sv = find_service(NULL, AROS_BE2WORD((UWORD)port), mask);

    return sv ? give_service(SocketBase, sv, mask) : NULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(struct protoent *, getprotobyname,
         AROS_LHA(const char *, name, A0),
         struct bsdsocketBase *, SocketBase, 41, BSDSocket)
{
    AROS_LIBFUNC_INIT

    int i;

    for (i = 0; i < NPROTOCOLS; i++)
        if (same(name, protocols[i].name) || same(name, protocols[i].alias))
            return give_protocol(SocketBase, i);
    return NULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(struct protoent *, getprotobynumber,
         AROS_LHA(int, proto, D0),
         struct bsdsocketBase *, SocketBase, 42, BSDSocket)
{
    AROS_LIBFUNC_INIT

    int i;

    for (i = 0; i < NPROTOCOLS; i++)
        if (protocols[i].proto == proto)
            return give_protocol(SocketBase, i);
    return NULL;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(void, setprotoent,
         AROS_LHA(int, stayopen, D0),
         struct bsdsocketBase *, SocketBase, 93, BSDSocket)
{
    AROS_LIBFUNC_INIT
    SocketBase->protopos = 0;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(void, endprotoent,
         struct bsdsocketBase *, SocketBase, 94, BSDSocket)
{
    AROS_LIBFUNC_INIT
    SocketBase->protopos = 0;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(struct protoent *, getprotoent,
         struct bsdsocketBase *, SocketBase, 95, BSDSocket)
{
    AROS_LIBFUNC_INIT
    return SocketBase->protopos < NPROTOCOLS ? give_protocol(SocketBase, SocketBase->protopos++) : NULL;
    AROS_LIBFUNC_EXIT
}

AROS_LH1(void, setservent,
         AROS_LHA(int, stayopen, D0),
         struct bsdsocketBase *, SocketBase, 96, BSDSocket)
{
    AROS_LIBFUNC_INIT
    SocketBase->servpos = 0;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(void, endservent,
         struct bsdsocketBase *, SocketBase, 97, BSDSocket)
{
    AROS_LIBFUNC_INIT
    SocketBase->servpos = 0;
    AROS_LIBFUNC_EXIT
}

AROS_LH0(struct servent *, getservent,
         struct bsdsocketBase *, SocketBase, 98, BSDSocket)
{
    AROS_LIBFUNC_INIT

    ULONG pos;

    /* A service of both protocols comes twice */
    while ((pos = SocketBase->servpos) < NSERVICES * 2)
    {
        int mask = 1 << (pos & 1);

        SocketBase->servpos++;
        if (services[pos / 2].proto & mask)
            return give_service(SocketBase, &services[pos / 2], mask);
    }
    return NULL;

    AROS_LIBFUNC_EXIT
}

/* -1 if it is not a number up to 65535 */
static LONG number(const char *s)
{
    LONG v = 0;

    if (!*s)
        return -1;
    for (; *s; s++)
    {
        if (*s < '0' || *s > '9')
            return -1;
        v = v * 10 + *s - '0';
        if (v > 65535)
            return -1;
    }
    return v;
}

struct ai_block
{
    struct addrinfo    ai;
    struct sockaddr_in sin;
    char               name[1];
};

AROS_LH1(void, RS_freeaddrinfo,
         AROS_LHA(struct addrinfo *, ai, A0),
         struct bsdsocketBase *, SocketBase, 135, BSDSocket)
{
    AROS_LIBFUNC_INIT

    while (ai)
    {
        struct addrinfo *next = ai->ai_next;

        FreeVec(ai);
        ai = next;
    }

    AROS_LIBFUNC_EXIT
}

AROS_LH4(LONG, RS_getaddrinfo,
         AROS_LHA(const char *, hostname, A0),
         AROS_LHA(const char *, servname, A1),
         AROS_LHA(const struct addrinfo *, hints, A2),
         AROS_LHA(struct addrinfo **, result, A3),
         struct bsdsocketBase *, SocketBase, 136, BSDSocket)
{
    AROS_LIBFUNC_INIT

    static const struct { UBYTE type, proto, mask; } kinds[] =
    {
        { SOCK_STREAM, IPPROTO_TCP, 1 }, { SOCK_DGRAM, IPPROTO_UDP, 2 }, { SOCK_RAW, 0, 0 }
    };
    LONG flags = hints ? hints->ai_flags : 0;
    LONG type = hints ? hints->ai_socktype : 0;
    LONG proto = hints ? hints->ai_protocol : 0;
    struct addrinfo *first = NULL, **link = &first;
    struct hs_answer ans;
    BOOL found = FALSE;
    LONG error;
    ULONG i;
    int k;

    *result = NULL;
    if (!hostname && !servname)
        return EAI_NONAME;
    if (hints && hints->ai_family != AF_UNSPEC && hints->ai_family != AF_INET)
        return EAI_FAMILY;
    if (type < 0 || type > SOCK_RAW)
        return EAI_SOCKTYPE;

    if (!hostname)
    {
        ans.count = 1;
        ans.name[0] = 0;
        hs_aton((flags & AI_PASSIVE) ? "0.0.0.0" : "127.0.0.1", &ans.addrs[0]);
    }
    else if (flags & AI_NUMERICHOST)
    {
        if (!hs_aton(hostname, &ans.addrs[0]))
            return EAI_NONAME;
        ans.count = 1;
        strncpy(ans.name, hostname, HOST_MAX - 1);
        ans.name[HOST_MAX - 1] = 0;
    }
    else
    {
        error = hs_resolve(SocketBase, hostname, 0, &ans);
        if (error)
        {
            hs_fail(SocketBase, error);
            return EAI_SYSTEM;
        }
        switch (ans.herr)
        {
        case NETDB_SUCCESS:     break;
        case HOST_NOT_FOUND:    return EAI_NONAME;
        case TRY_AGAIN:         return EAI_AGAIN;
        case NO_DATA:           return EAI_NODATA;
        default:                return EAI_FAIL;
        }
    }

    for (i = 0; i < ans.count; i++)
    {
        for (k = 0; k < 3; k++)
        {
            struct ai_block *b;
            LONG port = 0;

            if (type ? type != kinds[k].type : kinds[k].type == SOCK_RAW)
                continue;
            if (proto && kinds[k].proto && proto != kinds[k].proto)
                continue;
            if (servname && *servname)
            {
                port = number(servname);
                if (port < 0)
                {
                    const struct service *sv = (flags & AI_NUMERICSERV) ? NULL : find_service(servname, 0, kinds[k].mask);

                    if (!sv)
                        continue;
                    port = sv->port;
                }
            }
            found = TRUE;

            b = AllocVec(sizeof(*b) + strlen(ans.name), MEMF_PUBLIC | MEMF_CLEAR);
            if (!b)
            {
                while (first)
                {
                    struct addrinfo *next = first->ai_next;

                    FreeVec(first);
                    first = next;
                }
                return EAI_MEMORY;
            }
            b->sin.sin_len = sizeof(b->sin);
            b->sin.sin_family = AF_INET;
            b->sin.sin_port = AROS_WORD2BE(port);
            b->sin.sin_addr.s_addr = ans.addrs[i];
            b->ai.ai_flags = flags;
            b->ai.ai_family = AF_INET;
            b->ai.ai_socktype = kinds[k].type;
            b->ai.ai_protocol = kinds[k].proto ? kinds[k].proto : proto;
            b->ai.ai_addrlen = sizeof(b->sin);
            b->ai.ai_addr = (struct sockaddr *)&b->sin;
            if ((flags & AI_CANONNAME) && !first && hostname)
            {
                strcpy(b->name, ans.name);
                b->ai.ai_canonname = b->name;
            }
            *link = &b->ai;
            link = &b->ai.ai_next;
        }
    }
    if (!found)
        return EAI_SERVICE;

    *result = first;
    return 0;

    AROS_LIBFUNC_EXIT
}

AROS_LH1(STRPTR, RS_gai_strerror,
         AROS_LHA(LONG, code, D0),
         struct bsdsocketBase *, SocketBase, 137, BSDSocket)
{
    AROS_LIBFUNC_INIT

    static const char *const texts[] =
    {
        "Success", "Address family for hostname not supported", "Temporary failure in name resolution",
        "Invalid value for ai_flags", "Non-recoverable failure in name resolution", "ai_family not supported",
        "Memory allocation failure", "No address associated with hostname",
        "hostname nor servname provided, or not known", "servname not supported for ai_socktype",
        "ai_socktype not supported", "System error returned in errno"
    };

    return (STRPTR)(code >= 0 && code < sizeof(texts) / sizeof(texts[0]) ? texts[code] : "Unknown error");

    AROS_LIBFUNC_EXIT
}

AROS_LH7(LONG, RS_getnameinfo,
         AROS_LHA(const struct sockaddr *, sa, A0),
         AROS_LHA(LONG, salen, D0),
         AROS_LHA(char *, host, A1),
         AROS_LHA(LONG, hostlen, D1),
         AROS_LHA(char *, serv, A2),
         AROS_LHA(LONG, servlen, D2),
         AROS_LHA(LONG, flags, D3),
         struct bsdsocketBase *, SocketBase, 138, BSDSocket)
{
    AROS_LIBFUNC_INIT

    const struct sockaddr_in *sin = (const struct sockaddr_in *)sa;

    if (!sa || salen < sizeof(*sin) || sin->sin_family != AF_INET)
        return EAI_FAMILY;

    if (serv && servlen > 0)
    {
        UWORD port = AROS_BE2WORD(sin->sin_port);
        const struct service *sv = (flags & NI_NUMERICSERV) ? NULL : find_service(NULL, port, (flags & NI_DGRAM) ? 2 : 1);
        char num[8], *p = &num[7];
        const char *s = p;

        *p = 0;
        do
            *--p = '0' + port % 10;
        while (port /= 10);
        s = sv ? sv->name : p;
        if (strlen(s) >= servlen)
            return EAI_MEMORY;
        strcpy(serv, s);
    }

    if (host && hostlen > 0)
    {
        struct hs_answer ans;
        char num[16];
        const char *s = NULL;

        if (!(flags & NI_NUMERICHOST))
        {
            LONG error = hs_resolve(SocketBase, NULL, sin->sin_addr.s_addr, &ans);

            if (error)
            {
                hs_fail(SocketBase, error);
                return EAI_SYSTEM;
            }
            if (!ans.herr)
                s = ans.name;
            else if (flags & NI_NAMEREQD)
                return ans.herr == TRY_AGAIN ? EAI_AGAIN : EAI_NONAME;
        }
        if (!s)
        {
            hs_ntoa(sin->sin_addr.s_addr, num);
            s = num;
        }
        if (strlen(s) >= hostlen)
            return EAI_MEMORY;
        strcpy(host, s);
    }
    return 0;

    AROS_LIBFUNC_EXIT
}
