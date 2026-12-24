/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    ahi.device's library interface for 68k programs.

    A program that opens ahi.device with AHI_NO_UNIT calls it as a library:
    it allocates an AHIAudioCtrl, loads sounds and plays them on channels,
    mostly from hooks. The requests of the other units (CMD_WRITE) are in
    m68kemu_devices.c.

    AHI calls the hooks from a task of its own, the one that mixes. That
    task takes the program's lock for the call and is a task of the program
    until the hook returns. Every call into AHI lets go of the lock: AHI can
    wait for its task, and that one for the lock.

    Samples wider than a byte are big-endian in the program's memory, and
    AHI wants the byte order of the host. Such a sound gets a native copy.
    A program may change a dynamic sample at any time, so its copy is made
    anew around each hook and when the sound is started.

    ahi.device is built apart from this library, so the few structures and
    constants of <devices/ahi.h> needed here are given below.
*/

#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <aros/asmcall.h>
#include <aros/libcall.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <string.h>

#include "m68kemu_intern.h"
#include "m68kemu_thunks.h"

extern void *shadow_lookup(struct M68KEmuContext *ctx, ULONG m68k_addr);

#define AHI_TAG(n)              (TAG_USER + (n))
#define AHI_RTAG(n)             ((TAG_USER | 0x8000) + (n))

#define AHIA_AudioID            AHI_TAG(1)
#define AHIA_Sounds             AHI_TAG(4)
#define AHIA_SoundFunc          AHI_TAG(5)
#define AHIA_PlayerFunc         AHI_TAG(6)
#define AHIA_RecordFunc         AHI_TAG(10)
#define AHIA_UserData           AHI_TAG(11)

#define AHIC_MonitorVolume_Query AHI_TAG(83)
#define AHIC_MixFreq_Query      AHI_TAG(84)
#define AHIC_InputGain_Query    AHI_TAG(86)
#define AHIC_OutputVolume_Query AHI_TAG(88)
#define AHIC_Input_Query        AHI_TAG(90)
#define AHIC_Output_Query       AHI_TAG(92)

#define AHIDB_Driver            AHI_RTAG(101)
#define AHIDB_Name              AHI_RTAG(109)
#define AHIDB_FrequencyArg      AHI_TAG(116)
#define AHIDB_Author            AHI_TAG(118)
#define AHIDB_Copyright         AHI_TAG(119)
#define AHIDB_Version           AHI_TAG(120)
#define AHIDB_Annotation        AHI_TAG(121)
#define AHIDB_BufferLen         AHI_TAG(122)
#define AHIDB_IndexArg          AHI_TAG(123)
#define AHIDB_InputArg          AHI_TAG(137)
#define AHIDB_OutputArg         AHI_TAG(140)
#define AHIDB_Data              AHI_RTAG(142)
#define AHIDB_DriverBaseName    AHI_RTAG(143)

#define AHIB_Dizzy              AHI_TAG(190)

#define AHIR_Window             AHI_TAG(200)
#define AHIR_Screen             AHI_TAG(201)
#define AHIR_PubScreenName      AHI_TAG(202)
#define AHIR_IntuiMsgFunc       AHI_TAG(204)
#define AHIR_UserData           AHI_TAG(207)
#define AHIR_TextAttr           AHI_TAG(220)
#define AHIR_Locale             AHI_TAG(221)
#define AHIR_TitleText          AHI_TAG(222)
#define AHIR_NegativeText       AHI_TAG(224)
#define AHIR_FilterTags         AHI_TAG(270)
#define AHIR_FilterFunc         AHI_TAG(271)

#define AHIET_CANCEL            (1UL << 31)
#define AHIET_MASTERVOLUME      1
#define AHIET_DSPMASK           3
#define AHIET_DSPECHO           4

#define AHIST_SAMPLE            0
#define AHIST_DYNAMICSAMPLE     1
#define AHI_NOSOUND             0xffff
#define AHI_DEFAULT_ID          0
#define AHI_INVALID_ID          0xffffffffUL

#define AHIE_OK                 0
#define AHIE_NOMEM              1
#define AHIE_BADSOUNDTYPE       2
#define AHIE_BADSAMPLETYPE      3
#define AHIE_UNKNOWN            5

struct AHIAudioCtrl { APTR ahiac_UserData; };
struct AHISoundMessage { UWORD ahism_Channel; };
struct AHISampleInfo { ULONG ahisi_Type; APTR ahisi_Address; ULONG ahisi_Length; };
struct AHIEffMasterVolume { ULONG ahie_Effect; LONG ahiemv_Volume; };
struct AHIEffDSPMask { ULONG ahie_Effect; UWORD ahiedm_Channels; UBYTE ahiedm_Mask[]; };
struct AHIEffDSPEcho { ULONG ahie_Effect; ULONG ahiede_Delay; LONG ahiede_Feedback, ahiede_Mix, ahiede_Cross; };
struct AHIAudioModeRequester
{
    ULONG ahiam_AudioID, ahiam_MixFreq;
    WORD  ahiam_LeftEdge, ahiam_TopEdge, ahiam_Width, ahiam_Height;
    BOOL  ahiam_InfoOpened;
    WORD  ahiam_InfoLeftEdge, ahiam_InfoTopEdge, ahiam_InfoWidth, ahiam_InfoHeight;
    UWORD ahiam_ObsoleteUserData[2];
    UWORD ahiam_Pad;
    APTR  ahiam_UserData;
};
#define GUEST_REQ_SIZE          36

