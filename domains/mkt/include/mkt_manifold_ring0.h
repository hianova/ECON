#ifndef MKT_MANIFOLD_RING0_H
#define MKT_MANIFOLD_RING0_H

/* ============================================================================
 * MKT v3.0.0 — Pure-GPR Options Volatility-Manifold & Quote-Pull Engine
 * ============================================================================
 * Distilled from formal no-arbitrage manifold invariants into freestanding C17:
 *   1. Put-Call Parity Geometry, Box-Spread No-Arbitrage & Frechet Tightening
 *   2. Exact 0-ULP 4-Way Bid/Ask Quote-Pull Healing & Butterfly Convexity
 *   3. Model-Free Carr-Madan Corridor Variance, Tail Kurtosis & Vol-of-Vol Law
 *   4. Q48.16 2-Jet EMA + Pure-GPR Citardauq Root Solver & Fearless Shadow Gate
 *
 * Invariants: Zero FPU/SIMD, Zero udiv/sdiv, Zero libc, Zero heap, C17 + C++20.
 * ============================================================================ */

#include "flow.h"
#include "../../../../MATH/include/math_polytope_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MKT_ULP_GUARD       INT64_C(2)
#define MKT_ACT_HOLD        0U
#define MKT_ACT_ENTER_LONG  1U
#define MKT_ACT_ENTER_SHORT 2U
#define MKT_ACT_EXIT_FLAT   3U

__extension__ typedef unsigned __int128 mkt_u128_t;

typedef struct {
    int64_t strike_q16;
    int64_t c_bid_q16;
    int64_t c_ask_q16;
    int64_t p_bid_q16;
    int64_t p_ask_q16;
} mkt_opt_quote_t;

typedef struct {
    int64_t  syn_bid_q16;
    int64_t  syn_ask_q16;
    int64_t  box_width_q16;
    int64_t  locked_profit_q16;
    uint32_t crossed_arb;
    uint32_t pad0;
} mkt_box_cert_t;

typedef struct {
    int64_t c_star_q16;
    int64_t p_star_q16;
    int64_t straddle_extrinsic_q16;
} mkt_healed_strike_t;

typedef struct {
    int64_t  v_q16;
    int64_t  d1_q16;
    int64_t  d2_q16;
    uint32_t taylor_ok;
    uint32_t pad0;
} mkt_jet2_t;

typedef struct {
    int64_t  pos_lots;
    int64_t  entry_q16;
    int64_t  net_pnl_q16;
    uint32_t last_action;
    uint32_t trades_closed;
} mkt_shadow_state_t;

typedef struct {
    int64_t b_enter_q16;
    int64_t b_exit_q16;
    int64_t slip_q16;
    int64_t fee_q16;
    int64_t tax_bps;
} mkt_friction_cfg_t;

/* Shared Q16.16 / saturating arithmetic provided by MATH math_polytope_ring0.h */

/* ============================================================================
 * 1. Put-Call Parity Geometry, Box-Spread & Global Frechet Intersection
 * ============================================================================ */

FLOW_FORCE_INL int64_t mkt_q16_mid(int64_t a_q16, int64_t b_q16) {
    return flow_sym_shr_i64(a_q16 + b_q16, 1U);
}

FLOW_FORCE_INL int64_t mkt_call_intrinsic_q16(int64_t strike_q16, int64_t spot_q16) {
    return (spot_q16 > strike_q16) ? (spot_q16 - strike_q16) : 0;
}

FLOW_FORCE_INL int64_t mkt_put_intrinsic_q16(int64_t strike_q16, int64_t spot_q16) {
    return (strike_q16 > spot_q16) ? (strike_q16 - spot_q16) : 0;
}

FLOW_FORCE_INL int64_t mkt_call_extrinsic_q16(int64_t strike_q16, int64_t call_q16, int64_t fut_q16) {
    return call_q16 - mkt_call_intrinsic_q16(strike_q16, fut_q16);
}

FLOW_FORCE_INL int64_t mkt_put_extrinsic_q16(int64_t strike_q16, int64_t put_q16, int64_t fut_q16) {
    return put_q16 - mkt_put_intrinsic_q16(strike_q16, fut_q16);
}

FLOW_FORCE_INL int64_t mkt_syn_bid_q16(const mkt_opt_quote_t *q) {
    return q->strike_q16 + q->c_bid_q16 - q->p_ask_q16;
}

