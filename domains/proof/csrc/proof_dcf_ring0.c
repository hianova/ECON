/* SPDX-License-Identifier: MIT */
#include "../include/proof_dcf_ring0.h"

/* ============================================================================
 * Internal Pure-GPR Helpers (0 libc, 0 float, 0 udiv/sdiv, 0 indirect calls)
 * ============================================================================ */

static uint64_t proof_dcf_udiv_round(math_r0_u128 num, math_r0_u128 den) {
    if (den == (math_r0_u128)0U) {
        return UINT64_C(0);
    }
    math_r0_u128 q = math_r0_udiv_u128(num + (den >> 1U), den);
    return math_r0_u128_to_u64_sat(q);
}

static uint64_t proof_dcf_udiv_ceil(math_r0_u128 num, math_r0_u128 den) {
    if (den == (math_r0_u128)0U) {
        return UINT64_C(0);
    }
    math_r0_u128 q = math_r0_udiv_u128(num + (den - (math_r0_u128)1U), den);
    return math_r0_u128_to_u64_sat(q);
}

int32_t proof_r0_real_dcf_corridor(
    const proof_dcf_req_t *req,
    proof_dcf_res_t *res) {
    if (req == NULL || res == NULL) {
        return PROOF_DCF_ERR_NULL;
    }
    math_r0_zero_bytes(res, sizeof(*res));

    if (req->event_ts == UINT64_C(0) || req->as_of_ts == UINT64_C(0) ||
        req->event_ts > req->as_of_ts) {
        return PROOF_DCF_ERR_FUTURE;
    }
    if (req->horizon_yrs == 0U || req->horizon_yrs > PROOF_DCF_MAX_HORIZON) {
        return PROOF_DCF_ERR_INVALID;
    }
    if (req->cf_lo_u > req->cf_hi_u || req->term_mult_lo_bps > req->term_mult_hi_bps) {
        return PROOF_DCF_ERR_BOUNDS;
    }

    (void)req->book_debt_ignored;

    const math_r0_u128 bps_one = (math_r0_u128)UINT64_C(10000);
    const math_r0_u128 den_hi = bps_one + (math_r0_u128)req->r_real_bps + (math_r0_u128)req->obs_risk_bps;
    const math_r0_u128 den_lo = den_hi + (math_r0_u128)req->disp_spread_bps;

    uint64_t df_lo = PROOF_DCF_Q32_ONE;
    uint64_t df_hi = PROOF_DCF_Q32_ONE;
    uint64_t sum_lo = UINT64_C(0);
    uint64_t sum_hi = UINT64_C(0);

    for (uint32_t t = 0U; t < req->horizon_yrs; ++t) {
        df_lo = proof_dcf_udiv_round((math_r0_u128)df_lo * bps_one, den_lo);
        df_hi = proof_dcf_udiv_round((math_r0_u128)df_hi * bps_one, den_hi);
        sum_lo += df_lo;
        sum_hi += df_hi;
    }

    uint64_t term_lo_q32 = proof_dcf_udiv_round((math_r0_u128)df_lo * (math_r0_u128)req->term_mult_lo_bps, bps_one);
    uint64_t term_hi_q32 = proof_dcf_udiv_round((math_r0_u128)df_hi * (math_r0_u128)req->term_mult_hi_bps, bps_one);

    uint64_t mult_lo_q32 = sum_lo + term_lo_q32;
    uint64_t mult_hi_q32 = sum_hi + term_hi_q32;

    const math_r0_u128 half_q32 = (math_r0_u128)(UINT64_C(1) << 31U);
    math_r0_u128 v_min128 = ((math_r0_u128)req->cf_lo_u * (math_r0_u128)mult_lo_q32 + half_q32) >> 32U;
    math_r0_u128 v_max128 = ((math_r0_u128)req->cf_hi_u * (math_r0_u128)mult_hi_q32 + half_q32) >> 32U;

    uint64_t v_min = math_r0_u128_to_u64_sat(v_min128);
    uint64_t v_max = math_r0_u128_to_u64_sat(v_max128);

    res->v_min_u = v_min;
    res->v_max_u = v_max;
    res->mult_lo_q32 = mult_lo_q32;
    res->mult_hi_q32 = mult_hi_q32;
    res->corridor_ok = (v_min <= v_max) ? 1U : 0U;
    return (res->corridor_ok == 1U) ? PROOF_DCF_OK : PROOF_DCF_ERR_BOUNDS;
}