/* a sound whose samples need another byte order */
struct M68KAhiSound
{
    ULONG type;             /* of the samples */
    ULONG addr, size;       /* in the program's memory */
    UBYTE *copy;            /* NULL: AHI reads the program's memory */
    BOOL  dynamic;
};

#define AHI_CB_STACK 16384

struct M68KAhiCtrl
{
    struct M68KAhiCtrl *next;
    struct M68KEmuContext *ctx;
    struct AHIAudioCtrl *native;
    struct Library *base;
    ULONG guest;            /* the program's AHIAudioCtrl */
    ULONG stack;            /* 68k stack and message of the hooks */
    ULONG player, sound;    /* the program's hooks */
    struct Hook player_hook, sound_hook;
    void *cpu;              /* kept between the hook calls */
    BOOL  dead;
    UWORD num_sounds;
    struct M68KAhiSound sounds[];
};

struct M68KAhiRequester
{
    struct M68KAhiRequester *next;
    struct AHIAudioModeRequester *native;
    struct Library *base;
    ULONG guest;
};

/* ── byte order ── */

ULONG m68k_ahi_sample_unit(ULONG type)
{
#if AROS_BIG_ENDIAN
    return 1;
#else
    switch (type)
    {
    case 1:             /* AHIST_M16S */
    case 3:             /* AHIST_S16S */
        return 2;
    case 8:             /* AHIST_M32S */
    case 10:            /* AHIST_S32S */
    case 0x00c3000aUL:  /* AHIST_L7_1 */
        return 4;
    }
    return 1;
#endif
}

void m68k_ahi_samples_in(APTR to, const void *from, ULONG size, ULONG unit)
{
    const UBYTE *s = from;
    ULONG i;

    if (unit == 2)
        for (i = 0; i + 2 <= size; i += 2)
            ((UWORD *)to)[i / 2] = (s[i] << 8) | s[i + 1];
    else if (unit == 4)
        for (i = 0; i + 4 <= size; i += 4)
            ((ULONG *)to)[i / 4] = ((ULONG)s[i] << 24) | (s[i + 1] << 16) | (s[i + 2] << 8) | s[i + 3];
    else
        memcpy(to, s, size);
}

static ULONG frame_size(ULONG type)
{
    switch (type)
    {
    case 0:  return 1;
    case 1:
    case 2:  return 2;
    case 3:
    case 8:  return 4;
    case 10: return 8;
    case 0x00c3000aUL: return 32;
    }
    return 0;
}

static void sound_refresh(struct M68KAhiCtrl *c, ULONG n)
{
    struct M68KAhiSound *s = &c->sounds[n];

    if (s->copy && s->dynamic)
        m68k_ahi_samples_in(s->copy, c->ctx->mem + s->addr, s->size, m68k_ahi_sample_unit(s->type));
}

static void sounds_refresh(struct M68KAhiCtrl *c)
{
    for (ULONG n = 0; n < c->num_sounds; n++)
        sound_refresh(c, n);
}

/* ── hooks ── */

static void hook_run(struct M68KAhiCtrl *c, ULONG hook, ULONG msg)
{
    struct M68KEmuContext *ctx = c->ctx;
    struct M68KTaskState *ts;
    ULONG regs[15] = { 0 }, entry;

    if (!(entry = m68k_read32(ctx, hook + 8)))
        return;
    regs[8] = hook;
    regs[9] = msg;
    regs[10] = c->guest;
    regs[14] = ctx->m68k_sysbase;
    ts = m68k_ts(ctx);
    if (ts == &ctx->orphan)
        return;
    ts->cb_sp = c->stack + AHI_CB_STACK - 32;
    /* the CPU of the last call: too big to make one each time */
    if (!ts->nest_cpu[0])
    {
        ts->nest_cpu[0] = c->cpu;
        c->cpu = NULL;
    }
    M68KEmu_Call68k(ctx, NULL, entry, regs);
    if (!c->cpu)
    {
        c->cpu = ts->nest_cpu[0];
        ts->nest_cpu[0] = NULL;
    }
    ts->cb_sp = 0;
    m68k_ts_drop(ctx);
}

static BOOL hook_enter(struct M68KAhiCtrl *c)
{
    if (c->dead || c->ctx->faulted)
        return FALSE;
    m68k_gil_obtain(c->ctx);
    if (!c->dead && !c->ctx->faulted)
        return TRUE;
    m68k_ts_drop(c->ctx);
    m68k_gil_release(c->ctx);
    return FALSE;
}

