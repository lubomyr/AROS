/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Reaction slider.gadget - BOOPSI class implementation
*/
#define DEBUG 0

#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/utility.h>
#include <proto/graphics.h>
#include <proto/alib.h>

#include <graphics/gfxmacros.h>
#include <intuition/intuition.h>
#include <intuition/classes.h>
#include <intuition/classusr.h>
#include <intuition/cghooks.h>
#include <intuition/gadgetclass.h>
#include <intuition/imageclass.h>
#include <gadgets/slider.h>
#include <utility/tagitem.h>

#include <string.h>

#include "slider_intern.h"
#include "../reaction_box.h"

#define SliderBase ((struct Library *)(cl->cl_UserData))

#define TICK_LENGTH     6
#define SHORTTICK_LENGTH 3

#ifndef VOID_FUNC
typedef void (*VOID_FUNC)();
#endif

/* RawDoFmt-callable putchar — collects formatted text into a bounded buffer. */
struct slider_putch_data
{
    UBYTE *p;
    LONG   remain;
};

AROS_UFH2(void, slider_putch_func,
    AROS_UFHA(UBYTE, c, D0),
    AROS_UFHA(APTR,  dat, A3))
{
    AROS_USERFUNC_INIT

    struct slider_putch_data *pcd = (struct slider_putch_data *)dat;
    if (pcd->remain > 0)
    {
        *pcd->p++ = c;
        pcd->remain--;
    }
    if (c == 0) pcd->remain = 0;

    AROS_USERFUNC_EXIT
}

/******************************************************************************/

/*
 * propgclass draws and moves the knob. It counts from 0 in 16 bits, so a
 * wider range of levels is scaled down for it.
 */
#define PROP_STEPS      0xFFFE

static ULONG slider_steps(struct SliderData *data)
{
    QUAD range = (QUAD)data->sd_Max - data->sd_Min;

    if (range < 0)
        return 0;
    return range > PROP_STEPS ? PROP_STEPS : (ULONG)range;
}

static ULONG slider_level_to_top(struct SliderData *data)
{
    QUAD range = (QUAD)data->sd_Max - data->sd_Min;
    ULONG steps = slider_steps(data), top;

    if (!steps)
        return 0;
    top = ((QUAD)data->sd_Level - data->sd_Min) * steps / range;
    return data->sd_Invert ? steps - top : top;
}

static LONG slider_top_to_level(struct SliderData *data, ULONG top)
{
    QUAD range = (QUAD)data->sd_Max - data->sd_Min;
    ULONG steps = slider_steps(data);

    if (!steps)
        return data->sd_Min;
    if (top > steps)
        top = steps;
    if (data->sd_Invert)
        top = steps - top;
    return data->sd_Min + (QUAD)top * range / steps;
}

/* Returns TRUE if the slider has to be drawn again */
static BOOL slider_set(Class *cl, Object *o, struct TagItem *tags)
{
    struct SliderData *data = INST_DATA(cl, o);
    struct TagItem *tag;
    BOOL changed = FALSE;

    while ((tag = NextTagItem(&tags)))
    {
        switch (tag->ti_Tag)
        {
            case SLIDER_Min:
                data->sd_Min = (LONG)tag->ti_Data;
                break;
            case SLIDER_Max:
                data->sd_Max = (LONG)tag->ti_Data;
                break;
            case SLIDER_Level:
                /* a program that shows a position here must not pull the
                 * knob out of the user's hand */
                if (!data->sd_Dragging)
                    data->sd_Level = (LONG)tag->ti_Data;
                break;
            case SLIDER_Orientation:
                data->sd_Orientation = tag->ti_Data;
                break;
            case SLIDER_Ticks:
                data->sd_Ticks = (UWORD)tag->ti_Data;
                break;
            case SLIDER_ShortTicks:
                data->sd_ShortTicks = (UWORD)tag->ti_Data;
                break;
            case SLIDER_Invert:
                data->sd_Invert = tag->ti_Data ? TRUE : FALSE;
                break;
            case SLIDER_LevelFormat:
                data->sd_LevelFormat = (STRPTR)tag->ti_Data;
                break;
            case SLIDER_LevelMaxLen:
                data->sd_LevelMaxLen = (LONG)tag->ti_Data;
                break;
            case SLIDER_LevelPlace:
                data->sd_LevelPlace = (ULONG)tag->ti_Data;
                break;
            default:
                continue;
        }
        changed = TRUE;
    }

    /* Clamp level to valid range */
    if (data->sd_Level > data->sd_Max)
        data->sd_Level = data->sd_Max;
    if (data->sd_Level < data->sd_Min)
        data->sd_Level = data->sd_Min;

    return changed;
}

