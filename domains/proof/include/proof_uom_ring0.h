/* SPDX-License-Identifier: MIT */
#ifndef PROOF_UOM_RING0_H
#define PROOF_UOM_RING0_H

/* ============================================================================
 * PROOF_UOM_RING0 — Freestanding Pure-GPR Composite Unit of Measure (U_t) Core
 * ============================================================================
 * Zero heap, zero libc, zero FPU/SIMD, zero hardware udiv/sdiv, zero br/blr.
 * Reuses:
 *   - MATH/include/math_solver_ring0.h (exact 128-bit & fixed-point math)
 *   - FLOW/sdk/flow_wire_pack.h        (canonical ULEB128 wire serialization)
 * ============================================================================ */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../../../../FLOW/sdk/flow_wire_pack.h"
#include "../../../../MATH/include/math_solver_ring0.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PROOF_R0_OK              0
#define PROOF_R0_ERR_NULL       -1
#define PROOF_R0_ERR_INVALID    -2
#define PROOF_R0_ERR_BOUNDS     -3
#define PROOF_R0_ERR_FUTURE     -4
#define PROOF_R0_ERR_WEIGHTS    -5
#define PROOF_R0_ERR_WIRE       -6

#define PROOF_Q16_ONE           UINT64_C(65536)
#define PROOF_Q32_ONE           (UINT64_C(1) << 32U)
#define PROOF_BPS_ONE           UINT32_C(10000)
#define PROOF_MIN_WEIGHT_BPS    UINT32_C(1000) /* 10.00% hard simplex floor */
#define PROOF_MAX_WEIGHT_BPS    UINT32_C(7000) /* implied cap for 4 pillars */
#define PROOF_NUM_PILLARS       4U             /* E=0, C=1, Y=2, A=3 */
#define PROOF_MAX_HIST          64U

#define PROOF_MODE_FIXED        0U
#define PROOF_MODE_CAUSAL_MDL   1U

#define PROOF_WIRE_MAGIC        UINT32_C(0x31465250) /* "PRF1" LE */
#define PROOF_WIRE_VERSION      UINT32_C(1)
#define PROOF_WIRE_MAX_BYTES    256U

typedef struct {
    uint64_t as_of_ts;                     /* YYYYMMDD causal cutoff */
    uint32_t mode;                         /* PROOF_MODE_FIXED | PROOF_MODE_CAUSAL_MDL */
    uint32_t n_hist;                       /* <= PROOF_MAX_HIST */
    uint64_t pillar_q16[PROOF_NUM_PILLARS];/* current normalized levels (base=65536) */
    uint64_t pillar_ts[PROOF_NUM_PILLARS]; /* observation timestamps (must <= as_of_ts) */
    uint64_t hist_q16[PROOF_MAX_HIST][PROOF_NUM_PILLARS];
    uint64_t hist_ts[PROOF_MAX_HIST];
} proof_uom_req_t;

typedef struct {
    uint64_t as_of_ts;
    uint32_t mode;
    uint32_t weights_bps[PROOF_NUM_PILLARS]; /* sum == 10000, each >= 1000 */
    uint64_t u_q32;                          /* Composite U_t level in Q32 */
    uint64_t u_q16;                          /* Rounded U_t level in Q16 */
    uint64_t min_pillar_q16;
    uint64_t max_pillar_q16;
    uint64_t causal_disp_q16;                /* Mean inverse-dispersion proxy */
    uint32_t weights_ok;
    uint32_t bounds_ok;
    uint32_t causal_ok;
} proof_uom_res_t;

typedef struct {
    uint64_t reserve_q16;
    uint64_t liability_q16;
    uint32_t duration_gap_days;
    uint32_t n_peers;
    uint64_t local_verify_cost_q16;
    uint64_t per_peer_relay_cost_q16;
} proof_clear_arch_req_t;

typedef struct {
    uint64_t shortfall_q16;
    uint64_t verify_entropy_q16;
    uint64_t externality_cost_q16;
    uint64_t total_friction_q16;
    uint32_t info_insensitive_ok;
} proof_clear_arch_res_t;

int32_t proof_r0_project_bounded_simplex(
    const uint64_t scores_q16[PROOF_NUM_PILLARS],
    uint32_t out_weights_bps[PROOF_NUM_PILLARS]);

int32_t proof_r0_calibrate_uom(
    const proof_uom_req_t *req,
    proof_uom_res_t *res);

int32_t proof_r0_eval_clear_arch(
    const proof_clear_arch_req_t *req,
    proof_clear_arch_res_t *res);

int32_t proof_r0_pack_wire(
    const proof_uom_res_t *res,
    uint8_t *buf,
    size_t cap,
    size_t *out_len);

int32_t proof_r0_unpack_wire(
    const uint8_t *buf,
    uint32_t len,
    proof_uom_res_t *out_res);

#ifdef __cplusplus
}
#endif

#endif /* PROOF_UOM_RING0_H */
