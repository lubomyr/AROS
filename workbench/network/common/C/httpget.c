/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: HTTPGet, fetch a file over HTTP.
*/
/******************************************************************************

    NAME

        HTTPGet

    SYNOPSIS

        URL/A,TO/K,QUIET/S

    LOCATION

        C:

    FUNCTION

        Fetches a file from a web server. HTTPS is not supported.

    INPUTS

        URL   --  http://host[:port]/path
        TO    --  File to write. By default it is named as in the URL. "*" is
                  the console.
        QUIET --  Print errors only.

    RESULT

        RETURN_ERROR if the server can't be reached or refuses, RETURN_FAIL if
        the file can't be written or is not complete.

******************************************************************************/

#include <dos/dos.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/bsdsocket.h>
#include <sys/socket.h>
#include <sys/errno.h>
#include <netinet/in.h>
#include <netdb.h>

#include <stdlib.h>
#include <string.h>

const char version[] = "$VER: HTTPGet 1.0 (23.12.2026)";

struct Library *SocketBase;

#define HOSTLEN     256
#define PATHLEN     2048
#define HEADLEN     16384
#define BUFLEN      32768
#define REDIRECTS   5

static char host[HOSTLEN], path[PATHLEN], location[PATHLEN];
static char head[HEADLEN + 1];
static char buf[BUFLEN];

static void neterror(CONST_STRPTR what)
{
    LONG error = Errno();
    struct TagItem tags[] =
    {
        { SBTM_GETVAL(SBTC_ERRNOSTRPTR), error },
        { TAG_DONE }
    };

    SocketBaseTagList(tags);
    if (error == EINTR)
        PrintFault(ERROR_BREAK, "HTTPGet");
    else
        Printf("HTTPGet: %s: %s\n", what, (STRPTR)tags[0].ti_Data);
}

/* The value of a header line, or NULL */
static char *header(CONST_STRPTR name)
{
    ULONG len = strlen(name);
    char *line = head;

    while ((line = strstr(line, "\r\n")))
    {
        line += 2;
        if (!strncasecmp(line, name, len) && line[len] == ':')
        {
            line += len + 1;
            while (*line == ' ' || *line == '\t')
                line++;
            return line;
        }
    }
    return NULL;
}

static BOOL parse_url(CONST_STRPTR url, ULONG *port)
{
    CONST_STRPTR p, end;

    if (!strncasecmp(url, "http://", 7))
        url += 7;
    else if (strstr(url, "://"))
    {
        Printf("HTTPGet: only http:// is supported: %s\n", url);
        return FALSE;
    }

    for (end = url; *end && *end != '/' && *end != '?' && *end != '#'; end++);
    for (p = url; p < end && *p != ':'; p++);
    if (p == url || p - url >= HOSTLEN)
    {
        Printf("HTTPGet: no host in the URL\n");
        return FALSE;
    }
    CopyMem(url, host, p - url);
    host[p - url] = 0;
    *port = p < end ? strtoul(p + 1, NULL, 10) : 80;
    if (*port == 0 || *port > 65535)
    {
        Printf("HTTPGet: bad port\n");
        return FALSE;
    }

    path[0] = '/';
    strncpy(path + (*end == '/' ? 0 : 1), end, PATHLEN - 2);
    path[strcspn(path, "#")] = 0;
    return TRUE;
}

static LONG connect_to(ULONG port)
{
    struct hostent *he = gethostbyname(host);
    struct sockaddr_in sin;
    LONG s = -1;
    int i;

    if (!he)
    {
        if (CheckSignal(SIGBREAKF_CTRL_C))
            PrintFault(ERROR_BREAK, "HTTPGet");
        else
            Printf("HTTPGet: host not found: %s\n", host);
        return -1;
    }

    for (i = 0; he->h_addr_list[i]; i++)
    {
        s = socket(AF_INET, SOCK_STREAM, 0);
        if (s < 0)
            break;
        memset(&sin, 0, sizeof(sin));
        sin.sin_len = sizeof(sin);
        sin.sin_family = AF_INET;
        sin.sin_port = htons(port);
        CopyMem(he->h_addr_list[i], &sin.sin_addr, 4);
        if (connect(s, (struct sockaddr *)&sin, sizeof(sin)) == 0)
            return s;

        i = Errno() == EINTR ? -1 : i;
        CloseSocket(s);
        s = -1;
        if (i < 0)
            break;
    }
    neterror(host);
    return -1;
}

