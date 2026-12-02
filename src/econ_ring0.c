/* SPDX-License-Identifier: MIT */
#include "econ_ring0.h"

typedef math_r0_i128 econ_r0_i128;
typedef math_r0_u128 econ_r0_u128;

/* --------------------------------------------------------------------------
 * 1. Excess-of-Loss (XoL) Reinsurance Layering
 * -------------------------------------------------------------------------- */

int32_t econ_r0_xol_single(int64_t gross_loss, int64_t retention, int64_t limit,
                           int64_t *out_cedent, int64_t *out_reinsurer,
                           int64_t *out_spillover) {
    if (gross_loss < 0 || retention < 0 || limit < 0) {
        return ECON_R0_ERR_INVALID;
    }
    econ_r0_i128 g = (econ_r0_i128)gross_loss;
    econ_r0_i128 r = (econ_r0_i128)retention;
    econ_r0_i128 l = (econ_r0_i128)limit;

    econ_r0_i128 excess = (g > r) ? (g - r) : (econ_r0_i128)0;
    econ_r0_i128 reins = (excess < l) ? excess : l;
    econ_r0_i128 spill = (excess > l) ? (excess - l) : (econ_r0_i128)0;
    econ_r0_i128 cedent = g - reins;

    if (out_cedent != NULL) {
        *out_cedent = (int64_t)cedent;
    }
    if (out_reinsurer != NULL) {
        *out_reinsurer = (int64_t)reins;
    }
    if (out_spillover != NULL) {
        *out_spillover = (int64_t)spill;
    }
    return ECON_R0_OK;
}

int32_t econ_r0_xol_tower(const econ_r0_xol_req_t *req, econ_r0_xol_res_t *res) {
    if (req == NULL || res == NULL) {
        return ECON_R0_ERR_NULL;
    }
    if (req->n_layers == 0U || req->n_layers > ECON_R0_MAX_XOL_LAYERS) {
        return ECON_R0_ERR_BOUNDS;
    }
    if (req->gross_loss < 0) {
        return ECON_R0_ERR_INVALID;
    }

    math_r0_zero_bytes(res, sizeof(*res));
    res->gross_loss = req->gross_loss;
    res->n_layers = req->n_layers;

    econ_r0_i128 prev_top = (econ_r0_i128)0;
    for (uint32_t i = 0U; i < req->n_layers; ++i) {
        int64_t r = req->layers[i].retention;
        int64_t l = req->layers[i].limit;
        if (r < 0 || l < 0) {
            return ECON_R0_ERR_INVALID;
        }
        econ_r0_i128 r128 = (econ_r0_i128)r;
        econ_r0_i128 l128 = (econ_r0_i128)l;
        if (r128 < prev_top) {
            return ECON_R0_ERR_INVALID;
        }
        prev_top = r128 + l128;
    }

    econ_r0_i128 g = (econ_r0_i128)req->gross_loss;
    econ_r0_i128 r0 = (econ_r0_i128)req->layers[0].retention;
    res->primary_retention = (int64_t)((g < r0) ? g : r0);
    res->top_spillover = (int64_t)((g > prev_top) ? (g - prev_top) : (econ_r0_i128)0);

    econ_r0_i128 total_reins = (econ_r0_i128)0;
    for (uint32_t i = 0U; i < req->n_layers; ++i) {
        int64_t ced = 0;
        int64_t reins = 0;
        int64_t spill = 0;
        int32_t rc = econ_r0_xol_single(req->gross_loss,
                                        req->layers[i].retention,
                                        req->layers[i].limit,
                                        &ced, &reins, &spill);
        if (rc != ECON_R0_OK) {
            return rc;
        }
        (void)ced;
        (void)spill;
        res->layer_ceded[i] = reins;
        total_reins += (econ_r0_i128)reins;
        if (reins > 0) {
            res->active_layers += 1U;
        }
        econ_r0_i128 top_i = (econ_r0_i128)req->layers[i].retention +
                             (econ_r0_i128)req->layers[i].limit;
        if (req->layers[i].limit > 0 && g >= top_i) {
            res->layer_exhausted[i] = 1U;
            res->exhausted_layers += 1U;
        }
    }

    if (total_reins > g || total_reins > (econ_r0_i128)INT64_MAX) {
        return ECON_R0_ERR_OVERFLOW;
    }
    res->total_reinsurer = (int64_t)total_reins;
    res->total_cedent = (int64_t)(g - total_reins);
    res->conservation_ok =
        (((econ_r0_i128)res->total_cedent + (econ_r0_i128)res->total_reinsurer) == g)
            ? 1U
            : 0U;
    return ECON_R0_OK;
}

