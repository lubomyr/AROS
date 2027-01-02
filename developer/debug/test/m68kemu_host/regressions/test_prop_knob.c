/*
    Copyright (C) 2027, The AROS Development Team. All rights reserved.

    A program moves its slider by writing its PropInfo and the Image of its
    knob. Intuition sees that, and the program sees what Intuition changed.
*/
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef uint8_t UBYTE;
typedef uint16_t UWORD;
typedef int16_t WORD;
typedef uint32_t ULONG;
typedef int BOOL;
enum { FALSE, TRUE };
#define AUTOKNOB         0x0001
#define FREEVERT         0x0004
#define KNOBHIT          0x0100
#define GTYP_GTYPEMASK   0x0007
#define GTYP_PROPGADGET  0x0003
#define CUSTOMIMAGEDEPTH (-1)

struct Image { WORD LeftEdge, TopEdge, Width, Height, Depth; UWORD *ImageData; UBYTE PlanePick, PlaneOnOff; };
struct PropInfo { UWORD Flags, HorizPot, VertPot, HorizBody, VertBody; };
struct Gadget { UWORD Flags, GadgetType; void *GadgetRender, *SpecialInfo; };
struct M68KEmuContext {
    UBYTE *mem;
    ULONG mem_size;
    struct { ULONG m68k; void *native; UWORD gt, prop[4]; ULONG knob, knob_data, knob_next; struct Image *old_knob; } gadmap[1];
};

static UWORD m68k_read16(struct M68KEmuContext *c, ULONG a) { return (UWORD)(c->mem[a] << 8 | c->mem[a + 1]); }
static ULONG m68k_read32(struct M68KEmuContext *c, ULONG a) { return (ULONG)m68k_read16(c, a) << 16 | m68k_read16(c, a + 2); }
static void m68k_write16(struct M68KEmuContext *c, ULONG a, UWORD v) { c->mem[a] = (UBYTE)(v >> 8); c->mem[a + 1] = (UBYTE)v; }
static BOOL m68k_in_mem(struct M68KEmuContext *c, ULONG a, ULONG n) { return a && a < c->mem_size && n <= c->mem_size - a; }

static struct Image *image_from_m68k(struct M68KEmuContext *c, ULONG mi, int left)
{
    struct Image *im = calloc(1, sizeof(*im));
    (void)left;
    im->Width  = (WORD)m68k_read16(c, mi + 4);
    im->Height = (WORD)m68k_read16(c, mi + 6);
    im->Depth  = (WORD)m68k_read16(c, mi + 8);
    im->PlaneOnOff = c->mem[mi + 15];
    return im;
}
static void image_free(struct Image *im) { free(im); }

#include "prop_knob_actual.h"

static int failures;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main(void)
{
    enum { GAD = 16, PROP = 80, IMG = 120, IMG2 = 160 };
    static UBYTE mem[256];
    struct PropInfo pi = { AUTOKNOB, 0, 0, 0, 0 };
    struct Gadget g = { 0, GTYP_PROPGADGET, calloc(1, sizeof(struct Image)), &pi };
    struct M68KEmuContext c = { .mem = mem, .mem_size = sizeof(mem), .gadmap = {{ .m68k = GAD, .native = &g }} };
    struct Image *im;

    m68k_write16(&c, GAD + M68K_GAD_RENDER + 2, IMG);
    m68k_write16(&c, GAD + M68K_GAD_SPECIAL + 2, PROP);
    m68k_write16(&c, PROP, FREEVERT);
    m68k_write16(&c, PROP + 8, 0xffff);
    m68k_write16(&c, IMG + 4, 10);
    m68k_write16(&c, IMG + 6, 286);
    mem[IMG + 15] = 1;

    /* the gadget is new: its own knob, though GFLG_GADGIMAGE is not set */
    gadget_prop_sync(&c, 0, FALSE, TRUE);
    im = g.GadgetRender;
    CHECK(pi.Flags == FREEVERT && pi.VertBody == 0xffff);
    CHECK(im->Width == 10 && im->Height == 286 && im->PlaneOnOff == 1);

    /* the program makes the knob smaller without any call */
    m68k_write16(&c, PROP + 8, 0x7000);
    m68k_write16(&c, IMG + 6, 120);
    gadget_prop_sync(&c, 0, FALSE, FALSE);
    CHECK(pi.VertBody == 0x7000 && g.GadgetRender == im && im->Height == 120);

    /* the user drags it: waiting writes nothing, a message brings it */
    pi.VertPot = 0x4000; pi.Flags |= KNOBHIT; im->TopEdge = 33;
    gadget_prop_sync(&c, 0, FALSE, FALSE);
    CHECK(pi.VertPot == 0x4000 && m68k_read16(&c, PROP + 4) == 0);
    gadget_prop_sync(&c, 0, TRUE, FALSE);
    CHECK(m68k_read16(&c, PROP + 4) == 0x4000 && m68k_read16(&c, IMG + 2) == 33);
    CHECK(pi.Flags == (FREEVERT | KNOBHIT));

    /* what the program wrote is not replaced by the older native state */
    m68k_write16(&c, PROP + 4, 0x1000);
    gadget_prop_sync(&c, 0, TRUE, FALSE);
    CHECK(pi.VertPot == 0x1000 && m68k_read16(&c, PROP + 4) == 0x1000);

    /* another picture: the replaced one lives on for a drawing Intuition */
    m68k_write16(&c, IMG2 + 4, 8);
    m68k_write16(&c, IMG2 + 6, 20);
    m68k_write16(&c, GAD + M68K_GAD_RENDER + 2, IMG2);
    gadget_prop_sync(&c, 0, FALSE, FALSE);
    CHECK(c.gadmap[0].old_knob == im && ((struct Image *)g.GadgetRender)->Width == 8);

    /* an image object, no image, or AUTOKNOB: Intuition draws the knob */
    m68k_write16(&c, IMG2 + 8, 0xffff);
    gadget_prop_sync(&c, 0, FALSE, FALSE);
    CHECK(pi.Flags & AUTOKNOB);
    m68k_write16(&c, GAD + M68K_GAD_RENDER + 2, IMG);
    gadget_prop_sync(&c, 0, FALSE, FALSE);
    CHECK(!(pi.Flags & AUTOKNOB));
    m68k_write16(&c, GAD + M68K_GAD_RENDER + 2, 0);
    gadget_prop_sync(&c, 0, FALSE, FALSE);
    CHECK(pi.Flags & AUTOKNOB);

    /* a PropInfo outside the program's memory is left alone */
    m68k_write16(&c, GAD + M68K_GAD_SPECIAL + 2, 250);
    gadget_prop_sync(&c, 0, TRUE, FALSE);
    CHECK(pi.VertPot == 0x1000);

    free(c.gadmap[0].old_knob);
    free(g.GadgetRender);
    printf("prop knob: %s\n", failures ? "FAILED" : "passed");
    return failures != 0;
}
