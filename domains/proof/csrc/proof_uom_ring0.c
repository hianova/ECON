/* SPDX-License-Identifier: MIT */
#include "../include/proof_uom_ring0.h"

/* ============================================================================
 * Internal Pure-GPR Helpers (0 libc, 0 float, 0 udiv/sdiv, 0 indirect calls)
 * ============================================================================ */

static uint32_t proof_r0_fnv1a32_bytes(const uint8_t *data, size_t len) {
    uint32_t h = UINT32_C(2166136261);
    for (size_t i = 0U; i < len; ++i) {
        h ^= (uint32_t)data[i];
        h *= UINT32_C(16777619);
    }
    return h;
}

static uint64_t proof_r0_udiv_round_u128(math_r0_u128 num, math_r0_u128 den) {
    if (den == (math_r0_u128)0U) {
        return UINT64_C(0);
    }
    math_r0_u128 q = math_r0_udiv_u128(num + (den >> 1U), den);
    return math_r0_u128_to_u64_sat(q);
}

/*
 * Project 4 non-negative efficiency/inverse-dispersion scores onto the bounded
 * simplex: sum(w_i) == 10000 bps and every w_i >= 1000 bps.
 * Allocates the 4000-bps floor first, then distributes the 6000-bps residual
 * proportionally via exact floor + deterministic remainder tie-break.
 */
int32_t proof_r0_project_bounded_simplex(
    const uint64_t scores_q16[PROOF_NUM_PILLARS],
    uint32_t out_weights_bps[PROOF_NUM_PILLARS]) {
    if (scores_q16 == NULL || out_weights_bps == NULL) {
        return PROOF_R0_ERR_NULL;
    }

    math_r0_u128 total_score = (math_r0_u128)0U;
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        total_score += (math_r0_u128)scores_q16[i];
    }

    if (total_score == (math_r0_u128)0U) {
        for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
            out_weights_bps[i] = UINT32_C(2500);
        }
        return PROOF_R0_OK;
    }

    const math_r0_u128 slack = (math_r0_u128)(PROOF_BPS_ONE - (PROOF_NUM_PILLARS * PROOF_MIN_WEIGHT_BPS));
    math_r0_u128 rems[PROOF_NUM_PILLARS];
    uint32_t used_slack = 0U;

    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        math_r0_u128 scaled = (math_r0_u128)scores_q16[i] * slack;
        math_r0_u128 q = (math_r0_u128)0U;
        math_r0_u128 r = (math_r0_u128)0U;
        math_r0_udivmod_u128(scaled, total_score, &q, &r);
        uint32_t add_w = (uint32_t)q;
        out_weights_bps[i] = PROOF_MIN_WEIGHT_BPS + add_w;
        used_slack += add_w;
        rems[i] = r;
    }

    uint32_t rem_needed = (uint32_t)slack - used_slack;
    uint8_t picked[PROOF_NUM_PILLARS];
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        picked[i] = UINT8_C(0);
    }

    for (uint32_t step = 0U; step < rem_needed; ++step) {
        uint32_t best_idx = 0U;
        bool found = false;
        for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
            if (picked[i] != UINT8_C(0)) {
                continue;
            }
            if (!found || rems[i] > rems[best_idx]) {
                best_idx = i;
                found = true;
            }
        }
        if (found) {
            out_weights_bps[best_idx] += 1U;
            picked[best_idx] = UINT8_C(1);
        }
    }

    uint32_t check_sum = 0U;
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        if (out_weights_bps[i] < PROOF_MIN_WEIGHT_BPS ||
            out_weights_bps[i] > PROOF_MAX_WEIGHT_BPS) {
            return PROOF_R0_ERR_WEIGHTS;
        }
        check_sum += out_weights_bps[i];
    }
    if (check_sum != PROOF_BPS_ONE) {
        return PROOF_R0_ERR_WEIGHTS;
    }
    return PROOF_R0_OK;
}

