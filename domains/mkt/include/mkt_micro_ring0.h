#ifndef MKT_MICRO_RING0_H
#define MKT_MICRO_RING0_H

/* ============================================================================
 * MKT v4.0.0 — Pure-GPR Market Microstructure & Adverse-Selection Engine
 * ============================================================================
 * 100% freestanding Pure-GPR compatible with C17 & C++20:
 *   - Avellaneda-Stoikov & Gueant-Lehalle-Tapia (GLT) inventory-aware quoting
 *   - VPIN (Volume-Synchronized Probability of Informed Trading)
 *   - Kyle's Lambda online price-impact estimator
 *   - Hawkes self-exciting toxic-flow intensity guard
 *   - Almgren-Chriss optimal execution trajectory
 *
 * Invariants: Zero FPU/SIMD, Zero udiv/sdiv, Zero libc, Zero heap, Zero UB.
 * ============================================================================ */

#include "mkt_amm_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MKT_VPIN_BUCKETS   16U
#define MKT_AC_MAX_SLICES  32U

#define MKT_MM_NORMAL      0U
#define MKT_MM_WIDENED     1U
#define MKT_MM_TOXIC_PULL  2U

/* Shared abs/min/max arithmetic provided by MATH math_polytope_ring0.h */

/* ============================================================================
 * 1. Avellaneda-Stoikov / Gueant-Lehalle-Tapia (GLT) Market Making
 * ============================================================================ */

typedef struct {
    int64_t gamma_q16;             /* risk aversion gamma > 0 */
    int64_t kappa_q16;             /* order book decay intensity kappa > 0 */
    int64_t sigma2_q16;            /* mid-price variance per step */
    int64_t tau_q16;               /* remaining horizon tau >= 0 */
    int64_t q_max_q16;             /* soft/hard inventory limit > 0 */
    int64_t min_half_spread_q16;   /* minimum half-spread tick floor */
    int64_t vpin_widen_q16;        /* spread sensitivity to VPIN */
    int64_t hawkes_widen_q16;      /* spread sensitivity to excess Hawkes intensity */
    int64_t toxic_vpin_thresh_q16; /* VPIN level triggering asymmetric toxic pull */
} mkt_as_cfg_t;

typedef struct {
    int64_t  reservation_px_q16; /* r(s, q, tau) = s - q * gamma * sigma^2 * tau */
    int64_t  half_spread_q16;    /* optimal base half-spread delta */
    int64_t  skew_q16;           /* s - r = q * gamma * sigma^2 * tau */
    int64_t  bid_q16;
    int64_t  ask_q16;
    uint32_t toxic_guard;
    uint32_t pad0;
} mkt_mm_quote_t;

FLOW_INL mkt_mm_quote_t mkt_as_quote_ring0(int64_t mid_q16, int64_t inv_q16,
                                           const mkt_as_cfg_t *cfg) {
    mkt_mm_quote_t out = {mid_q16, 0, 0, mid_q16, mid_q16, MKT_MM_NORMAL, 0U};
    if (!cfg) return out;

    int64_t gamma  = math_max_i64(cfg->gamma_q16, INT64_C(64));
    int64_t kappa  = math_max_i64(cfg->kappa_q16, INT64_C(64));
    int64_t sigma2 = math_max_i64(cfg->sigma2_q16, 0);
    int64_t tau    = math_max_i64(cfg->tau_q16, 0);

    int64_t g_s2_tau = math_mul_q16(math_mul_q16(gamma, sigma2), tau);
    int64_t skew     = math_mul_q16(inv_q16, g_s2_tau);
    int64_t res_px   = math_sat_sub_i64(mid_q16, skew);

    int64_t g_over_k = math_div_q16(gamma, kappa, FLOW_MAX_Q16);
    int64_t ln_term  = mkt_ln_q16(math_sat_add_i64(MKT_Q16_ONE, g_over_k));
    int64_t liq_half = math_div_q16(ln_term, gamma, FLOW_MAX_Q16);
    int64_t var_half = flow_sym_shr_i64(g_s2_tau, 1U);
    int64_t half_sp  = math_sat_add_i64(var_half, liq_half);
    if (half_sp < cfg->min_half_spread_q16) {
        half_sp = cfg->min_half_spread_q16;
    }

    out.reservation_px_q16 = res_px;
    out.half_spread_q16    = half_sp;
    out.skew_q16           = skew;
    out.bid_q16            = math_sat_sub_i64(res_px, half_sp);
    out.ask_q16            = math_sat_add_i64(res_px, half_sp);
    return out;
}