AROS_UFH3(static IPTR, ahi_player_entry,
    AROS_UFHA(struct Hook *, h, A0),
    AROS_UFHA(struct AHIAudioCtrl *, actrl, A2),
    AROS_UFHA(APTR, msg, A1))
{
    AROS_USERFUNC_INIT
    struct M68KAhiCtrl *c = h->h_Data;

    if (hook_enter(c))
    {
        if (c->player)
            hook_run(c, c->player, 0);
        else
            m68k_ts_drop(c->ctx);
        sounds_refresh(c);
        m68k_gil_release(c->ctx);
    }
    return 0;
    AROS_USERFUNC_EXIT
}

AROS_UFH3(static IPTR, ahi_sound_entry,
    AROS_UFHA(struct Hook *, h, A0),
    AROS_UFHA(struct AHIAudioCtrl *, actrl, A2),
    AROS_UFHA(struct AHISoundMessage *, msg, A1))
{
    AROS_USERFUNC_INIT
    struct M68KAhiCtrl *c = h->h_Data;

    if (hook_enter(c))
    {
        ULONG mmsg = c->stack + AHI_CB_STACK - 16;

        /* the sound that starts now may have been filled after it was set */
        sounds_refresh(c);
        if (c->sound)
        {
            m68k_write16(c->ctx, mmsg, msg->ahism_Channel);
            hook_run(c, c->sound, mmsg);
        }
        else
            m68k_ts_drop(c->ctx);
        m68k_gil_release(c->ctx);
    }
    return 0;
    AROS_USERFUNC_EXIT
}

/* ── tag lists ── */

#define AHI_MAX_TAGS 128

/* Results AHI writes through a pointer in a tag */
struct TagResults
{
    IPTR  value[AHI_MAX_TAGS];
    ULONG addr[AHI_MAX_TAGS];   /* 0: not a result */
};

static BOOL valid_hook(struct M68KEmuContext *ctx, ULONG hook)
{
    return hook && !(hook & 1) && m68k_in_mem(ctx, hook, 20);
}

static struct TagItem *tags_in(struct M68KEmuContext *ctx, struct M68KAhiCtrl *c, ULONG list,
                               struct TagResults *res, BOOL attrs)
{
    struct TagItem *t = AllocVec((AHI_MAX_TAGS + 1) * sizeof(struct TagItem), MEMF_ANY);
    ULONG ti, n = 0;

    if (!t)
        return NULL;
    while (list && n < AHI_MAX_TAGS && (ti = m68k_next_tag(ctx, &list)))
    {
        ULONG tag = m68k_read32(ctx, ti), v = m68k_read32(ctx, ti + 4);
        IPTR d = v;
        BOOL result = FALSE;

        switch (tag)
        {
        case AHIA_PlayerFunc:
            if (!c)
                continue;
            c->player = valid_hook(ctx, v) ? v : 0;
            d = (IPTR)&c->player_hook;
            break;
        case AHIA_SoundFunc:
            if (!c)
                continue;
            c->sound = valid_hook(ctx, v) ? v : 0;
            d = c->sound ? (IPTR)&c->sound_hook : 0;
            break;
        case AHIA_UserData:
            if (c)
                m68k_write32(ctx, c->guest, v);
            continue;
        case AHIA_RecordFunc:       /* recording is not bridged */
        case AHIDB_Data:
        case AHIDB_DriverBaseName:
        case AHIB_Dizzy:
            continue;
        case AHIC_MonitorVolume_Query:
        case AHIC_MixFreq_Query:
        case AHIC_InputGain_Query:
        case AHIC_OutputVolume_Query:
        case AHIC_Input_Query:
        case AHIC_Output_Query:
            result = TRUE;
            break;
        case AHIDB_FrequencyArg:
        case AHIDB_IndexArg:
        case AHIDB_InputArg:
        case AHIDB_OutputArg:
        case AHIDB_BufferLen:
            break;
        case AHIDB_Driver:
        case AHIDB_Name:
        case AHIDB_Author:
        case AHIDB_Copyright:
        case AHIDB_Version:
        case AHIDB_Annotation:
            if (!attrs || !m68k_in_mem(ctx, v, 1))
                continue;
            d = (IPTR)(ctx->mem + v);
            break;
        default:
            result = attrs;
            break;
        }
        if (res)
            res->addr[n] = 0;
        if (result)
        {
            if (!res || !m68k_in_mem(ctx, v, 4))
                continue;
            res->addr[n] = v;
            res->value[n] = 0;
            /* a tag AHI does not know leaves the program's variable alone */
            *(ULONG *)&res->value[n] = m68k_read32(ctx, v);
            d = (IPTR)&res->value[n];
        }
        t[n].ti_Tag = tag;
        t[n].ti_Data = d;
        n++;
    }
    t[n].ti_Tag = TAG_DONE;
    return t;
}