FLOW_FORCE_INL int64_t mkt_syn_ask_q16(const mkt_opt_quote_t *q) {
    return q->strike_q16 + q->c_ask_q16 - q->p_bid_q16;
}

FLOW_INL mkt_box_cert_t mkt_frechet_box_intersect_ring0(const mkt_opt_quote_t *chain, uint32_t n) {
    mkt_box_cert_t cert;
    cert.syn_bid_q16       = -FLOW_MAX_Q16;
    cert.syn_ask_q16       = FLOW_MAX_Q16;
    cert.box_width_q16     = 0;
    cert.locked_profit_q16 = 0;
    cert.crossed_arb       = 0U;
    cert.pad0              = 0U;
    if (!chain || n == 0U) return cert;

    for (uint32_t i = 0U; i < n; ++i) {
        int64_t sb = mkt_syn_bid_q16(&chain[i]);
        int64_t sa = mkt_syn_ask_q16(&chain[i]);
        if (sb > cert.syn_bid_q16) cert.syn_bid_q16 = sb;
        if (sa < cert.syn_ask_q16) cert.syn_ask_q16 = sa;
    }
    cert.box_width_q16 = cert.syn_ask_q16 - cert.syn_bid_q16;
    if (cert.syn_bid_q16 > cert.syn_ask_q16) {
        cert.crossed_arb       = 1U;
        cert.locked_profit_q16 = cert.syn_bid_q16 - cert.syn_ask_q16;
    }
    return cert;
}

/* ============================================================================
 * 2. Exact 0-ULP 4-Way Quote-Pull Healing & Butterfly Convexity
 * ============================================================================ */

FLOW_INL mkt_healed_strike_t mkt_parity_heal_strike_ring0(const mkt_opt_quote_t *q,
                                                          int64_t fut_eq_q16,
                                                          int64_t proj_fut_q16) {
    mkt_healed_strike_t out;
    int64_t c_spr = q->c_ask_q16 - q->c_bid_q16;
    int64_t p_spr = q->p_ask_q16 - q->p_bid_q16;
    int64_t c_mid = mkt_q16_mid(q->c_bid_q16, q->c_ask_q16);
    int64_t p_mid = mkt_q16_mid(q->p_bid_q16, q->p_ask_q16);

    out.c_star_q16 = (c_spr <= p_spr) ? c_mid : (fut_eq_q16 - q->strike_q16 + p_mid);
    out.p_star_q16 = (p_spr <= c_spr) ? p_mid : (q->strike_q16 - fut_eq_q16 + c_mid);
    out.straddle_extrinsic_q16 =
        mkt_call_extrinsic_q16(q->strike_q16, out.c_star_q16, proj_fut_q16) +
        mkt_put_extrinsic_q16(q->strike_q16, out.p_star_q16, proj_fut_q16);
    return out;
}

FLOW_FORCE_INL int64_t mkt_butterfly_mid_q16(int64_t c_left, int64_t c_center, int64_t c_right) {
    return c_left - (c_center + c_center) + c_right;
}

FLOW_FORCE_INL int64_t mkt_exec_butterfly_cost_q16(int64_t c_left_ask, int64_t c_center_bid,
                                                   int64_t c_right_ask) {
    return c_left_ask - (c_center_bid + c_center_bid) + c_right_ask;
}

FLOW_INL int64_t mkt_healed_butterfly_ring0(const mkt_opt_quote_t *q_left,
                                            const mkt_opt_quote_t *q_center,
                                            const mkt_opt_quote_t *q_right,
                                            int64_t fut_eq_q16) {
    mkt_healed_strike_t hl = mkt_parity_heal_strike_ring0(q_left, fut_eq_q16, fut_eq_q16);
    mkt_healed_strike_t hc = mkt_parity_heal_strike_ring0(q_center, fut_eq_q16, fut_eq_q16);
    mkt_healed_strike_t hr = mkt_parity_heal_strike_ring0(q_right, fut_eq_q16, fut_eq_q16);
    return mkt_butterfly_mid_q16(hl.c_star_q16, hc.c_star_q16, hr.c_star_q16);
}

/* ============================================================================
 * 3. Model-Free Carr-Madan Corridor Variance, Tail Kurtosis & Vol-of-Vol
 * ============================================================================ */

