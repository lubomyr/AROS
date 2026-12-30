/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Closing a window must drop the views of its RastPort and Layer, and
    nothing else: a program that opens windows by the hundred filled
    shadow_map[], after which every further object was refused.
*/
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t ULONG;
typedef uint16_t UWORD;
typedef void *APTR;
struct RastPort { int x; };
struct Layer { int x; };

#define M68KEMU_RP_SEEN_MAX 4
#define M68K_SHADOW_LAYER 30
#define M68K_SIZEOF_RASTPORT 100
#define M68K_SIZEOF_LAYER_SHADOW 160
#define M68K_SIZEOF_CLIPRECT 40
#define M68K_LAYER_DAMAGELIST 156
#define M68K_SIZEOF_REGION 12
#define M68K_WIN_RPORT 50
#define M68K_WIN_WLAYER 124

struct M68KEmuContext
{
    struct { ULONG m68k_addr; void *native_ptr; UWORD type; } shadow_map[16];
    UWORD num_shadows;
    struct { ULONG mrp; } rp_seen[M68KEMU_RP_SEEN_MAX];
    ULONG win_rp, win_layer, damage, freed[8], freed_size[8];
    int frees;
};

static ULONG m68k_read32(struct M68KEmuContext *ctx, ULONG a)
{
    if (a == 0x3000 + M68K_LAYER_DAMAGELIST) return ctx->damage;
    return a == 0x1000 + M68K_WIN_RPORT ? ctx->win_rp : a == 0x1000 + M68K_WIN_WLAYER ? ctx->win_layer : 0;
}

static void M68KEmu_HeapFree(struct M68KEmuContext *ctx, ULONG a, ULONG size)
{
    ctx->freed[ctx->frees] = a;
    ctx->freed_size[ctx->frees++] = size;
}

static void *shadow_lookup(struct M68KEmuContext *ctx, ULONG a)
{
    for (UWORD i = 0; i < ctx->num_shadows; i++)
        if (ctx->shadow_map[i].m68k_addr == a)
            return ctx->shadow_map[i].native_ptr;
    return NULL;
}

static void shadow_remove(struct M68KEmuContext *ctx, ULONG a)
{
    for (UWORD i = 0; i < ctx->num_shadows; i++)
        if (ctx->shadow_map[i].m68k_addr == a)
        {
            ctx->shadow_map[i] = ctx->shadow_map[--ctx->num_shadows];
            return;
        }
}

#include "window_views.inc"

static int failures;
static void expect(const char *what, long got, long want)
{
    if (got == want) return;
    printf("FAIL %s: got %ld, expected %ld\n", what, got, want);
    failures++;
}

static void add(struct M68KEmuContext *ctx, ULONG a, void *native, UWORD type)
{
    ctx->shadow_map[ctx->num_shadows].m68k_addr = a;
    ctx->shadow_map[ctx->num_shadows].native_ptr = native;
    ctx->shadow_map[ctx->num_shadows++].type = type;
}

int main(void)
{
    static struct M68KEmuContext ctx;
    struct RastPort rp, other_rp;
    struct Layer layer, other_layer;
    int region;

    for (int by_view = 0; by_view < 2; by_view++)
    {
        memset(&ctx, 0, sizeof(ctx));
        add(&ctx, 0x2000, &rp, 3);
        add(&ctx, 0x3000, &layer, M68K_SHADOW_LAYER);
        add(&ctx, 0x4000, &other_rp, 3);
        add(&ctx, 0x5000, &other_layer, M68K_SHADOW_LAYER);
        add(&ctx, 0x6000, &rp, 14);            /* another kind at the same address */
        add(&ctx, 0x7000, &region, 10);        /* the layer's damage list */
        ctx.damage = 0x7000;
        ctx.rp_seen[1].mrp = 0x2000;
        ctx.rp_seen[2].mrp = 0x4000;
        ctx.win_rp = 0x2000;
        ctx.win_layer = 0x3000;
        if (by_view) window_views_gone_by_view(&ctx, 0x1000);
        else window_views_gone(&ctx, &rp, &layer);
        expect("entries left", ctx.num_shadows, 3);
        expect("RastPort view", shadow_lookup(&ctx, 0x2000) != NULL, 0);
        expect("Layer view", shadow_lookup(&ctx, 0x3000) != NULL, 0);
        expect("damage list view", shadow_lookup(&ctx, 0x7000) != NULL, 0);
        expect("other RastPort", shadow_lookup(&ctx, 0x4000) == &other_rp, 1);
        expect("other Layer", shadow_lookup(&ctx, 0x5000) == &other_layer, 1);
        expect("other kind", shadow_lookup(&ctx, 0x6000) == &rp, 1);
        expect("blocks freed", ctx.frees, 3);
        expect("their sizes", ctx.freed_size[0] + ctx.freed_size[1] + ctx.freed_size[2], 312);
        expect("remembered state", ctx.rp_seen[1].mrp, 0);
        expect("state of the other", ctx.rp_seen[2].mrp, 0x4000);
    }
    /* a window without views changes nothing */
    window_views_gone(&ctx, NULL, NULL);
    expect("nothing to drop", ctx.num_shadows, 3);
    if (!failures) puts("window views: ok");
    return failures != 0;
}