FLOW_INL mkt_mm_quote_t mkt_glt_toxic_quote_ring0(int64_t mid_q16, int64_t inv_q16,
                                                  int64_t vpin_q16, int64_t kyle_lambda_q16,
                                                  int64_t hawkes_excess_q16,
                                                  int64_t flow_imbalance_q16,
                                                  const mkt_as_cfg_t *cfg) {
    mkt_mm_quote_t q = mkt_as_quote_ring0(mid_q16, inv_q16, cfg);
    if (!cfg) return q;

    int64_t vpin_pos   = math_max_i64(vpin_q16, 0);
    int64_t hawk_pos   = math_max_i64(hawkes_excess_q16, 0);
    int64_t lam_pos    = math_max_i64(kyle_lambda_q16, 0);
    int64_t extra_vpin = math_mul_q16(cfg->vpin_widen_q16, vpin_pos);
    int64_t extra_hawk = math_mul_q16(cfg->hawkes_widen_q16, hawk_pos);
    int64_t extra_lam  = math_mul_q16(lam_pos, MKT_Q16_ONE);
    int64_t adv_widen  = math_sat_add_i64(math_sat_add_i64(extra_vpin, extra_hawk), extra_lam);

    /* GLT quadratic inventory-cap penalty when |inv| > q_max / 2 */
    int64_t qmax = math_max_i64(cfg->q_max_q16, MKT_Q16_ONE);
    int64_t ainv = math_abs_i64(inv_q16);
    int64_t half_qmax = flow_sym_shr_i64(qmax, 1U);
    if (ainv > half_qmax) {
        int64_t excess_ratio = math_div_q16(ainv - half_qmax, half_qmax, MKT_Q16_ONE * INT64_C(4));
        int64_t glt_pen = math_mul_q16(q.half_spread_q16, math_mul_q16(excess_ratio, excess_ratio));
        int64_t signed_pen = (inv_q16 > 0) ? glt_pen : math_sat_neg_i64(glt_pen);
        q.reservation_px_q16 = math_sat_sub_i64(q.reservation_px_q16, signed_pen);
        q.skew_q16           = math_sat_sub_i64(mid_q16, q.reservation_px_q16);
    }

    int64_t bid_spread = math_sat_add_i64(q.half_spread_q16, adv_widen);
    int64_t ask_spread = math_sat_add_i64(q.half_spread_q16, adv_widen);
    uint32_t guard     = (adv_widen > INT64_C(64)) ? MKT_MM_WIDENED : MKT_MM_NORMAL;

    /* Asymmetric toxic-flow shield: pull/widen the side informed flow is attacking */
    if (vpin_pos >= cfg->toxic_vpin_thresh_q16 || hawk_pos > 0) {
        int64_t asym = math_sat_add_i64(adv_widen, flow_sym_shr_i64(q.half_spread_q16, 1U));
        if (flow_imbalance_q16 > INT64_C(6554)) {
            ask_spread = math_sat_add_i64(ask_spread, asym);
            guard      = MKT_MM_TOXIC_PULL;
        } else if (flow_imbalance_q16 < -INT64_C(6554)) {
            bid_spread = math_sat_add_i64(bid_spread, asym);
            guard      = MKT_MM_TOXIC_PULL;
        }
    }

    /* Hard inventory limit skew-away */
    if (inv_q16 >= qmax) {
        bid_spread = math_sat_add_i64(bid_spread, flow_shl_i64(q.half_spread_q16, 2U));
        guard      = MKT_MM_TOXIC_PULL;
    } else if (inv_q16 <= math_sat_neg_i64(qmax)) {
        ask_spread = math_sat_add_i64(ask_spread, flow_shl_i64(q.half_spread_q16, 2U));
        guard      = MKT_MM_TOXIC_PULL;
    }

    q.half_spread_q16 = flow_sym_shr_i64(math_sat_add_i64(bid_spread, ask_spread), 1U);
    q.bid_q16         = math_sat_sub_i64(q.reservation_px_q16, bid_spread);
    q.ask_q16         = math_sat_add_i64(q.reservation_px_q16, ask_spread);
    q.toxic_guard     = guard;
    return q;
}

