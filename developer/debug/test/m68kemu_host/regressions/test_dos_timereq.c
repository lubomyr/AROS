/*
    Copyright (C) 2027, The AROS Development Team. All rights reserved.

    C libraries take timer.device from DosLibrary->dl_TimeReq and call
    ReadEClock() through it, without opening the device.
*/
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t UBYTE;
typedef uint16_t UWORD;
typedef uint32_t ULONG;
enum { M68KEMU_MAX_IOREQS = 2, DEV_TIMER = 1, NT_REPLYMSG = 7, MEMF_CLEAR = 1 };
enum { IO_MSGTYPE = 8, IO_MSGLENGTH = 18, IO_DEVICE = 20 };
enum { DOSLIB = 64, TIMER = 256, HEAP = 400 };

struct Library { UWORD lib_Version, lib_Revision; };
struct Device { struct Library dd_Library; };
struct IORequest { struct Device *io_Device; };
struct timerequest { struct IORequest tr_node; };
struct DosLibrary { struct timerequest *dl_TimeReq; } dos, *DOSBase = &dos;
struct M68KThunkEntry { ULONG lvo; void *func; };
struct M68KEmuContext { UBYTE mem[512]; struct { struct IORequest *native; ULONG kind; } ioreqs[M68KEMU_MAX_IOREQS]; };

static const struct M68KThunkEntry dev_timer_tab[7];
static ULONG timer_lib, heap, setups;

static void m68k_write16(struct M68KEmuContext *c, ULONG a, UWORD v) { c->mem[a] = (UBYTE)(v >> 8); c->mem[a + 1] = (UBYTE)v; }
static void m68k_write32(struct M68KEmuContext *c, ULONG a, ULONG v) { m68k_write16(c, a, (UWORD)(v >> 16)); m68k_write16(c, a + 2, (UWORD)v); }
static ULONG read32(struct M68KEmuContext *c, ULONG a) { return (ULONG)c->mem[a] << 24 | c->mem[a + 1] << 16 | c->mem[a + 2] << 8 | c->mem[a + 3]; }
static ULONG M68KEmu_FindLibBase(struct M68KEmuContext *c, const char *n) { (void)c; return strcmp(n, "timer.device") ? 0 : timer_lib; }
static ULONG M68KEmu_SetupDeviceOrResource(struct M68KEmuContext *c, const char *n, UWORD v, const struct M68KThunkEntry *t, ULONG num)
{
    (void)c; (void)n; (void)v; (void)t;
    setups += num == 7;
    return timer_lib = TIMER;
}
static ULONG M68KEmu_HeapAlloc(struct M68KEmuContext *c, ULONG size, ULONG flags) { (void)c; (void)flags; return size == 40 ? heap : 0; }

#include "dos_timereq_actual.h"

static int failures;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); failures++; } } while (0)

int main(void)
{
    static struct M68KEmuContext c;
    struct Device timer = { { 50, 3 } }, opened = { { 51, 0 } };
    struct timerequest tr = { { &timer } };
    struct IORequest own = { &opened };

    /* dos.library without a timer: the field stays empty */
    heap = HEAP;
    m68k_dos_timereq_out(&c, DOSLIB);
    CHECK(!read32(&c, DOSLIB + 58) && !setups);

    /* the request names a device whose functions the program can call */
    dos.dl_TimeReq = &tr;
    m68k_dos_timereq_out(&c, DOSLIB);
    CHECK(read32(&c, DOSLIB + 58) == HEAP && read32(&c, HEAP + IO_DEVICE) == TIMER && setups == 1);
    CHECK(c.mem[HEAP + IO_MSGTYPE] == NT_REPLYMSG && c.mem[HEAP + IO_MSGLENGTH + 1] == 40);
    CHECK(c.mem[TIMER + M68K_LIB_VERSION + 1] == 50 && c.mem[TIMER + M68K_LIB_REVISION + 1] == 3);
    CHECK(timer_base(&c) == &timer);

    /* the program's own open comes first; the base is made only once */
    c.ioreqs[1].native = &own;
    c.ioreqs[1].kind = DEV_TIMER;
    CHECK(timer_base(&c) == &opened);
    m68k_dos_timereq_out(&c, DOSLIB);
    CHECK(setups == 1);

    /* no memory: no dangling address */
    heap = 0;
    m68k_dos_timereq_out(&c, DOSLIB);
    CHECK(!read32(&c, DOSLIB + 58));
    printf("dos timer request: %s\n", failures ? "FAILED" : "passed");
    return failures != 0;
}
