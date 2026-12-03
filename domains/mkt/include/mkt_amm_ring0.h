#ifndef MKT_AMM_RING0_H
#define MKT_AMM_RING0_H

/* ============================================================================
 * MKT v2.0.0 — Pure-GPR Incremental LMSR (<1us), CLOB+AMM, Tree LOPMM & Frechet
 * ============================================================================
 * 100% freestanding Pure-GPR compatible with C17 & C++20:
 *   - Zero FPU / SIMD (-mgeneral-regs-only clean)
 *   - Zero udiv / sdiv / libc calls / heap / indirect jump tables
 * ============================================================================ */

#include "flow.h"
#include "../../../../MATH/include/math_polytope_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MKT_Q16_ONE         FLOW_Q16_ONE
#define MKT_LMSR_MAX_EVENTS 6U
#define MKT_LMSR_MAX_STATES 64U
#define MKT_TREE_MAX_NODES  32U
#define MKT_CLOB_MAX_ASKS   16U

#define MKT_ARB_OK          0U
#define MKT_ARB_VETOED      1U

#define MKT_INV_LN2_Q32     INT64_C(6196328019) /* round(2^32 / ln(2)) */
#define MKT_LN2_Q24         INT64_C(11629080)   /* round(ln(2) * 2^24) */
#define MKT_Q24_ONE         INT64_C(16777216)

FLOW_FORCE_INL int64_t mkt__mul_q24(int64_t a, int64_t b) {
    return flow_sym_shr_i128((flow_i128)a * (flow_i128)b, 24U);
}

FLOW_INL uint32_t mkt__bsr64_gpr(uint64_t x) {
    uint32_t r = 0U;
    if (x == 0ULL) return 0U;
    if ((x >> 32U) != 0ULL) { x >>= 32U; r += 32U; }
    if ((x >> 16U) != 0ULL) { x >>= 16U; r += 16U; }
    if ((x >> 8U) != 0ULL)  { x >>= 8U;  r += 8U;  }
    if ((x >> 4U) != 0ULL)  { x >>= 4U;  r += 4U;  }
    if ((x >> 2U) != 0ULL)  { x >>= 2U;  r += 2U;  }
    if ((x >> 1U) != 0ULL)  { r += 1U; }
    return r;
}

FLOW_INL int64_t mkt_exp_q16(int64_t x_q16) {
    flow_i128 t_q48 = (flow_i128)x_q16 * (flow_i128)MKT_INV_LN2_Q32;
    int64_t k       = flow_ashr_i128_to_i64(t_q48, 48U);
    if (k <= -18) return 0;
    if (k >= 44) return FLOW_MAX_Q16;
    flow_i128 rem_q48 = t_q48 - flow_shl_i128((flow_i128)k, 48U);
    int64_t f_q24     = flow_sym_shr_i128(rem_q48, 24U);

    int64_t acc = INT64_C(2585);
    acc         = INT64_C(22370) + mkt__mul_q24(f_q24, acc);
    acc         = INT64_C(161365) + mkt__mul_q24(f_q24, acc);
    acc         = INT64_C(931204) + mkt__mul_q24(f_q24, acc);
    acc         = INT64_C(4030333) + mkt__mul_q24(f_q24, acc);
    acc         = MKT_LN2_Q24 + mkt__mul_q24(f_q24, acc);
    acc         = MKT_Q24_ONE + mkt__mul_q24(f_q24, acc);

    if (k >= 8) {
        uint32_t sh = (uint32_t)(k - 8);
        if (sh >= 39U) return FLOW_MAX_Q16;
        return flow_shl_i64(acc, sh);
    }
    return flow_sym_shr_i64(acc, (uint32_t)(8 - k));
}

