/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Host fixture for exec.library RawDoFmt() called from 68k code. The two
    functions that read the arguments and write the text come verbatim from
    m68kemu_thunks.c, through run_rawdofmt_args.py.
*/
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t UBYTE; typedef uint16_t UWORD; typedef int16_t WORD; typedef uint32_t ULONG; typedef int32_t LONG;
typedef uintptr_t IPTR; typedef int BOOL;
#define MEMF_CLEAR 0x10000

struct M68KEmuContext { UBYTE *mem; ULONG mem_size; };

static UBYTE mem[0x1000];

static void *m68k_to_host(struct M68KEmuContext *ctx, ULONG a) { return a && a < ctx->mem_size ? ctx->mem + a : NULL; }
static void *AllocMem(size_t size, ULONG flags) { (void)flags; return calloc(1, size); }

#include "rawdofmt_args_extracted.inc"

static int failed, checks;

static void check(const char *fmt, const UBYTE *stream, ULONG size, const char *want)
{
    struct M68KEmuContext ctx = { mem, sizeof(mem) };
    char text[128];
    ULONG used, len;
    int n;
    IPTR *args;

    memcpy(mem + 0x100, stream, size);
    args = translate_fmt_args(&ctx, fmt, 0x100, &n, &used);
    len = fmt_text(fmt, args, n, text, sizeof(text));
    free(args);
    checks++;
    if (strcmp(text, want) || len != strlen(want) || used != size)
    {
        printf("FAIL '%s': '%s' (length %u, %u bytes read), not '%s' (%u bytes)\n", fmt, text,
               (unsigned)len, (unsigned)used, want, (unsigned)size);
        failed++;
    }
}

int main(void)
{
    static const UBYTE high[] = { 0xd7, 0xbb, 0x7a, 0x9f }, minus[] = { 0xff, 0xff, 0xff, 0xfe };
    static const UBYTE bstr[] = { 0, 0, 0, 0x80, 0, 0, 0, 7 }, none[4] = { 0 };
    static const UBYTE both[] = { 0xff, 0xfe, 0x80, 0x00, 0x00, 0x01, 0xff, 0xfd };

    check("%08lx", high, 4, "d7bb7a9f");
    check("%lu", minus, 4, "4294967294");
    check("%ld", minus, 4, "-2");
    check("%x", minus, 2, "ffff");
    check("%u", minus, 2, "65535");
    check("%d", minus, 2, "-1");
    check("%d %lx %d", both, 8, "-2 80000001 -3");
    /* a BSTR: an address in longwords, of a length byte and unterminated text */
    memcpy(mem + 0x200, "\3RAMxyz", 7);
    check("%b:", bstr, 4, "RAM:");
    check("%lb %ld", bstr, 8, "RAM 7");
    check("<%-5b>", bstr, 4, "<RAM  >");
    check("<%b>", none, 4, "<>");
    printf("RawDoFmt arguments: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
