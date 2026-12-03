#include "investor_ring0.h"
#include "../../../../MATH/include/math_solver_ring0.h"

void inv_owner_earnings_eval(int64_t net_income_m, int64_t da_m,
                             int64_t maint_capex_m, int64_t wc_delta_m,
                             int64_t taxes_m, int64_t interest_m,
                             inv_owner_earnings_res_t *out) {
    if (!out) {
        return;
    }
    math_r0_zero_bytes(out, sizeof(*out));
    int64_t gross_cf = math_r0_sat_add_i64(net_income_m, da_m);
    int64_t oe = math_r0_sat_sub_i64(math_r0_sat_sub_i64(gross_cf, maint_capex_m), wc_delta_m);
    int64_t ebitda = math_r0_sat_add_i64(math_r0_sat_add_i64(gross_cf, taxes_m), interest_m);
    out->owner_earnings_m = oe;
    out->ebitda_proxy_m = ebitda;
    out->illusion_gap_m = math_r0_sat_sub_i64(ebitda, oe);
    out->positive_oe = (oe > INT64_C(0)) ? 1 : 0;
}

void inv_mos_gate_eval(int64_t oe_m, int64_t dgs10_bps, int64_t risk_prem_bps,
                       int64_t debt_m, int64_t cash_m, int64_t interest_m,
                       int64_t op_inc_m, int64_t price_mcap_m, int64_t mos_bps,
                       inv_mos_res_t *out) {
    if (!out) {
        return;
    }
    math_r0_zero_bytes(out, sizeof(*out));

    int64_t raw_cap = math_r0_sat_add_i64(dgs10_bps, risk_prem_bps);
    int64_t cap_rate = (raw_cap < INT64_C(800)) ? INT64_C(800) : raw_cap;
    int64_t mos_clamped = math_r0_clamp_i64(mos_bps, INT64_C(0), INT64_C(9500));
    out->cap_rate_bps = cap_rate;

    int64_t iv_oe = INT64_C(0);
    if (oe_m > INT64_C(0)) {
        math_r0_i128 num = (math_r0_i128)oe_m * (math_r0_i128)INV_SCALE_BPS;
        iv_oe = math_r0_idiv_trunc_i64(num, (math_r0_i128)cap_rate);
    }

    int64_t net_cash = math_r0_sat_sub_i64(cash_m, debt_m);
    int64_t adj_cash = (net_cash < INT64_C(0))
                           ? net_cash
                           : math_r0_idiv_trunc_i64((math_r0_i128)net_cash, (math_r0_i128)2);
    int64_t v_int = math_r0_sat_add_i64(iv_oe, adj_cash);
    if (v_int < INT64_C(0)) {
        v_int = INT64_C(0);
    }
    out->v_intrinsic_m = v_int;

    int64_t keep_bps = INV_SCALE_BPS - mos_clamped;
    math_r0_i128 max_num = (math_r0_i128)keep_bps * (math_r0_i128)v_int;
    out->max_buy_mcap_m = math_r0_idiv_trunc_i64(max_num, (math_r0_i128)INV_SCALE_BPS);

    out->rule1_oe_ok = (oe_m > INT64_C(0)) ? 1 : 0;

    int32_t lev_ok = 1;
    if (debt_m > cash_m) {
        int64_t oe_floor = (oe_m > INT64_C(0)) ? oe_m : INT64_C(0);
        int64_t net_debt = math_r0_sat_sub_i64(debt_m, cash_m);
        if ((math_r0_i128)net_debt > (math_r0_i128)4 * (math_r0_i128)oe_floor) {
            lev_ok = 0;
        }
    }
    if (interest_m > INT64_C(0)) {
        int64_t op_pos = (op_inc_m > INT64_C(0)) ? op_inc_m : INT64_C(0);
        if ((math_r0_i128)interest_m * (math_r0_i128)3 > (math_r0_i128)op_pos) {
            lev_ok = 0;
        }
    }
    out->rule1_leverage_ok = lev_ok;

    int32_t mos_ok = 0;
    if (v_int > INT64_C(0) && price_mcap_m >= INT64_C(0)) {
        math_r0_i128 lhs = (math_r0_i128)price_mcap_m * (math_r0_i128)INV_SCALE_BPS;
        math_r0_i128 rhs = (math_r0_i128)keep_bps * (math_r0_i128)v_int;
        if (lhs <= rhs) {
            mos_ok = 1;
        }
    }
    out->mos_ok = mos_ok;
    out->vetoed = (out->rule1_oe_ok && out->rule1_leverage_ok && out->mos_ok) ? 0 : 1;
}