/* ============================================================================
 * 2. VPIN (Volume-Synchronized Probability of Informed Trading)
 * ============================================================================ */

typedef struct {
    int64_t  bucket_vol_q16;
    int64_t  cur_buy_q16;
    int64_t  cur_sell_q16;
    int64_t  cur_vol_q16;
    int64_t  abs_imb_ring[MKT_VPIN_BUCKETS];
    int64_t  sum_abs_imb_q16;
    int64_t  last_vpin_q16;
    uint32_t head;
    uint32_t filled;
    uint64_t total_buckets;
} mkt_vpin_t;

FLOW_INL void mkt_vpin_init(mkt_vpin_t *v, int64_t bucket_vol_q16) {
    uint32_t i;
    if (!v) return;
    v->bucket_vol_q16  = (bucket_vol_q16 > INT64_C(64)) ? bucket_vol_q16 : MKT_Q16_ONE;
    v->cur_buy_q16     = 0;
    v->cur_sell_q16    = 0;
    v->cur_vol_q16     = 0;
    v->sum_abs_imb_q16 = 0;
    v->last_vpin_q16   = 0;
    v->head            = 0U;
    v->filled          = 0U;
    v->total_buckets   = 0ULL;
    for (i = 0U; i < MKT_VPIN_BUCKETS; ++i) {
        v->abs_imb_ring[i] = 0;
    }
}

FLOW_INL int64_t mkt_vpin_step_ring0(mkt_vpin_t *v, int64_t buy_vol_q16, int64_t sell_vol_q16) {
    if (!v) return 0;
    int64_t b = math_max_i64(buy_vol_q16, 0);
    int64_t s = math_max_i64(sell_vol_q16, 0);
    int64_t tot = math_sat_add_i64(b, s);
    if (tot <= 0) return v->last_vpin_q16;

    int64_t b_frac = math_div_q16(b, tot, MKT_Q16_ONE);
    int64_t s_frac = MKT_Q16_ONE - b_frac;
    int64_t rem    = tot;

    for (uint32_t iter = 0U; iter < MKT_VPIN_BUCKETS && rem > 0; ++iter) {
        int64_t need = math_sat_sub_i64(v->bucket_vol_q16, v->cur_vol_q16);
        if (need <= 0) need = v->bucket_vol_q16;
        int64_t take = math_min_i64(rem, need);
        int64_t tb   = math_mul_q16(take, b_frac);
        int64_t ts   = math_sat_sub_i64(take, tb);
        if (ts < 0) ts = math_mul_q16(take, s_frac);

        v->cur_buy_q16  = math_sat_add_i64(v->cur_buy_q16, tb);
        v->cur_sell_q16 = math_sat_add_i64(v->cur_sell_q16, ts);
        v->cur_vol_q16  = math_sat_add_i64(v->cur_vol_q16, take);
        rem             = math_sat_sub_i64(rem, take);

        if (v->cur_vol_q16 >= v->bucket_vol_q16) {
            int64_t imb = math_abs_i64(math_sat_sub_i64(v->cur_buy_q16, v->cur_sell_q16));
            if (imb > v->bucket_vol_q16) imb = v->bucket_vol_q16;

            uint32_t idx = v->head & (MKT_VPIN_BUCKETS - 1U);
            if (v->filled == MKT_VPIN_BUCKETS) {
                v->sum_abs_imb_q16 = math_sat_sub_i64(v->sum_abs_imb_q16, v->abs_imb_ring[idx]);
            } else {
                v->filled += 1U;
            }
            v->abs_imb_ring[idx] = imb;
            v->sum_abs_imb_q16   = math_sat_add_i64(v->sum_abs_imb_q16, imb);
            v->head              = (v->head + 1U) & (MKT_VPIN_BUCKETS - 1U);
            v->total_buckets += 1ULL;
            v->cur_buy_q16       = 0;
            v->cur_sell_q16      = 0;
            v->cur_vol_q16       = 0;
        }
    }

    if (v->filled == 0U) {
        if (v->cur_vol_q16 <= 0) {
            v->last_vpin_q16 = 0;
        } else {
            int64_t cur_imb = math_abs_i64(math_sat_sub_i64(v->cur_buy_q16, v->cur_sell_q16));
            v->last_vpin_q16 = math_div_q16(cur_imb, v->cur_vol_q16, MKT_Q16_ONE);
        }
    } else {
        flow_i128 den = (flow_i128)v->filled * (flow_i128)v->bucket_vol_q16;
        v->last_vpin_q16 =
            flow_sym_div128_clamped(flow_shl_i128((flow_i128)v->sum_abs_imb_q16, 16U), den, MKT_Q16_ONE);
    }
    return v->last_vpin_q16;
}

