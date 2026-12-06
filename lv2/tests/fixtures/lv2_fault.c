/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (C) 2026 Pau Aliagas <linuxnow@gmail.com> */
/*
 * omx-fault.lv2: a -20 dB stereo pad whose run() faults on demand (lv2_fault.h). The fault is the `fault` port's value
 * when run() starts, so a host drives it with a parameter write like any other: the clean blocks before it are the
 * measured baseline, the faulting block is the one the write lands in. The test-only bundle the fault trap is proven
 * against (lv2/tests/lv2_fault_trap_test.c); never a plugin a scanner finds (it installs as sources, tests/fixtures.mk).
 */
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#include <lv2/core/lv2.h>

#include "lv2_fault.h"

struct fault
{
    const float *in[2];
    float *out[2];
    const float *mode;
    volatile float *wild;   /* a page of its own, PROT_NONE: no host buffer, a store into it faults */
    size_t wild_len;
};

static LV2_Handle instantiate(const LV2_Descriptor *d, double rate, const char *path, const LV2_Feature *const *f)
{
    struct fault *p = calloc(1, sizeof(*p));

    (void)d, (void)rate, (void)path, (void)f;
    if (!p)
        return NULL;
    p->wild_len = (size_t)sysconf(_SC_PAGESIZE);
    p->wild = mmap(NULL, p->wild_len, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p->wild == MAP_FAILED)
    {
        free(p);
        return NULL;
    }
    return p;
}

static void connect_port(LV2_Handle h, uint32_t port, void *data)
{
    struct fault *p = h;

    if (port < 2)
        p->in[port] = data;
    else if (port < 4)
        p->out[port - 2] = data;
    else if (port == 4)
        p->mode = data;
}

static void divide_by_zero(void)
{
#if defined(__x86_64__) || defined(__i386__)
    volatile int zero = 0, one = 1, q;

    q = one / zero;
    (void)q;
#else
    raise(SIGFPE);   /* an integer division by zero does not trap here */
#endif
}

static void run(LV2_Handle h, uint32_t n)
{
    struct fault *p = h;
    const int mode = p->mode ? (int)*p->mode : LV2_FAULT_NONE;

    for (uint32_t c = 0; c < 2; c++)
        for (uint32_t i = 0; i < n; i++)
            p->out[c][i] = p->in[c][i] * LV2_FAULT_GAIN;
    if (mode == LV2_FAULT_OVERRUN)
    {
        // a plugin that ignores n: it writes on until the store faults
        volatile float *o = p->out[1];

        for (size_t i = n;; i++)
            o[i] = 0.0f;
    }
    else if (mode == LV2_FAULT_WILD)
        p->wild[0] = 1.0f;
    else if (mode == LV2_FAULT_DIVIDE)
        divide_by_zero();
}

static void cleanup(LV2_Handle h)
{
    struct fault *p = h;

    munmap((void *)(uintptr_t)p->wild, p->wild_len);
    free(p);
}

static const LV2_Descriptor DESC = {LV2_FAULT_URI, instantiate, connect_port, NULL, run, NULL, cleanup, NULL};

LV2_SYMBOL_EXPORT const LV2_Descriptor *lv2_descriptor(uint32_t index)
{
    return index == 0 ? &DESC : NULL;
}
