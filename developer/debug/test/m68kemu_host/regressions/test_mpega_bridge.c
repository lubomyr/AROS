/*
    Copyright (C) 2027, The AROS Development Team. All rights reserved.

    Host test of rom/m68kemu/m68kemu_mpega.c (mpega.library for 68k
    programs): the production file is compiled as it is, with a stand-in for
    the native library that gives a known ramp of samples.
*/
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t UBYTE; typedef uint16_t UWORD; typedef int16_t WORD; typedef uint32_t ULONG; typedef int32_t LONG;
typedef uintptr_t IPTR; typedef int BOOL; typedef void *APTR; typedef const unsigned char *CONST_STRPTR;
#define TRUE 1
#define FALSE 0
#define MEMF_ANY 0
#define MEMF_CLEAR 0x10000
#define NT_TASK 1
#define NT_PROCESS 13
#define AROS_WORD2BE(x) ((UWORD)(((UWORD)(x) >> 8) | ((UWORD)(x) << 8)))

struct Library { UWORD lib_Version; };
struct Node { UBYTE ln_Type; };
struct Task { struct Node tc_Node; };
struct Process { struct Task pr_Task; APTR pr_WindowPtr; };
struct Hook { IPTR (*h_Entry)(struct Hook *, APTR, APTR); APTR h_Data; };
struct M68KMpega;
struct M68KEmuContext {
    UBYTE *mem;
    ULONG mem_size, m68k_sysbase;
    BOOL low_guard, faulted;
    UWORD num_libs;
    struct Library *mpega_base;
    struct M68KMpega *mpega_streams;
};
struct M68KTaskState { void *cur_cpu; };
struct M68KThunkEntry { UWORD lvo; IPTR (*fn)(struct M68KEmuContext *, void *); };
struct Regs { ULONG d[8], a[8]; };
#define THUNK_D(n) (((struct Regs *)cpu)->d[n])
#define THUNK_A(n) (((struct Regs *)cpu)->a[n])

#define AROS_UFH3(t, n, a, b, c) t n(a, b, c)
#define AROS_UFHA(t, n, r) t n
#define AROS_USERFUNC_INIT
#define AROS_USERFUNC_EXIT
#define AROS_LCA(t, n, r) (n)
#define AROS_LVO_CALL1NR(t, a, bt, b, l, x) native_##l(a)
#define AROS_LVO_CALL2(t, a, c, bt, b, l, x) native_##l(a, c)

#include "constants.inc"

static struct Process me = { { { NT_PROCESS } }, (APTR)5 };
static struct Task *FindTask(const char *n) { (void)n; return &me.pr_Task; }
static struct M68KTaskState ts;
static struct M68KTaskState *m68k_ts(struct M68KEmuContext *c) { (void)c; return &ts; }
static void m68k_low_write_trap(struct M68KEmuContext *c, ULONG a, const char *w) { (void)c; (void)a; (void)w; }
static int gil = 1, invalidated;
static void m68k_gil_release(struct M68KEmuContext *c) { (void)c; gil--; }
static void m68k_gil_obtain(struct M68KEmuContext *c) { (void)c; gil++; }
static void m68k_engine_invalidate_range(struct M68KEmuContext *c, ULONG a, ULONG s) { (void)c; (void)a; invalidated += s; }

static int vecs, blocks, lib_opens, fails;
static void *AllocVec(size_t s, ULONG f) { (void)f; vecs++; return calloc(1, s); }
static void FreeVec(void *p) { vecs--; free(p); }

static ULONG heap_next = 0x4000;
static ULONG M68KEmu_HeapAlloc(struct M68KEmuContext *c, ULONG s, ULONG f)
{
    ULONG a = heap_next;
    (void)c; (void)f;
    heap_next += (s + 15) & ~15u;
    blocks++;
    memset(c->mem + a, 0, s);
    return a;
}
static void M68KEmu_HeapFree(struct M68KEmuContext *c, ULONG a, ULONG s) { (void)c; (void)a; (void)s; blocks--; }

static struct Library native_lib = { 2 };
static int present = 1;
static struct Library *OpenLibrary(CONST_STRPTR n, ULONG v)
{
    (void)v;
    /* not looked for in the program's directory, and without requesters */
    if (!present || strcmp((const char *)n, "LIBS:mpega.library") || me.pr_WindowPtr != (APTR)-1 || gil)
        return NULL;
    lib_opens++;
    return &native_lib;
}
static void CloseLibrary(struct Library *l) { (void)l; lib_opens--; }
static ULONG guest_base;
static ULONG M68KEmu_FindLibBase(struct M68KEmuContext *c, const char *n) { (void)c; (void)n; return guest_base; }
static const struct M68KThunkEntry *table;
static ULONG M68KEmu_SetupLibBase(struct M68KEmuContext *c, UWORD id, const char *n, UWORD v,
    const struct M68KThunkEntry *t, ULONG cnt, const struct M68KThunkEntry *g, ULONG gc)
{
    (void)c; (void)id; (void)g; (void)gc;
    if (strcmp(n, "mpega.library") || cnt != 7 || v < 12)
        return 0;
    table = t;
    return guest_base = 0x9000;
}