/* --------------------------------------------------------------------------
 * 2. Eisenberg-Noe Monotone Integer Interbank Clearing
 * -------------------------------------------------------------------------- */

static void econ_r0__clear_step(uint32_t nb,
                                const econ_r0_clearing_req_t *req,
                                const int64_t p_bar[ECON_R0_MAX_BANKS],
                                const int64_t p_in[ECON_R0_MAX_BANKS],
                                int64_t p_out[ECON_R0_MAX_BANKS],
                                int64_t inflow_out[ECON_R0_MAX_BANKS],
                                int64_t equity_out[ECON_R0_MAX_BANKS]) {
    for (uint32_t i = 0U; i < nb; ++i) {
        econ_r0_i128 inflow = (econ_r0_i128)0;
        for (uint32_t j = 0U; j < nb; ++j) {
            if (p_bar[j] > 0 && p_in[j] > 0) {
                int64_t l_ji = req->L[(size_t)j * (size_t)nb + (size_t)i];
                if (l_ji > 0) {
                    econ_r0_u128 num = (econ_r0_u128)l_ji * (econ_r0_u128)p_in[j];
                    econ_r0_u128 share = math_r0_udiv_u128(num, (econ_r0_u128)p_bar[j]);
                    inflow += (econ_r0_i128)share;
                }
            }
        }
        econ_r0_i128 assets = (econ_r0_i128)req->ext_assets[i] + inflow;
        econ_r0_i128 pb = (econ_r0_i128)p_bar[i];
        econ_r0_i128 pay = (pb < assets) ? pb : assets;
        econ_r0_i128 eq = assets - pay;

        inflow_out[i] = (int64_t)inflow;
        p_out[i] = (int64_t)pay;
        equity_out[i] = (int64_t)eq;
    }
}

static uint32_t econ_r0__run_fp(uint32_t nb,
                                const econ_r0_clearing_req_t *req,
                                const int64_t p_bar[ECON_R0_MAX_BANKS],
                                uint32_t max_iters,
                                bool init_upper,
                                int64_t p_out[ECON_R0_MAX_BANKS],
                                int64_t inflow_out[ECON_R0_MAX_BANKS],
                                int64_t equity_out[ECON_R0_MAX_BANKS],
                                uint32_t *out_rounds,
                                uint32_t *out_first_round_def_mask) {
    int64_t cur[ECON_R0_MAX_BANKS];
    int64_t nxt[ECON_R0_MAX_BANKS];
    int64_t inf[ECON_R0_MAX_BANKS];
    int64_t eq[ECON_R0_MAX_BANKS];
    math_r0_zero_bytes(cur, sizeof(cur));
    math_r0_zero_bytes(nxt, sizeof(nxt));
    math_r0_zero_bytes(inf, sizeof(inf));
    math_r0_zero_bytes(eq, sizeof(eq));

    for (uint32_t i = 0U; i < nb; ++i) {
        cur[i] = init_upper ? p_bar[i] : 0;
    }

    uint32_t converged = 0U;
    uint32_t rounds = 0U;
    for (uint32_t it = 0U; it < max_iters; ++it) {
        econ_r0__clear_step(nb, req, p_bar, cur, nxt, inf, eq);
        if (it == 0U && out_first_round_def_mask != NULL) {
            uint32_t mask = 0U;
            for (uint32_t i = 0U; i < nb; ++i) {
                if (nxt[i] < p_bar[i]) {
                    mask |= (UINT32_C(1) << i);
                }
            }
            *out_first_round_def_mask = mask;
        }
        bool same = true;
        for (uint32_t i = 0U; i < nb; ++i) {
            if (nxt[i] != cur[i]) {
                same = false;
            }
            cur[i] = nxt[i];
        }
        rounds = it + 1U;
        if (same) {
            converged = 1U;
            break;
        }
    }

    if (converged == 0U) {
        econ_r0__clear_step(nb, req, p_bar, cur, nxt, inf, eq);
    }
    math_r0_copy_bytes(p_out, cur, (size_t)nb * sizeof(int64_t));
    math_r0_copy_bytes(inflow_out, inf, (size_t)nb * sizeof(int64_t));
    math_r0_copy_bytes(equity_out, eq, (size_t)nb * sizeof(int64_t));
    if (out_rounds != NULL) {
        *out_rounds = rounds;
    }
    return converged;
}

