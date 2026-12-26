/*------------------------------------------------------------------------------
 * SPDX-License-Identifier: Apache-2.0
 * SPDX-FileType: SOURCE
 * SPDX-FileCopyrightText: (c) 2026, ThinkElastic <Think@Elastic.com>
 *------------------------------------------------------------------------------*/
/* Training build only (make PGO_TRAIN=1, see pgo/README.txt).
 *
 * 1. The counter routines of GCC 13's libgcov-profiler.c: a libgcov built without C library headers leaves them out.
 * 2. The end of a timedemo is a call of I_Error. The linker wraps it (LDFLAGS), so no source file of the game changes:
 *    it first prints every unit's counters to the console as hex lines "PGO <hex>". -fprofile-info-section=gcov_info makes the linker provide the list of units,
 *    libgcov's __gcov_info_to_gcda writes the stream that gcov-tool merge-stream reads. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#define NI __attribute__((no_profile_instrument_function, noinline))

typedef long long ct;
ct __gcov_time_profiler_counter = 1;
struct kvp { ct value, count; struct kvp *next; };
struct tuple { void *callee; ct *counters; };
__thread struct tuple __gcov_indirect_call;   /* the compiler refers to it as a thread-local variable */
static struct kvp pool[65536]; static unsigned used;
static inline __attribute__((no_profile_instrument_function)) void topn(ct *c, ct value)
{
    struct kvp *prev = 0, *min = 0, *n = (struct kvp *)(intptr_t)c[2];
    if (c[0] < 0) return;
    c[0]++;
    for (; n; prev = n, n = n->next) { if (n->value == value) { n->count++; return; } if (!min || n->count < min->count) min = n; }
    if (c[1] == 32) { if (--min->count < 1) { min->value = value; min->count = 1; } return; }
    if (used == sizeof pool / sizeof pool[0]) return;
    n = &pool[used++]; n->value = value; n->count = 1; n->next = 0;
    if (!c[2]) c[2] = (intptr_t)n; else prev->next = n;
    c[1]++;
}
NI void __gcov_topn_values_profiler(ct *c, ct v) { topn(c, v); }
NI void __gcov_indirect_call_profiler_v4(ct v, void *cur) { if (cur == __gcov_indirect_call.callee) topn(__gcov_indirect_call.counters, v); __gcov_indirect_call.callee = 0; }
NI void __gcov_interval_profiler(ct *c, ct v, int start, unsigned steps) { ct d = v - start; if (d < 0) c[steps + 1]++; else if (d >= steps) c[steps]++; else c[d]++; }
NI void __gcov_pow2_profiler(ct *c, ct v) { if (v == 0 || (v & (v - 1))) c[0]++; else c[1]++; }
NI void __gcov_average_profiler(ct *c, ct v) { c[0] += v; c[1]++; }
NI void __gcov_ior_profiler(ct *c, ct v) { *c |= v; }

struct gcov_info;
extern const struct gcov_info *const __start_gcov_info[], *const __stop_gcov_info[];
void __gcov_info_to_gcda(const struct gcov_info *, void (*)(const char *, void *), void (*)(const void *, unsigned, void *), void *(*)(unsigned, void *), void *);
void __gcov_filename_to_gcfn(const char *, void (*)(const void *, unsigned, void *), void *);
static unsigned char line[256]; static unsigned fill; static unsigned long total;
static NI void flush_line(void)
{
    static const char d[] = "0123456789abcdef"; static char t[4 + 512 + 2]; unsigned n = 4;
    if (!fill) return;
    t[0] = 'P'; t[1] = 'G'; t[2] = 'O'; t[3] = ' ';
    for (unsigned i = 0; i < fill; i++) { t[n++] = d[line[i] >> 4]; t[n++] = d[line[i] & 15]; }
    t[n++] = '\n'; fill = 0;
    for (unsigned o = 0; o < n; ) { int r = write(1, t + o, n - o); if (r <= 0) break; o += (unsigned)r; }
}
static NI void put(const void *p, unsigned n, void *a) { const unsigned char *c = p; (void)a; total += n; while (n--) { line[fill++] = *c++; if (fill == sizeof line) flush_line(); } }
static NI void name(const char *f, void *a) { __gcov_filename_to_gcfn(f, put, a); }
static NI void *get(unsigned n, void *a) { (void)a; return malloc(n); }
NI void pgo_dump(void)
{
    unsigned units = 0; char t[64];
    fflush(stdout); fflush(stderr);
    for (const struct gcov_info *const *p = __start_gcov_info; p != __stop_gcov_info; p++) { __gcov_info_to_gcda(*p, name, put, get, 0); units++; }
    flush_line(); int n = snprintf(t, sizeof t, "PGO_END units=%u bytes=%lu\n", units, total); write(1, t, (unsigned)n);
}
void __real_I_Error(const char *, ...);
NI void __wrap_I_Error(const char *f, ...) { static char b[512]; va_list ap; va_start(ap, f); vsnprintf(b, sizeof b, f, ap); va_end(ap); pgo_dump(); __real_I_Error("%s", b); }
/* libgcov of a compiler without C library headers lacks these two. Merging happens on the host, they are never called. */
void __gcov_merge_time_profile(long long *c, unsigned n) { (void)c; (void)n; }
void __gcov_merge_ior(long long *c, unsigned n) { (void)c; (void)n; }
