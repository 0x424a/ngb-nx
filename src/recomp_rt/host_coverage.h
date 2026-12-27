/* SPDX-License-Identifier: GPL-3.0-or-later
 * Function coverage for the host harness only (NGB_COVERAGE=1, VALIDATION-PLAN V3; local measurement). Not part of
 * any default or console build: tools/host-boot/build.sh force-includes this header AFTER ngb_gen_prelude.h only when
 * NGB_COVERAGE=1, so the prelude and every default (host or Switch) lifted object stay byte-identical.
 *
 * It redefines RECOMP_ENTRY as the prelude's default inline countdown (keep the two in sync) plus one statement that
 * sets the entered function's bit in ngb_cov_bits (one bit per guest byte address below NGB_COV_LIMIT; va is a
 * constant, so one load, or and store). The runtime (rt_runtime.cpp, built with -DNGB_COVERAGE=1) writes the set bits
 * to NGB_COVERAGE_OUT at the end of the run; tools/perf/coverage reads them. */
#ifndef NGB_HOST_COVERAGE_H
#define NGB_HOST_COVERAGE_H

#if !defined(NGB_GEN_PRELUDE_H)
#error "host_coverage.h must be force-included after ngb_gen_prelude.h"
#endif
#if defined(NGB_ENTRY_TOOLKIT) && NGB_ENTRY_TOOLKIT
#error "NGB_COVERAGE does not support the NGB_ENTRY_TOOLKIT A/B entry shape"
#endif

#ifdef NGB_GEN_HAVE_TYPES
#ifndef NGB_COV_LIMIT
#define NGB_COV_LIMIT 0x01000000u
#endif
extern unsigned char ngb_cov_bits[NGB_COV_LIMIT / 8u];
#define NGB_GEN_COVER(va) if ((uint32_t)(va) < NGB_COV_LIMIT) \
    ngb_cov_bits[(uint32_t)(va) >> 3] |= (unsigned char)(1u << ((uint32_t)(va) & 7u));
#undef RECOMP_ENTRY
#define RECOMP_ENTRY(va) NGB_BASE_DECL() do { NGB_GEN_COUNT_ENTRY(); NGB_GEN_COVER(va) \
        if (__builtin_expect(--ngb_rt_entry_left <= 0, 0)) ngb_rt_entry_slow(va); } while (0)
#endif

#endif