int32_t proof_r0_calibrate_uom(
    const proof_uom_req_t *req,
    proof_uom_res_t *res) {
    if (req == NULL || res == NULL) {
        return PROOF_R0_ERR_NULL;
    }

    math_r0_zero_bytes(res, sizeof(*res));

    if (req->as_of_ts == UINT64_C(0) ||
        (req->mode != PROOF_MODE_FIXED && req->mode != PROOF_MODE_CAUSAL_MDL) ||
        req->n_hist > PROOF_MAX_HIST) {
        return PROOF_R0_ERR_INVALID;
    }

    /* Strict-causal boundary: reject any current pillar or historical point > as_of_ts */
    uint64_t min_p = UINT64_MAX;
    uint64_t max_p = UINT64_C(0);
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        if (req->pillar_q16[i] == UINT64_C(0)) {
            return PROOF_R0_ERR_BOUNDS;
        }
        if (req->pillar_ts[i] == UINT64_C(0) || req->pillar_ts[i] > req->as_of_ts) {
            return PROOF_R0_ERR_FUTURE;
        }
        if (req->pillar_q16[i] < min_p) {
            min_p = req->pillar_q16[i];
        }
        if (req->pillar_q16[i] > max_p) {
            max_p = req->pillar_q16[i];
        }
    }

    for (uint32_t t = 0U; t < req->n_hist; ++t) {
        if (req->hist_ts[t] == UINT64_C(0) || req->hist_ts[t] > req->as_of_ts) {
            return PROOF_R0_ERR_FUTURE;
        }
        for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
            if (req->hist_q16[t][i] == UINT64_C(0)) {
                return PROOF_R0_ERR_BOUNDS;
            }
        }
    }

    uint32_t w_bps[PROOF_NUM_PILLARS];
    uint64_t disp_sum = UINT64_C(0);

    if (req->mode == PROOF_MODE_FIXED || req->n_hist < 2U) {
        for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
            w_bps[i] = UINT32_C(2500);
        }
        res->causal_disp_q16 = PROOF_Q16_ONE;
    } else {
        /* Causal inverse-MAD score across consecutive causal deltas (minimal MDL step variance) */
        uint64_t scores_q16[PROOF_NUM_PILLARS];
        const math_r0_u128 n_deltas = (math_r0_u128)(req->n_hist - 1U);
        const uint64_t eps_q16 = UINT64_C(656); /* ~1% floor to keep inverse variance finite */

        for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
            math_r0_u128 mad_sum_q16 = (math_r0_u128)0U;
            for (uint32_t t = 1U; t < req->n_hist; ++t) {
                uint64_t prev = req->hist_q16[t - 1U][i];
                uint64_t curr = req->hist_q16[t][i];
                uint64_t diff = (curr >= prev) ? (curr - prev) : (prev - curr);
                /* Normalized absolute change in Q16: diff * 2^16 / prev */
                uint64_t rel_q16 = proof_r0_udiv_round_u128(
                    ((math_r0_u128)diff) << 16U, (math_r0_u128)prev);
                mad_sum_q16 += (math_r0_u128)rel_q16;
            }
            uint64_t mean_abs_q16 = proof_r0_udiv_round_u128(mad_sum_q16, n_deltas);
            disp_sum += mean_abs_q16;
            uint64_t denom_q16 = mean_abs_q16 + eps_q16;
            /* score_q16 = (2^32) / denom_q16 */
            scores_q16[i] = proof_r0_udiv_round_u128(
                (math_r0_u128)PROOF_Q32_ONE, (math_r0_u128)denom_q16);
        }

        int32_t wrc = proof_r0_project_bounded_simplex(scores_q16, w_bps);
        if (wrc != PROOF_R0_OK) {
            return wrc;
        }
        res->causal_disp_q16 = proof_r0_udiv_round_u128(
            (math_r0_u128)disp_sum, (math_r0_u128)PROOF_NUM_PILLARS);
    }

    math_r0_u128 weighted_sum_q16 = (math_r0_u128)0U;
    uint32_t wsum_check = 0U;
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        res->weights_bps[i] = w_bps[i];
        wsum_check += w_bps[i];
        weighted_sum_q16 += (math_r0_u128)w_bps[i] * (math_r0_u128)req->pillar_q16[i];
    }

    uint64_t u_q32 = proof_r0_udiv_round_u128(
        weighted_sum_q16 << 16U, (math_r0_u128)PROOF_BPS_ONE);
    uint64_t u_q16 = (u_q32 + UINT64_C(32768)) >> 16U;

    uint32_t bounds_ok = (u_q16 >= min_p && u_q16 <= max_p) ? 1U : 0U;
    uint32_t weights_ok = (wsum_check == PROOF_BPS_ONE) ? 1U : 0U;

    res->as_of_ts = req->as_of_ts;
    res->mode = req->mode;
    res->u_q32 = u_q32;
    res->u_q16 = u_q16;
    res->min_pillar_q16 = min_p;
    res->max_pillar_q16 = max_p;
    res->weights_ok = weights_ok;
    res->bounds_ok = bounds_ok;
    res->causal_ok = 1U;
    return (weights_ok == 1U && bounds_ok == 1U) ? PROOF_R0_OK : PROOF_R0_ERR_BOUNDS;
}