/* ============================================================================
 * 3. Kyle's Lambda Price-Impact Estimator
 * ============================================================================ */

typedef struct {
    int64_t  alpha_q16;
    int64_t  cov_dp_q_q16;
    int64_t  var_q_q16;
    int64_t  lambda_q16;
    int64_t  prev_mid_q16;
    uint32_t initialized;
    uint32_t steps;
} mkt_kyle_t;

FLOW_INL void mkt_kyle_init(mkt_kyle_t *k, int64_t alpha_q16, int64_t init_mid_q16) {
    if (!k) return;
    k->alpha_q16    = flow_sel_i64(alpha_q16 <= 0, INT64_C(3277),
                                   flow_sel_i64(alpha_q16 > MKT_Q16_ONE, MKT_Q16_ONE, alpha_q16));
    k->cov_dp_q_q16 = 0;
    k->var_q_q16    = MKT_Q16_ONE;
    k->lambda_q16   = 0;
    k->prev_mid_q16 = init_mid_q16;
    k->initialized  = 1U;
    k->steps        = 0U;
}

FLOW_INL int64_t mkt_kyle_step_ring0(mkt_kyle_t *k, int64_t mid_q16, int64_t signed_vol_q16) {
    if (!k) return 0;
    if (k->initialized == 0U) {
        mkt_kyle_init(k, INT64_C(3277), mid_q16);
        return 0;
    }
    int64_t dp       = math_sat_sub_i64(mid_q16, k->prev_mid_q16);
    k->prev_mid_q16  = mid_q16;

    int64_t cross    = math_mul_q16(dp, signed_vol_q16);
    int64_t q2       = math_mul_q16(signed_vol_q16, signed_vol_q16);
    int64_t one_m_a  = MKT_Q16_ONE - k->alpha_q16;

    k->cov_dp_q_q16  = math_sat_add_i64(math_mul_q16(one_m_a, k->cov_dp_q_q16),
                                        math_mul_q16(k->alpha_q16, cross));
    k->var_q_q16     = math_sat_add_i64(math_mul_q16(one_m_a, k->var_q_q16),
                                        math_mul_q16(k->alpha_q16, q2));
    int64_t eff_var  = math_max_i64(k->var_q_q16, INT64_C(6554));
    int64_t raw_lam  = math_div_q16(k->cov_dp_q_q16, eff_var, FLOW_MAX_Q16);
    k->lambda_q16    = math_max_i64(raw_lam, 0);
    k->steps += 1U;
    return k->lambda_q16;
}