static void tags_out(struct M68KEmuContext *ctx, struct TagItem *t, struct TagResults *res)
{
    for (ULONG n = 0; t[n].ti_Tag != TAG_DONE; n++)
        if (res->addr[n])
            m68k_write32(ctx, res->addr[n], *(ULONG *)&res->value[n]);
}

/* ── the functions ── */

static struct M68KAhiCtrl *ctrl_of(struct M68KEmuContext *ctx, ULONG guest)
{
    struct M68KAhiCtrl *c;

    for (c = ctx->ahi_ctrls; c; c = c->next)
        if (c->guest == guest && !c->dead)
            return c;
    return NULL;
}

/* AHI is called without the program's lock, see above */

static void ctrl_free(struct M68KAhiCtrl *c)
{
    struct M68KEmuContext *ctx = c->ctx;

    if (c->cpu)
    {
        struct M68KTaskState *ts = AllocMem(sizeof(*ts), MEMF_CLEAR);

        if (ts)
        {
            ts->nest_cpu[0] = c->cpu;
            M68KEmu_FreeNestCpus(ctx, ts);
            FreeMem(ts, sizeof(*ts));
        }
    }
    for (ULONG n = 0; n < c->num_sounds; n++)
        FreeVec(c->sounds[n].copy);
    if (c->guest)
        M68KEmu_HeapFree(ctx, c->guest, 16);
    if (c->stack)
        M68KEmu_HeapFree(ctx, c->stack, AHI_CB_STACK);
    FreeVec(c);
}

static BOOL mode_exists(struct Library *base, ULONG id)
{
    ULONG n = AHI_INVALID_ID;

    if (id == AHI_DEFAULT_ID)
        return TRUE;
    while ((n = AROS_LVO_CALL1(ULONG, AROS_LCA(ULONG, n, D0), struct Library *, base, 17, Ahi)) != AHI_INVALID_ID)
        if (n == id)
            return TRUE;
    return FALSE;
}

static IPTR ahi_AllocAudioA(struct M68KEmuContext *ctx, void *cpu)
{
    struct Library *base = ctx->ahi_base;
    ULONG list = THUNK_A(1), state = list, ti, sounds = 0;
    struct M68KAhiCtrl *c;
    struct TagItem *t;

    if (!base)
        return 0;
    while (state && (ti = m68k_next_tag(ctx, &state)))
        if (m68k_read32(ctx, ti) == AHIA_Sounds)
            sounds = m68k_read32(ctx, ti + 4);
    if (sounds > 0xffff)
        return 0;
    c = AllocVec(sizeof(*c) + sounds * sizeof(struct M68KAhiSound), MEMF_PUBLIC | MEMF_CLEAR);
    if (!c)
        return 0;
    c->ctx = ctx;
    c->base = base;
    c->num_sounds = sounds;
    c->player_hook.h_Entry = (HOOKFUNC)ahi_player_entry;
    c->player_hook.h_Data = c;
    c->sound_hook.h_Entry = (HOOKFUNC)ahi_sound_entry;
    c->sound_hook.h_Data = c;
    c->guest = M68KEmu_HeapAlloc(ctx, 16, 0);
    c->stack = M68KEmu_HeapAlloc(ctx, AHI_CB_STACK, 0);
    if (c->guest && c->stack)
    {
        memset(ctx->mem + c->guest, 0, 16);
        if ((t = tags_in(ctx, c, list, NULL, FALSE)))
        {
            /* a mode saved on another machine, which this one does not have */
            for (ULONG n = 0; t[n].ti_Tag != TAG_DONE; n++)
                if (t[n].ti_Tag == AHIA_AudioID && !mode_exists(base, (ULONG)t[n].ti_Data))
                {
                    m68k_log(ctx, "%s: audio mode %08lx does not exist here, the default mode is used",
                             ctx->program_name[0] ? ctx->program_name : "68k program", (unsigned long)t[n].ti_Data);
                    t[n].ti_Data = AHI_DEFAULT_ID;
                }
            m68k_gil_release(ctx);
            c->native = AROS_LVO_CALL1(struct AHIAudioCtrl *,
                AROS_LCA(struct TagItem *, t, A1), struct Library *, base, 7, Ahi);
            m68k_gil_obtain(ctx);
            FreeVec(t);
        }
    }
    if (!c->native)
    {
        m68k_log(ctx, "%s: AHI has no such audio mode, or it is in use",
                 ctx->program_name[0] ? ctx->program_name : "68k program");
        ctrl_free(c);
        return 0;
    }
    c->next = ctx->ahi_ctrls;
    ctx->ahi_ctrls = c;
    return c->guest;
}

static void ctrl_close(struct M68KAhiCtrl *c, BOOL locked)
{
    struct M68KEmuContext *ctx = c->ctx;
    struct M68KAhiCtrl **link = &ctx->ahi_ctrls;

    c->dead = TRUE;     /* no hook runs from here on */
    if (locked)
        m68k_gil_release(ctx);
    AROS_LVO_CALL1NR(void, AROS_LCA(struct AHIAudioCtrl *, c->native, A2),
                     struct Library *, c->base, 8, Ahi);
    if (locked)
        m68k_gil_obtain(ctx);
    while (*link && *link != c)
        link = &(*link)->next;
    if (*link)
        *link = c->next;
    ctrl_free(c);
}