FLOW_INL int64_t mkt_ln_q16(int64_t y_q16) {
    if (y_q16 <= 0) return -FLOW_MAX_Q16;
    uint64_t uy    = (uint64_t)y_q16;
    uint32_t msb   = mkt__bsr64_gpr(uy);
    int64_t k_log2 = (int64_t)msb - 16;

    int64_t m_q24 = (msb >= 24U) ? (int64_t)(uy >> (msb - 24U)) : (int64_t)(uy << (24U - msb));
    int64_t t_q24 = flow_sym_div128_clamped(flow_shl_i128((flow_i128)(m_q24 - MKT_Q24_ONE), 24U),
                                            (flow_i128)(m_q24 + MKT_Q24_ONE), MKT_Q24_ONE);
    int64_t t2    = mkt__mul_q24(t_q24, t_q24);
    int64_t t3    = mkt__mul_q24(t2, t_q24);
    int64_t t5    = mkt__mul_q24(t3, t2);
    int64_t t7    = mkt__mul_q24(t5, t2);

    int64_t ln_m_q24 = flow_shl_i64(
        t_q24 + mkt__mul_q24(t3, INT64_C(5592405)) + mkt__mul_q24(t5, INT64_C(3355443)) +
            mkt__mul_q24(t7, INT64_C(2396745)),
        1U);
    int64_t ln_y_q24 = math_sat_add_i64(k_log2 * MKT_LN2_Q24, ln_m_q24);
    return flow_sym_shr_i64(ln_y_q24, 8U);
}

/* ============================================================================
 * 1. Exact Joint & Incremental Cached LMSR (N <= 6 Events => 2^N <= 64 States)
 * ============================================================================ */

typedef struct {
    uint32_t n_events;
    uint32_t n_states;
    int64_t  b_q16;
    int64_t  q_max_q16;
    int64_t  sum_exp_q16;
    int64_t  q_q16[MKT_LMSR_MAX_STATES];
    int64_t  exp_cache_q16[MKT_LMSR_MAX_STATES];
} mkt_lmsr_t;

FLOW_INL void mkt__lmsr_sync_cache(mkt_lmsr_t *m) {
    uint32_t w;
    int64_t q_max = m->q_q16[0];
    for (w = 1U; w < m->n_states; ++w) {
        if (m->q_q16[w] > q_max) q_max = m->q_q16[w];
    }
    int64_t s = 0;
    for (w = 0U; w < m->n_states; ++w) {
        int64_t scaled      = math_div_q16(m->q_q16[w] - q_max, m->b_q16, INT64_C(64) * MKT_Q16_ONE);
        int64_t ew          = mkt_exp_q16(scaled);
        m->exp_cache_q16[w] = ew;
        s += ew;
    }
    m->q_max_q16   = q_max;
    m->sum_exp_q16 = s;
}

FLOW_INL void mkt_lmsr_init(mkt_lmsr_t *m, uint32_t n_events, int64_t b_q16) {
    uint32_t i;
    if (n_events == 0U) n_events = 1U;
    if (n_events > MKT_LMSR_MAX_EVENTS) n_events = MKT_LMSR_MAX_EVENTS;
    m->n_events  = n_events;
    m->n_states  = UINT32_C(1) << n_events;
    m->b_q16     = (b_q16 > INT64_C(64)) ? b_q16 : MKT_Q16_ONE;
    m->q_max_q16 = 0;
    for (i = 0U; i < MKT_LMSR_MAX_STATES; ++i) {
        m->q_q16[i]         = 0;
        m->exp_cache_q16[i] = (i < m->n_states) ? MKT_Q16_ONE : 0;
    }
    m->sum_exp_q16 = (int64_t)m->n_states * MKT_Q16_ONE;
}

FLOW_INL uint64_t mkt_event_mask(uint32_t n_states, uint32_t ev_idx) {
    uint64_t mask = 0ULL;
    uint32_t w;
    for (w = 0U; w < n_states; ++w) {
        if (((w >> ev_idx) & 1U) != 0U) mask |= (UINT64_C(1) << w);
    }
    return mask;
}

FLOW_INL int64_t mkt_lmsr_cost_ring0(const mkt_lmsr_t *m) {
    return math_sat_add_i64(m->q_max_q16, math_mul_q16(m->b_q16, mkt_ln_q16(m->sum_exp_q16)));
}

