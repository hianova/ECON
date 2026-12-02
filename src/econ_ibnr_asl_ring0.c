/* SPDX-License-Identifier: MIT */
#include "econ_ibnr_asl_ring0.h"

typedef math_r0_i128 econ_r0_i128;
typedef math_r0_u128 econ_r0_u128;

static int32_t econ_r0__u128_ceil_i64(econ_r0_u128 num, econ_r0_u128 den, int64_t *out) {
    if (den == (econ_r0_u128)0U || out == NULL) {
        return ECON_IBNR_ERR_INVALID;
    }
    econ_r0_u128 q = (econ_r0_u128)0U;
    econ_r0_u128 r = (econ_r0_u128)0U;
    math_r0_udivmod_u128(num, den, &q, &r);
    if (r > (econ_r0_u128)0U) {
        q += (econ_r0_u128)1U;
    }
    if (q > (econ_r0_u128)INT64_MAX) {
        return ECON_IBNR_ERR_OVERFLOW;
    }
    *out = (int64_t)q;
    return ECON_IBNR_OK;
}

static int32_t econ_r0__u128_floor_i64(econ_r0_u128 num, econ_r0_u128 den, int64_t *out) {
    if (den == (econ_r0_u128)0U || out == NULL) {
        return ECON_IBNR_ERR_INVALID;
    }
    econ_r0_u128 q = (econ_r0_u128)0U;
    econ_r0_u128 r = (econ_r0_u128)0U;
    math_r0_udivmod_u128(num, den, &q, &r);
    (void)r;
    if (q > (econ_r0_u128)INT64_MAX) {
        return ECON_IBNR_ERR_OVERFLOW;
    }
    *out = (int64_t)q;
    return ECON_IBNR_OK;
}

/* --------------------------------------------------------------------------
 * 1. IBNR Development-Triangle Reserve Adequacy Gate (CL & BF Envelope)
 * -------------------------------------------------------------------------- */