static IPTR ahi_FreeAudio(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));

    if (c)
        ctrl_close(c, TRUE);
    return 0;
}

static IPTR ahi_ControlAudioA(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    struct TagResults *res;
    struct TagItem *t;
    ULONG rc = AHIE_NOMEM;

    if (!c)
        return AHIE_UNKNOWN;
    if (!(res = AllocVec(sizeof(*res), MEMF_ANY)))
        return AHIE_NOMEM;
    if ((t = tags_in(ctx, c, THUNK_A(1), res, FALSE)))
    {
        sounds_refresh(c);
        m68k_gil_release(ctx);
        rc = AROS_LVO_CALL2(ULONG, AROS_LCA(struct AHIAudioCtrl *, c->native, A2),
            AROS_LCA(struct TagItem *, t, A1), struct Library *, c->base, 10, Ahi);
        m68k_gil_obtain(ctx);
        tags_out(ctx, t, res);
        FreeVec(t);
    }
    FreeVec(res);
    return rc;
}

static IPTR ahi_SetVol(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    ULONG chan = THUNK_D(0), vol = THUNK_D(1), pan = THUNK_D(2), flags = THUNK_D(3);

    if (c)
    {
        m68k_gil_release(ctx);
        AROS_LVO_CALL5(void, AROS_LCA(UWORD, chan, D0), AROS_LCA(LONG, vol, D1),
            AROS_LCA(LONG, pan, D2), AROS_LCA(struct AHIAudioCtrl *, c->native, A2),
            AROS_LCA(ULONG, flags, D3), struct Library *, c->base, 11, Ahi);
        m68k_gil_obtain(ctx);
    }
    return 0;
}

static IPTR ahi_SetFreq(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    ULONG chan = THUNK_D(0), freq = THUNK_D(1), flags = THUNK_D(2);

    if (c)
    {
        m68k_gil_release(ctx);
        AROS_LVO_CALL4NR(void, AROS_LCA(UWORD, chan, D0), AROS_LCA(ULONG, freq, D1),
            AROS_LCA(struct AHIAudioCtrl *, c->native, A2), AROS_LCA(ULONG, flags, D2),
            struct Library *, c->base, 12, Ahi);
        m68k_gil_obtain(ctx);
    }
    return 0;
}

static IPTR ahi_SetSound(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    ULONG chan = THUNK_D(0), sound = (UWORD)THUNK_D(1), offset = THUNK_D(2), length = THUNK_D(3), flags = THUNK_D(4);

    if (!c)
        return 0;
    if (sound < c->num_sounds)
        sound_refresh(c, sound);
    m68k_gil_release(ctx);
    AROS_LVO_CALL6(void, AROS_LCA(UWORD, chan, D0), AROS_LCA(UWORD, sound, D1),
        AROS_LCA(ULONG, offset, D2), AROS_LCA(LONG, length, D3),
        AROS_LCA(struct AHIAudioCtrl *, c->native, A2), AROS_LCA(ULONG, flags, D4),
        struct Library *, c->base, 13, Ahi);
    m68k_gil_obtain(ctx);
    return 0;
}

static IPTR ahi_SetEffect(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    ULONG eff = THUNK_A(0), type, rc = AHIE_UNKNOWN;
    union
    {
        struct AHIEffMasterVolume volume;
        struct AHIEffDSPEcho echo;
        struct AHIEffDSPMask mask;
        ULONG space[(sizeof(struct AHIEffDSPMask) + 256 + 3) / 4];
    } e = { .space = { 0 } };

    if (!c || !m68k_in_mem(ctx, eff, 4))
        return rc;
    /* AHI does not keep the structures of these effects. The two it does
       keep call a hook of the program for each buffer; those are refused. */
    e.space[0] = type = m68k_read32(ctx, eff);
    switch (type)
    {
    case AHIET_MASTERVOLUME:
        if (!m68k_in_mem(ctx, eff, 8))
            return rc;
        e.volume.ahiemv_Volume = m68k_read32(ctx, eff + 4);
        break;
    case AHIET_DSPECHO:
        if (!m68k_in_mem(ctx, eff, 20))
            return rc;
        e.echo.ahiede_Delay = m68k_read32(ctx, eff + 4);
        e.echo.ahiede_Feedback = m68k_read32(ctx, eff + 8);
        e.echo.ahiede_Mix = m68k_read32(ctx, eff + 12);
        e.echo.ahiede_Cross = m68k_read32(ctx, eff + 16);
        break;
    case AHIET_DSPMASK:
        if (!m68k_in_mem(ctx, eff, 6) ||
            (e.mask.ahiedm_Channels = m68k_read16(ctx, eff + 4)) > 256 ||
            !m68k_in_mem(ctx, eff, 6 + e.mask.ahiedm_Channels))
            return rc;
        memcpy(e.mask.ahiedm_Mask, ctx->mem + eff + 6, e.mask.ahiedm_Channels);
        break;
    default:
        if (!(type & AHIET_CANCEL))
            return rc;
    }
    m68k_gil_release(ctx);
    rc = AROS_LVO_CALL2(ULONG, AROS_LCA(APTR, &e, A0),
        AROS_LCA(struct AHIAudioCtrl *, c->native, A2), struct Library *, c->base, 14, Ahi);
    m68k_gil_obtain(ctx);
    return rc;
}