static ULONG M68KEmu_Call68k(struct M68KEmuContext *ctx, void *cpu, ULONG entry, const ULONG regs[15]);

/* the stand-in of the native library */
struct MPEGA_STREAM; struct MPEGA_CTRL;
static struct MPEGA_STREAM *native_5(char *name, struct MPEGA_CTRL *ctrl);
static void native_6(struct MPEGA_STREAM *s);
static LONG native_7(struct MPEGA_STREAM *s, WORD **pcm);
static LONG native_8(struct MPEGA_STREAM *s, ULONG ms);
static LONG native_9(struct MPEGA_STREAM *s, ULONG *ms);
static LONG native_10(UBYTE *b, LONG n);
static LONG native_11(struct MPEGA_STREAM *s, LONG p);

#include "accessors.inc"
#include "mpega_bridge.inc"

static struct M68KEmuContext ctx;
static struct Regs r;
static int native_streams, channels = 2, gil_in_native, frame_result, close_in_decode;
static char opened[64];
static struct MPEGA_CTRL got;
static IPTR hook_handle;
static UBYTE hook_data[8];
static LONG hook_read, seek_pos;
static ULONG stream;

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); fails++; } } while (0)

static struct MPEGA_STREAM *native_5(char *name, struct MPEGA_CTRL *ctrl)
{
    struct MPEGA_STREAM *s;
    got = *ctrl;
    gil_in_native = gil;
    opened[0] = 0;
    if (ctrl->bs_access)
    {
        struct MPEGA_ACCESS a = { .func = MPEGA_BSFUNC_OPEN };
        a.data.open.buffer_size = 4096;
        hook_handle = ctrl->bs_access->h_Entry(ctrl->bs_access, NULL, &a);
        if (!hook_handle)
            return NULL;
        CHECK(a.data.open.stream_size == 123456 && a.data.open.buffer_size == 2048);
        a.func = MPEGA_BSFUNC_READ;
        a.data.read.buffer = hook_data;
        a.data.read.num_bytes = 6;
        hook_read = (LONG)ctrl->bs_access->h_Entry(ctrl->bs_access, (APTR)hook_handle, &a);
    }
    else if (!strcmp(name, "missing"))
        return NULL;
    else
        strcpy(opened, name);
    native_streams++;
    s = calloc(1, sizeof(*s));
    s->norm = 1; s->layer = 3; s->mode = 1; s->bitrate = 128; s->frequency = 44100; s->channels = 2;
    s->ms_duration = 200000; s->dec_channels = channels; s->dec_quality = 2; s->dec_frequency = 22050;
    s->handle = s;
    return s;
}
static void native_6(struct MPEGA_STREAM *s)
{
    if (got.bs_access)
    {
        struct MPEGA_ACCESS a = { .func = MPEGA_BSFUNC_CLOSE };
        got.bs_access->h_Entry(got.bs_access, (APTR)hook_handle, &a);
    }
    native_streams--;
    free(s);
}
static LONG native_7(struct MPEGA_STREAM *s, WORD **pcm)
{
    gil_in_native = gil;
    if (close_in_decode)
    {
        struct Regs c = { .a = { stream } };
        thunk_mpega_close(&ctx, &c);
        CHECK(native_streams == 1);
    }
    for (int i = 0; i < 1152; i++)
    {
        pcm[0][i] = (WORD)(i * 50 - 20000);
        if (pcm[1])
            pcm[1][i] = (WORD)-i;
    }
    s->bitrate = 160;
    return frame_result;
}
static LONG native_8(struct MPEGA_STREAM *s, ULONG ms)
{
    if (got.bs_access)
    {
        struct MPEGA_ACCESS a = { .func = MPEGA_BSFUNC_SEEK };
        a.data.seek.abs_byte_seek_pos = (LONG)ms;
        return (LONG)got.bs_access->h_Entry(got.bs_access, (APTR)hook_handle, &a);
    }
    (void)s;
    return ms == 5000 ? 0 : -5;
}
static LONG native_9(struct MPEGA_STREAM *s, ULONG *ms) { (void)s; *ms = 0x12345678; return 0; }
static LONG native_10(UBYTE *b, LONG n) { return n == 100 && b[0] == 7 ? 42 : -4; }
static LONG native_11(struct MPEGA_STREAM *s, LONG p) { (void)s; return p == 50 ? 0 : -5; }