/* Full reference quote (O(2^N) exp calls) */
FLOW_INL int64_t mkt_lmsr_quote_ring0(const mkt_lmsr_t *m, uint64_t bundle_mask, int64_t dq_q16) {
    uint32_t w;
    int64_t c0 = mkt_lmsr_cost_ring0(m);
    int64_t q_after[MKT_LMSR_MAX_STATES];
    int64_t q_max = -FLOW_MAX_Q16;
    for (w = 0U; w < m->n_states; ++w) {
        int64_t val = m->q_q16[w] + ((((bundle_mask >> w) & 1ULL) != 0ULL) ? dq_q16 : 0);
        q_after[w]  = val;
        if (val > q_max) q_max = val;
    }
    int64_t sum_exp = 0;
    for (w = 0U; w < m->n_states; ++w) {
        int64_t scaled = math_div_q16(q_after[w] - q_max, m->b_q16, INT64_C(64) * MKT_Q16_ONE);
        sum_exp += mkt_exp_q16(scaled);
    }
    return (q_max + math_mul_q16(m->b_q16, mkt_ln_q16(sum_exp))) - c0;
}

/* Single-exp, single-ln incremental O(1)-exp LMSR quote using cached exp_cache_q16 */
FLOW_INL int64_t mkt_lmsr_fast_quote_ring0(const mkt_lmsr_t *m, uint64_t bundle_mask, int64_t dq_q16) {
    if (bundle_mask == 0ULL || dq_q16 == 0) return 0;
    uint32_t w;
    int64_t s_in = 0;
    for (w = 0U; w < m->n_states; ++w) {
        if (((bundle_mask >> w) & 1ULL) != 0ULL) {
            s_in = math_sat_add_i64(s_in, m->exp_cache_q16[w]);
        }
    }
    int64_t s_out = math_sat_sub_i64(m->sum_exp_q16, s_in);
    if (s_in == 0 || s_out <= 0) {
        return (s_out <= 0) ? dq_q16 : 0;
    }

    int64_t c0 = mkt_lmsr_cost_ring0(m);
    int64_t c1;
    if (dq_q16 >= 0) {
        int64_t neg_shift = flow_sym_div128_clamped(flow_shl_i128(-(flow_i128)dq_q16, 16U),
                                                    (flow_i128)m->b_q16, INT64_C(64) * MKT_Q16_ONE);
        int64_t new_sum   = math_sat_add_i64(s_in, math_mul_q16(s_out, mkt_exp_q16(neg_shift)));
        c1                = math_sat_add_i64(math_sat_add_i64(m->q_max_q16, dq_q16), math_mul_q16(m->b_q16, mkt_ln_q16(new_sum)));
    } else {
        int64_t shift   = math_div_q16(dq_q16, m->b_q16, INT64_C(64) * MKT_Q16_ONE);
        int64_t new_sum = math_sat_add_i64(s_out, math_mul_q16(s_in, mkt_exp_q16(shift)));
        c1              = math_sat_add_i64(m->q_max_q16, math_mul_q16(m->b_q16, mkt_ln_q16(new_sum)));
    }
    return math_sat_sub_i64(c1, c0);
}

FLOW_INL int64_t mkt_lmsr_trade_ring0(mkt_lmsr_t *m, uint64_t bundle_mask, int64_t dq_q16) {
    int64_t cost = mkt_lmsr_fast_quote_ring0(m, bundle_mask, dq_q16);
    uint32_t w;
    for (w = 0U; w < m->n_states; ++w) {
        if (((bundle_mask >> w) & 1ULL) != 0ULL) {
            m->q_q16[w] += dq_q16;
        }
    }
    mkt__lmsr_sync_cache(m);
    return cost;
}

FLOW_INL int64_t mkt_lmsr_prob_ring0(const mkt_lmsr_t *m, uint64_t bundle_mask) {
    uint32_t w;
    int64_t num_exp = 0;
    for (w = 0U; w < m->n_states; ++w) {
        if (((bundle_mask >> w) & 1ULL) != 0ULL) {
            num_exp += m->exp_cache_q16[w];
        }
    }
    return math_div_q16(num_exp, m->sum_exp_q16, MKT_Q16_ONE);
}

/* ============================================================================
 * 2. Hybrid CLOB x AMM Best-Execution Order Router
 * ============================================================================ */

typedef struct {
    uint32_t n_asks;
    int64_t  ask_px_q16[MKT_CLOB_MAX_ASKS];
    int64_t  ask_qty_q16[MKT_CLOB_MAX_ASKS];
} mkt_clob_t;

