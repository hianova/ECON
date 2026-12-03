#ifndef MKT_POLYTOPE_RING0_H
#define MKT_POLYTOPE_RING0_H

/* ============================================================================
 * MKT v2.0.0 — Pure-GPR Cyclic Polytope Arbitrage Repair (General Boolean Rules)
 * ============================================================================
 * Repairs arbitrary arbitrageable probability vectors p_in in [0, 1]^N over
 * cyclic / non-tree logical constraints (MUTEX, SIMPLEX, IMPLIES, FRECHET_AB)
 * via deterministic Bregman/Euclidean alternating projections (0 FPU, 0 div).
 * ============================================================================ */

#include "mkt_amm_ring0.h"
#include "../../../../MATH/include/math_polytope_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MKT_POLY_MAX_N 32U
#define MKT_POLY_MAX_M 48U

typedef struct {
    uint32_t n_vars;
    uint32_t n_cons;
    int64_t  a_q16[MKT_POLY_MAX_M][MKT_POLY_MAX_N]; /* constraint: sum_i a[k][i]*p[i] <= c[k] */
    int64_t  c_q16[MKT_POLY_MAX_M];
    int64_t  norm2_q16[MKT_POLY_MAX_M];
} mkt_polytope_t;

typedef struct {
    int64_t  init_max_viol_q16;
    int64_t  final_max_viol_q16;
    int64_t  arb_l1_q16;
    uint32_t iters;
    bool     repaired;
} mkt_poly_cert_t;

FLOW_INL void mkt_poly_init(mkt_polytope_t *poly, uint32_t n_vars) {
    uint32_t k, i;
    if (n_vars == 0U) n_vars = 1U;
    if (n_vars > MKT_POLY_MAX_N) n_vars = MKT_POLY_MAX_N;
    poly->n_vars = n_vars;
    poly->n_cons = 0U;
    for (k = 0U; k < MKT_POLY_MAX_M; ++k) {
        poly->c_q16[k]     = 0;
        poly->norm2_q16[k] = 0;
        for (i = 0U; i < MKT_POLY_MAX_N; ++i) {
            poly->a_q16[k][i] = 0;
        }
    }
}

FLOW_INL bool mkt_poly_add_le(mkt_polytope_t *poly, const int64_t *coeffs_q16, int64_t rhs_q16) {
    if (!poly || poly->n_cons >= MKT_POLY_MAX_M) return false;
    uint32_t k  = poly->n_cons++;
    int64_t n2  = 0;
    uint32_t i;
    for (i = 0U; i < poly->n_vars; ++i) {
        poly->a_q16[k][i] = coeffs_q16[i];
        n2 += math_mul_q16(coeffs_q16[i], coeffs_q16[i]);
    }
    poly->c_q16[k]     = rhs_q16;
    poly->norm2_q16[k] = n2;
    return true;
}

FLOW_INL bool mkt_poly_add_implies(mkt_polytope_t *poly, uint32_t ev_a, uint32_t ev_b) {
    int64_t row[MKT_POLY_MAX_N];
    uint32_t i;
    for (i = 0U; i < poly->n_vars; ++i) row[i] = 0;
    row[ev_a] = MKT_Q16_ONE;
    row[ev_b] = -MKT_Q16_ONE;
    return mkt_poly_add_le(poly, row, 0); /* p_a - p_b <= 0 */
}

FLOW_INL bool mkt_poly_add_mutex_subset(mkt_polytope_t *poly, uint32_t mask, int64_t rhs_q16) {
    int64_t row[MKT_POLY_MAX_N];
    uint32_t i;
    for (i = 0U; i < poly->n_vars; ++i) {
        row[i] = (((mask >> i) & 1U) != 0U) ? MKT_Q16_ONE : 0;
    }
    return mkt_poly_add_le(poly, row, rhs_q16);
}

FLOW_INL void mkt_poly_add_frechet(mkt_polytope_t *poly, uint32_t idx_a, uint32_t idx_b,
                                   uint32_t idx_ab) {
    int64_t row[MKT_POLY_MAX_N];
    uint32_t i;
    for (i = 0U; i < poly->n_vars; ++i) row[i] = 0;
    /* p_ab <= p_a */
    row[idx_ab] = MKT_Q16_ONE; row[idx_a] = -MKT_Q16_ONE;
    (void)mkt_poly_add_le(poly, row, 0);
    /* p_ab <= p_b */
    row[idx_a] = 0; row[idx_b] = -MKT_Q16_ONE;
    (void)mkt_poly_add_le(poly, row, 0);
    /* p_a + p_b - p_ab <= 1 */
    row[idx_a] = MKT_Q16_ONE; row[idx_b] = MKT_Q16_ONE; row[idx_ab] = -MKT_Q16_ONE;
    (void)mkt_poly_add_le(poly, row, MKT_Q16_ONE);
}

