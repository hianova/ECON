#ifndef MKT_SURFACE_RING0_H
#define MKT_SURFACE_RING0_H

/* ============================================================================
 * MKT v4.0.0 — Pure-GPR Arbitrage-Free SVI Surface, SDD-Kelly & "MKTT" Codec
 * ============================================================================
 * 100% freestanding Pure-GPR compatible with C17 & C++20:
 *   1. Discrete SVI / total variance surface with vertical, butterfly & calendar
 *      no-arbitrage repair + Pure-GPR A&S 26.2.17 Black-Scholes normalized call
 *   2. Multi-Asset PSD Covariance Certification (via FLOW flow_cholesky_sdd_floor_i64)
 *      + Fractional DRO-Kelly portfolio sizer
 *   3. Canonical "MKTT" Binary Market Event Wire Codec + FNV-1a-64 integrity
 *
 * Invariants: Zero FPU/SIMD, Zero udiv/sdiv, Zero libc, Zero heap, Zero UB.
 * ============================================================================ */

#include "mkt_amm_ring0.h"
#include "flow_cholesky_sdd.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MKT_SURF_MAX_T      8U
#define MKT_SURF_MAX_K      17U
#define MKT_PORT_MAX_N      8U

#define MKT_TAPE_MAGIC      UINT32_C(0x54544B4D) /* "MKTT" LE */
#define MKT_TAPE_VERSION    UINT16_C(1)
#define MKT_TAPE_FLAG_CRLF  UINT16_C(1)
#define MKT_TAPE_HDR_SIZE   32U
#define MKT_TAPE_MAX_TERMS  2048U

/* Q24 constants for A&S 26.2.17 Normal CDF */
#define MKT_AS_P_Q24        INT64_C(3886307)  /* round(0.2316419 * 2^24) */
#define MKT_AS_INV_S2PI_Q24 INT64_C(6693142)  /* round(0.39894228 * 2^24) */
#define MKT_AS_B1_Q24       INT64_C(5358335)  /* round(0.319381530 * 2^24) */
#define MKT_AS_B2_Q24       INT64_C(-5981929) /* round(-0.356563782 * 2^24) */
#define MKT_AS_B3_Q24       INT64_C(29888029) /* round(1.781477937 * 2^24) */
#define MKT_AS_B4_Q24       INT64_C(-30554364)/* round(-1.821255978 * 2^24) */
#define MKT_AS_B5_Q24       INT64_C(22317408) /* round(1.330274429 * 2^24) */

/* Shared abs/min/max arithmetic provided by MATH math_polytope_ring0.h */

/* ============================================================================
 * 1. Pure-GPR Normal CDF, Black-Scholes Call & SVI Variance Surface Repair
 * ============================================================================ */

FLOW_INL int64_t mkt_norm_cdf_q16(int64_t x_q16) {
    if (x_q16 >= INT64_C(6) * MKT_Q16_ONE) return MKT_Q16_ONE;
    if (x_q16 <= -INT64_C(6) * MKT_Q16_ONE) return 0;

    bool neg   = (x_q16 < 0);
    int64_t ax = math_abs_i64(x_q16);
    int64_t ax_q24 = flow_shl_i64(ax, 8U);

    /* t = 1 / (1 + p * |x|) in Q24 */
    int64_t p_ax = mkt__mul_q24(MKT_AS_P_Q24, ax_q24);
    int64_t t_q24 = flow_sym_div128_clamped(flow_shl_i128((flow_i128)MKT_Q24_ONE, 24U),
                                            (flow_i128)(MKT_Q24_ONE + p_ax), MKT_Q24_ONE);

    /* poly(t) = t * (b1 + t * (b2 + t * (b3 + t * (b4 + t * b5)))) */
    int64_t poly = MKT_AS_B5_Q24;
    poly = MKT_AS_B4_Q24 + mkt__mul_q24(t_q24, poly);
    poly = MKT_AS_B3_Q24 + mkt__mul_q24(t_q24, poly);
    poly = MKT_AS_B2_Q24 + mkt__mul_q24(t_q24, poly);
    poly = MKT_AS_B1_Q24 + mkt__mul_q24(t_q24, poly);
    poly = mkt__mul_q24(t_q24, poly);

    /* phi(|x|) = (1/sqrt(2pi)) * exp(-0.5 * x^2) */
    int64_t neg_half_x2_q16 = math_sat_neg_i64(flow_sym_shr_i64(math_mul_q16(ax, ax), 1U));
    int64_t e_q16           = mkt_exp_q16(neg_half_x2_q16);
    int64_t e_q24           = flow_shl_i64(e_q16, 8U);
    int64_t pdf_q24         = mkt__mul_q24(MKT_AS_INV_S2PI_Q24, e_q24);

    int64_t tail_q24 = mkt__mul_q24(pdf_q24, poly);
    int64_t tail_q16 = flow_sym_shr_i64(tail_q24, 8U);
    if (tail_q16 < 0) tail_q16 = 0;
    if (tail_q16 > MKT_Q16_ONE) tail_q16 = MKT_Q16_ONE;

    int64_t cdf = neg ? tail_q16 : (MKT_Q16_ONE - tail_q16);
    return math_max_i64(0, math_min_i64(MKT_Q16_ONE, cdf));
}