void inv_buyback_eval(int64_t v_int_m, int64_t shares_m,
                      int64_t retire_shares_m, int64_t price_cents,
                      inv_buyback_res_t *out) {
    if (!out) {
        return;
    }
    math_r0_zero_bytes(out, sizeof(*out));
    if (v_int_m <= INT64_C(0) || shares_m <= INT64_C(0) ||
        retire_shares_m <= INT64_C(0) || retire_shares_m >= shares_m ||
        price_cents <= INT64_C(0)) {
        out->verdict = -2;
        return;
    }

    math_r0_i128 v_cents = (math_r0_i128)v_int_m * (math_r0_i128)100;
    math_r0_i128 spend_cents = (math_r0_i128)retire_shares_m * (math_r0_i128)price_cents;
    if (spend_cents >= v_cents) {
        out->verdict = -2;
        return;
    }

    out->ivps_before_cents = math_r0_idiv_trunc_i64(v_cents, (math_r0_i128)shares_m);
    out->ivps_after_cents = math_r0_idiv_trunc_i64(
        v_cents - spend_cents,
        (math_r0_i128)(shares_m - retire_shares_m));

    /* Exact algebraic identity: (V - R*P)*S - V*(S - R) = R*(V - P*S) */
    math_r0_i128 ps_cents = (math_r0_i128)price_cents * (math_r0_i128)shares_m;
    math_r0_i128 delta128 = (math_r0_i128)retire_shares_m * (v_cents - ps_cents);
    out->cross_delta = math_r0_sym_clamp_i128_to_i64(delta128);

    if (ps_cents < v_cents) {
        out->verdict = 1;
    } else if (ps_cents > v_cents) {
        out->verdict = -1;
    } else {
        out->verdict = 0;
    }
}

void inv_float_econ_eval(int64_t premiums_m, int64_t losses_m, int64_t expenses_m,
                         int64_t float_balance_m, int64_t inv_yield_bps,
                         int64_t callable_debt_bps, inv_float_res_t *out) {
    if (!out) {
        return;
    }
    math_r0_zero_bytes(out, sizeof(*out));
    if (premiums_m <= INT64_C(0) || losses_m < INT64_C(0) ||
        expenses_m < INT64_C(0) || float_balance_m < INT64_C(0)) {
        return;
    }

    int64_t outgo = math_r0_sat_add_i64(losses_m, expenses_m);
    int64_t uw_profit = math_r0_sat_sub_i64(premiums_m, outgo);
    int64_t cr_bps = math_r0_idiv_round_i64(
        (math_r0_i128)outgo * (math_r0_i128)INV_SCALE_BPS,
        (math_r0_i128)premiums_m);
    int64_t float_cost = math_r0_sat_sub_i64(cr_bps, INV_SCALE_BPS);

    out->underwriting_profit_m = uw_profit;
    out->combined_ratio_bps = cr_bps;
    out->float_cost_bps = float_cost;
    out->float_edge_bps = math_r0_sat_sub_i64(callable_debt_bps, float_cost);
    int64_t inv_inc = math_r0_idiv_round_i64(
        (math_r0_i128)float_balance_m * (math_r0_i128)inv_yield_bps,
        (math_r0_i128)INV_SCALE_BPS);
    out->net_float_income_m = math_r0_sat_add_i64(inv_inc, uw_profit);
    out->negative_cost_float = (uw_profit > INT64_C(0)) ? 1 : 0;
}

void inv_tax_compound_eval(int64_t principal, int64_t annual_ret_bps,
                           int64_t tax_bps, uint32_t years,
                           inv_tax_res_t *out) {
    if (!out) {
        return;
    }
    math_r0_zero_bytes(out, sizeof(*out));
    if (principal <= INT64_C(0) || annual_ret_bps < INT64_C(0) ||
        tax_bps < INT64_C(0) || tax_bps >= INV_SCALE_BPS || years == UINT32_C(0)) {
        return;
    }

    uint32_t capped_years = (years > UINT32_C(30)) ? UINT32_C(30) : years;
    int64_t ret_clamped = math_r0_clamp_i64(annual_ret_bps, INT64_C(0), INT64_C(1000000));
    int64_t keep_tax_bps = math_r0_sat_sub_i64(INV_SCALE_BPS, tax_bps);
    int64_t net_ret_bps = math_r0_idiv_trunc_i64(
        (math_r0_i128)ret_clamped * (math_r0_i128)keep_tax_bps,
        (math_r0_i128)INV_SCALE_BPS);

    int64_t ret_factor = math_r0_sat_add_i64(INV_SCALE_BPS, ret_clamped);
    int64_t net_factor = math_r0_sat_add_i64(INV_SCALE_BPS, net_ret_bps);
    int64_t def_gross = principal;
    int64_t ann_net = principal;
    for (uint32_t y = UINT32_C(0); y < capped_years; ++y) {
        def_gross = math_r0_idiv_trunc_i64(
            (math_r0_i128)def_gross * (math_r0_i128)ret_factor,
            (math_r0_i128)INV_SCALE_BPS);
        ann_net = math_r0_idiv_trunc_i64(
            (math_r0_i128)ann_net * (math_r0_i128)net_factor,
            (math_r0_i128)INV_SCALE_BPS);
    }

    int64_t cum_gain = (def_gross > principal) ? math_r0_sat_sub_i64(def_gross, principal) : INT64_C(0);
    int64_t end_tax = math_r0_idiv_trunc_i64(
        (math_r0_i128)cum_gain * (math_r0_i128)tax_bps,
        (math_r0_i128)INV_SCALE_BPS);
    int64_t def_net = math_r0_sat_sub_i64(def_gross, end_tax);

    out->deferred_gross = def_gross;
    out->deferred_net = def_net;
    out->annual_net = ann_net;
    out->compounding_edge = math_r0_sat_sub_i64(def_net, ann_net);

    /* Exact algebraic identity from Lean 4: r^2 * tau * (S - tau) */
    math_r0_i128 exact_diff = (math_r0_i128)ret_clamped * (math_r0_i128)ret_clamped *
                              (math_r0_i128)tax_bps * (math_r0_i128)keep_tax_bps;
    out->two_period_exact_diff_num = math_r0_sym_clamp_i128_to_i64(exact_diff);
    out->edge_positive = (out->compounding_edge > INT64_C(0)) ? 1 : 0;
}