int32_t econ_r0_ibnr_gate(const econ_r0_ibnr_req_t *req, econ_r0_ibnr_res_t *res) {
    if (req == NULL || res == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    if (req->n_years < 2U || req->n_years > ECON_IBNR_MAX_YEARS) {
        return ECON_IBNR_ERR_BOUNDS;
    }
    if (req->factor_scale <= 0 || req->tail_factor_scaled < req->factor_scale ||
        req->ldf_min_scaled < 0 || req->ldf_max_scaled < req->ldf_min_scaled ||
        req->ibnr_held < 0) {
        return ECON_IBNR_ERR_INVALID;
    }

    uint32_t n = req->n_years;
    econ_r0_i128 tot_paid = (econ_r0_i128)0;
    econ_r0_i128 tot_case = (econ_r0_i128)0;
    econ_r0_i128 tot_rep = (econ_r0_i128)0;

    for (uint32_t i = 0U; i < n; ++i) {
        if (req->paid_to_date[i] < 0 || req->case_reserve[i] < 0 ||
            req->earned_premium[i] < 0 || req->elr_scaled[i] < 0) {
            return ECON_IBNR_ERR_INVALID;
        }
        uint32_t d = (n - 1U) - i;
        for (uint32_t j = 0U; j <= d; ++j) {
            int64_t val = req->tri[(size_t)i * (size_t)n + (size_t)j];
            if (val < 0) {
                return ECON_IBNR_ERR_INVALID;
            }
        }
        int64_t c_diag = req->tri[(size_t)i * (size_t)n + (size_t)d];
        econ_r0_i128 expected_diag =
            (req->case_included_in_tri != 0U)
                ? ((econ_r0_i128)req->paid_to_date[i] + (econ_r0_i128)req->case_reserve[i])
                : (econ_r0_i128)req->paid_to_date[i];
        if ((econ_r0_i128)c_diag != expected_diag) {
            return ECON_IBNR_ERR_INVALID;
        }
        tot_paid += (econ_r0_i128)req->paid_to_date[i];
        tot_case += (econ_r0_i128)req->case_reserve[i];
        tot_rep += (econ_r0_i128)c_diag;
    }

    econ_r0_i128 tot_carried = tot_paid + tot_case + (econ_r0_i128)req->ibnr_held;
    if (tot_carried > (econ_r0_i128)INT64_MAX) {
        return ECON_IBNR_ERR_OVERFLOW;
    }

    econ_r0_u128 num_arr[ECON_IBNR_MAX_YEARS];
    econ_r0_u128 den_arr[ECON_IBNR_MAX_YEARS];
    for (uint32_t j = 0U; j < ECON_IBNR_MAX_YEARS; ++j) {
        num_arr[j] = (econ_r0_u128)0U;
        den_arr[j] = (econ_r0_u128)0U;
    }

    bool ldf_bounded = true;
    bool ldf_monotone = true;
    econ_r0_u128 scale_u = (econ_r0_u128)req->factor_scale;
    econ_r0_u128 ldf_min_u = (econ_r0_u128)req->ldf_min_scaled;
    econ_r0_u128 ldf_max_u = (econ_r0_u128)req->ldf_max_scaled;

    for (uint32_t j = 0U; j + 1U < n; ++j) {
        uint32_t rows = (n - 1U) - j;
        econ_r0_u128 num_j = (econ_r0_u128)0U;
        econ_r0_u128 den_j = (econ_r0_u128)0U;
        for (uint32_t i = 0U; i < rows; ++i) {
            den_j += (econ_r0_u128)req->tri[(size_t)i * (size_t)n + (size_t)j];
            num_j += (econ_r0_u128)req->tri[(size_t)i * (size_t)n + (size_t)(j + 1U)];
        }
        if (den_j == (econ_r0_u128)0U) {
            return ECON_IBNR_ERR_INVALID;
        }
        num_arr[j] = num_j;
        den_arr[j] = den_j;

        /* Exact rational bounds check via cross-multiplication: lmin * den <= num * S <= lmax * den */
        if ((ldf_min_u * den_j > num_j * scale_u) || (num_j * scale_u > ldf_max_u * den_j)) {
            ldf_bounded = false;
        }
        /* Exact rational monotonicity across lags: num[j-1]/den[j-1] >= num[j]/den[j] */
        if (j > 0U) {
            if (num_arr[j - 1U] * den_j < num_j * den_arr[j - 1U]) {
                ldf_monotone = false;
            }
        }
    }

    math_r0_zero_bytes(res, sizeof(*res));
    res->n_years = n;
    res->total_paid = (int64_t)tot_paid;
    res->total_case = (int64_t)tot_case;
    res->total_reported = (int64_t)tot_rep;
    res->ibnr_held = req->ibnr_held;
    res->total_carried = (int64_t)tot_carried;
    res->link_ratios_monotone = ldf_monotone ? 1U : 0U;
    res->link_ratios_bounded = ldf_bounded ? 1U : 0U;
    res->link_ratio_ok =
        (ldf_bounded && (req->require_monotone_ldf == 0U || ldf_monotone)) ? 1U : 0U;

    for (uint32_t j = 0U; j + 1U < n; ++j) {
        int32_t rc_f = econ_r0__u128_floor_i64(num_arr[j] * scale_u, den_arr[j], &res->ldf_floor[j]);
        if (rc_f != ECON_IBNR_OK) {
            return rc_f;
        }
        int32_t rc_c = econ_r0__u128_ceil_i64(num_arr[j] * scale_u, den_arr[j], &res->ldf_ceil[j]);
        if (rc_c != ECON_IBNR_OK) {
            return rc_c;
        }
    }

    res->cdf_lo[n - 1U] = req->tail_factor_scaled;
    res->cdf_hi[n - 1U] = req->tail_factor_scaled;
    for (uint32_t k = 1U; k < n; ++k) {
        uint32_t j = (n - 1U) - k;
        int32_t rc_lo = econ_r0__u128_floor_i64(
            (econ_r0_u128)res->cdf_lo[j + 1U] * num_arr[j], den_arr[j], &res->cdf_lo[j]);
        if (rc_lo != ECON_IBNR_OK) {
            return rc_lo;
        }
        int32_t rc_hi = econ_r0__u128_ceil_i64(
            (econ_r0_u128)res->cdf_hi[j + 1U] * num_arr[j], den_arr[j], &res->cdf_hi[j]);
        if (rc_hi != ECON_IBNR_OK) {
            return rc_hi;
        }
    }

    econ_r0_i128 sum_cl_lo = (econ_r0_i128)0;
    econ_r0_i128 sum_cl_hi = (econ_r0_i128)0;
    econ_r0_i128 sum_bf_lo = (econ_r0_i128)0;
    econ_r0_i128 sum_bf_hi = (econ_r0_i128)0;

    for (uint32_t i = 0U; i < n; ++i) {
        uint32_t d = (n - 1U) - i;
        econ_r0_u128 c_diag = (econ_r0_u128)req->tri[(size_t)i * (size_t)n + (size_t)d];
        econ_r0_u128 cdf_l = (econ_r0_u128)res->cdf_lo[d];
        econ_r0_u128 cdf_h = (econ_r0_u128)res->cdf_hi[d];

        int64_t cl_lo_i = 0;
        int64_t cl_hi_i = 0;
        int32_t rc1 = econ_r0__u128_floor_i64(c_diag * cdf_l, scale_u, &cl_lo_i);
        if (rc1 != ECON_IBNR_OK) {
            return rc1;
        }
        int32_t rc2 = econ_r0__u128_ceil_i64(c_diag * cdf_h, scale_u, &cl_hi_i);
        if (rc2 != ECON_IBNR_OK) {
            return rc2;
        }
        sum_cl_lo += (econ_r0_i128)cl_lo_i;
        sum_cl_hi += (econ_r0_i128)cl_hi_i;

        econ_r0_u128 prem_elr = (econ_r0_u128)req->earned_premium[i] * (econ_r0_u128)req->elr_scaled[i];
        int64_t apriori_lo = 0;
        int64_t apriori_hi = 0;
        int32_t rc3 = econ_r0__u128_floor_i64(prem_elr, scale_u, &apriori_lo);
        if (rc3 != ECON_IBNR_OK) {
            return rc3;
        }
        int32_t rc4 = econ_r0__u128_ceil_i64(prem_elr, scale_u, &apriori_hi);
        if (rc4 != ECON_IBNR_OK) {
            return rc4;
        }

        int64_t bf_ibnr_lo = 0;
        if (cdf_l > scale_u) {
            int32_t rc5 = econ_r0__u128_floor_i64(
                (econ_r0_u128)apriori_lo * (cdf_l - scale_u), cdf_l, &bf_ibnr_lo);
            if (rc5 != ECON_IBNR_OK) {
                return rc5;
            }
        }
        int64_t bf_ibnr_hi = 0;
        if (cdf_h > scale_u) {
            int32_t rc6 = econ_r0__u128_ceil_i64(
                (econ_r0_u128)apriori_hi * (cdf_h - scale_u), cdf_h, &bf_ibnr_hi);
            if (rc6 != ECON_IBNR_OK) {
                return rc6;
            }
        }
        sum_bf_lo += (econ_r0_i128)c_diag + (econ_r0_i128)bf_ibnr_lo;
        sum_bf_hi += (econ_r0_i128)c_diag + (econ_r0_i128)bf_ibnr_hi;
    }

    if (sum_cl_lo > (econ_r0_i128)INT64_MAX || sum_cl_hi > (econ_r0_i128)INT64_MAX ||
        sum_bf_lo > (econ_r0_i128)INT64_MAX || sum_bf_hi > (econ_r0_i128)INT64_MAX) {
        return ECON_IBNR_ERR_OVERFLOW;
    }

    res->ult_cl_lo = (int64_t)sum_cl_lo;
    res->ult_cl_hi = (int64_t)sum_cl_hi;
    res->ult_bf_lo = (int64_t)sum_bf_lo;
    res->ult_bf_hi = (int64_t)sum_bf_hi;
    res->envelope_ult_lo = math_r0_min_i64(res->ult_cl_lo, res->ult_bf_lo);
    res->envelope_ult_hi = math_r0_max_i64(res->ult_cl_hi, res->ult_bf_hi);

    econ_r0_i128 paid_plus_case = tot_paid + tot_case;
    econ_r0_i128 req_lb = (econ_r0_i128)res->envelope_ult_lo - paid_plus_case;
    econ_r0_i128 req_ub = (econ_r0_i128)res->envelope_ult_hi - paid_plus_case;
    res->required_ibnr_lb = (req_lb > (econ_r0_i128)0) ? (int64_t)req_lb : 0;
    res->required_ibnr_ub = (req_ub > (econ_r0_i128)0) ? (int64_t)req_ub : 0;

    res->reserve_margin_lb = math_r0_sym_clamp_i128_to_i64(tot_carried - (econ_r0_i128)res->envelope_ult_lo);
    res->reserve_margin_ub = math_r0_sym_clamp_i128_to_i64(tot_carried - (econ_r0_i128)res->envelope_ult_hi);

    res->reserve_adequate = (tot_carried >= (econ_r0_i128)res->envelope_ult_lo) ? 1U : 0U;
    res->prudent_envelope_ok = (tot_carried >= (econ_r0_i128)res->envelope_ult_hi) ? 1U : 0U;
    res->ibnr_gate_ok = (res->link_ratio_ok != 0U && res->reserve_adequate != 0U) ? 1U : 0U;
    res->vetoed = (res->ibnr_gate_ok != 0U) ? 0U : 1U;
    return ECON_IBNR_OK;
}

/* --------------------------------------------------------------------------
 * 2. Multi-Peril Aggregate Stop-Loss (ASL) Conservation & Solvency Gate
 * -------------------------------------------------------------------------- */

int32_t econ_r0_asl_gate(const econ_r0_asl_req_t *req, econ_r0_asl_res_t *res) {
    if (req == NULL || res == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    if (req->n_perils == 0U || req->n_perils > ECON_ASL_MAX_PERILS) {
        return ECON_IBNR_ERR_BOUNDS;
    }
    if (req->attachment_point < 0 || req->limit < 0 || req->required_reserve < 0) {
        return ECON_IBNR_ERR_INVALID;
    }

    math_r0_zero_bytes(res, sizeof(*res));
    uint32_t np = req->n_perils;
    res->n_perils = np;
    res->required_reserve = req->required_reserve;

    econ_r0_i128 gross_sum = (econ_r0_i128)0;
    econ_r0_i128 subj_sum = (econ_r0_i128)0;
    for (uint32_t p = 0U; p < np; ++p) {
        int64_t g = req->peril_gross[p];
        int64_t ded = req->peril_deductible[p];
        int64_t sub = req->peril_sublimit[p];
        if (g < 0 || ded < 0 || sub < 0) {
            return ECON_IBNR_ERR_INVALID;
        }
        econ_r0_i128 g128 = (econ_r0_i128)g;
        econ_r0_i128 ded128 = (econ_r0_i128)ded;
        econ_r0_i128 net128 = (g128 > ded128) ? (g128 - ded128) : (econ_r0_i128)0;
        if (sub > 0 && net128 > (econ_r0_i128)sub) {
            net128 = (econ_r0_i128)sub;
        }
        res->peril_subject[p] = (int64_t)net128;
        gross_sum += g128;
        subj_sum += net128;
    }

    if (gross_sum > (econ_r0_i128)INT64_MAX || subj_sum > (econ_r0_i128)INT64_MAX) {
        return ECON_IBNR_ERR_OVERFLOW;
    }

    econ_r0_i128 att = (econ_r0_i128)req->attachment_point;
    econ_r0_i128 lim = (econ_r0_i128)req->limit;

    econ_r0_i128 primary_peril = gross_sum - subj_sum;
    econ_r0_i128 treaty_prim = (subj_sum < att) ? subj_sum : att;
    econ_r0_i128 excess = (subj_sum > att) ? (subj_sum - att) : (econ_r0_i128)0;
    econ_r0_i128 ceded = (excess < lim) ? excess : lim;
    econ_r0_i128 spill = (excess > lim) ? (excess - lim) : (econ_r0_i128)0;
    econ_r0_i128 total_ret = gross_sum - ceded;

    econ_r0_i128 eff_surp = (econ_r0_i128)req->surplus;
    if (req->deduct_retained_from_surplus != 0U) {
        eff_surp -= total_ret;
    }
    if (eff_surp < (econ_r0_i128)(INT64_MIN + 1) || eff_surp > (econ_r0_i128)INT64_MAX) {
        return ECON_IBNR_ERR_OVERFLOW;
    }

    res->gross_agg_loss = (int64_t)gross_sum;
    res->subject_agg_loss = (int64_t)subj_sum;
    res->primary_peril_retained = (int64_t)primary_peril;
    res->treaty_primary_ret = (int64_t)treaty_prim;
    res->ceded_agg_loss = (int64_t)ceded;
    res->spillover_agg_loss = (int64_t)spill;
    res->total_retained_loss = (int64_t)total_ret;
    res->effective_surplus = (int64_t)eff_surp;
    res->surplus_margin = math_r0_sym_clamp_i128_to_i64(eff_surp - (econ_r0_i128)req->required_reserve);

    bool cons_ok = ((ceded + total_ret == gross_sum) &&
                    (primary_peril + treaty_prim + ceded + spill == gross_sum));
    bool bnd_ok = (treaty_prim >= (econ_r0_i128)0 && treaty_prim <= att &&
                   ceded >= (econ_r0_i128)0 && ceded <= lim &&
                   total_ret >= (econ_r0_i128)0 && total_ret <= gross_sum);
    bool within_att = (total_ret <= att);
    bool surp_ok = (eff_surp >= (econ_r0_i128)req->required_reserve);

    res->conservation_ok = cons_ok ? 1U : 0U;
    res->bounds_ok = bnd_ok ? 1U : 0U;
    res->treaty_exhausted = (spill > (econ_r0_i128)0) ? 1U : 0U;
    res->within_attachment = within_att ? 1U : 0U;
    res->surplus_adequate = surp_ok ? 1U : 0U;
    res->asl_gate_ok = (cons_ok && bnd_ok && surp_ok) ? 1U : 0U;
    res->vetoed = (res->asl_gate_ok != 0U) ? 0U : 1U;
    return ECON_IBNR_OK;
}

/* --------------------------------------------------------------------------
 * 3. Joint Actuarial Reserve & Aggregate Reinsurance Guardrail
 * -------------------------------------------------------------------------- */

int32_t econ_r0_ibnr_asl_guardrail(const econ_r0_ibnr_asl_req_t *req,
                                   econ_r0_ibnr_asl_res_t *res) {
    if (req == NULL || res == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    math_r0_zero_bytes(res, sizeof(*res));

    int32_t rc1 = econ_r0_ibnr_gate(&req->ibnr, &res->ibnr);
    if (rc1 != ECON_IBNR_OK) {
        return rc1;
    }

    econ_r0_i128 sf128 = (econ_r0_i128)res->ibnr.envelope_ult_lo - (econ_r0_i128)res->ibnr.total_carried;
    int64_t shortfall = (sf128 > (econ_r0_i128)0) ? (int64_t)sf128 : 0;
    int64_t req_res = math_r0_max_i64(req->asl.required_reserve, shortfall);

    econ_r0_asl_req_t asl_eff;
    math_r0_zero_bytes(&asl_eff, sizeof(asl_eff));
    asl_eff.n_perils = req->asl.n_perils;
    asl_eff.deduct_retained_from_surplus = req->asl.deduct_retained_from_surplus;
    asl_eff.attachment_point = req->asl.attachment_point;
    asl_eff.limit = req->asl.limit;
    asl_eff.surplus = req->asl.surplus;
    asl_eff.required_reserve = req->asl.required_reserve;
    for (uint32_t p = 0U; p < ECON_ASL_MAX_PERILS; ++p) {
        asl_eff.peril_gross[p] = req->asl.peril_gross[p];
        asl_eff.peril_deductible[p] = req->asl.peril_deductible[p];
        asl_eff.peril_sublimit[p] = req->asl.peril_sublimit[p];
    }
    asl_eff.required_reserve = req_res;

    int32_t rc2 = econ_r0_asl_gate(&asl_eff, &res->asl);
    if (rc2 != ECON_IBNR_OK) {
        return rc2;
    }

    res->ibnr_shortfall = shortfall;
    res->required_tail_ibnr_reserve = req_res;
    res->guardrail_ok = (res->ibnr.ibnr_gate_ok != 0U && res->asl.asl_gate_ok != 0U) ? 1U : 0U;
    res->vetoed = (res->guardrail_ok != 0U) ? 0U : 1U;
    return ECON_IBNR_OK;
}

/* --------------------------------------------------------------------------
 * 4. Explicit-pay_len Binary Wire Codec ("EIBA") — Zero NSW / Zero len-4U
 * -------------------------------------------------------------------------- */

int32_t econ_r0_ibnr_wire_pack(const uint8_t *payload, uint32_t pay_len,
                               uint8_t *out, size_t out_cap, size_t *out_len) {
    if (out == NULL || out_len == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    if (pay_len > ECON_IBNR_WIRE_MAX_PAYLOAD || (pay_len > 0U && payload == NULL)) {
        return ECON_IBNR_ERR_WIRE;
    }
    size_t body_len = (size_t)ECON_IBNR_WIRE_HDR_BYTES + (size_t)pay_len;
    size_t total_len = body_len + (size_t)ECON_IBNR_WIRE_CSUM_BYTES;
    if (out_cap < total_len) {
        return ECON_IBNR_ERR_BOUNDS;
    }

    flow_ir_wire_write_le32(out + 0U, ECON_IBNR_WIRE_MAGIC);
    flow_ir_wire_write_le32(out + 4U, ECON_IBNR_WIRE_VERSION);
    flow_ir_wire_write_le32(out + 8U, pay_len);
    if (pay_len > 0U) {
        math_r0_copy_bytes(out + (size_t)ECON_IBNR_WIRE_HDR_BYTES, payload, (size_t)pay_len);
    }
    uint32_t crc = flow_data_env_crc32(out, body_len);
    flow_ir_wire_write_le32(out + body_len, crc);
    *out_len = total_len;
    return ECON_IBNR_OK;
}

int32_t econ_r0_ibnr_wire_unpack(const uint8_t *in, size_t in_len,
                                 const uint8_t **out_payload, uint32_t *out_pay_len) {
    if (in == NULL || out_payload == NULL || out_pay_len == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    if (in_len < (size_t)ECON_IBNR_WIRE_MIN_BYTES) {
        return ECON_IBNR_ERR_WIRE;
    }
    uint32_t magic = flow_ir_wire_read_le32(in + 0U);
    uint32_t ver = flow_ir_wire_read_le32(in + 4U);
    uint32_t pay_len = flow_ir_wire_read_le32(in + 8U);
    if (magic != ECON_IBNR_WIRE_MAGIC || ver != ECON_IBNR_WIRE_VERSION ||
        pay_len > ECON_IBNR_WIRE_MAX_PAYLOAD) {
        return ECON_IBNR_ERR_WIRE;
    }
    size_t body_len = (size_t)ECON_IBNR_WIRE_HDR_BYTES + (size_t)pay_len;
    size_t expected_len = body_len + (size_t)ECON_IBNR_WIRE_CSUM_BYTES;
    if (in_len != expected_len) {
        return ECON_IBNR_ERR_WIRE;
    }
    uint32_t calc_crc = flow_data_env_crc32(in, body_len);
    uint32_t got_crc = flow_ir_wire_read_le32(in + body_len);
    if (calc_crc != got_crc) {
        return ECON_IBNR_ERR_WIRE;
    }
    *out_payload = in + (size_t)ECON_IBNR_WIRE_HDR_BYTES;
    *out_pay_len = pay_len;
    return ECON_IBNR_OK;
}

int32_t econ_r0_ibnr_asl_pack_summary(uint32_t as_of_ymd,
                                      const econ_r0_ibnr_asl_res_t *res,
                                      uint8_t *out, size_t out_cap, size_t *out_len) {
    if (res == NULL || out == NULL || out_len == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    uint8_t buf[ECON_IBNR_WIRE_SUMMARY_BYTES];
    math_r0_zero_bytes(buf, sizeof(buf));
    flow_ir_wire_write_le32(buf + 0U, as_of_ymd);
    flow_ir_wire_write_le32(buf + 4U, res->ibnr.n_years);
    flow_ir_wire_write_le32(buf + 8U, res->asl.n_perils);
    flow_ir_wire_write_le32(buf + 12U, res->guardrail_ok);
    flow_ir_wire_write_le64(buf + 16U, (uint64_t)res->ibnr.total_carried);
    flow_ir_wire_write_le64(buf + 24U, (uint64_t)res->ibnr.envelope_ult_lo);
    flow_ir_wire_write_le64(buf + 32U, (uint64_t)res->ibnr.envelope_ult_hi);
    flow_ir_wire_write_le64(buf + 40U, (uint64_t)res->asl.gross_agg_loss);
    flow_ir_wire_write_le64(buf + 48U, (uint64_t)res->asl.ceded_agg_loss);
    flow_ir_wire_write_le64(buf + 56U, (uint64_t)res->asl.total_retained_loss);
    flow_ir_wire_write_le64(buf + 64U, (uint64_t)res->asl.effective_surplus);
    flow_ir_wire_write_le64(buf + 72U, (uint64_t)res->required_tail_ibnr_reserve);
    flow_ir_wire_write_le64(buf + 80U, (uint64_t)res->ibnr.ldf_floor[0]);
    flow_ir_wire_write_le64(buf + 88U, (uint64_t)res->ibnr.cdf_lo[0]);
    return econ_r0_ibnr_wire_pack(buf, ECON_IBNR_WIRE_SUMMARY_BYTES, out, out_cap, out_len);
}

int32_t econ_r0_ibnr_asl_unpack_summary(const uint8_t *in, size_t in_len,
                                        econ_ibnr_asl_wire_summary_t *out_summary) {
    if (in == NULL || out_summary == NULL) {
        return ECON_IBNR_ERR_NULL;
    }
    const uint8_t *pay = NULL;
    uint32_t pay_len = 0U;
    int32_t rc = econ_r0_ibnr_wire_unpack(in, in_len, &pay, &pay_len);
    if (rc != ECON_IBNR_OK) {
        return rc;
    }
    if (pay_len != ECON_IBNR_WIRE_SUMMARY_BYTES) {
        return ECON_IBNR_ERR_WIRE;
    }
    out_summary->as_of_ymd = flow_ir_wire_read_le32(pay + 0U);
    out_summary->n_years = flow_ir_wire_read_le32(pay + 4U);
    out_summary->n_perils = flow_ir_wire_read_le32(pay + 8U);
    out_summary->guardrail_ok = flow_ir_wire_read_le32(pay + 12U);
    out_summary->total_carried = (int64_t)flow_ir_wire_read_le64(pay + 16U);
    out_summary->envelope_ult_lo = (int64_t)flow_ir_wire_read_le64(pay + 24U);
    out_summary->envelope_ult_hi = (int64_t)flow_ir_wire_read_le64(pay + 32U);
    out_summary->gross_agg_loss = (int64_t)flow_ir_wire_read_le64(pay + 40U);
    out_summary->ceded_agg_loss = (int64_t)flow_ir_wire_read_le64(pay + 48U);
    out_summary->total_retained_loss = (int64_t)flow_ir_wire_read_le64(pay + 56U);
    out_summary->effective_surplus = (int64_t)flow_ir_wire_read_le64(pay + 64U);
    out_summary->required_tail_ibnr_reserve = (int64_t)flow_ir_wire_read_le64(pay + 72U);
    out_summary->ldf_0_floor = (int64_t)flow_ir_wire_read_le64(pay + 80U);
    out_summary->cdf_0_lo = (int64_t)flow_ir_wire_read_le64(pay + 88U);
    return ECON_IBNR_OK;
}