/* Normalized Black-Scholes Call price C(F=1, K=exp(k), w=sigma^2*T) in Q16.16 */
FLOW_INL int64_t mkt_bs_norm_call_q16(int64_t k_q16, int64_t w_q16) {
    int64_t strike = mkt_exp_q16(k_q16);
    int64_t intr   = (MKT_Q16_ONE > strike) ? (MKT_Q16_ONE - strike) : 0;
    if (w_q16 <= INT64_C(4)) return intr;

    /* sqrt(w) in Q16.16 = isqrt(w_q16 << 16) */
    int64_t s_q16 = (int64_t)flow_isqrt_round_u128(flow_shl_i128((flow_i128)w_q16, 16U));
    if (s_q16 <= INT64_C(4)) return intr;

    int64_t neg_k_over_s = math_div_q16(math_sat_neg_i64(k_q16), s_q16, INT64_C(16) * MKT_Q16_ONE);
    int64_t half_s       = flow_sym_shr_i64(s_q16, 1U);
    int64_t d1           = math_sat_add_i64(neg_k_over_s, half_s);
    int64_t d2           = math_sat_sub_i64(d1, s_q16);

    int64_t nd1 = mkt_norm_cdf_q16(d1);
    int64_t nd2 = mkt_norm_cdf_q16(d2);
    int64_t px  = math_sat_sub_i64(nd1, math_mul_q16(strike, nd2));
    if (px < intr) px = intr;
    if (px > MKT_Q16_ONE) px = MKT_Q16_ONE;
    return px;
}