int32_t proof_r0_dealer_compare(
    const proof_dealer_req_t *req,
    proof_dealer_res_t *res) {
    if (req == NULL || res == NULL) {
        return PROOF_DCF_ERR_NULL;
    }
    math_r0_zero_bytes(res, sizeof(*res));

    if (req->dcf.corridor_ok != 1U || req->dcf.v_min_u > req->dcf.v_max_u) {
        return PROOF_DCF_ERR_BOUNDS;
    }
    if (req->mkt_px_u == UINT64_C(0) || req->bank_haircut_bps > UINT32_C(9900) ||
        req->base_spread_bps == 0U) {
        return PROOF_DCF_ERR_INVALID;
    }

    const math_r0_u128 bps_one = (math_r0_u128)UINT64_C(10000);
    const uint32_t bank_ltv_bps = UINT32_C(10000) - req->bank_haircut_bps;
    uint64_t bank_loan = proof_dcf_udiv_round(
        (math_r0_u128)req->mkt_px_u * (math_r0_u128)bank_ltv_bps, bps_one);
    uint64_t bank_over = (bank_loan > req->dcf.v_max_u) ? (bank_loan - req->dcf.v_max_u) : UINT64_C(0);

    uint64_t anchored_loan = (bank_loan <= req->dcf.v_max_u) ? bank_loan : req->dcf.v_max_u;
    uint32_t anchored_hc = req->bank_haircut_bps;
    if (req->mkt_px_u > req->dcf.v_max_u) {
        uint64_t excess = req->mkt_px_u - req->dcf.v_max_u;
        uint64_t req_hc64 = proof_dcf_udiv_ceil((math_r0_u128)excess * bps_one, (math_r0_u128)req->mkt_px_u);
        uint32_t req_hc = (req_hc64 > UINT64_C(10000)) ? UINT32_C(10000) : (uint32_t)req_hc64;
        if (req_hc > anchored_hc) {
            anchored_hc = req_hc;
        }
    }

    uint64_t inv_widen64 = proof_dcf_udiv_round(
        (math_r0_u128)req->vpin_bps * (math_r0_u128)req->inv_ratio_bps, bps_one);
    uint64_t vpin_widen64 = (uint64_t)req->vpin_bps + inv_widen64;
    uint32_t vpin_widen = (vpin_widen64 > UINT64_C(100000)) ? UINT32_C(100000) : (uint32_t)vpin_widen64;
    uint32_t pure_spread = req->base_spread_bps + vpin_widen;
    uint32_t pure_cliff = (req->toxic_vpin_bps > 0U && req->vpin_bps >= req->toxic_vpin_bps) ? 1U : 0U;

    uint32_t anchored_spread = pure_spread;
    uint32_t anchored_cliff = pure_cliff;
    uint32_t regime = 0U; /* INSIDE_CORRIDOR */

    if (req->mkt_px_u > req->dcf.v_max_u) {
        regime = 1U; /* BUBBLE_CAP */
        anchored_spread = pure_spread;
        anchored_cliff = pure_cliff;
    } else if (req->mkt_px_u < req->dcf.v_min_u && req->phys_intact != 0U) {
        regime = 2U; /* FIRESALE_DAMP */
        anchored_spread = req->base_spread_bps + (vpin_widen >> 1U);
        anchored_cliff = 0U;
    } else if (req->phys_intact != 0U) {
        regime = 0U; /* INSIDE_CORRIDOR */
        anchored_spread = req->base_spread_bps + (vpin_widen - (vpin_widen >> 2U));
        anchored_cliff = 0U;
    }

    res->bank_max_loan_u = bank_loan;
    res->bank_bubble_overlend_u = bank_over;
    res->anchored_haircut_bps = anchored_hc;
    res->pure_liquidity_cliff = pure_cliff;
    res->anchored_max_loan_u = anchored_loan;
    res->anchored_overlend_u = UINT64_C(0);
    res->pure_spread_bps = pure_spread;
    res->anchored_spread_bps = anchored_spread;
    res->spread_saved_bps = (pure_spread > anchored_spread) ? (pure_spread - anchored_spread) : 0U;
    res->anchored_liquidity_cliff = anchored_cliff;
    res->regime_code = regime;
    return PROOF_DCF_OK;
}
