/* SPDX-License-Identifier: MIT */
#ifndef ECON_RING0_H
#define ECON_RING0_H

/* ============================================================================
 * ECON_RING0 — Freestanding Pure-GPR Actuarial, Reinsurance & Clearing Core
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

#define ECON_R0_OK             0
#define ECON_R0_ERR_NULL      -1
#define ECON_R0_ERR_INVALID   -2
#define ECON_R0_ERR_BOUNDS    -3
#define ECON_R0_ERR_OVERFLOW  -4
#define ECON_R0_ERR_NO_CONV   -5

#define ECON_R0_MAX_XOL_LAYERS 16U
#define ECON_R0_MAX_BANKS      16U
#define ECON_R0_CLEAR_MAX_ITERS 4096U
#define ECON_R0_MAX_LOSSES     256U

/* --------------------------------------------------------------------------
 * 1. Excess-of-Loss (XoL) Reinsurance Layering (Exact Integer Conservation)
 * -------------------------------------------------------------------------- */

typedef struct {
    int64_t retention; /* Attachment point R >= 0 */
    int64_t limit;     /* Layer width L >= 0 */
} econ_r0_xol_layer_t;

typedef struct {
    int64_t  gross_loss;
    uint32_t n_layers;
    uint32_t reserved;
    econ_r0_xol_layer_t layers[ECON_R0_MAX_XOL_LAYERS];
} econ_r0_xol_req_t;

typedef struct {
    int64_t  gross_loss;
    int64_t  primary_retention;
    int64_t  total_reinsurer;
    int64_t  total_cedent;
    int64_t  top_spillover;
    int64_t  layer_ceded[ECON_R0_MAX_XOL_LAYERS];
    uint32_t layer_exhausted[ECON_R0_MAX_XOL_LAYERS];
    uint32_t n_layers;
    uint32_t active_layers;
    uint32_t exhausted_layers;
    uint32_t conservation_ok;
} econ_r0_xol_res_t;

int32_t econ_r0_xol_single(int64_t gross_loss, int64_t retention, int64_t limit,
                           int64_t *out_cedent, int64_t *out_reinsurer,
                           int64_t *out_spillover);

int32_t econ_r0_xol_tower(const econ_r0_xol_req_t *req, econ_r0_xol_res_t *res);

/* --------------------------------------------------------------------------
 * 2. Eisenberg-Noe Monotone Integer Interbank Clearing
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t n_banks;
    uint32_t max_iters; /* 0 uses ECON_R0_CLEAR_MAX_ITERS */
    int64_t  ext_assets[ECON_R0_MAX_BANKS];
    int64_t  L[ECON_R0_MAX_BANKS * ECON_R0_MAX_BANKS]; /* L[i * n_banks + j] = i owes j */
} econ_r0_clearing_req_t;

typedef struct {
    uint32_t n_banks;
    uint32_t converged_lo;
    uint32_t converged_hi;
    uint32_t rounds_lo;
    uint32_t rounds_hi;
    uint32_t initial_default_mask;
    uint32_t default_mask_lo;
    uint32_t default_mask_hi;
    uint32_t contagion_mask_lo;
    uint32_t contagion_mask_hi;
    uint32_t initial_default_count;
    uint32_t default_count_lo;
    uint32_t default_count_hi;
    uint32_t contagion_count_lo;
    uint32_t contagion_count_hi;
    uint32_t priority_and_liability_ok;
    uint32_t conservation_ok;
    int64_t  total_obligations;
    int64_t  total_ext_assets;
    int64_t  total_paid_lo;
    int64_t  total_paid_hi;
    int64_t  total_equity_lo;
    int64_t  total_equity_hi;
    int64_t  systemic_shortfall_lo;
    int64_t  p_bar[ECON_R0_MAX_BANKS];
    int64_t  p_lo[ECON_R0_MAX_BANKS];
    int64_t  p_hi[ECON_R0_MAX_BANKS];
    int64_t  inflow_lo[ECON_R0_MAX_BANKS];
    int64_t  equity_lo[ECON_R0_MAX_BANKS];
    int64_t  equity_hi[ECON_R0_MAX_BANKS];
} econ_r0_clearing_res_t;

int32_t econ_r0_clearing_solve(const econ_r0_clearing_req_t *req,
                               econ_r0_clearing_res_t *res);

/* --------------------------------------------------------------------------
 * 3. Solvency / Tail-VaR (Expected Shortfall) Capital Adequacy Gate
 * -------------------------------------------------------------------------- */

typedef struct {
    uint32_t n_losses;
    uint32_t reserved;
    int64_t  alpha_num; /* 0 < alpha_num < alpha_den (e.g. 9900 / 10000) */
    int64_t  alpha_den;
    int64_t  capital;
    int64_t  losses[ECON_R0_MAX_LOSSES];
} econ_r0_tvar_req_t;

typedef struct {
    uint32_t n_losses;
    uint32_t tail_start_idx;
    uint32_t tail_count;
    uint32_t solvency_ok;
    uint32_t vetoed;
    uint32_t reserved;
    int64_t  var_alpha;
    int64_t  tvar_floor;
    int64_t  tvar_ceil;
    int64_t  tvar_tail_sum;
    int64_t  capital;
    int64_t  solvency_surplus;
    int64_t  min_loss;
    int64_t  max_loss;
    int64_t  sorted_losses[ECON_R0_MAX_LOSSES];
} econ_r0_tvar_res_t;

int32_t econ_r0_tvar_gate(const econ_r0_tvar_req_t *req, econ_r0_tvar_res_t *res);

#ifdef __cplusplus
}
#endif

#endif /* ECON_RING0_H */