/* Invert monotone normalized BS Call price -> total variance w in Q16.16 (Pure-GPR bisection) */
FLOW_INL int64_t mkt_bs_inv_w_ring0(int64_t k_q16, int64_t target_c_q16, int64_t w_lo_q16,
                                    int64_t w_hi_q16) {
    int64_t lo = math_max_i64(w_lo_q16, INT64_C(32));
    int64_t hi = math_max_i64(w_hi_q16, lo + INT64_C(64));
    for (uint32_t it = 0U; it < 24U; ++it) {
        int64_t mid = flow_sym_shr_i64(math_sat_add_i64(lo, hi), 1U);
        int64_t c   = mkt_bs_norm_call_q16(k_q16, mid);
        if (c < target_c_q16) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return hi;
}

typedef struct {
    int64_t a_q16;
    int64_t b_q16;
    int64_t rho_q16;
    int64_t m_q16;
    int64_t sigma_q16;
} mkt_svi_params_t;

FLOW_INL int64_t mkt_svi_eval_q16(const mkt_svi_params_t *p, int64_t k_q16) {
    if (!p) return 0;
    int64_t dk  = math_sat_sub_i64(k_q16, p->m_q16);
    flow_i128 r2 = (flow_i128)dk * (flow_i128)dk + (flow_i128)p->sigma_q16 * (flow_i128)p->sigma_q16;
    int64_t rt  = (int64_t)flow_isqrt_round_u128((flow_u128)r2);
    int64_t term = math_sat_add_i64(math_mul_q16(p->rho_q16, dk), rt);
    int64_t w    = math_sat_add_i64(p->a_q16, math_mul_q16(p->b_q16, term));
    return math_max_i64(w, INT64_C(64));
}

typedef struct {
    uint32_t n_t;
    uint32_t n_k;
    int64_t  t_q16[MKT_SURF_MAX_T];
    int64_t  k_q16[MKT_SURF_MAX_K];
    int64_t  w_q16[MKT_SURF_MAX_T][MKT_SURF_MAX_K];
} mkt_var_surface_t;

typedef struct {
    uint32_t init_pos_viol;
    uint32_t init_cal_viol;
    uint32_t init_vert_viol;
    uint32_t init_bfly_viol;
    uint32_t final_pos_viol;
    uint32_t final_cal_viol;
    uint32_t final_vert_viol;
    uint32_t final_bfly_viol;
    int64_t  max_l1_repair_q16;
    uint32_t iters;
    bool     arb_free;
} mkt_surface_cert_t;

FLOW_INL void mkt__surface_count_arb(const mkt_var_surface_t *surf, uint32_t *pos_v,
                                     uint32_t *cal_v, uint32_t *vert_v, uint32_t *bfly_v) {
    uint32_t pv = 0U, cv = 0U, vv = 0U, bv = 0U;
    uint32_t m, j;
    uint32_t nt = (surf->n_t > MKT_SURF_MAX_T) ? MKT_SURF_MAX_T : surf->n_t;
    uint32_t nk = (surf->n_k > MKT_SURF_MAX_K) ? MKT_SURF_MAX_K : surf->n_k;

    int64_t strikes[MKT_SURF_MAX_K];
    int64_t c[MKT_SURF_MAX_T][MKT_SURF_MAX_K];
    for (j = 0U; j < nk; ++j) {
        strikes[j] = mkt_exp_q16(surf->k_q16[j]);
    }
    for (m = 0U; m < nt; ++m) {
        for (j = 0U; j < nk; ++j) {
            if (surf->w_q16[m][j] <= INT64_C(32)) pv += 1U;
            c[m][j] = mkt_bs_norm_call_q16(surf->k_q16[j], surf->w_q16[m][j]);
        }
    }
    for (m = 1U; m < nt; ++m) {
        for (j = 0U; j < nk; ++j) {
            if (surf->w_q16[m][j] < surf->w_q16[m - 1U][j]) cv += 1U;
        }
    }
    for (m = 0U; m < nt; ++m) {
        for (j = 1U; j < nk; ++j) {
            int64_t dk = math_sat_sub_i64(strikes[j], strikes[j - 1U]);
            int64_t dc = math_sat_sub_i64(c[m][j - 1U], c[m][j]);
            if (dc < 0 || dc > dk) vv += 1U;
        }
        for (j = 1U; j + 1U < nk; ++j) {
            int64_t dk_l = math_sat_sub_i64(strikes[j], strikes[j - 1U]);
            int64_t dk_r = math_sat_sub_i64(strikes[j + 1U], strikes[j]);
            if (dk_l <= 0 || dk_r <= 0) continue;
            flow_i128 lhs = (flow_i128)(c[m][j - 1U] - c[m][j]) * (flow_i128)dk_r;
            flow_i128 rhs = (flow_i128)(c[m][j] - c[m][j + 1U]) * (flow_i128)dk_l;
            if (lhs < rhs) bv += 1U;
        }
    }
    *pos_v  = pv;
    *cal_v  = cv;
    *vert_v = vv;
    *bfly_v = bv;
}

/* PAVA isotonic regression in-place: enforces s[0] <= s[1] <= ... <= s[len-1] weighted by dk */
FLOW_INL void mkt__pava_nondecreasing_q16(int64_t *s, const int64_t *wt, uint32_t len) {
    int64_t val[MKT_SURF_MAX_K];
    int64_t wsum[MKT_SURF_MAX_K];
    uint32_t cnt[MKT_SURF_MAX_K];
    uint32_t nb = 0U;
    for (uint32_t i = 0U; i < len && i < MKT_SURF_MAX_K; ++i) {
        val[nb]  = s[i];
        wsum[nb] = (wt[i] > 0) ? wt[i] : 1;
        cnt[nb]  = 1U;
        nb += 1U;
        while (nb >= 2U && val[nb - 2U] > val[nb - 1U]) {
            int64_t w1  = wsum[nb - 2U];
            int64_t w2  = wsum[nb - 1U];
            int64_t wt_tot = math_sat_add_i64(w1, w2);
            flow_i128 num = (flow_i128)val[nb - 2U] * (flow_i128)w1 +
                            (flow_i128)val[nb - 1U] * (flow_i128)w2;
            val[nb - 2U]  = flow_sym_div128_clamped(num, (flow_i128)wt_tot, FLOW_MAX_Q16);
            wsum[nb - 2U] = wt_tot;
            cnt[nb - 2U] += cnt[nb - 1U];
            nb -= 1U;
        }
    }
    uint32_t pos = 0U;
    for (uint32_t b = 0U; b < nb; ++b) {
        for (uint32_t r = 0U; r < cnt[b] && pos < len; ++r) {
            s[pos++] = val[b];
        }
    }
}

/* Repair perturbed variance surface to zero positivity, calendar, vertical, and butterfly arb */
FLOW_INL mkt_surface_cert_t mkt_surface_audit_and_repair_ring0(mkt_var_surface_t *surf) {
    mkt_surface_cert_t cert = {0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0, 0U, false};
    if (!surf || surf->n_t == 0U || surf->n_k < 3U) return cert;

    uint32_t nt = (surf->n_t > MKT_SURF_MAX_T) ? MKT_SURF_MAX_T : surf->n_t;
    uint32_t nk = (surf->n_k > MKT_SURF_MAX_K) ? MKT_SURF_MAX_K : surf->n_k;
    surf->n_t   = nt;
    surf->n_k   = nk;

    mkt__surface_count_arb(surf, &cert.init_pos_viol, &cert.init_cal_viol,
                           &cert.init_vert_viol, &cert.init_bfly_viol);
    if (cert.init_pos_viol == 0U && cert.init_cal_viol == 0U &&
        cert.init_vert_viol == 0U && cert.init_bfly_viol == 0U) {
        cert.arb_free = true;
        return cert;
    }

    int64_t orig_w[MKT_SURF_MAX_T][MKT_SURF_MAX_K];
    int64_t strikes[MKT_SURF_MAX_K];
    int64_t dk_arr[MKT_SURF_MAX_K];
    int64_t c[MKT_SURF_MAX_T][MKT_SURF_MAX_K];
    int64_t c_min[MKT_SURF_MAX_K];
    uint32_t m, j;

    for (j = 0U; j < nk; ++j) {
        strikes[j] = mkt_exp_q16(surf->k_q16[j]);
        int64_t intr = (MKT_Q16_ONE > strikes[j]) ? (MKT_Q16_ONE - strikes[j]) : 0;
        c_min[j]   = math_sat_add_i64(intr, INT64_C(4));
        if (j > 0U) {
            int64_t dk = math_sat_sub_i64(strikes[j], strikes[j - 1U]);
            dk_arr[j - 1U] = (dk > 0) ? dk : 1;
        }
    }
    for (m = 0U; m < nt; ++m) {
        for (j = 0U; j < nk; ++j) {
            orig_w[m][j] = surf->w_q16[m][j];
            int64_t w    = math_max_i64(surf->w_q16[m][j], INT64_C(128));
            if (m > 0U && w < surf->w_q16[m - 1U][j]) {
                w = surf->w_q16[m - 1U][j];
            }
            surf->w_q16[m][j] = w;
            c[m][j]           = mkt_bs_norm_call_q16(surf->k_q16[j], w);
        }
    }

    /* Stage 1: Exact per-slice PAVA slope projection -> guaranteed vertical + butterfly arb-free */
    for (m = 0U; m < nt; ++m) {
        int64_t slopes[MKT_SURF_MAX_K];
        for (j = 0U; j + 1U < nk; ++j) {
            int64_t s = math_div_q16(math_sat_sub_i64(c[m][j + 1U], c[m][j]), dk_arr[j],
                                     MKT_Q16_ONE);
            if (s < -MKT_Q16_ONE + INT64_C(256)) s = -MKT_Q16_ONE + INT64_C(256);
            if (s > -INT64_C(64)) s = -INT64_C(64);
            slopes[j] = s;
        }
        mkt__pava_nondecreasing_q16(slopes, dk_arr, nk - 1U);
        /* Blend 1/64 with strictly convex monotone reference slope -> guaranteed (-1, 0) & strict gap */
        for (j = 0U; j + 1U < nk; ++j) {
            int64_t num_ref = (flow_i128)j * (flow_i128)INT64_C(60293); /* 0.92 * Q16 */
            int64_t s_ref   = math_sat_add_i64(
                INT64_C(-62915), /* -0.96 * Q16 */
                flow_sym_div128_clamped(num_ref, (flow_i128)((nk > 2U) ? (nk - 2U) : 1U),
                                        INT64_C(60293)));
            flow_i128 blend = (flow_i128)slopes[j] * (flow_i128)63 + (flow_i128)s_ref;
            slopes[j]       = flow_sym_shr_i128(blend, 6U);
        }

        /* Reconstruct c[m][j] cleanly inside [c_min, 1] without per-point clamping */
        int64_t rel[MKT_SURF_MAX_K];
        rel[0] = 0;
        for (j = 0U; j + 1U < nk; ++j) {
            rel[j + 1U] = math_sat_add_i64(rel[j], math_mul_q16(slopes[j], dk_arr[j]));
        }
        flow_i128 sum_diff = 0;
        for (j = 0U; j < nk; ++j) {
            sum_diff += (flow_i128)math_sat_sub_i64(c[m][j], rel[j]);
        }
        int64_t c0 = flow_sym_div128_clamped(sum_diff, (flow_i128)nk, MKT_Q16_ONE);
        int64_t c0_lo = c_min[0];
        for (j = 0U; j < nk; ++j) {
            int64_t need_c0 = math_sat_sub_i64(c_min[j], rel[j]);
            if (need_c0 > c0_lo) c0_lo = need_c0;
        }
        if (c0 < c0_lo) c0 = c0_lo;
        if (c0 > MKT_Q16_ONE - INT64_C(16)) {
            int64_t c0_cap    = MKT_Q16_ONE - INT64_C(16);
            int64_t max_scale = MKT_Q16_ONE;
            for (j = 1U; j < nk; ++j) {
                int64_t denom_r = math_sat_neg_i64(rel[j]);
                if (denom_r > 0) {
                    int64_t num_r = math_sat_sub_i64(c0_cap, c_min[j]);
                    if (num_r < 0) num_r = 0;
                    int64_t sc = math_div_q16(num_r, denom_r, MKT_Q16_ONE);
                    if (sc < max_scale) max_scale = sc;
                }
            }
            rel[0] = 0;
            for (j = 0U; j + 1U < nk; ++j) {
                slopes[j]   = math_mul_q16(slopes[j], max_scale);
                rel[j + 1U] = math_sat_add_i64(rel[j], math_mul_q16(slopes[j], dk_arr[j]));
            }
            c0 = c0_cap;
        }
        for (j = 0U; j < nk; ++j) {
            c[m][j] = math_sat_add_i64(c0, rel[j]);
        }
    }

    /* Stage 2: Pointwise max across maturities preserves convexity & vertical monotonicity */
    for (m = 1U; m < nt; ++m) {
        for (j = 0U; j < nk; ++j) {
            if (c[m][j] < c[m - 1U][j]) {
                c[m][j] = c[m - 1U][j];
            }
        }
    }
    cert.iters = 1U;

    /* Stage 3: Invert repaired call prices back to total variance w_q16 */
    for (m = 0U; m < nt; ++m) {
        for (j = 0U; j < nk; ++j) {
            int64_t w_rep = mkt_bs_inv_w_ring0(surf->k_q16[j], c[m][j], INT64_C(64),
                                               INT64_C(4) * MKT_Q16_ONE);
            if (m > 0U && w_rep < surf->w_q16[m - 1U][j]) {
                w_rep = surf->w_q16[m - 1U][j];
            }
            surf->w_q16[m][j] = w_rep;
            int64_t l1 = math_abs_i64(math_sat_sub_i64(w_rep, orig_w[m][j]));
            if (l1 > cert.max_l1_repair_q16) cert.max_l1_repair_q16 = l1;
        }
    }

    mkt__surface_count_arb(surf, &cert.final_pos_viol, &cert.final_cal_viol,
                           &cert.final_vert_viol, &cert.final_bfly_viol);
    cert.arb_free = (cert.final_pos_viol == 0U && cert.final_cal_viol == 0U &&
                     cert.final_vert_viol == 0U && cert.final_bfly_viol == 0U);
    return cert;
}

/* ============================================================================
 * 2. Multi-Asset SDD-Certified Covariance + Fractional DRO-Kelly Sizer
 * ============================================================================ */

typedef struct {
    int64_t  weights_q16[MKT_PORT_MAX_N];
    int64_t  mu_psd_q16;
    int64_t  ridge_used_q16;
    int64_t  gross_lev_q16;
    int64_t  port_var_q16;
    uint32_t sdd_certified;
    uint32_t ridge_iters;
} mkt_portfolio_cert_t;

FLOW_INL bool mkt__cholesky_q16_factor(uint32_t n, const int64_t *a_q32, int64_t *l_q16) {
    if (!a_q32 || !l_q16) return false;
    if (n == 0U) return false;
    if (n > MKT_PORT_MAX_N) return false;
    size_t nn = (size_t)n;
    size_t i, j, k;
    for (i = 0U; i < nn * nn; ++i) l_q16[i] = 0;

    for (i = 0U; i < nn; ++i) {
        for (j = 0U; j <= i; ++j) {
            flow_i128 dot = 0;
            for (k = 0U; k < j; ++k) {
                dot += (flow_i128)l_q16[i * nn + k] * (flow_i128)l_q16[j * nn + k];
            }
            flow_i128 rem = (flow_i128)a_q32[i * nn + j] - dot;
            if (i == j) {
                if (rem <= (flow_i128)0) return false;
                uint64_t diag = flow_isqrt_round_u128((flow_u128)rem);
                if (diag == 0ULL || diag > (uint64_t)FLOW_MAX_Q16) return false;
                l_q16[i * nn + j] = (int64_t)diag;
            } else {
                int64_t ljj = l_q16[j * nn + j];
                if (ljj <= 0) return false;
                l_q16[i * nn + j] = flow_sym_div128_clamped(rem, (flow_i128)ljj, FLOW_MAX_Q16);
            }
        }
    }
    return true;
}

FLOW_INL mkt_portfolio_cert_t mkt_portfolio_sdd_kelly_ring0(uint32_t n, const int64_t *cov_q16,
                                                            const int64_t *mu_q16,
                                                            int64_t conformal_rad_q16,
                                                            int64_t kelly_frac_q16,
                                                            int64_t max_lev_q16) {
    mkt_portfolio_cert_t cert;
    size_t i, j;
    for (i = 0U; i < MKT_PORT_MAX_N; ++i) cert.weights_q16[i] = 0;
    cert.mu_psd_q16     = 0;
    cert.ridge_used_q16 = 0;
    cert.gross_lev_q16  = 0;
    cert.port_var_q16   = 0;
    cert.sdd_certified  = 0U;
    cert.ridge_iters    = 0U;

    if (!cov_q16 || !mu_q16) return cert;
    if (n == 0U) return cert;
    if (n > MKT_PORT_MAX_N) return cert;

    size_t nn = (size_t)n;

    /* Scale Q16.16 covariance to Q32.32 so L * L^T (L in Q16.16) matches FLOW's Cholesky-SDD */
    int64_t a_q32[MKT_PORT_MAX_N * MKT_PORT_MAX_N];
    int64_t l_q16[MKT_PORT_MAX_N * MKT_PORT_MAX_N];
    for (i = 0U; i < nn; ++i) {
        for (j = 0U; j < nn; ++j) {
            int64_t sym = flow_sym_shr_i64(
                math_sat_add_i64(cov_q16[i * nn + j], cov_q16[j * nn + i]), 1U);
            a_q32[i * nn + j] = flow_shl_i64(sym, 16U);
        }
    }

    int64_t ridge_q16 = math_max_i64(math_mul_q16(conformal_rad_q16, conformal_rad_q16),
                                          INT64_C(256));
    int64_t mu_psd_q32 = 0;
    bool ok = false;
    for (uint32_t it = 0U; it < 16U; ++it) {
        int64_t cand_q32[MKT_PORT_MAX_N * MKT_PORT_MAX_N];
        int64_t fact_q32[MKT_PORT_MAX_N * MKT_PORT_MAX_N];
        int64_t l_cert_q16[MKT_PORT_MAX_N * MKT_PORT_MAX_N];
        /* Split ridge: slack_q16 absorbs Q16.16 Cholesky truncation so SDD floor is strictly > 0 */
        int64_t slack_q16 = math_max_i64(flow_sym_shr_i64(ridge_q16, 2U), INT64_C(64));
        int64_t eff_r_q16 = math_sat_add_i64(ridge_q16, slack_q16);
        int64_t r_cert_q32 = flow_shl_i64(eff_r_q16, 16U);
        int64_t r_fact_q32 = flow_shl_i64(ridge_q16, 16U);
        for (i = 0U; i < nn * nn; ++i) {
            cand_q32[i] = a_q32[i];
            fact_q32[i] = a_q32[i];
        }
        for (i = 0U; i < nn; ++i) {
            cand_q32[i * nn + i] = math_sat_add_i64(cand_q32[i * nn + i], r_cert_q32);
            fact_q32[i * nn + i] = math_sat_add_i64(fact_q32[i * nn + i], r_fact_q32);
        }
        if (mkt__cholesky_q16_factor(n, fact_q32, l_cert_q16) &&
            mkt__cholesky_q16_factor(n, cand_q32, l_q16)) {
            int64_t mu_out = 0;
            if (flow_cholesky_sdd_floor_i64((int)n, (int)n, cand_q32, l_cert_q16, &mu_out) == 0 &&
                mu_out >= 0) {
                mu_psd_q32 = mu_out;
                ridge_q16  = eff_r_q16;
                ok         = true;
                cert.ridge_iters = it + 1U;
                break;
            }
        }
        ridge_q16 = math_sat_add_i64(flow_shl_i64(ridge_q16, 1U), INT64_C(512));
        cert.ridge_iters = it + 1U;
    }

    cert.ridge_used_q16 = ridge_q16;
    cert.mu_psd_q16     = flow_sym_shr_i64(mu_psd_q32, 16U);
    if (!ok) return cert;
    cert.sdd_certified = 1U;

    /* DRO return shrinkage: mu_eff = sign(mu) * max(0, |mu| - 0.25 * conformal_rad) */
    int64_t rad_pen = flow_sym_shr_i64(math_max_i64(conformal_rad_q16, 0), 2U);
    int64_t mu_eff[MKT_PORT_MAX_N];
    for (i = 0U; i < nn; ++i) {
        int64_t am = math_abs_i64(mu_q16[i]);
        int64_t sh = (am > rad_pen) ? (am - rad_pen) : 0;
        mu_eff[i]  = (mu_q16[i] < 0) ? math_sat_neg_i64(sh) : sh;
    }

    /* Solve L * y = mu_eff (forward substitution) */
    int64_t y[MKT_PORT_MAX_N];
    for (i = 0U; i < nn; ++i) {
        flow_i128 acc = flow_shl_i128((flow_i128)mu_eff[i], 16U);
        for (j = 0U; j < i; ++j) {
            acc -= (flow_i128)l_q16[i * nn + j] * (flow_i128)y[j];
        }
        int64_t lii = math_max_i64(l_q16[i * nn + i], INT64_C(64));
        y[i] = flow_sym_div128_clamped(acc, (flow_i128)lii, FLOW_MAX_Q16);
    }

    /* Solve L^T * w = y (back substitution) */
    int64_t w_raw[MKT_PORT_MAX_N];
    for (i = nn; i > 0U; --i) {
        size_t row = i - 1U;
        flow_i128 acc = flow_shl_i128((flow_i128)y[row], 16U);
        for (j = row + 1U; j < nn; ++j) {
            acc -= (flow_i128)l_q16[j * nn + row] * (flow_i128)w_raw[j];
        }
        int64_t lrr = math_max_i64(l_q16[row * nn + row], INT64_C(64));
        w_raw[row] = flow_sym_div128_clamped(acc, (flow_i128)lrr, FLOW_MAX_Q16);
    }

    /* Fractional Kelly scaling + gross leverage cap */
    int64_t gross = 0;
    for (i = 0U; i < nn; ++i) {
        int64_t wi = math_mul_q16(w_raw[i], kelly_frac_q16);
        cert.weights_q16[i] = wi;
        gross = math_sat_add_i64(gross, math_abs_i64(wi));
    }
    int64_t cap = math_max_i64(max_lev_q16, INT64_C(64));
    if (gross > cap && gross > 0) {
        int64_t scale = math_div_q16(cap, gross, MKT_Q16_ONE);
        int64_t g2    = 0;
        for (i = 0U; i < nn; ++i) {
            cert.weights_q16[i] = math_mul_q16(cert.weights_q16[i], scale);
            g2 = math_sat_add_i64(g2, math_abs_i64(cert.weights_q16[i]));
        }
        gross = g2;
    }
    cert.gross_lev_q16 = gross;

    flow_i128 pvar_q32 = 0;
    for (i = 0U; i < nn; ++i) {
        for (j = 0U; j < nn; ++j) {
            int64_t wij = math_mul_q16(cert.weights_q16[i], cert.weights_q16[j]);
            pvar_q32 += (flow_i128)wij * (flow_i128)cov_q16[i * nn + j];
        }
    }
    cert.port_var_q16 = flow_sym_shr_i128(pvar_q32, 16U);
    return cert;
}

/* ============================================================================
 * 3. Canonical "MKTT" Binary Market Event Wire Codec & FNV-1a-64 Integrity
 * ============================================================================ */

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t n_events;
    uint32_t n_terms;
    uint32_t term_blob_bytes;
    uint32_t reserved;
} mkt_tape_hdr_t;