typedef struct {
    int64_t total_cost_q16;
    int64_t clob_qty_q16;
    int64_t amm_qty_q16;
    int64_t avg_px_q16;
} mkt_fill_t;

FLOW_INL mkt_fill_t mkt_clob_amm_route_ring0(mkt_clob_t *clob, mkt_lmsr_t *amm,
                                            uint64_t bundle_mask, int64_t buy_qty_q16) {
    mkt_fill_t res = {0, 0, 0, 0};
    int64_t rem    = buy_qty_q16;
    uint32_t i;

    if (clob && rem > 0) {
        for (i = 0U; i < clob->n_asks && i < MKT_CLOB_MAX_ASKS && rem > 0; ++i) {
            if (clob->ask_qty_q16[i] <= 0) continue;
            int64_t amm_spot = mkt_lmsr_prob_ring0(amm, bundle_mask);
            if (clob->ask_px_q16[i] > amm_spot) {
                break; /* asks assumed sorted ascending; route remainder to AMM or check slice */
            }
            int64_t take = (rem < clob->ask_qty_q16[i]) ? rem : clob->ask_qty_q16[i];
            clob->ask_qty_q16[i] -= take;
            rem -= take;
            res.clob_qty_q16 += take;
            res.total_cost_q16 += math_mul_q16(take, clob->ask_px_q16[i]);
        }
    }
    if (rem > 0) {
        res.amm_qty_q16 = rem;
        res.total_cost_q16 += mkt_lmsr_trade_ring0(amm, bundle_mask, rem);
    }
    if (buy_qty_q16 > 0) {
        res.avg_px_q16 = math_div_q16(res.total_cost_q16, buy_qty_q16, MKT_Q16_ONE);
    }
    return res;
}

/* ============================================================================
 * 3. Frechet-Hoeffding Arbitrage Firewall & O(N) Tree LOPMM
 * ============================================================================ */

typedef struct {
    uint32_t status;
    int64_t  lower_bound_q16;
    int64_t  upper_bound_q16;
    int64_t  violation_q16;
} mkt_frechet_cert_t;

FLOW_INL mkt_frechet_cert_t mkt_check_frechet_ring0(int64_t pa_q16, int64_t pb_q16, int64_t pab_q16) {
    mkt_frechet_cert_t c;
    int64_t sum_ab = math_sat_add_i64(pa_q16, pb_q16);
    int64_t lo     = math_sat_sub_i64(sum_ab, MKT_Q16_ONE);
    if (lo < 0) lo = 0;
    int64_t hi   = flow_sel_i64(pa_q16 < pb_q16, pa_q16, pb_q16);
    int64_t v_lo = (pab_q16 < lo) ? math_sat_sub_i64(lo, pab_q16) : 0;
    int64_t v_hi = (pab_q16 > hi) ? math_sat_sub_i64(pab_q16, hi) : 0;
    int64_t p_or = math_sat_sub_i64(sum_ab, pab_q16);
    int64_t v_or = (p_or > MKT_Q16_ONE) ? math_sat_sub_i64(p_or, MKT_Q16_ONE) : 0;
    int64_t viol = flow_sel_i64(v_lo > v_hi, v_lo, v_hi);
    viol         = flow_sel_i64(v_or > viol, v_or, viol);

    c.lower_bound_q16 = lo;
    c.upper_bound_q16 = hi;
    c.violation_q16   = viol;
    c.status          = (viol > INT64_C(8)) ? MKT_ARB_VETOED : MKT_ARB_OK;
    return c;
}

typedef struct {
    uint32_t n_nodes;
    int32_t  parent[MKT_TREE_MAX_NODES];
    int64_t  h_q16[MKT_TREE_MAX_NODES];
    int64_t  j_q16[MKT_TREE_MAX_NODES];
} mkt_lopmm_t;

FLOW_INL void mkt_lopmm_init_chain(mkt_lopmm_t *tr, uint32_t n_nodes, int64_t coupling_j_q16) {
    uint32_t i;
    if (n_nodes == 0U) n_nodes = 1U;
    if (n_nodes > MKT_TREE_MAX_NODES) n_nodes = MKT_TREE_MAX_NODES;
    tr->n_nodes = n_nodes;
    for (i = 0U; i < n_nodes; ++i) {
        tr->parent[i] = (i == 0U) ? -1 : (int32_t)(i - 1U);
        tr->h_q16[i]  = 0;
        tr->j_q16[i]  = (i == 0U) ? 0 : coupling_j_q16;
    }
}

