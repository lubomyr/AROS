/*
    Copyright (C) 2027, The AROS Development Team. All rights reserved.

    Host test of paula_in_step() of rom/m68kemu/m68kemu_chipset.c: channels
    that were started together report the end of a buffer together.
*/
#include <stdint.h>
#include <stdio.h>

typedef uint16_t UWORD; typedef uint32_t ULONG; typedef int BOOL;
#define TRUE 1
#define FALSE 0
#define INTF_AUD0 0x80
struct IOAudio { ULONG ioa_Length; UWORD ioa_Cycles; };
struct M68KPaulaChan { BOOL dma, watched; UWORD per, start; ULONG turns; struct IOAudio *cur; };
struct M68KPaula { struct M68KPaulaChan ch[4]; };
struct M68KEmuContext { struct { UWORD intena; } chipset; };

#include "paula_in_step.inc"

static int fails;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); fails++; } } while (0)

static struct M68KEmuContext ctx;
static struct M68KPaula p;
static struct IOAudio io[4];

static void reset(void)
{
    ctx.chipset.intena = 0;
    for (int i = 0; i < 4; i++)
    {
        io[i] = (struct IOAudio){ 4096, 1 };
        p.ch[i] = (struct M68KPaulaChan){ TRUE, TRUE, 80, 3, 7, &io[i] };
    }
}

int main(void)
{
    reset();
    CHECK(!paula_in_step(&ctx, &p, 0, 1));          /* the others still play */
    CHECK(!paula_in_step(&ctx, &p, 2, 7));          /* one of them still plays */
    CHECK(paula_in_step(&ctx, &p, 0, 15));
    p.ch[3].dma = FALSE;
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); p.ch[3].cur = NULL;
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); p.ch[3].start = 4;                     /* started on its own */
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); p.ch[3].turns = 8;
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); p.ch[3].per = 90;
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); io[3].ioa_Length = 2;
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); io[3].ioa_Cycles = 0;                  /* endless: it has no end to wait for */
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); p.ch[3].watched = FALSE;
    CHECK(paula_in_step(&ctx, &p, 0, 7));
    reset(); p.ch[0].watched = FALSE;               /* nobody polls for this one */
    CHECK(paula_in_step(&ctx, &p, 0, 1));
    reset(); ctx.chipset.intena = INTF_AUD0;        /* a handler takes each request */
    CHECK(paula_in_step(&ctx, &p, 0, 1));
    printf(fails ? "paula in step: %d failures\n" : "paula in step: passed\n", fails);
    return fails != 0;
}