typedef struct {
    uint32_t prob_time_micro;
    uint32_t prob_mkt_micro;
    int64_t  prob_time_q16;
    int64_t  prob_mkt_q16;
    uint32_t outcome;
    uint32_t term_a;
    uint32_t term_b;
} mkt_tape_event_t;

FLOW_INL uint64_t mkt_fnv1a64_ring0(const uint8_t *data, size_t len) {
    uint64_t h = UINT64_C(0xCBF29CE484222325);
    if (!data) return h;
    for (size_t i = 0U; i < len; ++i) {
        h ^= (uint64_t)data[i];
        h *= UINT64_C(0x100000001B3);
    }
    return h;
}

FLOW_FORCE_INL void mkt__store_le32(uint8_t p[4], uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8U) & 0xFFU);
    p[2] = (uint8_t)((v >> 16U) & 0xFFU);
    p[3] = (uint8_t)((v >> 24U) & 0xFFU);
}

FLOW_FORCE_INL uint32_t mkt__load_le32(const uint8_t p[4]) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8U) | ((uint32_t)p[2] << 16U) |
           ((uint32_t)p[3] << 24U);
}

FLOW_INL void mkt_tape_encode_hdr_ring0(uint8_t buf[MKT_TAPE_HDR_SIZE], const mkt_tape_hdr_t *h) {
    if (!buf || !h) return;
    mkt__store_le32(&buf[0], h->magic);
    mkt__store_le32(&buf[4], ((uint32_t)h->version) | ((uint32_t)h->flags << 16U));
    mkt__store_le32(&buf[8], h->n_events);
    mkt__store_le32(&buf[12], h->n_terms);
    mkt__store_le32(&buf[16], h->term_blob_bytes);
    mkt__store_le32(&buf[20], h->reserved);
    flow_store_le64(&buf[24], UINT64_C(0));
}