/* ============================================================================
 * 4. Hawkes Self-Exciting Toxic-Flow Intensity Guard
 * ============================================================================ */

typedef struct {
    int64_t  mu_q16;        /* baseline arrival intensity */
    int64_t  alpha_q16;     /* excitation jump per toxic event */
    int64_t  beta_q16;      /* exponential decay rate (alpha < beta) */
    int64_t  crit_q16;      /* critical intensity threshold */
    int64_t  r_q16;         /* residual self-excitation state >= 0 */
    int64_t  intensity_q16; /* mu + R(t) */
    uint32_t regime;        /* 0 = calm, 1 = toxic cluster */
    uint32_t alarm_count;
} mkt_hawkes_t;

FLOW_INL void mkt_hawkes_init(mkt_hawkes_t *h, int64_t mu_q16, int64_t alpha_q16,
                              int64_t beta_q16, int64_t crit_q16) {
    if (!h) return;
    h->mu_q16        = math_max_i64(mu_q16, 0);
    h->alpha_q16     = math_max_i64(alpha_q16, 0);
    h->beta_q16      = math_max_i64(beta_q16, INT64_C(64));
    h->crit_q16      = math_max_i64(crit_q16, h->mu_q16);
    h->r_q16         = 0;
    h->intensity_q16 = h->mu_q16;
    h->regime        = 0U;
    h->alarm_count   = 0U;
}

FLOW_INL int64_t mkt_hawkes_step_ring0(mkt_hawkes_t *h, int64_t dt_q16, bool toxic_event) {
    if (!h) return 0;
    int64_t dt_pos = math_max_i64(dt_q16, 0);
    int64_t neg_bt = math_sat_neg_i64(math_mul_q16(h->beta_q16, dt_pos));
    int64_t decay  = mkt_exp_q16(neg_bt);
    if (decay > MKT_Q16_ONE) decay = MKT_Q16_ONE;
    if (decay < 0) decay = 0;

    int64_t r_next = math_mul_q16(h->r_q16, decay);
    if (toxic_event) {
        r_next = math_sat_add_i64(r_next, h->alpha_q16);
    }
    if (r_next > FLOW_MAX_Q16) r_next = FLOW_MAX_Q16;
    h->r_q16         = r_next;
    h->intensity_q16 = math_sat_add_i64(h->mu_q16, r_next);
    h->regime        = (h->intensity_q16 >= h->crit_q16) ? 1U : 0U;
    if (h->regime != 0U) {
        h->alarm_count += 1U;
    }
    return h->intensity_q16;
}

/* ============================================================================
 * 5. Almgren-Chriss Optimal Execution Trajectory
 * ============================================================================ */

typedef struct {
    uint32_t n_slices;
    uint32_t pad0;
    int64_t  kappa_ac_q16;
    int64_t  total_shares_q16;
    int64_t  rem_q16[MKT_AC_MAX_SLICES + 1U];
    int64_t  trade_slice_q16[MKT_AC_MAX_SLICES];
    int64_t  exp_shortfall_q16;
    int64_t  exec_var_q16;
} mkt_ac_schedule_t;

