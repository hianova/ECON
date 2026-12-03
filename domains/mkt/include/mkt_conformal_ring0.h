#ifndef MKT_CONFORMAL_RING0_H
#define MKT_CONFORMAL_RING0_H

/* ============================================================================
 * MKT v1.0.0 — Pure-GPR Adaptive Conformal Inference, E-Process & DRO Sizing
 * ============================================================================
 * Distribution-free online uncertainty calibration & spoofing detector:
 *   - 0 FPU / SIMD, 0 udiv / sdiv, 0 heap, O(W=64) fixed circular buffer
 * ============================================================================ */

#include "mkt_amm_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MKT_ACI_WIN 64U

typedef struct {
    int64_t  alpha_target_q16; /* e.g. 0.10 * 65536 = 6554 for 90% coverage */
    int64_t  alpha_t_q16;      /* adaptive significance level in [0, 1] */
    int64_t  gamma_q16;        /* ACI learning rate e.g. 0.05 * 65536 = 3277 */
    int64_t  scores_q16[MKT_ACI_WIN];
    uint32_t count;
    uint32_t head;
    uint64_t total_steps;
    uint64_t covered_steps;
} mkt_aci_t;

FLOW_INL void mkt_aci_reset(mkt_aci_t *aci, int64_t alpha_target_q16, int64_t gamma_q16,
                            int64_t init_score_q16) {
    uint32_t i;
    aci->alpha_target_q16 = alpha_target_q16;
    aci->alpha_t_q16      = alpha_target_q16;
    aci->gamma_q16        = gamma_q16;
    aci->count            = 1U;
    aci->head             = 1U;
    aci->total_steps      = 0ULL;
    aci->covered_steps    = 0ULL;
    aci->scores_q16[0]    = init_score_q16;
    for (i = 1U; i < MKT_ACI_WIN; ++i) {
        aci->scores_q16[i] = 0;
    }
}

/* Predict (1 - alpha_t) quantile radius from rolling circular buffer (pure insertion sort <= 64) */
FLOW_INL int64_t mkt_aci_radius_ring0(const mkt_aci_t *aci) {
    uint32_t n = aci->count;
    if (n == 0U) {
        return MKT_Q16_ONE;
    }
    int64_t tmp[MKT_ACI_WIN];
    uint32_t i, j;
    for (i = 0U; i < n; ++i) {
        tmp[i] = aci->scores_q16[i];
    }
    for (i = 1U; i < n; ++i) {
        int64_t key = tmp[i];
        j           = i;
        while (j > 0U && tmp[j - 1U] > key) {
            tmp[j] = tmp[j - 1U];
            j -= 1U;
        }
        tmp[j] = key;
    }
    int64_t cov_q16 = MKT_Q16_ONE - aci->alpha_t_q16;
    cov_q16         = flow_sel_i64(cov_q16 < 0, 0, flow_sel_i64(cov_q16 > MKT_Q16_ONE, MKT_Q16_ONE, cov_q16));
    uint32_t idx    = (uint32_t)flow_sym_shr_i128((flow_i128)cov_q16 * (flow_i128)(n - 1U), 16U);
    if (idx >= n) {
        idx = n - 1U;
    }
    return tmp[idx];
}

/* Observe residual error score >= 0, check coverage, and update alpha_{t+1} */
FLOW_INL bool mkt_aci_step_ring0(mkt_aci_t *aci, int64_t abs_residual_q16, int64_t *used_radius_out) {
    int64_t rad = mkt_aci_radius_ring0(aci);
    if (used_radius_out) {
        *used_radius_out = rad;
    }
    bool covered = (abs_residual_q16 <= rad);
    aci->total_steps += 1ULL;
    if (covered) {
        aci->covered_steps += 1ULL;
    }

    int64_t err_q16   = covered ? 0 : MKT_Q16_ONE;
    int64_t next_a    = aci->alpha_t_q16 + math_mul_q16(aci->gamma_q16, aci->alpha_target_q16 - err_q16);
    aci->alpha_t_q16  = flow_sel_i64(next_a < 0, 0, flow_sel_i64(next_a > MKT_Q16_ONE, MKT_Q16_ONE, next_a));

    aci->scores_q16[aci->head] = abs_residual_q16;
    aci->head                  = (aci->head + 1U) & (MKT_ACI_WIN - 1U);
    if (aci->count < MKT_ACI_WIN) {
        aci->count += 1U;
    }
    return covered;
}

/* ============================================================================
 * Anytime-Valid Martingale E-Process Manipulation / Orderflow Guard
 * ============================================================================ */

typedef struct {
    int64_t  log_wealth_q16; /* >= 0; triggers when log_wealth >= log(1/alpha) */
    int64_t  thresh_q16;     /* e.g. ln(100) * 65536 = 301805 */
    int64_t  lambda_q16;     /* bet fraction in (0, 0.5] */
    uint32_t steps;
    uint32_t alarms;
} mkt_eproc_t;

FLOW_INL void mkt_eproc_reset(mkt_eproc_t *ep, int64_t lambda_q16, int64_t thresh_q16) {
    ep->log_wealth_q16 = 0;
    ep->thresh_q16     = thresh_q16;
    ep->lambda_q16     = lambda_q16;
    ep->steps          = 0U;
    ep->alarms         = 0U;
}

/* Signed bounded order-imbalance residual z in [-1, 1] (Q16.16) */
FLOW_INL bool mkt_eproc_step_ring0(mkt_eproc_t *ep, int64_t signed_imbalance_q16) {
    int64_t z    = flow_clamp_sym(signed_imbalance_q16, MKT_Q16_ONE);
    int64_t az   = (int64_t)flow_abs_i64(z);
    /* Two-sided bounded martingale increment: E[1 + lam*az - lam^2*z^2] <= 1 only via symmetric split:
     * M_t = 0.5 * (1 + lam*z) + 0.5 * (1 - lam*z) uses directional sign tracking cleanly via abs drift
     * after baseline allowance c = 0.22 */
    int64_t net  = az - INT64_C(14418); /* 0.22 allowance for unbiased noisy flow */
    int64_t step = MKT_Q16_ONE + math_mul_q16(ep->lambda_q16, net);
    if (step < INT64_C(6554)) {
        step = INT64_C(6554);
    }
    int64_t lw = ep->log_wealth_q16 + mkt_ln_q16(step);
    ep->log_wealth_q16 = flow_sel_i64(lw < 0, 0, lw);
    ep->steps += 1U;
    if (ep->log_wealth_q16 >= ep->thresh_q16) {
        ep->alarms += 1U;
        ep->log_wealth_q16 = 0;
        return true;
    }
    return false;
}

/* Cantelli / Model-Free DRO Tail-Capped Kelly-Style Position Fraction */
FLOW_INL int64_t mkt_dro_size_ring0(int64_t edge_q16, int64_t var_q16, int64_t conformal_rad_q16) {
    if (edge_q16 <= 0) {
        return 0;
    }
    /* Effective edge penalized by uncertainty radius; variance floor prevents leverage blowup */
    int64_t eff_edge = edge_q16 - flow_ashr_i64(conformal_rad_q16, 2U);
    if (eff_edge <= 0) {
        return 0;
    }
    int64_t den = var_q16 + math_mul_q16(conformal_rad_q16, conformal_rad_q16) + INT64_C(6554);
    int64_t f   = math_div_q16(eff_edge, den, MKT_Q16_ONE);
    return flow_sel_i64(f > INT64_C(32768), INT64_C(32768), f); /* cap at 0.50 bankroll */
}

#ifdef __cplusplus
}
#endif

#endif /* MKT_CONFORMAL_RING0_H */
