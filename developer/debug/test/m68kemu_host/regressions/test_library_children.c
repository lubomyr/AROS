/*
    Copyright (C) 2027, The AROS Development Team. All rights reserved.

    The tasks that the 68k libraries of a program started end after the
    program and its own processes, and not before. Runs the functions of
    m68kemu_tasks.c with a small context.
*/
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t ULONG;
typedef int32_t LONG;
typedef uint16_t UWORD;
typedef int BOOL;
typedef void *APTR;
#define TRUE 1
#define FALSE 0

struct M68KEmuContext
{
    unsigned char mem[4096];
    ULONG mem_size;
    BOOL running, faulted, main_done;
    LONG num_children, num_lib_children;
    ULONG lib_image[128];
    UWORD num_lib_images, num_shadows;
    struct { ULONG m68k_addr; APTR native_ptr; UWORD type; BOOL saved_addr_only; } shadow_map[4];
};

static int woken, holds;
static void m68k_chipset_wake_waiters(struct M68KEmuContext *ctx) { (void)ctx; woken++; }
static void m68k_gil_hold(struct M68KEmuContext *ctx) { (void)ctx; holds++; }
static void m68k_gil_unhold(struct M68KEmuContext *ctx) { (void)ctx; holds--; }
static BOOL m68k_in_mem(struct M68KEmuContext *ctx, ULONG a, ULONG n) { return a < ctx->mem_size && n <= ctx->mem_size - a; }
static ULONG m68k_read32(struct M68KEmuContext *ctx, ULONG a)
{
    return (ULONG)ctx->mem[a] << 24 | ctx->mem[a + 1] << 16 | ctx->mem[a + 2] << 8 | ctx->mem[a + 3];
}
static void put32(struct M68KEmuContext *ctx, ULONG a, ULONG v)
{
    for (int i = 0; i < 4; i++) ctx->mem[a + i] = v >> (24 - 8 * i);
}

#include "library_children_actual.h"

static int checks, failures;
static void check(int ok, const char *what)
{
    checks++;
    if (!ok) { failures++; printf("FAIL: %s\n", what); }
}

static struct M68KEmuContext c;

/* a hunk as the loader lays it out: size, BPTR to the next link, data */
static void hunk(ULONG data, ULONG size, ULONG next)
{
    put32(&c, data - 8, size + 8);
    put32(&c, data - 4, next ? (next - 4) >> 2 : 0);
}

static void reset(LONG children, LONG lib)
{
    memset(&c, 0, sizeof(c));
    c.mem_size = sizeof(c.mem);
    c.running = TRUE;
    c.num_children = children;
    c.num_lib_children = lib;
    hunk(0x108, 0x40, 0x208);
    hunk(0x208, 0x20, 0);
    c.lib_image[c.num_lib_images++] = 0x108;
    woken = 0;
}

int main(void)
{
    reset(0, 0);
    check(library_code(&c, 0x108) && library_code(&c, 0x146), "code in the first hunk of a library");
    check(library_code(&c, 0x208) && library_code(&c, 0x226), "code in its second hunk");
    check(!library_code(&c, 0x148) && !library_code(&c, 0x106) && !library_code(&c, 0x228), "code next to its hunks");
    check(!library_code(&c, 0x800), "the program's own code");

    reset(2, 2);
    library_children_stop(&c);
    check(!c.faulted && c.running, "nothing ends while the program runs");
    m68k_program_done(&c);
    check(c.faulted && !c.running && woken == 1 && !holds, "only library tasks are left: they end");

    reset(3, 2);
    m68k_program_done(&c);
    check(c.main_done && !c.faulted, "a process of the program itself goes on, with the libraries' tasks");
    c.num_children--;
    library_children_stop(&c);
    check(c.faulted, "they end after the last one");

    reset(1, 0);
    m68k_program_done(&c);
    check(!c.faulted, "a detached program is left alone");

    reset(1, 1);
    c.num_shadows = 1;
    c.shadow_map[0].type = M68K_SHADOW_WINDOW;
    c.shadow_map[0].native_ptr = &c;
    m68k_program_done(&c);
    check(!c.faulted, "a library task goes on while a window is open");

    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