static void sound_unload(struct M68KAhiCtrl *c, ULONG n)
{
    struct M68KEmuContext *ctx = c->ctx;
    UBYTE *copy = c->sounds[n].copy;

    m68k_gil_release(ctx);
    AROS_LVO_CALL2NR(void, AROS_LCA(UWORD, n, D0),
        AROS_LCA(struct AHIAudioCtrl *, c->native, A2), struct Library *, c->base, 16, Ahi);
    m68k_gil_obtain(ctx);
    c->sounds[n].copy = NULL;
    FreeVec(copy);
}

static IPTR ahi_LoadSound(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    ULONG n = (UWORD)THUNK_D(0), kind = THUNK_D(1), info = THUNK_A(0), rc, frame;
    struct M68KAhiSound s = { 0 };
    struct AHISampleInfo si;

    if (!c || n >= c->num_sounds)
        return AHIE_UNKNOWN;
    if (kind != AHIST_SAMPLE && kind != AHIST_DYNAMICSAMPLE)
        return AHIE_BADSOUNDTYPE;
    if (!m68k_in_mem(ctx, info, 12))
        return AHIE_UNKNOWN;
    si.ahisi_Type = s.type = m68k_read32(ctx, info);
    s.addr = m68k_read32(ctx, info + 4);
    si.ahisi_Length = m68k_read32(ctx, info + 8);
    if (!(frame = frame_size(s.type)))
        return AHIE_BADSAMPLETYPE;
    if (kind == AHIST_DYNAMICSAMPLE && !s.addr && si.ahisi_Length == 0xffffffffUL)
    {
        /* AHI_SetSound() gives addresses as offsets */
        if (m68k_ahi_sample_unit(s.type) != 1)
            return AHIE_BADSAMPLETYPE;
        si.ahisi_Length = ctx->mem_size / frame;
        si.ahisi_Address = ctx->mem;
    }
    else
    {
        if (si.ahisi_Length > ctx->mem_size / frame || !m68k_in_mem(ctx, s.addr, si.ahisi_Length * frame))
            return AHIE_UNKNOWN;
        s.size = si.ahisi_Length * frame;
        s.dynamic = kind == AHIST_DYNAMICSAMPLE;
        si.ahisi_Address = ctx->mem + s.addr;
        if (m68k_ahi_sample_unit(s.type) != 1)
        {
            if (!(s.copy = AllocVec(s.size + 4, MEMF_PUBLIC)))
                return AHIE_NOMEM;
            m68k_ahi_samples_in(s.copy, ctx->mem + s.addr, s.size, m68k_ahi_sample_unit(s.type));
            si.ahisi_Address = s.copy;
        }
    }
    if (c->sounds[n].copy)
        sound_unload(c, n);
    m68k_gil_release(ctx);
    rc = AROS_LVO_CALL4(ULONG, AROS_LCA(UWORD, n, D0), AROS_LCA(ULONG, kind, D1),
        AROS_LCA(APTR, &si, A0), AROS_LCA(struct AHIAudioCtrl *, c->native, A2),
        struct Library *, c->base, 15, Ahi);
    m68k_gil_obtain(ctx);
    if (rc != AHIE_OK)
        FreeVec(s.copy);
    else
        c->sounds[n] = s;
    return rc;
}

static IPTR ahi_UnloadSound(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    ULONG n = (UWORD)THUNK_D(0);

    if (c && n < c->num_sounds)
        sound_unload(c, n);
    return 0;
}

static IPTR ahi_NextAudioID(struct M68KEmuContext *ctx, void *cpu)
{
    if (!ctx->ahi_base)
        return AHI_INVALID_ID;
    return AROS_LVO_CALL1(ULONG, AROS_LCA(ULONG, THUNK_D(0), D0), struct Library *, ctx->ahi_base, 17, Ahi);
}

