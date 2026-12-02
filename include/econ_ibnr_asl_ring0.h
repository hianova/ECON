/* SPDX-License-Identifier: MIT */
#ifndef ECON_IBNR_ASL_RING0_H
#define ECON_IBNR_ASL_RING0_H

/* ============================================================================
 * ECON_IBNR_ASL_RING0 — Freestanding Pure-GPR IBNR & Multi-Peril ASL Guardrail
 * ============================================================================
 * Zero heap allocation, zero libc/stdio/string, zero FPU/SIMD, zero udiv/sdiv,
 * zero indirect calls (blr/br), zero jump tables, NSW-0 clean.
 * Reuses `MATH/include/math_solver_ring0.h` (`math_r0_*`) & `FLOW/sdk/`.
 * ============================================================================ */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../MATH/include/math_solver_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ECON_IBNR_OK               0
#define ECON_IBNR_ERR_NULL        -1
#define ECON_IBNR_ERR_INVALID     -2
#define ECON_IBNR_ERR_BOUNDS      -3
#define ECON_IBNR_ERR_OVERFLOW    -4
#define ECON_IBNR_ERR_WIRE        -5

#define ECON_IBNR_MAX_YEARS        16U
#define ECON_ASL_MAX_PERILS        16U
#define ECON_IBNR_FACTOR_SCALE     INT64_C(1000000)

/* Explicit pay_len wire envelope: magic[4] | ver[4] | pay_len[4] | payload[pay_len] | csum[4] */
#define ECON_IBNR_WIRE_MAGIC       UINT32_C(0x41424945) /* "EIBA" LE */
#define ECON_IBNR_WIRE_VERSION     UINT32_C(1)
#define ECON_IBNR_WIRE_HDR_BYTES   12U
#define ECON_IBNR_WIRE_CSUM_BYTES  4U
#define ECON_IBNR_WIRE_MIN_BYTES   16U
#define ECON_IBNR_WIRE_MAX_PAYLOAD 4096U
#define ECON_IBNR_WIRE_SUMMARY_BYTES 96U

/* --------------------------------------------------------------------------
 * 1. IBNR Development-Triangle Reserve Adequacy Gate (CL & BF Envelope)
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t n_years;               /* 2 .. ECON_IBNR_MAX_YEARS */
    uint32_t case_included_in_tri;  /* 1: tri[i,d] = paid[i] + case[i]; 0: tri[i,d] = paid[i] */
    uint32_t require_monotone_ldf;  /* 1: reject non-monotonic ldf[j] < ldf[j+1] */
    uint32_t reserved;
    int64_t  factor_scale;          /* > 0 (e.g. 1000000 = 1.0x) */
    int64_t  tail_factor_scaled;    /* >= factor_scale */
    int64_t  ldf_min_scaled;        /* >= 0 */
    int64_t  ldf_max_scaled;        /* >= ldf_min_scaled */
    int64_t  tri[ECON_IBNR_MAX_YEARS * ECON_IBNR_MAX_YEARS]; /* upper-left triangle: i + j < n_years */
    int64_t  paid_to_date[ECON_IBNR_MAX_YEARS];
    int64_t  case_reserve[ECON_IBNR_MAX_YEARS];
    int64_t  earned_premium[ECON_IBNR_MAX_YEARS];
    int64_t  elr_scaled[ECON_IBNR_MAX_YEARS];
    int64_t  ibnr_held;             /* Total carried IBNR reserve >= 0 */
} econ_r0_ibnr_req_t;

typedef struct {
    uint32_t n_years;
    uint32_t link_ratios_monotone;  /* 1 iff ldf[j] >= ldf[j+1] in exact Q */
    uint32_t link_ratios_bounded;   /* 1 iff ldf_min <= ldf[j] <= ldf_max in exact Q */
    uint32_t link_ratio_ok;         /* bounded && (!require_monotone_ldf || monotone) */
    uint32_t reserve_adequate;      /* 1 iff total_carried >= envelope_ult_lo */
    uint32_t prudent_envelope_ok;   /* 1 iff total_carried >= envelope_ult_hi */
    uint32_t ibnr_gate_ok;          /* link_ratio_ok && reserve_adequate */
    uint32_t vetoed;                /* 1 - ibnr_gate_ok */
    int64_t  total_paid;
    int64_t  total_case;
    int64_t  total_reported;
    int64_t  ibnr_held;
    int64_t  total_carried;         /* total_paid + total_case + ibnr_held */
    int64_t  ult_cl_lo;             /* sum_i floor(tri[i,d_i] * cdf_lo[d_i] / factor_scale) */
    int64_t  ult_cl_hi;             /* sum_i ceil(tri[i,d_i] * cdf_hi[d_i] / factor_scale) */
    int64_t  ult_bf_lo;             /* sum_i (tri[i,d_i] + floor(apriori_lo[i] * (cdf_lo[d_i]-S)/cdf_lo[d_i])) */
    int64_t  ult_bf_hi;             /* sum_i (tri[i,d_i] + ceil(apriori_hi[i] * (cdf_hi[d_i]-S)/cdf_hi[d_i])) */
    int64_t  envelope_ult_lo;       /* min(ult_cl_lo, ult_bf_lo) */
    int64_t  envelope_ult_hi;       /* max(ult_cl_hi, ult_bf_hi) */
    int64_t  required_ibnr_lb;      /* max(0, envelope_ult_lo - (total_paid + total_case)) */
    int64_t  required_ibnr_ub;      /* max(0, envelope_ult_hi - (total_paid + total_case)) */
    int64_t  reserve_margin_lb;     /* total_carried - envelope_ult_lo */
    int64_t  reserve_margin_ub;     /* total_carried - envelope_ult_hi */
    int64_t  ldf_floor[ECON_IBNR_MAX_YEARS];
    int64_t  ldf_ceil[ECON_IBNR_MAX_YEARS];
    int64_t  cdf_lo[ECON_IBNR_MAX_YEARS];
    int64_t  cdf_hi[ECON_IBNR_MAX_YEARS];
} econ_r0_ibnr_res_t;

