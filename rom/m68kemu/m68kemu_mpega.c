/*
    Copyright (C) 2027, The AROS Development Team. All rights reserved.

    mpega.library bridge for 68k programs.

    A program that plays MPEG audio through mpega.library gets the native
    library when there is one: decoding is most of the work of a player. The
    native library is not part of this source tree. Without it, or when the
    program wants a newer version, the program's own 68k library is loaded
    as before.

    The program holds an MPEGA_STREAM of its own in the 68k layout. It is a
    copy of the public fields, written after each call that can change them,
    and its address names the native stream. Samples are decoded into native
    memory and stored big-endian in the program's buffers.

    The stream can read its file itself, or through the program's bs_access
    hook. In the first case the calls let go of the program lock, as they wait
    for the file system. The hook runs as 68k code in the calling task, with
    the lock held.

    The structures and function numbers of <libraries/mpega.h> needed here
    are given below.
*/

#include <exec/types.h>
#include <exec/memory.h>
#include <aros/asmcall.h>
#include <aros/libcall.h>
#include <dos/dosextens.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <string.h>

#include "m68kemu_intern.h"
#include "m68kemu_thunks.h"

#define MPEGA_BSFUNC_OPEN       0
#define MPEGA_BSFUNC_CLOSE      1
#define MPEGA_BSFUNC_READ       2
#define MPEGA_BSFUNC_SEEK       3

#define MPEGA_ERR_EOF           -1
#define MPEGA_ERR_BADVALUE      -5

#define MPEGA_PCM_SIZE          1152
#define MPEGA_VECTORS           (66 / 6 + 4)

struct MPEGA_ACCESS
{
    LONG func;
    union
    {
        struct { char *stream_name; LONG buffer_size; LONG stream_size; } open;
        struct { void *buffer; LONG num_bytes; } read;
        struct { LONG abs_byte_seek_pos; } seek;
    } data;
};

struct MPEGA_OUTPUT { WORD freq_div; WORD quality; LONG freq_max; };
struct MPEGA_LAYER { WORD force_mono; struct MPEGA_OUTPUT mono, stereo; };

struct MPEGA_CTRL
{
    struct Hook *bs_access;
    struct MPEGA_LAYER layer_1_2, layer_3;
    WORD check_mpeg;
    LONG stream_buffer_size;
};

struct MPEGA_STREAM
{
    WORD  norm, layer, mode, bitrate;
    LONG  frequency;
    WORD  channels;
    ULONG ms_duration;
    WORD  private_bit, copyright, original, dec_channels, dec_quality;
    LONG  dec_frequency;
    void *handle;
};

/* the 68k layouts */
#define M68K_CTRL_LAYER12       4
#define M68K_CTRL_LAYER3        22
#define M68K_CTRL_CHECK         40
#define M68K_CTRL_BUFSIZE       42
#define M68K_CTRL_SIZE          46
#define M68K_STREAM_SIZE        36
#define M68K_ACCESS_SIZE        16

struct M68KMpega
{
    struct M68KMpega *next;
    struct M68KEmuContext *ctx;
    struct MPEGA_STREAM *native;
    struct Hook hook;           /* the native end of the program's bs_access */
    ULONG guest;                /* the program's MPEGA_STREAM */
    ULONG guest_hook;
    ULONG name;                 /* during the open: the program's stream_name */
    ULONG a4;                   /* of the running call: the hook gets it */
    ULONG buf, buf_size;        /* the hook reads here */
    UWORD busy;                 /* calls that run without the program lock */
    BOOL  closing;              /* closed during such a call */
    BOOL  dead;                 /* no 68k code can run any more */
    WORD  pcm[2][MPEGA_PCM_SIZE];
};

/* ---------------------------------------------------------------------- */
/* the program's structures                                                */

static void mpega_layer_in(struct M68KEmuContext *ctx, ULONG m, struct MPEGA_LAYER *l)
{
    l->force_mono      = (WORD)m68k_read16(ctx, m);
    l->mono.freq_div   = (WORD)m68k_read16(ctx, m + 2);
    l->mono.quality    = (WORD)m68k_read16(ctx, m + 4);
    l->mono.freq_max   = (LONG)m68k_read32(ctx, m + 6);
    l->stereo.freq_div = (WORD)m68k_read16(ctx, m + 10);
    l->stereo.quality  = (WORD)m68k_read16(ctx, m + 12);
    l->stereo.freq_max = (LONG)m68k_read32(ctx, m + 14);
}