static IPTR ahi_GetAudioAttrsA(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = THUNK_A(2) ? ctrl_of(ctx, THUNK_A(2)) : NULL;
    struct AHIAudioCtrl *native = c ? c->native : NULL;
    struct Library *base = ctx->ahi_base;
    ULONG id = THUNK_D(0);
    struct TagResults *res;
    struct TagItem *t;
    BOOL ok = FALSE;

    if (!base || !(res = AllocVec(sizeof(*res), MEMF_ANY)))
        return FALSE;
    if ((t = tags_in(ctx, NULL, THUNK_A(1), res, TRUE)))
    {
        m68k_gil_release(ctx);
        ok = AROS_LVO_CALL3(BOOL, AROS_LCA(ULONG, id, D0),
            AROS_LCA(struct AHIAudioCtrl *, native, A2), AROS_LCA(struct TagItem *, t, A1),
            struct Library *, base, 18, Ahi);
        m68k_gil_obtain(ctx);
        if (ok)
            tags_out(ctx, t, res);
        FreeVec(t);
    }
    FreeVec(res);
    return ok ? TRUE : FALSE;
}

static IPTR ahi_BestAudioIDA(struct M68KEmuContext *ctx, void *cpu)
{
    struct Library *base = ctx->ahi_base;
    struct TagItem *t;
    ULONG id = AHI_INVALID_ID;

    if (base && (t = tags_in(ctx, NULL, THUNK_A(1), NULL, FALSE)))
    {
        m68k_gil_release(ctx);
        id = AROS_LVO_CALL1(ULONG, AROS_LCA(struct TagItem *, t, A1),
            struct Library *, base, 19, Ahi);
        m68k_gil_obtain(ctx);
        FreeVec(t);
    }
    return id;
}

static IPTR ahi_PlayA(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiCtrl *c = ctrl_of(ctx, THUNK_A(2));
    struct TagItem *t;

    if (c && (t = tags_in(ctx, NULL, THUNK_A(1), NULL, FALSE)))
    {
        sounds_refresh(c);
        m68k_gil_release(ctx);
        AROS_LVO_CALL2NR(void, AROS_LCA(struct AHIAudioCtrl *, c->native, A2),
            AROS_LCA(struct TagItem *, t, A1), struct Library *, c->base, 23, Ahi);
        m68k_gil_obtain(ctx);
        FreeVec(t);
    }
    return 0;
}

static IPTR ahi_SampleFrameSize(struct M68KEmuContext *ctx, void *cpu)
{
    return frame_size(THUNK_D(0));
}

/* ── the audio mode requester ── */

static struct M68KAhiRequester *req_of(struct M68KEmuContext *ctx, ULONG guest)
{
    struct M68KAhiRequester *r;

    for (r = ctx->ahi_requesters; r && r->guest != guest; r = r->next)
        ;
    return r;
}

static void req_out(struct M68KEmuContext *ctx, struct M68KAhiRequester *r)
{
    struct AHIAudioModeRequester *n = r->native;
    ULONG a = r->guest;

    m68k_write32(ctx, a, n->ahiam_AudioID);
    m68k_write32(ctx, a + 4, n->ahiam_MixFreq);
    m68k_write16(ctx, a + 8, n->ahiam_LeftEdge);
    m68k_write16(ctx, a + 10, n->ahiam_TopEdge);
    m68k_write16(ctx, a + 12, n->ahiam_Width);
    m68k_write16(ctx, a + 14, n->ahiam_Height);
    m68k_write16(ctx, a + 16, n->ahiam_InfoOpened);
    m68k_write16(ctx, a + 18, n->ahiam_InfoLeftEdge);
    m68k_write16(ctx, a + 20, n->ahiam_InfoTopEdge);
    m68k_write16(ctx, a + 22, n->ahiam_InfoWidth);
    m68k_write16(ctx, a + 24, n->ahiam_InfoHeight);
}

/* *filter: the native copy of AHIR_FilterTags, to be freed after the call */
static struct TagItem *req_tags_in(struct M68KEmuContext *ctx, ULONG guest, ULONG list, struct TagItem **filter)
{
    struct TagItem *t = tags_in(ctx, NULL, list, NULL, FALSE);
    ULONG n, w = 0;

    *filter = NULL;
    for (n = 0; t && t[n].ti_Tag != TAG_DONE; n++)
    {
        ULONG tag = t[n].ti_Tag, v = (ULONG)t[n].ti_Data;
        IPTR d = v;

        if (tag == AHIR_FilterFunc || tag == AHIR_IntuiMsgFunc || tag == AHIR_Locale || tag == AHIR_TextAttr)
            continue;
        if (tag == AHIR_UserData)
        {
            m68k_write32(ctx, guest + 32, v);
            continue;
        }
        if (tag == AHIR_Window || tag == AHIR_Screen)
        {
            if (v && !(d = (IPTR)shadow_lookup(ctx, v)))
                continue;
        }
        else if (tag == AHIR_PubScreenName || (tag >= AHIR_TitleText && tag <= AHIR_NegativeText))
        {
            if (v && !m68k_in_mem(ctx, v, 1))
                continue;
            d = v ? (IPTR)(ctx->mem + v) : 0;
        }
        else if (tag == AHIR_FilterTags)
        {
            FreeVec(*filter);
            *filter = v ? tags_in(ctx, NULL, v, NULL, FALSE) : NULL;
            d = (IPTR)*filter;
        }
        t[w].ti_Tag = tag;
        t[w++].ti_Data = d;
    }
    if (t)
        t[w].ti_Tag = TAG_DONE;
    return t;
}

