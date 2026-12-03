#include "mkt_amm_ring0.h"
#include "mkt_conformal_ring0.h"
#include "mkt_manifold_ring0.h"
#include "mkt_micro_ring0.h"
#include "mkt_polytope_ring0.h"
#include "mkt_surface_ring0.h"

int64_t mkt_lmsr_quote_ring0_export(const mkt_lmsr_t *m, uint64_t bundle_mask, int64_t dq_q16) {
    return mkt_lmsr_quote_ring0(m, bundle_mask, dq_q16);
}

int64_t mkt_lmsr_fast_quote_ring0_export(const mkt_lmsr_t *m, uint64_t bundle_mask, int64_t dq_q16) {
    return mkt_lmsr_fast_quote_ring0(m, bundle_mask, dq_q16);
}

mkt_frechet_cert_t mkt_check_frechet_ring0_export(int64_t pa_q16, int64_t pb_q16, int64_t pab_q16) {
    return mkt_check_frechet_ring0(pa_q16, pb_q16, pab_q16);
}

mkt_poly_cert_t mkt_polytope_project_ring0_export(const mkt_polytope_t *poly, const int64_t *p_in,
                                                  int64_t *p_out) {
    return mkt_polytope_project_ring0(poly, p_in, p_out);
}

bool mkt_aci_step_ring0_export(mkt_aci_t *aci, int64_t abs_residual_q16, int64_t *used_radius_out) {
    return mkt_aci_step_ring0(aci, abs_residual_q16, used_radius_out);
}

bool mkt_eproc_step_ring0_export(mkt_eproc_t *ep, int64_t signed_imbalance_q16) {
    return mkt_eproc_step_ring0(ep, signed_imbalance_q16);
}

mkt_box_cert_t mkt_frechet_box_intersect_ring0_export(const mkt_opt_quote_t *chain, uint32_t n) {
    return mkt_frechet_box_intersect_ring0(chain, n);
}

mkt_healed_strike_t mkt_parity_heal_strike_ring0_export(const mkt_opt_quote_t *q,
                                                         int64_t fut_eq_q16,
                                                         int64_t proj_fut_q16) {
    return mkt_parity_heal_strike_ring0(q, fut_eq_q16, proj_fut_q16);
}

int64_t mkt_healed_butterfly_ring0_export(const mkt_opt_quote_t *ql, const mkt_opt_quote_t *qc,
                                          const mkt_opt_quote_t *qr, int64_t fut_eq_q16) {
    return mkt_healed_butterfly_ring0(ql, qc, qr, fut_eq_q16);
}

int64_t mkt_carr_madan_strip_ring0_export(const mkt_opt_quote_t *chain, uint32_t n,
                                          int64_t fut_eq_q16) {
    return mkt_carr_madan_strip_ring0(chain, n, fut_eq_q16);
}

int64_t mkt_tail_kurtosis_bps_ring0_export(int64_t put_b, int64_t call_b, int64_t gauss_b) {
    return mkt_tail_kurtosis_bps_ring0(put_b, call_b, gauss_b);
}

void mkt_jet2_step_ring0_export(mkt_jet2_t *j, int64_t obs_q16, int64_t weight_q16,
                                int64_t tol_q16) {
    mkt_jet2_step_ring0(j, obs_q16, weight_q16, tol_q16);
}

int64_t mkt_jet2_root_t_q16_export(int64_t v_q16, int64_t d1_q16, int64_t d2_q16) {
    return mkt_jet2_root_t_q16(v_q16, d1_q16, d2_q16);
}

uint32_t mkt_shadow_step_ring0_export(mkt_shadow_state_t *st, const mkt_friction_cfg_t *cfg,
                                      bool surface_ok, bool exec_ok, bool surface_collapsed,
                                      int64_t net_res_q16, int64_t jet2_d1_q16,
                                      int64_t exec_bid_q16, int64_t exec_ask_q16) {
    return mkt_shadow_step_ring0(st, cfg, surface_ok, exec_ok, surface_collapsed, net_res_q16,
                                 jet2_d1_q16, exec_bid_q16, exec_ask_q16);
}

/* --- MKT v4.0.0 Microstructure, Surface, SDD-Kelly & MKTT Wire Probes --- */

mkt_mm_quote_t mkt_as_quote_ring0_export(int64_t mid_q16, int64_t inv_q16,
                                         const mkt_as_cfg_t *cfg) {
    return mkt_as_quote_ring0(mid_q16, inv_q16, cfg);
}

mkt_mm_quote_t mkt_glt_toxic_quote_ring0_export(int64_t mid_q16, int64_t inv_q16,
                                                int64_t vpin_q16, int64_t kyle_lambda_q16,
                                                int64_t hawkes_excess_q16,
                                                int64_t flow_imbalance_q16,
                                                const mkt_as_cfg_t *cfg) {
    return mkt_glt_toxic_quote_ring0(mid_q16, inv_q16, vpin_q16, kyle_lambda_q16,
                                     hawkes_excess_q16, flow_imbalance_q16, cfg);
}

int64_t mkt_vpin_step_ring0_export(mkt_vpin_t *v, int64_t buy_vol_q16, int64_t sell_vol_q16) {
    return mkt_vpin_step_ring0(v, buy_vol_q16, sell_vol_q16);
}

int64_t mkt_kyle_step_ring0_export(mkt_kyle_t *k, int64_t mid_q16, int64_t signed_vol_q16) {
    return mkt_kyle_step_ring0(k, mid_q16, signed_vol_q16);
}

int64_t mkt_hawkes_step_ring0_export(mkt_hawkes_t *h, int64_t dt_q16, bool toxic_event) {
    return mkt_hawkes_step_ring0(h, dt_q16, toxic_event);
}

void mkt_almgren_chriss_plan_ring0_export(mkt_ac_schedule_t *out, int64_t total_shares_q16,
                                          uint32_t n_slices, int64_t horizon_q16,
                                          int64_t risk_aversion_q16, int64_t sigma2_q16,
                                          int64_t temp_impact_eta_q16) {
    mkt_almgren_chriss_plan_ring0(out, total_shares_q16, n_slices, horizon_q16, risk_aversion_q16,
                                  sigma2_q16, temp_impact_eta_q16);
}

int64_t mkt_svi_eval_q16_export(const mkt_svi_params_t *p, int64_t k_q16) {
    return mkt_svi_eval_q16(p, k_q16);
}

mkt_surface_cert_t mkt_surface_audit_and_repair_ring0_export(mkt_var_surface_t *surf) {
    return mkt_surface_audit_and_repair_ring0(surf);
}

mkt_portfolio_cert_t mkt_portfolio_sdd_kelly_ring0_export(uint32_t n, const int64_t *cov_q16,
                                                          const int64_t *mu_q16,
                                                          int64_t conformal_rad_q16,
                                                          int64_t kelly_frac_q16,
                                                          int64_t max_lev_q16) {
    return mkt_portfolio_sdd_kelly_ring0(n, cov_q16, mu_q16, conformal_rad_q16, kelly_frac_q16,
                                         max_lev_q16);
}

uint64_t mkt_fnv1a64_ring0_export(const uint8_t *data, size_t len) {
    return mkt_fnv1a64_ring0(data, len);
}

bool mkt_tape_decode_hdr_ring0_export(const uint8_t buf[MKT_TAPE_HDR_SIZE], mkt_tape_hdr_t *h) {
    return mkt_tape_decode_hdr_ring0(buf, h);
}

void mkt_tape_unpack_event_ring0_export(uint64_t word, mkt_tape_event_t *ev) {
    mkt_tape_unpack_event_ring0(word, ev);
}