static uint32_t econ_r0__popcount_u32(uint32_t x) {
    uint32_t cnt = 0U;
    for (uint32_t b = 0U; b < ECON_R0_MAX_BANKS; ++b) {
        if ((x & (UINT32_C(1) << b)) != UINT32_C(0)) {
            cnt += 1U;
        }
    }
    return cnt;
}

int32_t econ_r0_clearing_solve(const econ_r0_clearing_req_t *req,
                               econ_r0_clearing_res_t *res) {
    if (req == NULL || res == NULL) {
        return ECON_R0_ERR_NULL;
    }
    if (req->n_banks == 0U || req->n_banks > ECON_R0_MAX_BANKS) {
        return ECON_R0_ERR_BOUNDS;
    }

    uint32_t nb = req->n_banks;
    uint32_t max_iters = req->max_iters;
    if (max_iters == 0U || max_iters > ECON_R0_CLEAR_MAX_ITERS) {
        max_iters = ECON_R0_CLEAR_MAX_ITERS;
    }

    math_r0_zero_bytes(res, sizeof(*res));
    res->n_banks = nb;

    econ_r0_i128 tot_ob = (econ_r0_i128)0;
    econ_r0_i128 tot_ext = (econ_r0_i128)0;
    for (uint32_t i = 0U; i < nb; ++i) {
        if (req->ext_assets[i] < 0) {
            return ECON_R0_ERR_INVALID;
        }
        tot_ext += (econ_r0_i128)req->ext_assets[i];
        econ_r0_i128 row_sum = (econ_r0_i128)0;
        for (uint32_t j = 0U; j < nb; ++j) {
            int64_t lij = req->L[(size_t)i * (size_t)nb + (size_t)j];
            if (lij < 0) {
                return ECON_R0_ERR_INVALID;
            }
            row_sum += (econ_r0_i128)lij;
        }
        if (row_sum > (econ_r0_i128)INT64_MAX) {
            return ECON_R0_ERR_OVERFLOW;
        }
        res->p_bar[i] = (int64_t)row_sum;
        tot_ob += row_sum;
    }
    if (tot_ob > (econ_r0_i128)INT64_MAX || tot_ext > (econ_r0_i128)INT64_MAX ||
        (tot_ob + tot_ext) > (econ_r0_i128)INT64_MAX) {
        return ECON_R0_ERR_OVERFLOW;
    }
    res->total_obligations = (int64_t)tot_ob;
    res->total_ext_assets = (int64_t)tot_ext;

    int64_t inf_hi[ECON_R0_MAX_BANKS];
    math_r0_zero_bytes(inf_hi, sizeof(inf_hi));

    res->converged_hi = econ_r0__run_fp(nb, req, res->p_bar, max_iters, true,
                                        res->p_hi, inf_hi, res->equity_hi,
                                        &res->rounds_hi, &res->initial_default_mask);
    res->converged_lo = econ_r0__run_fp(nb, req, res->p_bar, max_iters, false,
                                        res->p_lo, res->inflow_lo, res->equity_lo,
                                        &res->rounds_lo, NULL);

    econ_r0_i128 sum_plo = (econ_r0_i128)0;
    econ_r0_i128 sum_phi = (econ_r0_i128)0;
    econ_r0_i128 sum_eq_lo = (econ_r0_i128)0;
    econ_r0_i128 sum_eq_hi = (econ_r0_i128)0;
    uint32_t dmask_lo = 0U;
    uint32_t dmask_hi = 0U;
    bool prio_ok = true;

    for (uint32_t i = 0U; i < nb; ++i) {
        sum_plo += (econ_r0_i128)res->p_lo[i];
        sum_phi += (econ_r0_i128)res->p_hi[i];
        sum_eq_lo += (econ_r0_i128)res->equity_lo[i];
        sum_eq_hi += (econ_r0_i128)res->equity_hi[i];

        if (res->p_lo[i] < res->p_bar[i]) {
            dmask_lo |= (UINT32_C(1) << i);
            if (res->equity_lo[i] != 0) {
                prio_ok = false;
            }
        }
        if (res->p_hi[i] < res->p_bar[i]) {
            dmask_hi |= (UINT32_C(1) << i);
            if (res->equity_hi[i] != 0) {
                prio_ok = false;
            }
        }
        econ_r0_i128 assets_lo = (econ_r0_i128)req->ext_assets[i] + (econ_r0_i128)res->inflow_lo[i];
        if (res->p_lo[i] < 0 || res->p_lo[i] > res->p_bar[i] ||
            (econ_r0_i128)res->p_lo[i] > assets_lo || res->equity_lo[i] < 0) {
            prio_ok = false;
        }
    }

    res->default_mask_lo = dmask_lo;
    res->default_mask_hi = dmask_hi;
    res->contagion_mask_lo = dmask_lo & (~res->initial_default_mask);
    res->contagion_mask_hi = dmask_hi & (~res->initial_default_mask);
    res->initial_default_count = econ_r0__popcount_u32(res->initial_default_mask);
    res->default_count_lo = econ_r0__popcount_u32(dmask_lo);
    res->default_count_hi = econ_r0__popcount_u32(dmask_hi);
    res->contagion_count_lo = econ_r0__popcount_u32(res->contagion_mask_lo);
    res->contagion_count_hi = econ_r0__popcount_u32(res->contagion_mask_hi);

    res->total_paid_lo = (int64_t)sum_plo;
    res->total_paid_hi = (int64_t)sum_phi;
    res->total_equity_lo = (int64_t)sum_eq_lo;
    res->total_equity_hi = (int64_t)sum_eq_hi;
    res->systemic_shortfall_lo = (int64_t)(tot_ob - sum_plo);

    bool outflow_cons_ok = true;
    for (uint32_t j = 0U; j < nb; ++j) {
        econ_r0_i128 out_sum = (econ_r0_i128)0;
        if (res->p_bar[j] > 0 && res->p_lo[j] > 0) {
            for (uint32_t i = 0U; i < nb; ++i) {
                int64_t l_ji = req->L[(size_t)j * (size_t)nb + (size_t)i];
                if (l_ji > 0) {
                    econ_r0_u128 num = (econ_r0_u128)l_ji * (econ_r0_u128)res->p_lo[j];
                    out_sum += (econ_r0_i128)math_r0_udiv_u128(num, (econ_r0_u128)res->p_bar[j]);
                }
            }
        }
        if (out_sum > (econ_r0_i128)res->p_lo[j]) {
            outflow_cons_ok = false;
        }
    }

    res->priority_and_liability_ok = prio_ok ? 1U : 0U;
    res->conservation_ok =
        (outflow_cons_ok && res->converged_lo != 0U && sum_eq_lo <= tot_ext && sum_eq_hi <= tot_ext)
            ? 1U
            : 0U;

    if (res->converged_lo == 0U || res->converged_hi == 0U) {
        return ECON_R0_ERR_NO_CONV;
    }
    return ECON_R0_OK;
}