/* Fill prop, which has room for five, with what propgclass has to know */
static void slider_prop_tags(struct SliderData *data, struct TagItem *prop,
    struct TagItem *more)
{
    prop[0].ti_Tag  = PGA_Freedom;
    prop[0].ti_Data = (data->sd_Orientation & SLIDER_VERTICAL) ? FREEVERT : FREEHORIZ;
    prop[1].ti_Tag  = PGA_Total;
    prop[1].ti_Data = slider_steps(data) + 1;
    prop[2].ti_Tag  = PGA_Visible;
    prop[2].ti_Data = 1;
    prop[3].ti_Tag  = PGA_Top;
    prop[3].ti_Data = slider_level_to_top(data);
    /* the knob is where the user holds it */
    if (data->sd_Dragging)
        prop[3].ti_Tag = TAG_IGNORE;
    prop[4].ti_Tag  = more ? TAG_MORE : TAG_DONE;
    prop[4].ti_Data = (IPTR)more;
}

/* Take the level from the knob and tell the target about it */
static void slider_notify(Class *cl, Object *o, struct GadgetInfo *gi, BOOL final)
{
    struct SliderData *data = INST_DATA(cl, o);
    IPTR top = 0;
    struct opGet get = { OM_GET, PGA_Top, &top };

    DoSuperMethodA(cl, o, (Msg)&get);

    /* levels that a scaled range cannot tell apart stay as they were set */
    if (top != slider_level_to_top(data))
        data->sd_Level = slider_top_to_level(data, top);

    if (final || data->sd_Level != data->sd_Notified)
    {
        struct TagItem attrs[] =
        {
            { SLIDER_Level, data->sd_Level  },
            { GA_ID,        G(o)->GadgetID  },
            { TAG_DONE,     0               }
        };
        struct opUpdate notify =
        {
            OM_NOTIFY, attrs, gi, final ? 0 : OPUF_INTERIM
        };

        data->sd_Notified = data->sd_Level;
        DoSuperMethodA(cl, o, (Msg)&notify);
    }
}

/******************************************************************************/

IPTR Slider__OM_NEW(Class *cl, Object *o, struct opSet *msg)
{
    IPTR retval;

    D(bug("[Slider] OM_NEW: entry\n"));
    retval = DoSuperMethodA(cl, o, (Msg)msg);
    if (retval)
    {
        D(bug("[Slider] OM_NEW: obj=%p\n", (Object *)retval));
        struct SliderData *data = INST_DATA(cl, (Object *)retval);
        struct TagItem prop[5];
        struct opSet set = { OM_SET, prop, NULL };

        memset(data, 0, sizeof(struct SliderData));

        /* Defaults */
        data->sd_Min         = 0;
        data->sd_Max         = 100;
        data->sd_Level       = 0;
        data->sd_Orientation = SLIDER_HORIZONTAL;

        slider_set(cl, (Object *)retval, msg->ops_AttrList);
        data->sd_Notified = data->sd_Level;

        slider_prop_tags(data, prop, NULL);
        DoSuperMethodA(cl, (Object *)retval, (Msg)&set);
    }

    return retval;
}

/******************************************************************************/

IPTR Slider__OM_DISPOSE(Class *cl, Object *o, Msg msg)
{
    D(bug("[Slider] OM_DISPOSE: entry\n"));
    return DoSuperMethodA(cl, o, msg);
}

/******************************************************************************/

IPTR Slider__OM_SET(Class *cl, Object *o, struct opSet *msg)
{
    D(bug("[Slider] OM_SET: entry\n"));
    IPTR retval;

    if (slider_set(cl, o, msg->ops_AttrList))
    {
        /* OM_UPDATE comes here too, with flags after the common part */
        struct TagItem prop[5];
        struct opUpdate set;

        slider_prop_tags(INST_DATA(cl, o), prop, msg->ops_AttrList);
        set.MethodID     = msg->MethodID;
        set.opu_AttrList = prop;
        set.opu_GInfo    = msg->ops_GInfo;
        set.opu_Flags    = msg->MethodID == OM_UPDATE ? ((struct opUpdate *)msg)->opu_Flags : 0;

        retval = DoSuperMethodA(cl, o, (Msg)&set);
    }
    else
        retval = DoSuperMethodA(cl, o, (Msg)msg);

    /* propgclass leaves the drawing to a subclass, and programs do not look
     * at the result of SetGadgetAttrs() */
    if (retval && msg->ops_GInfo && OCLASS(o) == cl)
    {
        struct RastPort *rp = ObtainGIRPort(msg->ops_GInfo);

        if (rp)
        {
            DoMethod(o, GM_RENDER, (IPTR)msg->ops_GInfo, (IPTR)rp, GREDRAW_REDRAW);
            ReleaseGIRPort(rp);
            retval = 0;
        }
    }

    return retval;
}