int32_t econ_r0_ibnr_gate(const econ_r0_ibnr_req_t *req, econ_r0_ibnr_res_t *res);

/* --------------------------------------------------------------------------
 * 2. Multi-Peril Aggregate Stop-Loss (ASL) Conservation & Solvency Gate
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t n_perils;                     /* 1 .. ECON_ASL_MAX_PERILS */
    uint32_t deduct_retained_from_surplus; /* 1: effective_surplus = surplus - total_retained_loss */
    int64_t  attachment_point;             /* A >= 0 */
    int64_t  limit;                        /* L >= 0 */
    int64_t  surplus;                      /* Available capital/surplus */
    int64_t  required_reserve;             /* Required tail/IBNR reserve >= 0 */
    int64_t  peril_gross[ECON_ASL_MAX_PERILS];
    int64_t  peril_deductible[ECON_ASL_MAX_PERILS];
    int64_t  peril_sublimit[ECON_ASL_MAX_PERILS]; /* 0 = uncapped, >0 = per-peril cap */
} econ_r0_asl_req_t;

typedef struct {
    uint32_t n_perils;
    uint32_t conservation_ok;       /* ceded + total_retained == gross && primary + ceded + spillover == gross */
    uint32_t bounds_ok;             /* treaty_primary_ret <= attachment_point && ceded <= limit */
    uint32_t treaty_exhausted;      /* 1 iff spillover_agg_loss > 0 */
    uint32_t within_attachment;     /* 1 iff total_retained_loss <= attachment_point */
    uint32_t surplus_adequate;      /* 1 iff effective_surplus >= required_reserve */
    uint32_t asl_gate_ok;           /* conservation_ok && bounds_ok && surplus_adequate */
    uint32_t vetoed;                /* 1 - asl_gate_ok */
    int64_t  gross_agg_loss;
    int64_t  subject_agg_loss;
    int64_t  primary_peril_retained;
    int64_t  treaty_primary_ret;    /* min(subject_agg_loss, attachment_point) <= attachment_point */
    int64_t  ceded_agg_loss;        /* min(limit, max(0, subject_agg_loss - attachment_point)) <= limit */
    int64_t  spillover_agg_loss;    /* max(0, subject_agg_loss - attachment_point - limit) */
    int64_t  total_retained_loss;   /* gross_agg_loss - ceded_agg_loss */
    int64_t  effective_surplus;
    int64_t  required_reserve;
    int64_t  surplus_margin;        /* effective_surplus - required_reserve */
    int64_t  peril_subject[ECON_ASL_MAX_PERILS];
} econ_r0_asl_res_t;

int32_t econ_r0_asl_gate(const econ_r0_asl_req_t *req, econ_r0_asl_res_t *res);

/* --------------------------------------------------------------------------
 * 3. Joint Actuarial Reserve & Aggregate Reinsurance Guardrail
 * -------------------------------------------------------------------------- */

typedef struct {
    econ_r0_ibnr_req_t ibnr;
    econ_r0_asl_req_t  asl;
} econ_r0_ibnr_asl_req_t;

typedef struct {
    econ_r0_ibnr_res_t ibnr;
    econ_r0_asl_res_t  asl;
    int64_t  ibnr_shortfall;             /* max(0, envelope_ult_lo - total_carried) */
    int64_t  required_tail_ibnr_reserve; /* max(req->asl.required_reserve, ibnr_shortfall) */
    uint32_t guardrail_ok;               /* ibnr.ibnr_gate_ok && asl.asl_gate_ok */
    uint32_t vetoed;                     /* 1 - guardrail_ok */
} econ_r0_ibnr_asl_res_t;

int32_t econ_r0_ibnr_asl_guardrail(const econ_r0_ibnr_asl_req_t *req,
                                   econ_r0_ibnr_asl_res_t *res);

/* --------------------------------------------------------------------------
 * 4. Explicit-pay_len Binary Wire Codec ("EIBA") — Zero NSW / Zero len-4U
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t as_of_ymd;
    uint32_t n_years;
    uint32_t n_perils;
    uint32_t guardrail_ok;
    int64_t  total_carried;
    int64_t  envelope_ult_lo;
    int64_t  envelope_ult_hi;
    int64_t  gross_agg_loss;
    int64_t  ceded_agg_loss;
    int64_t  total_retained_loss;
    int64_t  effective_surplus;
    int64_t  required_tail_ibnr_reserve;
    int64_t  ldf_0_floor;
    int64_t  cdf_0_lo;
} econ_ibnr_asl_wire_summary_t;

int32_t econ_r0_ibnr_wire_pack(const uint8_t *payload, uint32_t pay_len,
                               uint8_t *out, size_t out_cap, size_t *out_len);

int32_t econ_r0_ibnr_wire_unpack(const uint8_t *in, size_t in_len,
                                 const uint8_t **out_payload, uint32_t *out_pay_len);

int32_t econ_r0_ibnr_asl_pack_summary(uint32_t as_of_ymd,
                                      const econ_r0_ibnr_asl_res_t *res,
                                      uint8_t *out, size_t out_cap, size_t *out_len);

int32_t econ_r0_ibnr_asl_unpack_summary(const uint8_t *in, size_t in_len,
                                        econ_ibnr_asl_wire_summary_t *out_summary);

#ifdef __cplusplus
}
#endif

#endif /* ECON_IBNR_ASL_RING0_H */