/* the program's hook */
static int hook_calls, hook_closes;
static ULONG M68KEmu_Call68k(struct M68KEmuContext *c, void *cpu, ULONG entry, const ULONG regs[15])
{
    ULONG msg = regs[9], func = m68k_read32(c, msg);
    (void)cpu;
    hook_calls++;
    CHECK(gil == 1 && entry == 0x1234 && regs[8] == 0x300 && regs[12] == 0xA4A4 && regs[14] == 0x600);
    CHECK(regs[10] == (func == MPEGA_BSFUNC_OPEN ? 0 : 0xFEDCBA98u));
    switch (func)
    {
        case MPEGA_BSFUNC_OPEN:
            CHECK(m68k_read32(c, msg + 4) == 0xDEAD0001u && m68k_read32(c, msg + 8) == 4096);
            m68k_write32(c, msg + 8, 2048);
            m68k_write32(c, msg + 12, 123456);
            return 0xFEDCBA98u;
        case MPEGA_BSFUNC_READ:
            CHECK(m68k_read32(c, msg + 8) == 6);
            memcpy(c->mem + m68k_read32(c, msg + 4), "abcdef", 6);
            return 99;      /* more than was asked for */
        case MPEGA_BSFUNC_SEEK:
            seek_pos = (LONG)m68k_read32(c, msg + 4);
            return 0;
    }
    hook_closes++;
    return 0;
}

static LONG call(int lvo)
{
    for (int i = 0; i < 7; i++)
        if (table[i].lvo == lvo)
            return (LONG)table[i].fn(&ctx, &r);
    fails++;
    return 0;
}

static ULONG open_stream(ULONG name, ULONG ctrl)
{
    r.a[0] = name;
    r.a[1] = ctrl;
    return (ULONG)call(30);
}