static IPTR ahi_AllocAudioRequestA(struct M68KEmuContext *ctx, void *cpu)
{
    struct Library *base = ctx->ahi_base;
    struct M68KAhiRequester *r;
    struct TagItem *t, *filter = NULL;

    if (!base || !(r = AllocVec(sizeof(*r), MEMF_CLEAR)))
        return 0;
    r->base = base;
    if ((r->guest = M68KEmu_HeapAlloc(ctx, GUEST_REQ_SIZE, 0)))
    {
        memset(ctx->mem + r->guest, 0, GUEST_REQ_SIZE);
        if ((t = req_tags_in(ctx, r->guest, THUNK_A(0), &filter)))
        {
            /* the requester keeps its tags' values: the filter comes with each
               AHI_AudioRequestA() or not at all */
            for (ULONG n = 0; t[n].ti_Tag != TAG_DONE; n++)
                if (t[n].ti_Tag == AHIR_FilterTags)
                    t[n].ti_Tag = TAG_IGNORE;
            r->native = AROS_LVO_CALL1(struct AHIAudioModeRequester *, AROS_LCA(struct TagItem *, t, A0),
                                       struct Library *, base, 20, Ahi);
            FreeVec(t);
        }
        FreeVec(filter);
    }
    if (!r->native)
    {
        if (r->guest)
            M68KEmu_HeapFree(ctx, r->guest, GUEST_REQ_SIZE);
        FreeVec(r);
        return 0;
    }
    req_out(ctx, r);
    r->next = ctx->ahi_requesters;
    ctx->ahi_requesters = r;
    return r->guest;
}

static IPTR ahi_AudioRequestA(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiRequester *r = req_of(ctx, THUNK_A(0));
    struct TagItem *t, *filter = NULL, *old = NULL, reset[] = { { AHIR_FilterTags, 0 }, { TAG_MORE, 0 } };
    BOOL ok = FALSE;

    if (r && (t = req_tags_in(ctx, r->guest, THUNK_A(1), &filter)))
    {
        /* no filter of an earlier call, whose copy is gone */
        reset[1].ti_Data = (IPTR)t;
        old = reset;
        m68k_gil_release(ctx);
        ok = AROS_LVO_CALL2(BOOL, AROS_LCA(struct AHIAudioModeRequester *, r->native, A0),
            AROS_LCA(struct TagItem *, old, A1), struct Library *, r->base, 21, Ahi);
        m68k_gil_obtain(ctx);
        req_out(ctx, r);
        FreeVec(t);
        FreeVec(filter);
    }
    return ok ? TRUE : FALSE;
}

static void req_free(struct M68KEmuContext *ctx, struct M68KAhiRequester *r)
{
    struct M68KAhiRequester **link = &ctx->ahi_requesters;

    while (*link && *link != r)
        link = &(*link)->next;
    if (*link)
        *link = r->next;
    AROS_LVO_CALL1NR(void, AROS_LCA(struct AHIAudioModeRequester *, r->native, A0),
                     struct Library *, r->base, 22, Ahi);
    M68KEmu_HeapFree(ctx, r->guest, GUEST_REQ_SIZE);
    FreeVec(r);
}

static IPTR ahi_FreeAudioRequest(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KAhiRequester *r = req_of(ctx, THUNK_A(0));

    if (r)
        req_free(ctx, r);
    return 0;
}

/* the audio mode database is not the program's to change */
static IPTR ahi_refuse(struct M68KEmuContext *ctx, void *cpu)
{
    return FALSE;
}

const struct M68KThunkEntry m68k_ahi_tab[M68K_AHI_FUNCS] = {
    {  42, ahi_AllocAudioA },
    {  48, ahi_FreeAudio },
    {  60, ahi_ControlAudioA },
    {  66, ahi_SetVol },
    {  72, ahi_SetFreq },
    {  78, ahi_SetSound },
    {  84, ahi_SetEffect },
    {  90, ahi_LoadSound },
    {  96, ahi_UnloadSound },
    { 102, ahi_NextAudioID },
    { 108, ahi_GetAudioAttrsA },
    { 114, ahi_BestAudioIDA },
    { 120, ahi_AllocAudioRequestA },
    { 126, ahi_AudioRequestA },
    { 132, ahi_FreeAudioRequest },
    { 138, ahi_PlayA },
    { 144, ahi_SampleFrameSize },
    { 150, ahi_refuse },
    { 156, ahi_refuse },
    { 162, ahi_refuse },
};

/* The program ends, or closes the device: nothing of AHI may stay */
void m68k_ahi_cleanup(struct M68KEmuContext *ctx, BOOL locked)
{
    while (ctx->ahi_ctrls)
        ctrl_close(ctx->ahi_ctrls, locked);
    while (ctx->ahi_requesters)
        req_free(ctx, ctx->ahi_requesters);
    ctx->ahi_base = NULL;
}