int32_t proof_r0_eval_clear_arch(
    const proof_clear_arch_req_t *req,
    proof_clear_arch_res_t *res) {
    if (req == NULL || res == NULL) {
        return PROOF_R0_ERR_NULL;
    }
    math_r0_zero_bytes(res, sizeof(*res));

    uint64_t shortfall = (req->liability_q16 > req->reserve_q16)
                             ? (req->liability_q16 - req->reserve_q16)
                             : UINT64_C(0);
    uint64_t gap_q16 = ((uint64_t)req->duration_gap_days) << 16U;
    uint64_t entropy = shortfall + gap_q16;

    math_r0_u128 ext128 = (req->n_peers > 1U)
                              ? ((math_r0_u128)(req->n_peers - 1U) *
                                 (math_r0_u128)req->per_peer_relay_cost_q16)
                              : (math_r0_u128)0U;
    uint64_t externality = math_r0_u128_to_u64_sat(ext128);
    math_r0_u128 total128 = (math_r0_u128)req->local_verify_cost_q16 +
                            (math_r0_u128)externality +
                            (math_r0_u128)entropy;

    res->shortfall_q16 = shortfall;
    res->verify_entropy_q16 = entropy;
    res->externality_cost_q16 = externality;
    res->total_friction_q16 = math_r0_u128_to_u64_sat(total128);
    res->info_insensitive_ok = (shortfall == UINT64_C(0) &&
                                req->duration_gap_days == 0U)
                                   ? 1U
                                   : 0U;
    return PROOF_R0_OK;
}

int32_t proof_r0_pack_wire(
    const proof_uom_res_t *res,
    uint8_t *buf,
    size_t cap,
    size_t *out_len) {
    if (res == NULL || buf == NULL || out_len == NULL) {
        return PROOF_R0_ERR_NULL;
    }
    if (res->weights_ok != 1U || res->bounds_ok != 1U || res->causal_ok != 1U ||
        res->as_of_ts == UINT64_C(0)) {
        return PROOF_R0_ERR_INVALID;
    }
    if (cap < 16U) {
        return PROOF_R0_ERR_WIRE;
    }

    flow_ir_wire_write_le32(buf + 0U, PROOF_WIRE_MAGIC);
    flow_ir_wire_write_le32(buf + 4U, PROOF_WIRE_VERSION);
    flow_ir_wire_write_le32(buf + 8U, UINT32_C(0)); /* payload_len patched below */
    size_t pos = 12U;

    if (!flow_wire_put_varu64(buf, cap, &pos, res->as_of_ts) ||
        !flow_wire_put_varu32(buf, cap, &pos, res->mode)) {
        return PROOF_R0_ERR_WIRE;
    }
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        if (!flow_wire_put_varu32(buf, cap, &pos, res->weights_bps[i])) {
            return PROOF_R0_ERR_WIRE;
        }
    }
    if (!flow_wire_put_varu64(buf, cap, &pos, res->u_q32) ||
        !flow_wire_put_varu64(buf, cap, &pos, res->u_q16) ||
        !flow_wire_put_varu64(buf, cap, &pos, res->min_pillar_q16) ||
        !flow_wire_put_varu64(buf, cap, &pos, res->max_pillar_q16) ||
        !flow_wire_put_varu64(buf, cap, &pos, res->causal_disp_q16)) {
        return PROOF_R0_ERR_WIRE;
    }
    if (pos + 4U > cap || pos > PROOF_WIRE_MAX_BYTES - 4U) {
        return PROOF_R0_ERR_WIRE;
    }
    uint32_t pay_len = (uint32_t)pos - UINT32_C(12);
    flow_ir_wire_write_le32(buf + 8U, pay_len);
    uint32_t csum = proof_r0_fnv1a32_bytes(buf, pos);
    flow_ir_wire_write_le32(buf + pos, csum);
    pos += 4U;
    *out_len = pos;
    return PROOF_R0_OK;
}