FLOW_INL void mkt_almgren_chriss_plan_ring0(mkt_ac_schedule_t *out, int64_t total_shares_q16,
                                            uint32_t n_slices, int64_t horizon_q16,
                                            int64_t risk_aversion_q16, int64_t sigma2_q16,
                                            int64_t temp_impact_eta_q16) {
    uint32_t k;
    if (!out) return;
    if (n_slices == 0U) n_slices = 1U;
    if (n_slices > MKT_AC_MAX_SLICES) n_slices = MKT_AC_MAX_SLICES;
    int64_t x0  = math_max_i64(total_shares_q16, 0);
    int64_t T   = math_max_i64(horizon_q16, INT64_C(64));
    int64_t lam = math_max_i64(risk_aversion_q16, 0);
    int64_t s2  = math_max_i64(sigma2_q16, 0);
    int64_t eta = math_max_i64(temp_impact_eta_q16, INT64_C(64));

    out->n_slices         = n_slices;
    out->pad0             = 0U;
    out->total_shares_q16 = x0;

    /* kappa = sqrt(lam * sigma^2 / eta) in Q16.16 */
    flow_i128 num_q32 = (flow_i128)lam * (flow_i128)s2;
    int64_t k2_q16    = flow_sym_div128_clamped(num_q32, (flow_i128)eta, FLOW_MAX_Q16);
    int64_t kappa     = (k2_q16 > 0)
                            ? (int64_t)flow_isqrt_round_u128(flow_shl_i128((flow_i128)k2_q16, 16U))
                            : 0;
    out->kappa_ac_q16 = kappa;

    int64_t kT        = math_mul_q16(kappa, T);
    out->rem_q16[0]   = x0;
    out->rem_q16[n_slices] = 0;

    if (kT <= INT64_C(1311)) { /* <= 0.02: TWAP linear limit */
        for (k = 1U; k < n_slices; ++k) {
            flow_i128 num = (flow_i128)x0 * (flow_i128)(n_slices - k);
            out->rem_q16[k] = flow_sym_div128_clamped(num, (flow_i128)n_slices, x0);
        }
    } else {
        /* Overflow-free hyperbolic trajectory:
         * sinh(kappa*(T - t_k)) / sinh(kappa*T)
         *   = exp(-kappa*t_k) * (1 - exp(-2*kappa*(T - t_k))) / (1 - exp(-2*kappa*T)) */
        int64_t two_kT = math_sat_neg_i64(flow_shl_i64(kT, 1U));
        int64_t denom  = math_sat_sub_i64(MKT_Q16_ONE, mkt_exp_q16(two_kT));
        if (denom < INT64_C(64)) denom = INT64_C(64);
        for (k = 1U; k < n_slices; ++k) {
            int64_t tk    = flow_sym_div128_clamped((flow_i128)T * (flow_i128)k, (flow_i128)n_slices, T);
            int64_t trem  = math_sat_sub_i64(T, tk);
            int64_t k_tk  = math_mul_q16(kappa, tk);
            int64_t k_tr  = math_mul_q16(kappa, trem);
            int64_t e1    = mkt_exp_q16(math_sat_neg_i64(k_tk));
            int64_t e2    = mkt_exp_q16(math_sat_neg_i64(flow_shl_i64(k_tr, 1U)));
            int64_t numer = math_mul_q16(e1, math_sat_sub_i64(MKT_Q16_ONE, e2));
            int64_t frac  = math_div_q16(numer, denom, MKT_Q16_ONE);
            if (frac < 0) frac = 0;
            if (frac > out->rem_q16[k - 1U] && x0 > 0) {
                /* enforce monotone non-increasing remaining inventory */
            }
            int64_t rk = math_mul_q16(x0, frac);
            if (rk > out->rem_q16[k - 1U]) rk = out->rem_q16[k - 1U];
            out->rem_q16[k] = rk;
        }
    }

    int64_t dt_slice = flow_sym_div128_clamped((flow_i128)T, (flow_i128)n_slices, T);
    if (dt_slice <= 0) dt_slice = 1;
    int64_t sf = 0;
    int64_t vr = 0;
    for (k = 0U; k < n_slices; ++k) {
        int64_t tr = math_sat_sub_i64(out->rem_q16[k], out->rem_q16[k + 1U]);
        out->trade_slice_q16[k] = tr;
        int64_t rate = math_div_q16(tr, dt_slice, FLOW_MAX_Q16);
        sf = math_sat_add_i64(sf, math_mul_q16(eta, math_mul_q16(tr, rate)));
        int64_t rk = out->rem_q16[k];
        int64_t r2 = math_mul_q16(rk, rk);
        vr = math_sat_add_i64(vr, math_mul_q16(math_mul_q16(s2, dt_slice), r2));
    }
    out->exp_shortfall_q16 = sf;
    out->exec_var_q16      = vr;
}

#ifdef __cplusplus
}
#endif

#endif /* MKT_MICRO_RING0_H */