FLOW_INL int64_t mkt_carr_madan_node_q16(int64_t dk_pts, int64_t q_star_q16, int64_t strike_pts) {
    if (dk_pts <= 0 || q_star_q16 < 0 || strike_pts <= 0) return 0;
    flow_i128 num = (flow_i128)20000 * (flow_i128)dk_pts * (flow_i128)q_star_q16;
    flow_i128 den = (flow_i128)strike_pts * (flow_i128)strike_pts;
    return flow_sym_div128_clamped(num, den, FLOW_MAX_Q16);
}

FLOW_INL int64_t mkt_carr_madan_strip_ring0(const mkt_opt_quote_t *chain, uint32_t n,
                                            int64_t fut_eq_q16) {
    if (!chain || n < 2U) return 0;
    int64_t total_q16 = 0;
    for (uint32_t i = 0U; i < n; ++i) {
        int64_t dk_q16;
        if (i == 0U) {
            dk_q16 = chain[1].strike_q16 - chain[0].strike_q16;
        } else if (i + 1U == n) {
            dk_q16 = chain[n - 1U].strike_q16 - chain[n - 2U].strike_q16;
        } else {
            dk_q16 = flow_sym_shr_i64(chain[i + 1U].strike_q16 - chain[i - 1U].strike_q16, 1U);
        }
        int64_t dk_pts     = flow_sym_shr_i64(dk_q16, 16U);
        int64_t strike_pts = flow_sym_shr_i64(chain[i].strike_q16, 16U);
        if (dk_pts <= 0 || strike_pts <= 0) continue;

        mkt_healed_strike_t hs = mkt_parity_heal_strike_ring0(&chain[i], fut_eq_q16, fut_eq_q16);
        int64_t otm_q16;
        if (chain[i].strike_q16 < fut_eq_q16) {
            otm_q16 = hs.p_star_q16;
        } else if (chain[i].strike_q16 > fut_eq_q16) {
            otm_q16 = hs.c_star_q16;
        } else {
            otm_q16 = mkt_q16_mid(hs.c_star_q16, hs.p_star_q16);
        }
        total_q16 += mkt_carr_madan_node_q16(dk_pts, otm_q16, strike_pts);
    }
    return total_q16;
}

FLOW_INL int64_t mkt_bachelier_wide_gauss_q16(int64_t stride_h_q16, int64_t theta_healed_q16) {
    if (stride_h_q16 <= 0 || theta_healed_q16 <= 0) return 0;
    flow_i128 num = (flow_i128)113 * (flow_i128)stride_h_q16 * (flow_i128)stride_h_q16;
    flow_i128 den = (flow_i128)355 * (flow_i128)theta_healed_q16;
    return flow_sym_div128_clamped(num, den, FLOW_MAX_Q16);
}

FLOW_INL int64_t mkt_tail_kurtosis_bps_ring0(int64_t put_bfly_q16, int64_t call_bfly_q16,
                                             int64_t gauss_bfly_q16) {
    if (gauss_bfly_q16 <= 0) return 0;
    flow_i128 num = ((flow_i128)put_bfly_q16 + (flow_i128)call_bfly_q16) * (flow_i128)5000;
    return flow_sym_div128_clamped(num, (flow_i128)gauss_bfly_q16, FLOW_MAX_Q16);
}

FLOW_FORCE_INL int64_t mkt_vxm_fair_var_q16(int64_t fwd_var_q16, int64_t vol_of_vol_var_q16) {
    return (fwd_var_q16 > vol_of_vol_var_q16 && vol_of_vol_var_q16 >= 0)
               ? (fwd_var_q16 - vol_of_vol_var_q16)
               : 0;
}

/* ============================================================================
 * 4. Q48.16 2-Jet EMA + Pure-GPR Citardauq Root Solver & Fearless Shadow Gate
 * ============================================================================ */

FLOW_INL uint64_t mkt__isqrt_u128_gpr(mkt_u128_t n) {
    mkt_u128_t rem = 0;
    uint64_t root  = 0ULL;
    for (int bit = 63; bit >= 0; --bit) {
        rem = (rem << 2U) | ((n >> (uint32_t)(bit * 2)) & (mkt_u128_t)3U);
        mkt_u128_t cand = ((mkt_u128_t)root << 2U) | (mkt_u128_t)1U;
        root <<= 1U;
        if (rem >= cand) {
            rem -= cand;
            root |= 1ULL;
        }
    }
    return root;
}