/* no control structure: full quality and rate */
static void mpega_layer_default(struct MPEGA_LAYER *l)
{
    l->force_mono = 0;
    l->mono.freq_div = l->stereo.freq_div = 1;
    l->mono.quality = l->stereo.quality = 2;
    l->mono.freq_max = l->stereo.freq_max = 48000;
}

static void mpega_stream_out(struct M68KMpega *s)
{
    struct M68KEmuContext *ctx = s->ctx;
    const struct MPEGA_STREAM *n = s->native;
    ULONG m = s->guest;

    m68k_write16(ctx, m, n->norm);
    m68k_write16(ctx, m + 2, n->layer);
    m68k_write16(ctx, m + 4, n->mode);
    m68k_write16(ctx, m + 6, n->bitrate);
    m68k_write32(ctx, m + 8, n->frequency);
    m68k_write16(ctx, m + 12, n->channels);
    m68k_write32(ctx, m + 14, n->ms_duration);
    m68k_write16(ctx, m + 18, n->private_bit);
    m68k_write16(ctx, m + 20, n->copyright);
    m68k_write16(ctx, m + 22, n->original);
    m68k_write16(ctx, m + 24, n->dec_channels);
    m68k_write16(ctx, m + 26, n->dec_quality);
    m68k_write32(ctx, m + 28, n->dec_frequency);
    m68k_write32(ctx, m + 32, m);       /* handle: private, but not NULL */
}

static struct M68KMpega *mpega_find(struct M68KEmuContext *ctx, ULONG guest)
{
    struct M68KMpega *s;

    for (s = ctx->mpega_streams; s; s = s->next)
        if (s->guest == guest && !s->closing)
            return s;
    return NULL;
}

/* ---------------------------------------------------------------------- */
/* the program's access hook                                               */

static BOOL mpega_hook_buffer(struct M68KMpega *s, ULONG size)
{
    if (s->buf && s->buf_size >= size)
        return TRUE;
    if (s->buf)
        M68KEmu_HeapFree(s->ctx, s->buf, s->buf_size);
    s->buf_size = size;
    s->buf = M68KEmu_HeapAlloc(s->ctx, size, 0);
    return s->buf != 0;
}

/* A0 = the hook, A2 = what its open returned, A1 = the MPEGA_ACCESS, A4 as
   the program called the library */
static LONG mpega_access(struct M68KMpega *s, ULONG handle, struct MPEGA_ACCESS *a, IPTR *result)
{
    struct M68KEmuContext *ctx = s->ctx;
    struct M68KTaskState *ts = m68k_ts(ctx);
    ULONG regs[15] = { 0 }, msg, entry, r;
    LONG want = 0;

    if (s->dead || ctx->faulted || !(entry = m68k_read32(ctx, s->guest_hook + 8)) ||
        !(msg = M68KEmu_HeapAlloc(ctx, M68K_ACCESS_SIZE, MEMF_CLEAR)))
        return FALSE;
    m68k_write32(ctx, msg, a->func);
    switch (a->func)
    {
        case MPEGA_BSFUNC_OPEN:
            m68k_write32(ctx, msg + 4, s->name);
            m68k_write32(ctx, msg + 8, a->data.open.buffer_size);
            break;
        case MPEGA_BSFUNC_READ:
            want = a->data.read.num_bytes;
            if (want <= 0 || !mpega_hook_buffer(s, want))
            {
                M68KEmu_HeapFree(ctx, msg, M68K_ACCESS_SIZE);
                return FALSE;
            }
            m68k_write32(ctx, msg + 4, s->buf);
            m68k_write32(ctx, msg + 8, want);
            break;
        case MPEGA_BSFUNC_SEEK:
            m68k_write32(ctx, msg + 4, a->data.seek.abs_byte_seek_pos);
            break;
    }
    regs[8] = s->guest_hook;
    regs[9] = msg;
    regs[10] = handle;
    regs[12] = s->a4;
    regs[14] = ctx->m68k_sysbase;
    r = M68KEmu_Call68k(ctx, ts->cur_cpu, entry, regs);
    if (a->func == MPEGA_BSFUNC_OPEN)
    {
        a->data.open.buffer_size = (LONG)m68k_read32(ctx, msg + 8);
        a->data.open.stream_size = (LONG)m68k_read32(ctx, msg + 12);
        *result = r;
    }
    else
    {
        if (a->func == MPEGA_BSFUNC_READ && (LONG)r > 0)
        {
            if ((LONG)r > want)
                r = want;
            memcpy(a->data.read.buffer, ctx->mem + s->buf, r);
        }
        *result = (IPTR)(LONG)r;
    }
    M68KEmu_HeapFree(ctx, msg, M68K_ACCESS_SIZE);
    return TRUE;
}

