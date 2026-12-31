/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    FP instructions inside translated blocks, for m68kjit_host_tests.c.
    Random programs run in a domain with the FPU, where a code generator
    can take them into its blocks and shorter ways compute the common
    cases, and in a BASE domain with the private FPU seam, where run()
    executes them one by one with the arithmetic that the vector checks
    cover. Both must leave the same registers, FPSR, memory and exit.
*/

static UQUAD fbl_seed = UINT64_C(0x9E3779B97F4A7C15);

static UQUAD fbl_random(void)
{
    fbl_seed ^= fbl_seed << 13;
    fbl_seed ^= fbl_seed >> 7;
    fbl_seed ^= fbl_seed << 17;
    return fbl_seed * UINT64_C(0x2545F4914F6CDD1D);
}

static unsigned fbl_below(unsigned n)
{
    return (unsigned)((fbl_random() >> 32) % n);
}

/* Significands with long runs of equal bits give ties, carries and exact
   results, near exponents give cancellation. */
static void fbl_number(UWORD *se, UQUAD *sig)
{
    static const UWORD edges[] =
    {
        0, 1, 2, 0x3F69, 0x3F6A, 0x3F80, 0x3F81, 0x3BCD, 0x3C00, 0x3C01, 0x407E, 0x407F, 0x43FE, 0x43FF,
        0x7FFD, 0x7FFE, 0x7FFF
    };
    unsigned form = fbl_below(16);
    UQUAD bits = fbl_random();

    if (form < 10)
        *se = (UWORD)(0x3FFF - 4 + fbl_below(9));
    else if (form < 12)
        *se = (UWORD)(0x3FFF - 70 + fbl_below(141));
    else if (form < 14)
        *se = edges[fbl_below(sizeof(edges) / sizeof(*edges))];
    else
        *se = (UWORD)(bits & 0x7FFF);
    switch (fbl_below(7))
    {
    case 0: bits = 0; break;
    case 1: bits = UINT64_MAX << fbl_below(64); break;
    case 2: bits = UINT64_C(1) << fbl_below(64); break;
    case 3: bits &= UINT64_MAX << 40; break;
    case 4: bits &= UINT64_MAX << 11; break;
    case 5: bits |= UINT64_MAX >> (1 + fbl_below(63)); break;
    default: break;
    }
    *sig = bits | (fbl_below(40) ? UINT64_C(0x8000000000000000) : 0);
    if (!fbl_below(16))
    {
        *se = 0x7FFF;
        if (fbl_below(2))   /* an infinity, with either integer bit */
            *sig &= UINT64_C(0x8000000000000000);
    }
    if (!fbl_below(12))
    {
        *se = 0;
        *sig = 0;
    }
    if (fbl_random() >> 63)
        *se |= 0x8000;
}

/* An effective address for size bytes. A0 to A3 stay inside the data. */
static unsigned fbl_ea(UWORD *code, UWORD *opcode)
{
    switch (fbl_below(6))
    {
    case 0: *opcode |= 0x10 | fbl_below(4); return 0;
    case 1: *opcode |= 0x18 | fbl_below(4); return 0;
    case 2: *opcode |= 0x20 | fbl_below(4); return 0;
    case 3: *opcode |= 0x28 | fbl_below(4); *code = (UWORD)(fbl_below(64) - 32); return 1;
    case 4: /* (d8,An,D7.W*scale) */
        *opcode |= 0x30 | fbl_below(4);
        *code = (UWORD)(0x7000 | fbl_below(4) << 9 | fbl_below(32));
        return 1;
    default: *opcode |= 0x38; *code = (UWORD)(0x7000 + fbl_below(64)); return 1;
    }
}