/******************************************************************************/

IPTR Slider__OM_GET(Class *cl, Object *o, struct opGet *msg)
{
    struct SliderData *data = INST_DATA(cl, o);

    switch (msg->opg_AttrID)
    {
        case SLIDER_Min:
            *msg->opg_Storage = data->sd_Min;
            return TRUE;

        case SLIDER_Max:
            *msg->opg_Storage = data->sd_Max;
            return TRUE;

        case SLIDER_Level:
            *msg->opg_Storage = data->sd_Level;
            return TRUE;

        case SLIDER_Orientation:
            *msg->opg_Storage = data->sd_Orientation;
            return TRUE;

        case SLIDER_Ticks:
            *msg->opg_Storage = data->sd_Ticks;
            return TRUE;

        case SLIDER_ShortTicks:
            *msg->opg_Storage = data->sd_ShortTicks;
            return TRUE;

        case SLIDER_Invert:
            *msg->opg_Storage = data->sd_Invert;
            return TRUE;
    }

    return DoSuperMethodA(cl, o, (Msg)msg);
}

/******************************************************************************/

static void slider_draw_ticks(struct RastPort *rp, struct DrawInfo *dri,
                              struct SliderData *data,
                              WORD x, WORD y, WORD w, WORD h)
{
    UWORD pen = dri ? dri->dri_Pens[SHADOWPEN] : 1;
    UWORD total_ticks;
    WORD i;

    if (data->sd_Ticks < 2)
        return;

    total_ticks = data->sd_Ticks;
    if (data->sd_ShortTicks > 0)
        total_ticks = (data->sd_Ticks - 1) * (data->sd_ShortTicks + 1) + 1;

    SetAPen(rp, pen);

    for (i = 0; i < total_ticks; i++)
    {
        BOOL is_major;
        WORD tick_len;
        WORD pos;

        if (data->sd_ShortTicks > 0)
            is_major = (i % (data->sd_ShortTicks + 1)) == 0;
        else
            is_major = TRUE;

        tick_len = is_major ? TICK_LENGTH : SHORTTICK_LENGTH;

        if (data->sd_Orientation == SLIDER_VERTICAL)
        {
            pos = y + (i * (h - 1)) / (total_ticks - 1);
            Move(rp, x + w, pos);
            Draw(rp, x + w + tick_len - 1, pos);
        }
        else
        {
            pos = x + (i * (w - 1)) / (total_ticks - 1);
            Move(rp, pos, y + h);
            Draw(rp, pos, y + h + tick_len - 1);
        }
    }
}

/******************************************************************************/