FLOW_INL int64_t mkt__poly_max_viol(const mkt_polytope_t *poly, const int64_t *p_q16) {
    int64_t mx = 0;
    uint32_t k, i;
    for (k = 0U; k < poly->n_cons; ++k) {
        int64_t dot = 0;
        for (i = 0U; i < poly->n_vars; ++i) {
            dot += math_mul_q16(poly->a_q16[k][i], p_q16[i]);
        }
        int64_t v = dot - poly->c_q16[k];
        if (v > mx) mx = v;
    }
    return mx;
}

/* Exact Pure-GPR 2D Active-Set QP projection (shared MATH Layer-0.5 Cramer QP2D solver) */
FLOW_INL bool mkt__solve_qp2d_exact_ring0(const mkt_polytope_t *poly, int64_t p0_in, int64_t p1_in,
                                          int64_t *p0_out, int64_t *p1_out) {
    if (!poly || !p0_out || !p1_out || poly->n_vars != 2U) return false;
    math_halfspace2d_t hs[MKT_POLY_MAX_M + 4U];
    uint32_t n_cons = (poly->n_cons > MKT_POLY_MAX_M) ? MKT_POLY_MAX_M : poly->n_cons;
    uint32_t m      = 0U;
    for (uint32_t i = 0U; i < n_cons; ++i) {
        /* a0*p0 + a1*p1 <= c  <=>  (-a0)*p0 + (-a1)*p1 >= -c */
        hs[m++] = math_halfspace2d_make(math_sat_neg_i64(poly->a_q16[i][0]),
                                        math_sat_neg_i64(poly->a_q16[i][1]),
                                        math_sat_neg_i64(poly->c_q16[i]));
    }
    /* Append [0, 1]^2 unit-box bounds as 4 halfspaces */
    math_halfspace2d_append_box(hs, &m, MKT_POLY_MAX_M + 4U, 0, MKT_Q16_ONE, 0, MKT_Q16_ONE);
    const int64_t tol = INT64_C(64);
    return math_qp2d_solve_ring0(hs, m, p0_in, p1_in, tol, p0_out, p1_out, NULL);
}

/* Pure-GPR cyclic alternating projection onto convex logical polytope intersect [0, 1]^N
 * (with exact 2D active-set KKT Cramer QP fast path via MATH Layer-0.5) */
FLOW_INL mkt_poly_cert_t mkt_polytope_project_ring0(const mkt_polytope_t *poly, const int64_t *p_in,
                                                    int64_t *p_out) {
    mkt_poly_cert_t cert = {0, 0, 0, 0U, false};
    if (!poly || !p_in || !p_out) return cert;

    uint32_t n = poly->n_vars;
    uint32_t i, k, it;
    for (i = 0U; i < n; ++i) {
        p_out[i] = math_clamp_i64(p_in[i], 0, MKT_Q16_ONE);
    }
    cert.init_max_viol_q16 = mkt__poly_max_viol(poly, p_out);

    int64_t ex0 = 0, ex1 = 0;
    if (n == 2U && cert.init_max_viol_q16 > INT64_C(64) &&
        mkt__solve_qp2d_exact_ring0(poly, p_out[0], p_out[1], &ex0, &ex1)) {
        p_out[0]   = ex0;
        p_out[1]   = ex1;
        cert.iters = 1U;
    } else {
        for (it = 0U; it < 48U; ++it) {
            bool any = false;
            for (k = 0U; k < poly->n_cons; ++k) {
                if (poly->norm2_q16[k] <= INT64_C(16)) continue;
                int64_t dot = 0;
                for (i = 0U; i < n; ++i) {
                    dot += math_mul_q16(poly->a_q16[k][i], p_out[i]);
                }
                int64_t viol = dot - poly->c_q16[k];
                if (viol > INT64_C(4)) {
                    int64_t step = math_div_q16(viol, poly->norm2_q16[k], FLOW_MAX_Q16);
                    for (i = 0U; i < n; ++i) {
                        int64_t pv = p_out[i] - math_mul_q16(step, poly->a_q16[k][i]);
                        p_out[i]   = math_clamp_i64(pv, 0, MKT_Q16_ONE);
                    }
                    any = true;
                }
            }
            cert.iters = it + 1U;
            if (!any) break;
        }
    }

    cert.final_max_viol_q16 = mkt__poly_max_viol(poly, p_out);
    int64_t l1              = 0;
    for (i = 0U; i < n; ++i) {
        l1 += (int64_t)flow_abs_i64(p_out[i] - p_in[i]);
    }
    cert.arb_l1_q16 = l1;
    cert.repaired   = (cert.init_max_viol_q16 > INT64_C(64)) &&
                      (cert.final_max_viol_q16 <= INT64_C(64));
    return cert;
}

#ifdef __cplusplus
}
#endif

#endif /* MKT_POLYTOPE_RING0_H */
