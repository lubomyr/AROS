/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Classic Intuition draws GadTools gadgets from the last to the first.
    reqtools relies on it: the last gadget of a requester has no size and
    shows the background and the text. AROS draws in list order, so the
    bridge moves that gadget behind the context gadget.
*/
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef uint16_t UWORD;
typedef int16_t WORD;
typedef uint32_t ULONG;
typedef void *APTR;

#define M68KEMU_MAX_GADGETS 512
#define GTYP_GADTOOLS    0x0100
#define GTYP_GTYPEMASK   0x0007
#define GTYP_BOOLGADGET  0x0001
#define GTYP_CUSTOM      0x0005
#define GFLG_RELWIDTH    0x0020
#define GFLG_RELHEIGHT   0x0040

struct Gadget
{
    struct Gadget *NextGadget;
    WORD Width, Height;
    UWORD Flags, GadgetType;
    APTR GadgetRender, GadgetText;
    int mapped;
};
struct M68KEmuContext { int unused; };

static ULONG gadget_m68k(struct M68KEmuContext *ctx, struct Gadget *g)
{
    (void)ctx;
    return g->mapped ? 0x1000 : 0;
}

#include "gadtools_backdrop_extracted.inc"

static int failures;
static struct Gadget g[5];

static void check(const char *what, const char *want)
{
    char got[16];
    int n = 0;

    for (struct Gadget *p = &g[0]; p && n < 15; p = p->NextGadget)
        got[n++] = (char)('0' + (p - g));
    got[n] = 0;
    if (strcmp(got, want))
    {
        printf("FAIL: %s: order %s, expected %s\n", what, got, want);
        failures++;
    }
}

/* 0 context gadget, 1 button, 2 text border, 3 background, 4 spare */
static void reset(int count)
{
    memset(g, 0, sizeof(g));
    for (int i = 0; i < count; i++)
    {
        g[i].NextGadget = i + 1 < count ? &g[i + 1] : NULL;
        g[i].Width = 40;
        g[i].Height = 12;
        g[i].GadgetType = GTYP_GADTOOLS | GTYP_BOOLGADGET;
        g[i].GadgetRender = &g[i];
        g[i].mapped = 1;
    }
    g[0].Width = g[0].Height = 0;
    g[0].GadgetType = GTYP_GADTOOLS;
    g[0].GadgetRender = NULL;
    if (count > 2)
        g[2].GadgetType = GTYP_GADTOOLS | GTYP_CUSTOM;
    if (count > 3)
        g[3].Width = g[3].Height = 0;
}

int main(void)
{
    struct M68KEmuContext ctx = { 0 };

    reset(4);
    gt_backdrop_first(&ctx, &g[0]);
    check("background with an image", "0312");
    gt_backdrop_first(&ctx, &g[0]);
    check("background already in front", "0312");

    reset(4);
    g[3].GadgetRender = NULL;
    g[3].GadgetText = &g[3];
    gt_backdrop_first(&ctx, &g[0]);
    check("background with a text only", "0312");

    reset(5);
    gt_backdrop_first(&ctx, &g[0]);
    check("a gadget follows the background", "03124");

    reset(4);
    g[3].GadgetRender = NULL;
    gt_backdrop_first(&ctx, &g[0]);
    check("nothing to draw", "0123");

    reset(4);
    g[3].Width = g[3].Height = 10;
    gt_backdrop_first(&ctx, &g[0]);
    check("a gadget with a size", "0123");

    reset(4);
    g[3].Flags = GFLG_RELWIDTH;
    gt_backdrop_first(&ctx, &g[0]);
    check("a gadget as wide as its window", "0123");

    reset(4);
    g[0].GadgetType = GTYP_BOOLGADGET;
    gt_backdrop_first(&ctx, &g[0]);
    check("no GadTools list", "0123");

    reset(1);
    gt_backdrop_first(&ctx, &g[0]);
    check("context gadget alone", "0");

    printf("gadtools backdrop: %d failures\n", failures);
    return failures != 0;
}