FLOW_INL void mkt_jet2_init(mkt_jet2_t *j, int64_t init_v_q16) {
    j->v_q16     = init_v_q16;
    j->d1_q16    = 0;
    j->d2_q16    = 0;
    j->taylor_ok = 1U;
    j->pad0      = 0U;
}

FLOW_INL void mkt_jet2_step_ring0(mkt_jet2_t *j, int64_t obs_q16, int64_t weight_q16,
                                  int64_t tol_q16) {
    int64_t prev_v  = j->v_q16;
    int64_t prev_d1 = j->d1_q16;
    int64_t prev_d2 = j->d2_q16;

    int64_t raw_d1 = math_sat_sub_i64(obs_q16, prev_v);
    int64_t raw_d2 = math_sat_sub_i64(raw_d1, prev_d1);

    int64_t next_v = math_clamp_i64(
        math_sat_add_i64(prev_v, flow_sym_shr_i128((flow_i128)raw_d1 * (flow_i128)weight_q16, 16U)),
        -FLOW_MAX_Q16, FLOW_MAX_Q16);
    int64_t next_d1 = math_clamp_i64(
        math_sat_add_i64(prev_d1, flow_sym_shr_i128((flow_i128)raw_d2 * (flow_i128)weight_q16, 16U)),
        -FLOW_MAX_Q16, FLOW_MAX_Q16);
    int64_t next_d2 = math_clamp_i64(
        math_sat_add_i64(prev_d2, flow_sym_shr_i128(
                                      (flow_i128)math_sat_sub_i64(raw_d2, prev_d2) * (flow_i128)weight_q16,
                                      16U)),
        -FLOW_MAX_Q16, FLOW_MAX_Q16);

    int64_t pred_v  = math_sat_add_i64(math_sat_add_i64(prev_v, prev_d1), flow_sym_shr_i64(prev_d2, 1U));
    int64_t pred_d1 = math_sat_add_i64(prev_d1, prev_d2);
    int64_t eff_tol = (tol_q16 > 0) ? tol_q16 : FLOW_MAX_Q16;

    j->v_q16     = next_v;
    j->d1_q16    = next_d1;
    j->d2_q16    = next_d2;
    j->taylor_ok = (math_abs_i64(math_sat_sub_i64(next_v, pred_v)) <= eff_tol &&
                    math_abs_i64(math_sat_sub_i64(next_d1, pred_d1)) <= eff_tol)
                       ? 1U
                       : 0U;
}

FLOW_INL int64_t mkt_jet2_root_t_q16(int64_t v_q16, int64_t d1_q16, int64_t d2_q16) {
    if (v_q16 == 0) return 0;
    int64_t max_root = INT64_C(1024) * FLOW_Q16_ONE;
    int64_t v0       = math_abs_i64(v_q16);
    int64_t v1       = (v_q16 > 0) ? d1_q16 : math_sat_neg_i64(d1_q16);
    int64_t v2       = (v_q16 > 0) ? d2_q16 : math_sat_neg_i64(d2_q16);

    if (v2 == 0) {
        if (v1 >= 0) return 0;
        int64_t t_lin = flow_sym_div128_clamped(flow_shl_i128((flow_i128)v0, 16U),
                                                (flow_i128)math_sat_neg_i64(v1), max_root + 1);
        return (t_lin > 0 && t_lin <= max_root) ? t_lin : 0;
    }

    flow_i128 disc_q32 = (flow_i128)v1 * (flow_i128)v1 -
                         flow_shl_i128((flow_i128)v0 * (flow_i128)v2, 1U);
    if (disc_q32 < 0) return 0;

    int64_t sqrt_disc = (int64_t)mkt__isqrt_u128_gpr((mkt_u128_t)disc_q32);
    int64_t two_q     = math_sat_neg_i64(math_sat_add_i64(v1, (v1 >= 0) ? sqrt_disc : math_sat_neg_i64(sqrt_disc)));
    int64_t r1 = (two_q != 0)
                     ? flow_sym_div128_clamped(flow_shl_i128((flow_i128)v0, 17U),
                                               (flow_i128)two_q, max_root + 1)
                     : 0;
    int64_t r2 = flow_sym_div128_clamped(flow_shl_i128((flow_i128)two_q, 16U),
                                         (flow_i128)v2, max_root + 1);

    bool r1_ok = (r1 > 0 && r1 <= max_root);
    bool r2_ok = (r2 > 0 && r2 <= max_root);
    if (r1_ok && r2_ok) return (r1 <= r2) ? r1 : r2;
    if (r1_ok) return r1;
    if (r2_ok) return r2;
    return 0;
}