AROS_UFH3(static IPTR, mpega_access_entry,
    AROS_UFHA(struct Hook *, h, A0),
    AROS_UFHA(APTR, handle, A2),
    AROS_UFHA(struct MPEGA_ACCESS *, a, A1))
{
    AROS_USERFUNC_INIT
    IPTR result = 0;

    if (!mpega_access(h->h_Data, (ULONG)(IPTR)handle, a, &result))
        return a->func == MPEGA_BSFUNC_OPEN || a->func == MPEGA_BSFUNC_CLOSE ? 0 : (IPTR)-1;
    return result;
    AROS_USERFUNC_EXIT
}

/* ---------------------------------------------------------------------- */
/* streams                                                                 */

static void mpega_native_close(struct Library *base, struct MPEGA_STREAM *n)
{
    AROS_LVO_CALL1NR(void, AROS_LCA(struct MPEGA_STREAM *, n, A0), struct Library *, base, 6, Mpega);
}

static void mpega_free(struct M68KMpega *s)
{
    struct M68KEmuContext *ctx = s->ctx;
    struct M68KMpega **p;

    for (p = &ctx->mpega_streams; *p; p = &(*p)->next)
        if (*p == s)
        {
            *p = s->next;
            break;
        }
    if (s->native)
        mpega_native_close(ctx->mpega_base, s->native);
    if (s->buf)
        M68KEmu_HeapFree(ctx, s->buf, s->buf_size);
    if (s->guest)
        M68KEmu_HeapFree(ctx, s->guest, M68K_STREAM_SIZE);
    FreeVec(s);
}

/* A stream that reads its file itself works without the program lock; one
   with a hook runs 68k code and keeps it. */
static void mpega_enter(struct M68KMpega *s, void *cpu)
{
    s->a4 = THUNK_A(4);
    s->busy++;
    if (!s->guest_hook)
        m68k_gil_release(s->ctx);
}

/* FALSE: another task closed the stream meanwhile, and it is gone now */
static BOOL mpega_leave(struct M68KMpega *s)
{
    if (!s->guest_hook)
        m68k_gil_obtain(s->ctx);
    if (--s->busy || !s->closing)
        return !s->closing;
    mpega_free(s);
    return FALSE;
}

/* the name of a file, whole inside the program's memory */
static BOOL mpega_name_ok(struct M68KEmuContext *ctx, ULONG m)
{
    ULONG i;

    for (i = 0; i < 1024; i++)
    {
        if (!m68k_in_mem(ctx, m + i, 1))
            return FALSE;
        if (!ctx->mem[m + i])
            return i != 0;
    }
    return FALSE;
}

/* -30: MPEGA_open(A0=stream_name, A1=ctrl) */
static IPTR thunk_mpega_open(struct M68KEmuContext *ctx, void *cpu)
{
    ULONG name = THUNK_A(0), m = THUNK_A(1);
    struct Library *base = ctx->mpega_base;
    struct MPEGA_CTRL ctrl;
    struct MPEGA_STREAM *n;
    struct M68KMpega *s;

    /* the library uses dos.library, which needs a process */
    if (!base || FindTask(NULL)->tc_Node.ln_Type != NT_PROCESS ||
        (m && !m68k_in_mem(ctx, m, M68K_CTRL_SIZE)))
        return 0;
    if (!(s = AllocVec(sizeof(*s), MEMF_ANY | MEMF_CLEAR)))
        return 0;
    s->ctx = ctx;
    s->name = name;
    memset(&ctrl, 0, sizeof(ctrl));
    if (m)
    {
        s->guest_hook = m68k_read32(ctx, m);
        mpega_layer_in(ctx, m + M68K_CTRL_LAYER12, &ctrl.layer_1_2);
        mpega_layer_in(ctx, m + M68K_CTRL_LAYER3, &ctrl.layer_3);
        ctrl.check_mpeg = (WORD)m68k_read16(ctx, m + M68K_CTRL_CHECK);
        ctrl.stream_buffer_size = (LONG)m68k_read32(ctx, m + M68K_CTRL_BUFSIZE);
    }
    else
    {
        mpega_layer_default(&ctrl.layer_1_2);
        mpega_layer_default(&ctrl.layer_3);
        ctrl.check_mpeg = 1;
    }
    if (s->guest_hook)
    {
        s->hook.h_Entry = (APTR)mpega_access_entry;
        s->hook.h_Data = s;
        ctrl.bs_access = &s->hook;
    }
    if ((s->guest_hook ? !m68k_in_mem(ctx, s->guest_hook, 20) : !mpega_name_ok(ctx, name)) ||
        !(s->guest = M68KEmu_HeapAlloc(ctx, M68K_STREAM_SIZE, MEMF_CLEAR)))
    {
        FreeVec(s);
        return 0;
    }
    s->next = ctx->mpega_streams;
    ctx->mpega_streams = s;

    mpega_enter(s, cpu);
    n = AROS_LVO_CALL2(struct MPEGA_STREAM *,
        AROS_LCA(char *, s->guest_hook ? NULL : (char *)ctx->mem + name, A0),
        AROS_LCA(struct MPEGA_CTRL *, &ctrl, A1), struct Library *, base, 5, Mpega);
    s->native = n;
    if (!mpega_leave(s))
        return 0;
    if (!n)
    {
        mpega_free(s);
        return 0;
    }
    mpega_stream_out(s);
    return s->guest;
}

