/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Host fixture for utility.library PackStructureTags() and
    UnpackStructureTags() called from 68k code. The functions come verbatim
    from m68kemu_tags.c, through run_structure_tags.py.
*/
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t UBYTE; typedef int8_t BYTE; typedef uint16_t UWORD; typedef int16_t WORD;
typedef uint32_t ULONG; typedef int32_t LONG; typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define TAG_DONE   0
#define TAG_IGNORE 1
#define TAG_MORE   2
#define TAG_SKIP   3

/* utility/pack.h */
#define PSTF_EXISTS 0x04000000
#define PSTF_PACK   0x20000000
#define PSTF_UNPACK 0x40000000
#define PSTF_SIGNED 0x80000000
#define PKCTRL_UBYTE   0x00000000
#define PKCTRL_BYTE    0x80000000
#define PKCTRL_UWORD   0x08000000
#define PKCTRL_WORD    0x88000000
#define PKCTRL_ULONG   0x10000000
#define PKCTRL_LONG    0x90000000
#define PKCTRL_BIT     0x18000000
#define PKCTRL_FLIPBIT 0x98000000

struct M68KEmuContext { UBYTE *mem; ULONG mem_size; };
static UBYTE mem[0x1000];
static ULONG areg[3];

static ULONG M68KEmu_GetA(void *cpu, int n) { (void)cpu; return areg[n]; }
static BOOL m68k_in_mem(struct M68KEmuContext *ctx, ULONG a, ULONG n) { return a && a < ctx->mem_size && n <= ctx->mem_size - a; }
static UWORD m68k_read16(struct M68KEmuContext *ctx, ULONG a) { return ctx->mem[a] << 8 | ctx->mem[a + 1]; }
static ULONG m68k_read32(struct M68KEmuContext *ctx, ULONG a) { return (ULONG)m68k_read16(ctx, a) << 16 | m68k_read16(ctx, a + 2); }
static void m68k_write16(struct M68KEmuContext *ctx, ULONG a, UWORD v) { ctx->mem[a] = v >> 8; ctx->mem[a + 1] = (UBYTE)v; }
static void m68k_write32(struct M68KEmuContext *ctx, ULONG a, ULONG v) { m68k_write16(ctx, a, v >> 16); m68k_write16(ctx, a + 2, (UWORD)v); }

#include "structure_tags_extracted.inc"

#define BASE  0x80010000
#define BASE2 0x80020000
#define FIELD(kind, tag, bit, offset) ((kind) | (ULONG)(tag) << 16 | (ULONG)(bit) << 13 | (offset))
#define TABLE  0x100
#define TAGS   0x200
#define PACK   0x400
#define VALUES 0x600

static struct M68KEmuContext ctx = { mem, sizeof(mem) };
static int failed, checks;

static void check(const char *what, ULONG got, ULONG want)
{
    checks++;
    if (got != want)
    {
        printf("FAIL %s: %08x, not %08x\n", what, got, want);
        failed++;
    }
}

static void longs(ULONG at, const ULONG *v, int n)
{
    while (n--)
    {
        m68k_write32(&ctx, at, *v++);
        at += 4;
    }
}

int main(void)
{
    static const ULONG table[] =
    {
        BASE,
        FIELD(PKCTRL_UWORD, 1, 0, 0), FIELD(PKCTRL_WORD, 2, 0, 2), FIELD(PKCTRL_UBYTE, 3, 0, 4),
        FIELD(PKCTRL_BYTE, 4, 0, 5), FIELD(PKCTRL_ULONG, 5, 0, 8), FIELD(PKCTRL_BIT, 6, 2, 6),
        FIELD(PKCTRL_FLIPBIT, 7, 7, 6), FIELD(PKCTRL_BIT, 8, 0, 6),
        FIELD(PKCTRL_BIT | PSTF_EXISTS, 9, 1, 6), FIELD(PKCTRL_UBYTE | PSTF_PACK, 10, 0, 7),
        FIELD(PKCTRL_UWORD | PSTF_UNPACK, 11, 0, 12), FIELD(PKCTRL_UWORD, 12, 0, 14),
        0xFFFFFFFF, BASE2, FIELD(PKCTRL_LONG, 0x3FF, 0, 16), 0
    };
    static const ULONG more[] = { BASE + 7, 0, BASE + 8, 0, BASE + 9, 0, BASE + 10, 0x77, BASE + 11, 0x1234, BASE2 + 0x3FF, 0xFFFFFFF0, TAG_DONE, 0 };
    static const ULONG tags[] = { TAG_IGNORE, 0, BASE + 1, 6, BASE + 2, 0xFFFFFFFE, BASE + 3, 0x181, BASE + 4, 0xFFFFFFFD, TAG_SKIP, 1, BASE + 5, 1, BASE + 5, 0x12345678, BASE + 6, 5, TAG_MORE, TAGS + 0x80 };
    ULONG out[2 * 12 + 1] = { 0 };

    longs(TABLE, table, sizeof(table) / 4);
    longs(TAGS, tags, sizeof(tags) / 4);
    longs(TAGS + 0x80, more, sizeof(more) / 4);
    mem[PACK + 6] = 1;
    mem[PACK + 14] = 0xAA;
    areg[0] = PACK; areg[1] = TABLE; areg[2] = TAGS;
    check("fields packed", pack_structure(&ctx, NULL, FALSE), 11);
    check("words", m68k_read32(&ctx, PACK), 0x0006FFFE);
    check("bytes and bits", m68k_read32(&ctx, PACK + 4), 0x81FD8600);
    check("longword", m68k_read32(&ctx, PACK + 8), 0x12345678);
    check("only packed, and no tag", m68k_read32(&ctx, PACK + 12), 0x1234AA00);
    check("second base", m68k_read32(&ctx, PACK + 16), 0xFFFFFFF0);

    for (int i = 0; i < 12; i++)
    {
        out[2 * i] = i < 11 ? BASE + 1 + i : BASE2 + 0x3FF;
        out[2 * i + 1] = VALUES + 4 * i;
        m68k_write32(&ctx, VALUES + 4 * i, 0xDEADBEEF);
    }
    longs(TAGS, out, 25);
    mem[PACK + 7] = 0x42;
    check("fields unpacked", pack_structure(&ctx, NULL, TRUE), 11);
    {
        static const ULONG want[] = { 6, 0xFFFFFFFE, 0x81, 0xFFFFFFFD, 0x12345678, 1, 0, 0, 1, 0x42, 0xDEADBEEF, 0xFFFFFFF0 };
        char name[16];

        for (int i = 0; i < 12; i++)
        {
            snprintf(name, sizeof(name), "value %d", i + 1);
            check(name, m68k_read32(&ctx, VALUES + 4 * i), want[i]);
        }
    }
    /* a structure or a table outside the program's memory is not touched */
    areg[0] = sizeof(mem) - 2; areg[2] = TAGS;
    check("end of memory", pack_structure(&ctx, NULL, TRUE), 1);
    areg[1] = 0xFFFFF000;
    check("no table", pack_structure(&ctx, NULL, FALSE), 0);
    printf("structure tags: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