FLOW_FORCE_INL int64_t mkt_statutory_tax_q16(int64_t price_q16, int64_t tax_bps) {
    if (price_q16 <= 0 || tax_bps <= 0) return 0;
    flow_i128 num = (flow_i128)price_q16 * (flow_i128)tax_bps + (flow_i128)9999;
    return flow_sym_div128_clamped(num, (flow_i128)10000, FLOW_MAX_Q16);
}

FLOW_FORCE_INL int64_t mkt_net_tradable_residual_q16(int64_t opt_pull_q16, int64_t lead_lag_q16,
                                                     int64_t box_half_q16, int64_t friction_q16) {
    bool coherent = (opt_pull_q16 > 0 && lead_lag_q16 >= 0) ||
                    (opt_pull_q16 < 0 && lead_lag_q16 <= 0);
    if (!coherent) return 0;
    int64_t barrier = box_half_q16 + friction_q16 + MKT_ULP_GUARD;
    if (opt_pull_q16 > barrier) return opt_pull_q16 - barrier;
    if (opt_pull_q16 < -barrier) return opt_pull_q16 + barrier;
    return 0;
}

FLOW_INL uint32_t mkt_shadow_step_ring0(mkt_shadow_state_t *st, const mkt_friction_cfg_t *cfg,
                                        bool surface_ok, bool exec_ok, bool surface_collapsed,
                                        int64_t net_res_q16, int64_t jet2_d1_q16,
                                        int64_t exec_bid_q16, int64_t exec_ask_q16) {
    bool eff_ok = (surface_collapsed && st->pos_lots != 0) ? exec_ok : surface_ok;
    uint32_t act = MKT_ACT_HOLD;
    if (eff_ok) {
        if (st->pos_lots == 0) {
            if (net_res_q16 > cfg->b_enter_q16 && jet2_d1_q16 >= 0) act = MKT_ACT_ENTER_LONG;
            else if (net_res_q16 < -cfg->b_enter_q16 && jet2_d1_q16 <= 0) act = MKT_ACT_ENTER_SHORT;
        } else if (st->pos_lots > 0) {
            if (net_res_q16 < cfg->b_exit_q16) act = MKT_ACT_EXIT_FLAT;
        } else {
            if (net_res_q16 > -cfg->b_exit_q16) act = MKT_ACT_EXIT_FLAT;
        }
    }

    if (act == MKT_ACT_ENTER_LONG) {
        st->pos_lots  = 1;
        st->entry_q16 = math_sat_add_i64(exec_ask_q16, cfg->slip_q16);
    } else if (act == MKT_ACT_ENTER_SHORT) {
        st->pos_lots  = -1;
        st->entry_q16 = math_sat_sub_i64(exec_bid_q16, cfg->slip_q16);
    } else if (act == MKT_ACT_EXIT_FLAT) {
        int64_t exit_px = (st->pos_lots > 0) ? math_sat_sub_i64(exec_bid_q16, cfg->slip_q16)
                                             : math_sat_add_i64(exec_ask_q16, cfg->slip_q16);
        int64_t gross   = (st->pos_lots > 0) ? math_sat_sub_i64(exit_px, st->entry_q16)
                                             : math_sat_sub_i64(st->entry_q16, exit_px);
        int64_t tax_e   = mkt_statutory_tax_q16(st->entry_q16, cfg->tax_bps);
        int64_t tax_x   = mkt_statutory_tax_q16(exit_px, cfg->tax_bps);
        int64_t fee2    = math_sat_add_i64(cfg->fee_q16, cfg->fee_q16);
        int64_t delta   = math_sat_sub_i64(math_sat_sub_i64(math_sat_sub_i64(gross, fee2), tax_e), tax_x);
        st->net_pnl_q16    = math_sat_add_i64(st->net_pnl_q16, delta);
        st->pos_lots       = 0;
        st->entry_q16      = 0;
        st->trades_closed += 1U;
    }
    st->last_action = act;
    return act;
}

#ifdef __cplusplus
}
#endif

#endif /* MKT_MANIFOLD_RING0_H */