/* -36: MPEGA_close(A0=stream) */
static IPTR thunk_mpega_close(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KMpega *s = mpega_find(ctx, THUNK_A(0));

    if (!s)
        return 0;
    s->closing = TRUE;
    s->a4 = THUNK_A(4);
    if (!s->busy)
        mpega_free(s);
    return 0;
}

/* -42: MPEGA_decode_frame(A0=stream, A1=pcm[2]) -> the samples of a channel */
static IPTR thunk_mpega_decode_frame(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KMpega *s = mpega_find(ctx, THUNK_A(0));
    ULONG m = THUNK_A(1), to[2];
    WORD *pcm[2];
    LONG r, i;

    if (!s || !s->native || s->busy || !m68k_in_mem(ctx, m, 4))
        return (IPTR)MPEGA_ERR_BADVALUE;
    to[0] = m68k_read32(ctx, m);
    /* a mono stream needs no second buffer, nor an array with one */
    to[1] = s->native->dec_channels > 1 && m68k_in_mem(ctx, m + 4, 4) ? m68k_read32(ctx, m + 4) : 0;
    if (!to[0])
        return (IPTR)MPEGA_ERR_BADVALUE;
    pcm[0] = s->pcm[0];
    pcm[1] = to[1] ? s->pcm[1] : NULL;

    mpega_enter(s, cpu);
    r = AROS_LVO_CALL2(LONG, AROS_LCA(struct MPEGA_STREAM *, s->native, A0),
        AROS_LCA(WORD **, pcm, A1), struct Library *, ctx->mpega_base, 7, Mpega);
    if (!mpega_leave(s))
        return (IPTR)MPEGA_ERR_EOF;
    mpega_stream_out(s);
    if (r > MPEGA_PCM_SIZE)
        r = MPEGA_PCM_SIZE;
    if (r <= 0)
        return (IPTR)r;
    for (i = 0; i < 2; i++)
    {
        UWORD *d;
        LONG j;

        if (!to[i])
            continue;
        if (!m68k_in_mem(ctx, to[i], r * 2) || m68k_guest_write_guarded(ctx, to[i], r * 2))
            return (IPTR)MPEGA_ERR_BADVALUE;
        d = (UWORD *)(ctx->mem + to[i]);
        for (j = 0; j < r; j++)
            d[j] = AROS_WORD2BE((UWORD)s->pcm[i][j]);
        m68k_engine_invalidate_range(ctx, to[i], r * 2);
    }
    return (IPTR)r;
}

/* -48: MPEGA_seek(A0=stream, D0=milliseconds) */
static IPTR thunk_mpega_seek(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KMpega *s = mpega_find(ctx, THUNK_A(0));
    ULONG ms = THUNK_D(0);
    LONG r;

    if (!s || !s->native || s->busy)
        return (IPTR)MPEGA_ERR_BADVALUE;
    mpega_enter(s, cpu);
    r = AROS_LVO_CALL2(LONG, AROS_LCA(struct MPEGA_STREAM *, s->native, A0),
        AROS_LCA(ULONG, ms, D0), struct Library *, ctx->mpega_base, 8, Mpega);
    if (!mpega_leave(s))
        return (IPTR)MPEGA_ERR_EOF;
    return (IPTR)r;
}