int main(void)
{
    ctx.mem_size = 0x10000;
    ctx.mem = calloc(1, ctx.mem_size);
    ctx.m68k_sysbase = 0x600;
    r.a[4] = 0xA4A4;

    /* no native library, or an older one: the program gets its own */
    present = 0;
    CHECK(m68k_mpega_open(&ctx, 0) == 0);
    present = 1;
    CHECK(m68k_mpega_open(&ctx, 3) == 0);
    CHECK(m68k_mpega_open(&ctx, 2) == 0x9000);
    CHECK(m68k_mpega_open(&ctx, 0) == 0x9000);
    CHECK(lib_opens == 1 && me.pr_WindowPtr == (APTR)5 && gil == 1);

    /* the control structure, at its 68k offsets */
    strcpy((char *)ctx.mem + 0x1000, "RAM:a.mp3");
    strcpy((char *)ctx.mem + 0x1100, "missing");
    m68k_write16(&ctx, 0x204, 1);               /* layer_1_2.force_mono */
    m68k_write32(&ctx, 0x200 + 10, 11025);      /* layer_1_2.mono.freq_max */
    m68k_write16(&ctx, 0x200 + 24, 2);          /* layer_3.mono.freq_div */
    m68k_write16(&ctx, 0x200 + 34, 1);          /* layer_3.stereo.quality */
    m68k_write32(&ctx, 0x200 + 36, 48000);      /* layer_3.stereo.freq_max */
    m68k_write16(&ctx, 0x200 + 40, 1);
    m68k_write32(&ctx, 0x200 + 42, 16384);
    stream = open_stream(0x1000, 0x200);
    CHECK(stream && !strcmp(opened, "RAM:a.mp3") && gil_in_native == 0 && gil == 1);
    CHECK(got.layer_1_2.force_mono == 1 && got.layer_1_2.mono.freq_max == 11025);
    CHECK(got.layer_3.mono.freq_div == 2 && got.layer_3.stereo.quality == 1);
    CHECK(got.layer_3.stereo.freq_max == 48000 && got.check_mpeg == 1 && got.stream_buffer_size == 16384);

    /* the program's stream, at its 68k offsets */
    CHECK(m68k_read16(&ctx, stream) == 1 && m68k_read16(&ctx, stream + 2) == 3 && m68k_read16(&ctx, stream + 6) == 128);
    CHECK(m68k_read32(&ctx, stream + 8) == 44100 && m68k_read16(&ctx, stream + 12) == 2);
    CHECK(m68k_read32(&ctx, stream + 14) == 200000 && m68k_read16(&ctx, stream + 24) == 2);
    CHECK(m68k_read16(&ctx, stream + 26) == 2 && m68k_read32(&ctx, stream + 28) == 22050);

    /* samples go out big-endian, and only as many as there are */
    frame_result = 576;
    m68k_write32(&ctx, 0x400, 0x2000);
    m68k_write32(&ctx, 0x404, 0x3000);
    memset(ctx.mem + 0x2000, 0x55, 0x2000);
    r.a[0] = stream;
    r.a[1] = 0x400;
    CHECK(call(42) == 576 && gil_in_native == 0 && gil == 1 && invalidated == 4 * 576);
    CHECK((WORD)m68k_read16(&ctx, 0x2000) == -20000 && (WORD)m68k_read16(&ctx, 0x2000 + 2 * 575) == 8750);
    CHECK((WORD)m68k_read16(&ctx, 0x3000 + 2 * 575) == -575);
    CHECK(m68k_read16(&ctx, 0x2000 + 2 * 576) == 0x5555);
    CHECK(m68k_read16(&ctx, stream + 6) == 160);    /* the bitrate of this frame */
    frame_result = -2;
    CHECK(call(42) == -2);
    frame_result = 1152;
    m68k_write32(&ctx, 0x404, ctx.mem_size - 100);  /* no room for the second channel */
    CHECK(call(42) == -5);
    m68k_write32(&ctx, 0x404, 0);
    CHECK(call(42) == 1152);

    r.a[1] = 0x500;
    CHECK(call(54) == 0 && m68k_read32(&ctx, 0x500) == 0x12345678);
    r.d[0] = 5000;
    CHECK(call(48) == 0);
    r.d[0] = 50;
    CHECK(call(66) == 0);
    r.a[0] = 0x700;
    ctx.mem[0x700] = 7;
    r.d[0] = 100;
    CHECK(call(60) == 42);
    r.d[0] = ctx.mem_size;
    CHECK(call(60) == -5);

    /* an address that is no stream */
    r.a[0] = 0x700;
    r.a[1] = 0x400;
    CHECK(call(42) == -5 && call(48) == -5 && call(66) == -5);
    call(36);
    CHECK(native_streams == 1);

    /* closed by another task while a frame is decoded */
    r.a[0] = stream;
    close_in_decode = 1;
    CHECK(call(42) == -1 && native_streams == 0 && vecs == 0 && blocks == 0);
    close_in_decode = 0;
    CHECK(call(42) == -5);

    /* what cannot be opened */
    CHECK(open_stream(0x1100, 0x200) == 0);
    CHECK(open_stream(0, 0x200) == 0 && open_stream(0x1000, ctx.mem_size - 20) == 0);
    me.pr_Task.tc_Node.ln_Type = NT_TASK;
    CHECK(open_stream(0x1000, 0x200) == 0);
    me.pr_Task.tc_Node.ln_Type = NT_PROCESS;
    CHECK(vecs == 0 && blocks == 0 && native_streams == 0);

    /* without a control structure; a mono stream with one buffer */
    channels = 1;
    stream = open_stream(0x1000, 0);
    CHECK(stream && got.layer_3.stereo.freq_max == 48000 && got.layer_3.stereo.quality == 2);
    m68k_write32(&ctx, 0x404, 0xFFFFFFF0u);
    r.a[0] = stream;
    r.a[1] = 0x400;
    CHECK(call(42) == 1152);
    call(36);
    CHECK(vecs == 0 && blocks == 0 && native_streams == 0);
    channels = 2;

    /* the program's access hook */
    m68k_write32(&ctx, 0x200, 0x300);
    m68k_write32(&ctx, 0x308, 0x1234);
    stream = open_stream(0xDEAD0001u, 0x200);
    CHECK(stream && gil_in_native == 1 && hook_handle == 0xFEDCBA98u && hook_read == 6 && !memcmp(hook_data, "abcdef\0", 7));
    r.a[0] = stream;
    r.d[0] = 7777;
    CHECK(call(48) == 0 && seek_pos == 7777);
    call(36);
    CHECK(hook_closes == 1 && hook_calls == 4 && vecs == 0 && blocks == 0);

    /* the program ends with a stream open: its hook runs no more */
    CHECK(open_stream(0xDEAD0001u, 0x200) != 0);
    m68k_mpega_cleanup(&ctx);
    CHECK(hook_closes == 1 && native_streams == 0 && vecs == 0 && blocks == 0 && lib_opens == 0);

    free(ctx.mem);
    printf(fails ? "mpega bridge: %d failures\n" : "mpega bridge: passed\n", fails);
    return fails != 0;
}