IPTR Slider__GM_RENDER(Class *cl, Object *o, struct gpRender *msg)
{
    D(bug("[Slider] GM_RENDER: redraw=%d\n", msg->gpr_Redraw));
    struct SliderData *data = INST_DATA(cl, o);
    struct RastPort *rp = msg->gpr_RPort;
    struct DrawInfo *dri = msg->gpr_GInfo ? msg->gpr_GInfo->gi_DrInfo : NULL;
    struct Gadget *gad = G(o);
    IPTR retval;
    WORD x, y, w, h;

    /* Let PROPGCLASS handle the proportional knob rendering */
    retval = DoSuperMethodA(cl, o, (Msg)msg);

    if (!rp && msg->gpr_GInfo)
        rp = ObtainGIRPort(msg->gpr_GInfo);

    if (!rp)
        return retval;

    reaction_gadget_box(gad, msg->gpr_GInfo, &x, &y, &w, &h);

    /* Draw tick marks */
    if (data->sd_Ticks > 0)
    {
        slider_draw_ticks(rp, dri, data, x, y, w, h);
    }

    /* Disabled rendering */
    if (gad->Flags & GFLG_DISABLED)
    {
        ULONG pattern[] = { 0x88888888, 0x22222222 };
        SetAPen(rp, dri ? dri->dri_Pens[BACKGROUNDPEN] : 0);
        SetAfPt(rp, (UWORD *)pattern, 1);
        RectFill(rp, x, y, x + w - 1, y + h - 1);
        SetAfPt(rp, NULL, 0);
    }

    /* SLIDER_LevelFormat: draw the current level as text. PLACETEXT_IN
     * centres the text inside the slider track; LEFT/RIGHT/ABOVE/BELOW
     * place it relative to the gadget bounding box. The application
     * supplies sd_LevelMaxLen to bound the buffer size. */
    if (data->sd_LevelFormat && data->sd_LevelMaxLen > 0)
    {
        UBYTE  buf[64];
        LONG   maxlen = data->sd_LevelMaxLen;
        IPTR   args[2];
        ULONG  len;

        if (maxlen > (LONG)sizeof(buf)) maxlen = (LONG)sizeof(buf);

        args[0] = (IPTR)data->sd_Level;
        args[1] = 0;

        {
            struct slider_putch_data pcd;
            pcd.p      = buf;
            pcd.remain = maxlen - 1;
            RawDoFmt(data->sd_LevelFormat, (RAWARG)args,
                     (VOID_FUNC)slider_putch_func, &pcd);
        }
        buf[sizeof(buf) - 1] = 0;
        len = strlen((const char *)buf);

        if (len > 0)
        {
            WORD tw = TextLength(rp, (STRPTR)buf, len);
            WORD th = rp->TxHeight;
            WORD by = rp->TxBaseline;
            WORD tx, ty;

            switch (data->sd_LevelPlace)
            {
                case PLACETEXT_LEFT:
                    tx = x - tw - 2;
                    ty = y + (h - th) / 2 + by;
                    break;
                case PLACETEXT_RIGHT:
                    tx = x + w + 2;
                    ty = y + (h - th) / 2 + by;
                    break;
                case PLACETEXT_ABOVE:
                    tx = x + (w - tw) / 2;
                    ty = y - 2 + by - th;
                    break;
                case PLACETEXT_BELOW:
                    tx = x + (w - tw) / 2;
                    ty = y + h + by;
                    break;
                case PLACETEXT_IN:
                default:
                    tx = x + (w - tw) / 2;
                    ty = y + (h - th) / 2 + by;
                    break;
            }

            SetAPen(rp, dri ? dri->dri_Pens[TEXTPEN] : 1);
            SetDrMd(rp, JAM1);
            Move(rp, tx, ty);
            Text(rp, (STRPTR)buf, len);
        }
    }

    if (!msg->gpr_RPort && msg->gpr_GInfo)
        ReleaseGIRPort(rp);

    return retval;
}

/******************************************************************************/

IPTR Slider__GM_GOACTIVE(Class *cl, Object *o, struct gpInput *msg)
{
    struct SliderData *data = INST_DATA(cl, o);
    IPTR retval = DoSuperMethodA(cl, o, (Msg)msg);

    data->sd_Dragging = (retval == GMR_MEACTIVE);

    /* a click beside the knob moves it at once and ends the input */
    if (msg->gpi_IEvent)
        slider_notify(cl, o, msg->gpi_GInfo, retval != GMR_MEACTIVE);
    if (retval & GMR_VERIFY)
        *msg->gpi_Termination = data->sd_Level;

    return retval;
}

/******************************************************************************/

IPTR Slider__GM_HANDLEINPUT(Class *cl, Object *o, struct gpInput *msg)
{
    struct SliderData *data = INST_DATA(cl, o);
    IPTR retval = DoSuperMethodA(cl, o, (Msg)msg);

    slider_notify(cl, o, msg->gpi_GInfo, retval != GMR_MEACTIVE);
    if (retval & GMR_VERIFY)
        *msg->gpi_Termination = data->sd_Level;

    return retval;
}

/******************************************************************************/

IPTR Slider__GM_GOINACTIVE(Class *cl, Object *o, struct gpGoInactive *msg)
{
    IPTR retval = DoSuperMethodA(cl, o, (Msg)msg);

    ((struct SliderData *)INST_DATA(cl, o))->sd_Dragging = FALSE;
    if (msg->gpgi_Abort == 1)
        slider_notify(cl, o, msg->gpgi_GInfo, TRUE);

    return retval;
}