int main(void)
{
    enum { ARG_URL, ARG_TO, ARG_QUIET, ARG_COUNT };
    IPTR args[ARG_COUNT] = { 0 };
    struct RDArgs *rda;
    CONST_STRPTR url, to;
    BPTR out = BNULL;
    BOOL console = FALSE;
    LONG s = -1, r = 0, rc = RETURN_ERROR;
    ULONG port, len, redirects, status = 0;
    unsigned long long total = 0, expected = 0, shown = 0;
    char *body = NULL, *value;
    BOOL known = FALSE;

    rda = ReadArgs("URL/A,TO/K,QUIET/S", args, NULL);
    if (!rda)
    {
        PrintFault(IoErr(), "HTTPGet");
        return RETURN_FAIL;
    }
    SocketBase = OpenLibrary("bsdsocket.library", 4);
    if (!SocketBase)
    {
        Printf("HTTPGet: no bsdsocket.library\n");
        FreeArgs(rda);
        return RETURN_FAIL;
    }

    url = (CONST_STRPTR)args[ARG_URL];
    for (redirects = 0;; redirects++)
    {
        static const char *const parts[] = { "GET ", path, " HTTP/1.0\r\nHost: ", host,
            "\r\nUser-Agent: HTTPGet/1.0 (AROS)\r\nAccept: */*\r\nConnection: close\r\n\r\n" };
        int i;

        if (!parse_url(url, &port) || (s = connect_to(port)) < 0)
            goto out;

        for (i = 0; i < 5; i++)
        {
            len = strlen(parts[i]);
            if (send(s, parts[i], len, 0) != len)
            {
                neterror(host);
                goto out;
            }
        }

        len = 0;
        body = NULL;
        do
        {
            r = recv(s, head + len, HEADLEN - len, 0);
            if (r < 0)
            {
                neterror(host);
                goto out;
            }
            len += r;
            head[len] = 0;
            body = strstr(head, "\r\n\r\n");
        } while (!body && r > 0 && len < HEADLEN);
        if (!body || strncmp(head, "HTTP/", 5) || !strchr(head, ' '))
        {
            Printf("HTTPGet: %s: this is not a web server\n", host);
            goto out;
        }
        body[2] = 0;
        body += 4;
        len -= body - head;

        status = strtoul(strchr(head, ' '), NULL, 10);
        value = header("Location");
        if (status < 300 || status >= 400 || !value)
            break;

        for (i = 0; i < PATHLEN - 1 && value[i] >= ' '; i++)
            location[i] = value[i];
        location[i] = 0;
        CloseSocket(s);
        s = -1;
        if (redirects == REDIRECTS)
        {
            Printf("HTTPGet: too many redirects\n");
            goto out;
        }
        if (location[0] == '/' && location[1] != '/')
        {
            /* On the same server */
            char *p = buf;

            strcpy(p, "http://");
            strcat(p, host);
            p += strlen(p);
            *p++ = ':';
            for (i = 10000; i; i /= 10)
                if (port >= i)
                    *p++ = '0' + port / i % 10;
            strcpy(p, location);
            strncpy(location, buf, PATHLEN - 1);
        }
        url = location;
        if (!args[ARG_QUIET])
            Printf("%s\n", url);
    }

    if (status != 200)
    {
        value = strstr(head, "\r\n");
        *value = 0;
        Printf("HTTPGet: %s\n", strchr(head, ' ') + 1);
        goto out;
    }
    if ((value = header("Content-Length")))
    {
        expected = strtoull(value, NULL, 10);
        known = TRUE;
    }

    to = (CONST_STRPTR)args[ARG_TO];
    if (!to)
    {
        char *p = strchr(path, '?');

        if (p)
            *p = 0;
        to = strrchr(path, '/') + 1;
        if (!*to)
            to = "index.html";
    }
    rc = RETURN_FAIL;
    console = !strcmp(to, "*");
    out = console ? Output() : Open(to, MODE_NEWFILE);
    if (!out)
    {
        PrintFault(IoErr(), to);
        goto out;
    }

    CopyMem(body, buf, len);
    r = len;
    for (;;)
    {
        if (r > 0 && (console ? FWrite(out, buf, 1, r) : Write(out, buf, r)) != r)
        {
            PrintFault(IoErr(), to);
            goto out;
        }
        total += r;
        if (!args[ARG_QUIET] && !console && (total - shown >= 256 * 1024 || (known && total >= expected)))
        {
            shown = total;
            if (known && expected)
                Printf("\r%s: %ld KB, %ld%% ", to, (long)(total / 1024), (long)(total * 100 / expected));
            else
                Printf("\r%s: %ld KB ", to, (long)(total / 1024));
            Flush(Output());
        }
        if (known && total >= expected)
            break;
        r = recv(s, buf, BUFLEN, 0);
        if (r == 0)
            break;
        if (r < 0)
        {
            Printf("\n");
            neterror(host);
            goto out;
        }
    }
    if (!args[ARG_QUIET] && !console)
    {
        if (!known)
            Printf("\r%s: %ld KB ", to, (long)(total / 1024));
        Printf("\n");
    }
    if (known && total < expected)
        Printf("HTTPGet: the server closed the connection too early\n");
    else
        rc = RETURN_OK;

out:
    if (out && !console)
        Close(out);
    if (s >= 0)
        CloseSocket(s);
    CloseLibrary(SocketBase);
    FreeArgs(rda);
    return rc;
}