/* --------------------------------------------------------------------------
 * 3. Solvency / Tail-VaR (Expected Shortfall) Capital Adequacy Gate
 * -------------------------------------------------------------------------- */

static void econ_r0__sort_i64(int64_t *arr, uint32_t n) {
    for (uint32_t i = 1U; i < n; ++i) {
        int64_t key = arr[i];
        uint32_t j = i;
        while (j > 0U && arr[j - 1U] > key) {
            arr[j] = arr[j - 1U];
            j -= 1U;
        }
        arr[j] = key;
    }
}

int32_t econ_r0_tvar_gate(const econ_r0_tvar_req_t *req, econ_r0_tvar_res_t *res) {
    if (req == NULL || res == NULL) {
        return ECON_R0_ERR_NULL;
    }
    if (req->n_losses == 0U || req->n_losses > ECON_R0_MAX_LOSSES) {
        return ECON_R0_ERR_BOUNDS;
    }
    if (req->alpha_den <= 0 || req->alpha_num <= 0 || req->alpha_num >= req->alpha_den) {
        return ECON_R0_ERR_INVALID;
    }

    math_r0_zero_bytes(res, sizeof(*res));
    uint32_t n = req->n_losses;
    res->n_losses = n;
    res->capital = req->capital;

    for (uint32_t i = 0U; i < n; ++i) {
        res->sorted_losses[i] = req->losses[i];
    }
    econ_r0__sort_i64(res->sorted_losses, n);
    res->min_loss = res->sorted_losses[0];
    res->max_loss = res->sorted_losses[n - 1U];

    econ_r0_u128 prod = (econ_r0_u128)req->alpha_num * (econ_r0_u128)n;
    econ_r0_u128 k0_u = math_r0_udiv_u128(prod, (econ_r0_u128)req->alpha_den);
    uint32_t k0 = (k0_u >= (econ_r0_u128)n) ? (n - 1U) : (uint32_t)k0_u;
    uint32_t tail_cnt = n - k0;

    econ_r0_i128 tail_sum = (econ_r0_i128)0;
    for (uint32_t k = k0; k < n; ++k) {
        tail_sum += (econ_r0_i128)res->sorted_losses[k];
    }
    if (tail_sum > (econ_r0_i128)INT64_MAX || tail_sum < (econ_r0_i128)(INT64_MIN + 1)) {
        return ECON_R0_ERR_OVERFLOW;
    }

    econ_r0_i128 q = (econ_r0_i128)0;
    econ_r0_i128 r = (econ_r0_i128)0;
    math_r0_idivmod_i128(tail_sum, (econ_r0_i128)tail_cnt, &q, &r);
    if (r < (econ_r0_i128)0) {
        q -= (econ_r0_i128)1;
        r += (econ_r0_i128)tail_cnt;
    }
    econ_r0_i128 q_ceil = (r > (econ_r0_i128)0) ? (q + (econ_r0_i128)1) : q;

    econ_r0_i128 cap_scaled = (econ_r0_i128)req->capital * (econ_r0_i128)tail_cnt;
    bool ok = (cap_scaled >= tail_sum);

    res->tail_start_idx = k0;
    res->tail_count = tail_cnt;
    res->var_alpha = res->sorted_losses[k0];
    res->tvar_floor = (int64_t)q;
    res->tvar_ceil = (int64_t)q_ceil;
    res->tvar_tail_sum = (int64_t)tail_sum;
    res->solvency_surplus = math_r0_sym_clamp_i128_to_i64((econ_r0_i128)req->capital - q_ceil);
    res->solvency_ok = ok ? 1U : 0U;
    res->vetoed = ok ? 0U : 1U;
    return ECON_R0_OK;
}
