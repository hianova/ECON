/* SPDX-License-Identifier: MIT */
#ifndef PROOF_DCF_RING0_H
#define PROOF_DCF_RING0_H

/* ============================================================================
 * PROOF_DCF_RING0 — Freestanding Pure-GPR Real-Productivity DCF & Dealer Anchor
 * ============================================================================
 * Zero heap, zero libc, zero FPU/SIMD, zero hardware udiv/sdiv, zero br/blr.
 * Reuses `MATH/include/math_solver_ring0.h`.
 * ============================================================================ */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../../../MATH/include/math_solver_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PROOF_DCF_OK              0
#define PROOF_DCF_ERR_NULL       -1
#define PROOF_DCF_ERR_INVALID    -2
#define PROOF_DCF_ERR_BOUNDS     -3
#define PROOF_DCF_ERR_FUTURE     -4

#define PROOF_DCF_MAX_HORIZON    20U
#define PROOF_DCF_Q32_ONE        (UINT64_C(1) << 32U)

typedef struct {
    uint64_t event_ts;
    uint64_t as_of_ts;
    uint32_t horizon_yrs;         /* 1 .. 20 */
    uint32_t r_real_bps;          /* real discount rate in U_t (bps/yr) */
    uint32_t obs_risk_bps;        /* EVAL obsolescence / hazard rate (bps/yr) */
    uint32_t disp_spread_bps;     /* extra conservatism for V_min discount */
    uint64_t cf_lo_u;             /* conservative annual free cashflow (in U_t units) */
    uint64_t cf_hi_u;             /* upper physical capacity FCF (in U_t units) */
    uint32_t term_mult_lo_bps;    /* terminal multiple in bps (e.g. 50000 = 5.0x) */
    uint32_t term_mult_hi_bps;
    uint64_t book_debt_ignored;   /* explicitly ignored: sunk-cost invariance */
} proof_dcf_req_t;

typedef struct {
    uint64_t v_min_u;
    uint64_t v_max_u;
    uint64_t mult_lo_q32;
    uint64_t mult_hi_q32;
    uint32_t corridor_ok;
} proof_dcf_res_t;

typedef struct {
    proof_dcf_res_t dcf;
    uint64_t mkt_px_u;            /* market price / valuation in U_t units */
    uint32_t bank_haircut_bps;    /* fixed credit-rating haircut (e.g. 2000 = 20%) */
    uint32_t base_spread_bps;     /* baseline normal dealer bid-ask (bps) */
    uint32_t vpin_bps;            /* VPIN / toxic-flow stress (bps) */
    uint32_t inv_ratio_bps;       /* dealer |inventory| / q_max (bps) */
    uint32_t toxic_vpin_bps;      /* pure-MM liquidity withdrawal threshold */
    uint32_t phys_intact;         /* 1 iff physical cashflow / capacity verified intact */
} proof_dealer_req_t;

typedef struct {
    uint64_t bank_max_loan_u;
    uint64_t bank_bubble_overlend_u;
    uint32_t anchored_haircut_bps;
    uint32_t pure_liquidity_cliff;
    uint64_t anchored_max_loan_u;
    uint64_t anchored_overlend_u;
    uint32_t pure_spread_bps;
    uint32_t anchored_spread_bps;
    uint32_t spread_saved_bps;
    uint32_t anchored_liquidity_cliff;
    uint32_t regime_code;         /* 0=INSIDE_CORRIDOR, 1=BUBBLE_CAP, 2=FIRESALE_DAMP */
} proof_dealer_res_t;

int32_t proof_r0_real_dcf_corridor(
    const proof_dcf_req_t *req,
    proof_dcf_res_t *res);

int32_t proof_r0_dealer_compare(
    const proof_dealer_req_t *req,
    proof_dealer_res_t *res);

#ifdef __cplusplus
}
#endif

#endif /* PROOF_DCF_RING0_H */