/* -54: MPEGA_time(A0=stream, A1=milliseconds) */
static IPTR thunk_mpega_time(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KMpega *s = mpega_find(ctx, THUNK_A(0));
    ULONG m = THUNK_A(1), ms = 0;
    LONG r;

    if (!s || !s->native || s->busy || !m68k_in_mem(ctx, m, 4))
        return (IPTR)MPEGA_ERR_BADVALUE;
    r = AROS_LVO_CALL2(LONG, AROS_LCA(struct MPEGA_STREAM *, s->native, A0),
        AROS_LCA(ULONG *, &ms, A1), struct Library *, ctx->mpega_base, 9, Mpega);
    if (r == 0)
        m68k_write32(ctx, m, ms);
    return (IPTR)r;
}

/* -60: MPEGA_find_sync(A0=buffer, D0=size) */
static IPTR thunk_mpega_find_sync(struct M68KEmuContext *ctx, void *cpu)
{
    ULONG m = THUNK_A(0);
    LONG size = (LONG)THUNK_D(0);

    if (!ctx->mpega_base || size <= 0 || !m68k_in_mem(ctx, m, size))
        return (IPTR)MPEGA_ERR_BADVALUE;
    return (IPTR)AROS_LVO_CALL2(LONG, AROS_LCA(UBYTE *, ctx->mem + m, A0),
        AROS_LCA(LONG, size, D0), struct Library *, ctx->mpega_base, 10, Mpega);
}

/* -66: MPEGA_scale(A0=stream, D0=percent) */
static IPTR thunk_mpega_scale(struct M68KEmuContext *ctx, void *cpu)
{
    struct M68KMpega *s = mpega_find(ctx, THUNK_A(0));

    if (!s || !s->native || s->busy)
        return (IPTR)MPEGA_ERR_BADVALUE;
    return (IPTR)AROS_LVO_CALL2(LONG, AROS_LCA(struct MPEGA_STREAM *, s->native, A0),
        AROS_LCA(LONG, (LONG)THUNK_D(0), D0), struct Library *, ctx->mpega_base, 11, Mpega);
}

static const struct M68KThunkEntry m68kemu_mpega_thunks[] = {
    { 30, thunk_mpega_open },
    { 36, thunk_mpega_close },
    { 42, thunk_mpega_decode_frame },
    { 48, thunk_mpega_seek },
    { 54, thunk_mpega_time },
    { 60, thunk_mpega_find_sync },
    { 66, thunk_mpega_scale },
};

/* OpenLibrary("mpega.library"): a base if the native library is there and new
   enough, else 0 and the program gets its 68k library */
ULONG m68k_mpega_open(struct M68KEmuContext *ctx, UWORD version)
{
    static const char name[] = "mpega.library";
    struct Library *native = ctx->mpega_base;
    ULONG base;

    if (!native)
    {
        struct Process *me = (struct Process *)FindTask(NULL);
        APTR window = NULL;
        BOOL process = me->pr_Task.tc_Node.ln_Type == NT_PROCESS;

        /* the library is optional: no requester for a missing volume */
        if (process)
        {
            window = me->pr_WindowPtr;
            me->pr_WindowPtr = (APTR)-1;
        }
        m68k_gil_release(ctx);
        /* from LIBS: only: a 68k library of this name in the program's own
           directory would end the search for the native one */
        native = OpenLibrary((CONST_STRPTR)"LIBS:mpega.library", 0);
        m68k_gil_obtain(ctx);
        if (process)
            me->pr_WindowPtr = window;
        if (!native)
            return 0;
        if (ctx->mpega_base)        /* another task was faster */
            CloseLibrary(native);
        else
            ctx->mpega_base = native;
        native = ctx->mpega_base;
    }
    if (native->lib_Version < version)
        return 0;
    if ((base = M68KEmu_FindLibBase(ctx, name)))
        return base;
    return M68KEmu_SetupLibBase(ctx, ctx->num_libs, name, MPEGA_VECTORS, m68kemu_mpega_thunks,
                                sizeof(m68kemu_mpega_thunks) / sizeof(m68kemu_mpega_thunks[0]), NULL, 0);
}

/* The program is gone: its files are closed, its hooks no longer run */
void m68k_mpega_cleanup(struct M68KEmuContext *ctx)
{
    while (ctx->mpega_streams)
    {
        ctx->mpega_streams->dead = TRUE;
        mpega_free(ctx->mpega_streams);
    }
    if (ctx->mpega_base)
        CloseLibrary(ctx->mpega_base);
    ctx->mpega_base = NULL;
}