int32_t inv_punch_card_gate(int32_t oe_ok, int32_t lev_ok, int32_t dilut_ok,
                            int32_t mos_ok, uint32_t used_slots) {
    if (oe_ok == 0 || lev_ok == 0 || dilut_ok == 0 || mos_ok == 0) {
        return 0;
    }
    if (used_slots >= INV_PUNCH_CARD_MAX) {
        return 0;
    }
    return 1;
}

bool inv_analyze_flwa(const uint8_t *buf, size_t len, uint32_t as_of_yyyymmdd,
                      inv_analyze_summary_t *out) {
    if (!out) {
        return false;
    }
    math_r0_zero_bytes(out, sizeof(*out));
    const flow_data_env_hdr_t *hdr = NULL;
    const uint8_t *payload = NULL;
    if (!flow_data_env_validate(buf, len, INV_SCHEMA_HASH, &hdr, &payload)) {
        return false;
    }
    if (hdr->record_size != (uint32_t)sizeof(inv_wire_record_t)) {
        return false;
    }

    out->total_records = hdr->record_count;
    for (uint32_t i = UINT32_C(0); i < hdr->record_count; ++i) {
        inv_wire_record_t rec;
        math_r0_copy_bytes(&rec, payload + (size_t)i * sizeof(inv_wire_record_t), sizeof(inv_wire_record_t));
        if (as_of_yyyymmdd != UINT32_C(0) && rec.filed_yyyymmdd > as_of_yyyymmdd) {
            continue;
        }
        out->causal_records += UINT32_C(1);

        int64_t oe_m = math_r0_sat_sub_i64(math_r0_sat_add_i64(rec.net_income_m, rec.da_m), rec.capex_m);
        if (rec.ocf_m != INT64_C(0) && rec.capex_m > INT64_C(0)) {
            int64_t ocf_oe = math_r0_sat_sub_i64(rec.ocf_m, rec.capex_m);
            if (ocf_oe < oe_m) {
                oe_m = ocf_oe;
            }
        }

        inv_mos_res_t mos_res;
        /* Rule #1 sanity gate without market-price assumption unless mcap_m > 0 */
        int64_t check_px = (rec.mcap_m > INT64_C(0)) ? rec.mcap_m : INT64_C(1);
        int64_t mos_req = (rec.mcap_m > INT64_C(0)) ? INT64_C(3000) : INT64_C(0);
        inv_mos_gate_eval(oe_m, (int64_t)rec.dgs10_bps, INT64_C(400),
                          rec.debt_m, rec.cash_m, rec.interest_m,
                          rec.operating_income_m, check_px, mos_req, &mos_res);

        if (rec.cohort_flag == UINT32_C(1)) {
            out->buffett_records += UINT32_C(1);
            out->sum_buffett_oe_m = math_r0_sat_add_i64(out->sum_buffett_oe_m, oe_m);
            if (oe_m > INT64_C(0)) {
                out->buffett_oe_positive += UINT32_C(1);
            }
            if (mos_res.rule1_oe_ok && mos_res.rule1_leverage_ok) {
                out->buffett_rule1_pass += UINT32_C(1);
            }
        } else {
            out->control_records += UINT32_C(1);
            out->sum_control_oe_m = math_r0_sat_add_i64(out->sum_control_oe_m, oe_m);
            if (oe_m > INT64_C(0)) {
                out->control_oe_positive += UINT32_C(1);
            }
            if (mos_res.vetoed != 0 || oe_m <= INT64_C(0)) {
                out->control_rule1_vetoed += UINT32_C(1);
            }
        }
    }
    return true;
}
