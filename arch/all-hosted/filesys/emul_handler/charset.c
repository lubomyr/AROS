/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Conversion of file names between UTF-8 and AROS character sets.
*/

#include <aros/debug.h>

#include <string.h>
#include <strings.h>

#include "emul_intern.h"

/*
 * Characters which the AROS character set doesn't have are represented by their
 * UTF-8 bytes in form of %XX, where XX is always 80 or greater. So every file can
 * be accessed. If a real name already contains something looking this way, its
 * percent sign is replaced with %25. The conversion is completely reversible.
 */

struct emulcharset
{
    const char  *name;
    const UWORD *table;     /* Unicode values for 0x80 - 0xFF, NULL if they are the same */
};

static const UWORD windows1251[128] =
{
    0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
    0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x0098, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
    0x00A0, 0x040E, 0x045E, 0x0408, 0x00A4, 0x0490, 0x00A6, 0x00A7, 0x0401, 0x00A9, 0x0404, 0x00AB, 0x00AC, 0x00AD, 0x00AE, 0x0407,
    0x00B0, 0x00B1, 0x0406, 0x0456, 0x0491, 0x00B5, 0x00B6, 0x00B7, 0x0451, 0x2116, 0x0454, 0x00BB, 0x0458, 0x0405, 0x0455, 0x0457,
    0x0410, 0x0411, 0x0412, 0x0413, 0x0414, 0x0415, 0x0416, 0x0417, 0x0418, 0x0419, 0x041A, 0x041B, 0x041C, 0x041D, 0x041E, 0x041F,
    0x0420, 0x0421, 0x0422, 0x0423, 0x0424, 0x0425, 0x0426, 0x0427, 0x0428, 0x0429, 0x042A, 0x042B, 0x042C, 0x042D, 0x042E, 0x042F,
    0x0430, 0x0431, 0x0432, 0x0433, 0x0434, 0x0435, 0x0436, 0x0437, 0x0438, 0x0439, 0x043A, 0x043B, 0x043C, 0x043D, 0x043E, 0x043F,
    0x0440, 0x0441, 0x0442, 0x0443, 0x0444, 0x0445, 0x0446, 0x0447, 0x0448, 0x0449, 0x044A, 0x044B, 0x044C, 0x044D, 0x044E, 0x044F
};

static const struct emulcharset charsets[] =
{
    {"ISO-8859-1"  , NULL       },
    {"windows-1251", windows1251},
    {NULL          , NULL       }
};

const struct emulcharset *FindCharset(const char *name)
{
    const struct emulcharset *cs;

    for (cs = charsets; cs->name; cs++)
    {
        if (!strcasecmp(cs->name, name))
            return cs;
    }
    return NULL;
}

static int hexdigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Returns value of XX if it's a byte of an UTF-8 sequence, otherwise -1 */
static int hexbyte(const char *s)
{
    int hi = hexdigit(s[0]);
    int lo = (hi < 8) ? -1 : hexdigit(s[1]);

    return (lo < 0) ? -1 : (hi << 4) | lo;
}

/* Checks if the text after a percent sign makes this sign ambiguous */
static BOOL ambiguous(const char *s)
{
    while (s[0] == '2' && s[1] == '5')
        s += 2;

    return hexbyte(s) >= 0;
}

/* Decodes one non-ASCII character. Returns its length, or 0 if it isn't valid UTF-8 */
static int getutf8(const UBYTE *s, ULONG *code)
{
    ULONG c, min;
    int i, len;

    if ((s[0] & 0xE0) == 0xC0)
    {
        len = 2;
        c   = s[0] & 0x1F;
        min = 0x80;
    }
    else if ((s[0] & 0xF0) == 0xE0)
    {
        len = 3;
        c   = s[0] & 0x0F;
        min = 0x800;
    }
    else if ((s[0] & 0xF8) == 0xF0)
    {
        len = 4;
        c   = s[0] & 0x07;
        min = 0x10000;
    }
    else
        return 0;

    for (i = 1; i < len; i++)
    {
        /* This also stops at the end of the string */
        if ((s[i] & 0xC0) != 0x80)
            return 0;
        c = (c << 6) | (s[i] & 0x3F);
    }

    if (c < min)
        return 0;

    *code = c;
    return len;
}

/* Returns 0 if there's no such character */
static UBYTE fromunicode(const struct emulcharset *cs, ULONG code)
{
    int i;

    if (!cs->table)
        return (code < 0x100) ? code : 0;

    for (i = 0; i < 128; i++)
    {
        if (cs->table[i] == code)
            return i + 0x80;
    }
    return 0;
}

/*
 * Convert a host name to AROS one. Without a character set the name is just copied.
 * The result is always terminated. Returns FALSE if it didn't fit in.
 */
BOOL HostToAROSName(const struct emulcharset *cs, const char *src, char *dest, ULONG size)
{
    static const char hex[] = "0123456789ABCDEF";
    const UBYTE *s = (const UBYTE *)src;
    char *end = dest + size - 1;

    while (*s)
    {
        char buf[12];
        int i, len = 1, used = 1;

        buf[0] = *s;
        if (!cs)
            ;
        else if (*s == '%')
        {
            if (ambiguous((const char *)s + 1))
            {
                buf[1] = '2';
                buf[2] = '5';
                len = 3;
            }
        }
        else if (*s >= 0x80)
        {
            ULONG code;
            UBYTE c = 0;

            used = getutf8(s, &code);
            if (used)
                c = fromunicode(cs, code);
            else
                used = 1;

            if (c)
                buf[0] = c;
            else
            {
                len = 0;
                for (i = 0; i < used; i++)
                {
                    buf[len++] = '%';
                    buf[len++] = hex[s[i] >> 4];
                    buf[len++] = hex[s[i] & 0x0F];
                }
            }
        }

        if (len > end - dest)
        {
            *dest = 0;
            return FALSE;
        }
        for (i = 0; i < len; i++)
            *dest++ = buf[i];
        s += used;
    }

    *dest = 0;
    return TRUE;
}

/*
 * Convert an AROS name to host one. The destination must have HOSTNAME_SIZE() bytes.
 * Returns pointer to the terminating zero.
 */
char *AROSToHostName(const struct emulcharset *cs, const char *src, char *dest)
{
    const UBYTE *s = (const UBYTE *)src;

    while (*s)
    {
        ULONG code = *s;

        if (cs && (code == '%'))
        {
            int byte = hexbyte((const char *)s + 1);

            if (byte >= 0)
            {
                *dest++ = byte;
                s += 3;
                continue;
            }
            if (s[1] == '2' && s[2] == '5' && ambiguous((const char *)s + 3))
                s += 2;
        }
        s++;

        if (!cs || (code < 0x80))
        {
            *dest++ = code;
            continue;
        }

        if (cs->table)
            code = cs->table[code - 0x80];
        if (code < 0x800)
            *dest++ = 0xC0 | (code >> 6);
        else
        {
            *dest++ = 0xE0 | (code >> 12);
            *dest++ = 0x80 | ((code >> 6) & 0x3F);
        }
        *dest++ = 0x80 | (code & 0x3F);
    }

    *dest = 0;
    return dest;
}