static unsigned fbl_instruction(UWORD *code)
{
    static const UBYTE common[] =
    {
        0x00, 0x22, 0x23, 0x28, 0x20, 0x38, 0x3A, 0x18, 0x1A, 0x04, 0x01, 0x03, 0x24, 0x27, 0x40, 0x44,
        0x41, 0x45, 0x58, 0x5C, 0x5A, 0x5E, 0x60, 0x64, 0x62, 0x66, 0x63, 0x67, 0x68, 0x6C
    };
    static const UBYTE sizes[] = {4, 4, 12, 0, 2, 8, 1, 0};
    static const UBYTE formats[] = {0, 1, 2, 4, 5, 6};
    static const UBYTE small[] = {0, 1, 4, 6};
    unsigned fp = fbl_below(8) << 7, format = formats[fbl_below(6)], n = 2;
    unsigned operation = fbl_below(40) ? common[fbl_below(sizeof(common))] : fbl_below(0x40);

    code[0] = 0xF200;
    switch (fbl_below(16))
    {
    case 0: case 1: case 2: case 3: case 4: /* FPm,FPn */
        code[1] = (UWORD)(fbl_below(8) << 10 | fp | operation);
        return 2;
    case 5: case 6: case 7: /* <ea>,FPn */
        code[1] = (UWORD)(0x4000 | format << 10 | fp | operation);
        return n + fbl_ea(code + 2, code);
    case 8: /* Dn,FPn */
        format = small[fbl_below(4)];
        code[0] |= fbl_below(8);
        code[1] = (UWORD)(0x4000 | format << 10 | fp | operation);
        return 2;
    case 9: /* #,FPn */
        code[0] |= 0x3C;
        code[1] = (UWORD)(0x4000 | format << 10 | fp | operation);
        for (unsigned i = 0; i < sizes[format]; i += 2)
            code[n++] = (UWORD)fbl_random();
        if (format == 1 || format == 5)     /* near one */
            code[2] = (UWORD)((code[2] & 0x800F) | 0x3FF0);
        else if (format == 2)
        {
            code[2] = (UWORD)((code[2] & 0x8007) | 0x3FF8);
            code[4] |= 0x8000;
        }
        return n;
    case 10: case 11: /* FPn,<ea> */
        code[1] = (UWORD)(0x6000 | format << 10 | fp);
        return n + fbl_ea(code + 2, code);
    case 12: /* FPn,Dn */
        code[0] |= fbl_below(8);
        code[1] = (UWORD)(0x6000 | small[fbl_below(4)] << 10 | fp);
        return 2;
    case 13: /* FMOVEM */
        switch (fbl_below(3))
        {
        case 0: code[0] |= 0x20 | fbl_below(4); code[1] = (UWORD)(0xE000 | fbl_below(256)); break;
        case 1: code[0] |= 0x18 | fbl_below(4); code[1] = (UWORD)(0xD000 | fbl_below(256)); break;
        default: code[0] |= 0x10 | fbl_below(4); code[1] = (UWORD)((fbl_below(2) ? 0xF000 : 0xD000) | fbl_below(256));
        }
        return 2;
    case 14: /* FBcc over a MOVEQ, FScc, a control register */
        switch (fbl_below(5))
        {
        case 4: code[0] = 0xF280; code[1] = 0; return 2;    /* FNOP */
        case 0: code[0] = (UWORD)(0xF240 | fbl_below(8)); code[1] = (UWORD)fbl_below(32); return 2;
        case 1: code[0] |= fbl_below(8); code[1] = (UWORD)(0xA000 | 0x400u << fbl_below(3)); return 2;
        case 2:
            code[0] = (UWORD)(0xF2C0 | fbl_below(32));
            code[1] = 0;
            code[2] = 6;
            code[3] = (UWORD)(0x7000 | fbl_below(256));
            return 4;
        default:
            code[0] = (UWORD)(0xF280 | fbl_below(32));
            code[1] = 4;
            code[2] = (UWORD)(0x7000 | fbl_below(256));
            return 3;
        }
    default: /* integer code between them */
        code[0] = (UWORD)(0xD080 | fbl_below(8) << 9 | fbl_below(8)); /* ADD.L Dn,Dm */
        return 1;
    }
}

static int fbl_open(struct M *blocks, struct M *single)
{
    if (!dlv_open(blocks, M68KENG_CAP_BASE | M68KENG_CAP_FPU) || !m_open(single, MIB, 0, 0))
        return 0;
    m68kjit_test_enable_fpu(single->d);
    /* an index register can lead a program anywhere */
    memcpy(blocks->h.mem, single->h.mem, MIB);
    return 1;
}

static int fbl_same(struct M *m, const struct M68KEngExit *x)
{
    struct M68KEngFPUState s[2];
    int same = x[0].reason == x[1].reason && x[0].pc == x[1].pc && x[0].retired == x[1].retired;

    for (unsigned i = 0; i < 2; i++)
    {
        memset(&s[i], 0, sizeof(s[i]));
        s[i].size_of = sizeof(s[i]);
        same &= ops->fpu_get_state(m[i].c, &s[i]) == M68KENG_OK;
    }
    same &= !memcmp(&s[0], &s[1], sizeof(s[0]));
    for (unsigned r = 0; r < 8; r++)
        same &= reg(m[0].c, R_D(r)) == reg(m[1].c, R_D(r)) && reg(m[0].c, R_A(r)) == reg(m[1].c, R_A(r));
    same &= reg(m[0].c, M68KENG_REG_SR) == reg(m[1].c, M68KENG_REG_SR);
    return same;
}