FLOW_INL int64_t mkt_lopmm_marginals_ring0(const mkt_lopmm_t *tr, int64_t marg_p_q16[MKT_TREE_MAX_NODES]) {
    uint32_t n = tr->n_nodes;
    int64_t up0[MKT_TREE_MAX_NODES], up1[MKT_TREE_MAX_NODES];
    int64_t down0[MKT_TREE_MAX_NODES], down1[MKT_TREE_MAX_NODES];
    uint32_t i;
    for (i = 0U; i < n; ++i) {
        up0[i] = 0; up1[i] = tr->h_q16[i];
        down0[i] = 0; down1[i] = 0;
    }
    for (i = n; i > 1U; --i) {
        uint32_t u = i - 1U;
        int32_t p  = tr->parent[u];
        if (p >= 0) {
            int64_t ju  = tr->j_q16[u];
            int64_t m00 = up0[u] + ju, m01 = up1[u];
            int64_t mx0 = flow_sel_i64(m00 > m01, m00, m01);
            up0[p] += mx0 + mkt_ln_q16(mkt_exp_q16(m00 - mx0) + mkt_exp_q16(m01 - mx0));

            int64_t m10 = up0[u], m11 = up1[u] + ju;
            int64_t mx1 = flow_sel_i64(m10 > m11, m10, m11);
            up1[p] += mx1 + mkt_ln_q16(mkt_exp_q16(m10 - mx1) + mkt_exp_q16(m11 - mx1));
        }
    }
    int64_t mx_root = flow_sel_i64(up0[0] > up1[0], up0[0], up1[0]);
    int64_t log_z   = mx_root + mkt_ln_q16(mkt_exp_q16(up0[0] - mx_root) + mkt_exp_q16(up1[0] - mx_root));

    for (i = 0U; i < n; ++i) {
        int64_t b0 = up0[i] + down0[i];
        int64_t b1 = up1[i] + down1[i];
        if (marg_p_q16) {
            int64_t mb    = flow_sel_i64(b0 > b1, b0, b1);
            int64_t e0    = mkt_exp_q16(b0 - mb);
            int64_t e1    = mkt_exp_q16(b1 - mb);
            marg_p_q16[i] = math_div_q16(e1, e0 + e1, MKT_Q16_ONE);
        }
        uint32_t c;
        for (c = i + 1U; c < n; ++c) {
            if (tr->parent[c] == (int32_t)i) {
                int64_t jc  = tr->j_q16[c];
                int64_t m00 = up0[c] + jc, m01 = up1[c];
                int64_t mx0 = flow_sel_i64(m00 > m01, m00, m01);
                int64_t msg0 = mx0 + mkt_ln_q16(mkt_exp_q16(m00 - mx0) + mkt_exp_q16(m01 - mx0));

                int64_t m10 = up0[c], m11 = up1[c] + jc;
                int64_t mx1 = flow_sel_i64(m10 > m11, m10, m11);
                int64_t msg1 = mx1 + mkt_ln_q16(mkt_exp_q16(m10 - mx1) + mkt_exp_q16(m11 - mx1));

                int64_t cav0 = b0 - msg0, cav1 = b1 - msg1;
                int64_t d00 = cav0 + jc, d01 = cav1;
                int64_t dx0 = flow_sel_i64(d00 > d01, d00, d01);
                down0[c]    = dx0 + mkt_ln_q16(mkt_exp_q16(d00 - dx0) + mkt_exp_q16(d01 - dx0));

                int64_t d10 = cav0, d11 = cav1 + jc;
                int64_t dx1 = flow_sel_i64(d10 > d11, d10, d11);
                down1[c]    = dx1 + mkt_ln_q16(mkt_exp_q16(d10 - dx1) + mkt_exp_q16(d11 - dx1));
            }
        }
    }
    return log_z;
}

#ifdef __cplusplus
}
#endif

#endif /* MKT_AMM_RING0_H */