FLOW_INL bool mkt_tape_decode_hdr_ring0(const uint8_t buf[MKT_TAPE_HDR_SIZE], mkt_tape_hdr_t *h) {
    if (!buf || !h) return false;
    uint32_t magic = mkt__load_le32(&buf[0]);
    uint32_t vf    = mkt__load_le32(&buf[4]);
    h->magic           = magic;
    h->version         = (uint16_t)(vf & 0xFFFFU);
    h->flags           = (uint16_t)(vf >> 16U);
    h->n_events        = mkt__load_le32(&buf[8]);
    h->n_terms         = mkt__load_le32(&buf[12]);
    h->term_blob_bytes = mkt__load_le32(&buf[16]);
    h->reserved        = mkt__load_le32(&buf[20]);
    return (magic == MKT_TAPE_MAGIC && h->version == MKT_TAPE_VERSION &&
            h->n_terms <= MKT_TAPE_MAX_TERMS);
}

FLOW_FORCE_INL uint64_t mkt_tape_pack_event_ring0(uint32_t prob_time_micro, uint32_t prob_mkt_micro,
                                                  uint32_t outcome, uint32_t term_a,
                                                  uint32_t term_b) {
    uint64_t pt = (uint64_t)(prob_time_micro & UINT32_C(0xFFFFF));
    uint64_t pm = (uint64_t)(prob_mkt_micro & UINT32_C(0xFFFFF));
    uint64_t y  = (uint64_t)(outcome & 1U);
    uint64_t ta = (uint64_t)(term_a & UINT32_C(0x7FF));
    uint64_t tb = (uint64_t)(term_b & UINT32_C(0x7FF));
    return pt | (pm << 20U) | (y << 40U) | (ta << 41U) | (tb << 52U) | (UINT64_C(1) << 63U);
}

FLOW_INL void mkt_tape_unpack_event_ring0(uint64_t word, mkt_tape_event_t *ev) {
    if (!ev) return;
    ev->prob_time_micro = (uint32_t)(word & UINT64_C(0xFFFFF));
    ev->prob_mkt_micro  = (uint32_t)((word >> 20U) & UINT64_C(0xFFFFF));
    ev->outcome         = (uint32_t)((word >> 40U) & UINT64_C(1));
    ev->term_a          = (uint32_t)((word >> 41U) & UINT64_C(0x7FF));
    ev->term_b          = (uint32_t)((word >> 52U) & UINT64_C(0x7FF));
    ev->prob_time_q16   = flow_sym_div128_clamped(flow_shl_i128((flow_i128)ev->prob_time_micro, 16U),
                                                  (flow_i128)1000000, MKT_Q16_ONE);
    ev->prob_mkt_q16    = flow_sym_div128_clamped(flow_shl_i128((flow_i128)ev->prob_mkt_micro, 16U),
                                                  (flow_i128)1000000, MKT_Q16_ONE);
}

#ifdef __cplusplus
}
#endif

#endif /* MKT_SURFACE_RING0_H */