static void t_fpu_blocks_random(void)
{
    static UBYTE data[2][0x800];
    struct M m[2];

    if (!fbl_open(&m[0], &m[1]))
    {
        CHECK(0);
        return;
    }
    for (unsigned round = 0; round < 12000 && failures < 20; round++)
    {
        UWORD code[64];
        unsigned n = 0, count = 1 + fbl_below(8);
        ULONG fpcr = fbl_below(4) ? 0 : fbl_below(16) << 4;

        for (unsigned i = 0; i < count; i++)
            n += fbl_instruction(code + n);
        for (unsigned set_no = 0; set_no < 4; set_no++)
        {
            struct M68KEngFPUState s = fpu_reset;
            struct M68KEngExit x[2];
            ULONG d[8], a[4];

            s.size_of = sizeof(s);
            s.fpcr = fpcr;
            s.fpsr = (ULONG)fbl_random() & 0x0FFFFFF8;
            for (unsigned i = 0; i < 8; i++)
            {
                fbl_number(&s.fp_sign_exp[i], &s.fp_significand[i]);
                d[i] = fbl_below(3) ? (ULONG)fbl_random() >> fbl_below(32) : 0x3F800000 + fbl_below(0x1000000);
            }
            d[7] = fbl_below(24);
            /* the last pointer is on the page of the program */
            for (unsigned i = 0; i < 4; i++)
                a[i] = (i < 3 ? 0x7100 : L_ENTRY + 0x300) + fbl_below(96);
            for (unsigned i = 0; i < sizeof(data[0]); i += 12)
            {
                UWORD se;
                UQUAD sig;

                fbl_number(&se, &sig);
                for (unsigned k = 0; k < 2; k++)
                {
                    ULONG at = (i < 0x400 ? 0x6F00 : L_ENTRY + 0x100 - 0x400) + i;

                    put32(&m[k], at, (ULONG)se << 16);
                    put32(&m[k], at + 4, (ULONG)(sig >> 32));
                    put32(&m[k], at + 8, (ULONG)sig);
                }
            }
            for (unsigned k = 0; k < 2; k++)
            {
                for (unsigned i = 0; i < 8; i++)
                    set(m[k].c, R_D(i), d[i]);
                for (unsigned i = 0; i < 4; i++)
                    set(m[k].c, R_A(i), a[i]);
                set(m[k].c, M68KENG_REG_SR, 0x2700 | (d[0] & 31));
                CHECK(ops->fpu_set_state(m[k].c, &s) == M68KENG_OK);
                x[k] = one(&m[k], code, n, 100);
                for (unsigned i = 0; i < 0x400; i += 4)
                {
                    ULONG v = get32(&m[k], 0x6F00 + i), w = get32(&m[k], L_ENTRY + 0x100 + i);

                    memcpy(&data[k][i], &v, 4);
                    memcpy(&data[k][0x400 + i], &w, 4);
                }
            }
            CHECK(fbl_same(m, x) && !memcmp(data[0], data[1], sizeof(data[0])));
            if (!fbl_same(m, x) || memcmp(data[0], data[1], sizeof(data[0])))
            {
                struct M68KEngFPUState t[2];

                printf("  round %u fpcr %x reason %u %u pc %x %x retired %u %u:", round, (unsigned)fpcr,
                       (unsigned)x[0].reason, (unsigned)x[1].reason, (unsigned)x[0].pc, (unsigned)x[1].pc,
                       (unsigned)x[0].retired, (unsigned)x[1].retired);
                for (unsigned i = 0; i < n; i++)
                    printf(" %04X", code[i]);
                printf("\n");
                for (unsigned k = 0; k < 2; k++)
                {
                    t[k].size_of = sizeof(t[k]);
                    ops->fpu_get_state(m[k].c, &t[k]);
                    printf("  fpsr %08X fpiar %X", (unsigned)t[k].fpsr, (unsigned)t[k].fpiar);
                    for (unsigned i = 0; i < 8; i++)
                        printf(" %04X:%016llX", t[k].fp_sign_exp[i], (unsigned long long)t[k].fp_significand[i]);
                    printf("\n");
                }
                break;
            }
        }
    }
    m_close(&m[0]);
    m_close(&m[1]);
}

/* A store of an FP register rewrites the next instruction. */
static void t_fpu_blocks_patch(void)
{
    static const UWORD code[] =
    {
        0xF200, 0x4000,         /* FMOVE.L D0,FP0 */
        0xF210, 0x6000,         /* FMOVE.L FP0,(A0) */
        0x7201, 0x7401          /* MOVEQ #1,D1 and D2, the target */
    };
    struct M m[2];

    if (!fbl_open(&m[0], &m[1]))
    {
        CHECK(0);
        return;
    }
    for (unsigned k = 0; k < 2; k++)
    {
        set(m[k].c, R_D(0), 0x72057406);
        set(m[k].c, R_A(0), L_ENTRY + 8);
        CHECK(ended(&(struct M68KEngExit){ .reason = one(&m[k], code, 6, 100).reason }));
        CHECK(reg(m[k].c, R_D(1)) == 5 && reg(m[k].c, R_D(2)) == 6);
        put32(&m[k], L_ENTRY + 8, 0x72017401);
    }
    m_close(&m[0]);
    m_close(&m[1]);
}