int32_t proof_r0_unpack_wire(
    const uint8_t *buf,
    uint32_t len,
    proof_uom_res_t *out_res) {
    if (buf == NULL || out_res == NULL) {
        return PROOF_R0_ERR_NULL;
    }
    math_r0_zero_bytes(out_res, sizeof(*out_res));
    if (len < 16U || len > PROOF_WIRE_MAX_BYTES) {
        return PROOF_R0_ERR_WIRE;
    }

    uint32_t magic = flow_ir_wire_read_le32(buf + 0U);
    uint32_t ver = flow_ir_wire_read_le32(buf + 4U);
    uint32_t pay_len = flow_ir_wire_read_le32(buf + 8U);
    if (magic != PROOF_WIRE_MAGIC || ver != PROOF_WIRE_VERSION ||
        pay_len < 4U || pay_len > (PROOF_WIRE_MAX_BYTES - 16U)) {
        return PROOF_R0_ERR_WIRE;
    }
    uint64_t expected_total = UINT64_C(16) + (uint64_t)pay_len;
    if ((uint64_t)len != expected_total) {
        return PROOF_R0_ERR_WIRE;
    }

    const size_t end = (size_t)UINT64_C(12) + (size_t)pay_len;
    uint32_t got_csum = flow_ir_wire_read_le32(buf + end);
    uint32_t exp_csum = proof_r0_fnv1a32_bytes(buf, end);
    if (got_csum != exp_csum) {
        return PROOF_R0_ERR_WIRE;
    }
    size_t pos = 12U;
    uint64_t as_of = UINT64_C(0);
    uint32_t mode = 0U;
    if (!flow_wire_get_varu64(buf, end, &pos, &as_of) ||
        !flow_wire_get_varu32(buf, end, &pos, &mode) ||
        as_of == UINT64_C(0) ||
        (mode != PROOF_MODE_FIXED && mode != PROOF_MODE_CAUSAL_MDL)) {
        return PROOF_R0_ERR_WIRE;
    }

    uint32_t wsum = 0U;
    for (uint32_t i = 0U; i < PROOF_NUM_PILLARS; ++i) {
        uint32_t wi = 0U;
        if (!flow_wire_get_varu32(buf, end, &pos, &wi) ||
            wi < PROOF_MIN_WEIGHT_BPS || wi > PROOF_MAX_WEIGHT_BPS) {
            return PROOF_R0_ERR_WEIGHTS;
        }
        out_res->weights_bps[i] = wi;
        wsum += wi;
    }
    if (wsum != PROOF_BPS_ONE) {
        return PROOF_R0_ERR_WEIGHTS;
    }

    if (!flow_wire_get_varu64(buf, end, &pos, &out_res->u_q32) ||
        !flow_wire_get_varu64(buf, end, &pos, &out_res->u_q16) ||
        !flow_wire_get_varu64(buf, end, &pos, &out_res->min_pillar_q16) ||
        !flow_wire_get_varu64(buf, end, &pos, &out_res->max_pillar_q16) ||
        !flow_wire_get_varu64(buf, end, &pos, &out_res->causal_disp_q16) ||
        pos != end) {
        return PROOF_R0_ERR_WIRE;
    }

    if (out_res->u_q16 < out_res->min_pillar_q16 ||
        out_res->u_q16 > out_res->max_pillar_q16) {
        return PROOF_R0_ERR_BOUNDS;
    }

    out_res->as_of_ts = as_of;
    out_res->mode = mode;
    out_res->weights_ok = 1U;
    out_res->bounds_ok = 1U;
    out_res->causal_ok = 1U;
    return PROOF_R0_OK;
}
