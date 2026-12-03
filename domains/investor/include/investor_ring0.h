#ifndef INVESTOR_RING0_H
#define INVESTOR_RING0_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define INV_SCHEMA_HASH        UINT64_C(0x494E565F56313030) /* "INV_V100" */
#define INV_SCALE_BPS          INT64_C(10000)
#define INV_PUNCH_CARD_MAX     UINT32_C(20)

/* Matched byte-for-byte with Python struct "<8sIIIi13q" (128 bytes). */
typedef struct __attribute__((packed)) {
    char     ticker[8];
    uint32_t cohort_flag;        /* 1 = BUFFETT_COMPOUNDER, 0 = TIME_SPEC_CONTROL */
    uint32_t filed_yyyymmdd;     /* strict causal filing timestamp */
    uint32_t period_end_yyyymmdd;
    int32_t  dgs10_bps;          /* risk-free 10Y Treasury yield in bps */
    int64_t  revenue_m;
    int64_t  operating_income_m;
    int64_t  net_income_m;
    int64_t  da_m;
    int64_t  capex_m;
    int64_t  ocf_m;
    int64_t  debt_m;
    int64_t  cash_m;
    int64_t  equity_m;
    int64_t  shares_m;
    int64_t  interest_m;
    int64_t  buyback_m;
    int64_t  mcap_m;
} inv_wire_record_t;

#ifdef __cplusplus
static_assert(sizeof(inv_wire_record_t) == 128U, "inv_wire_record_t must be 128 bytes");
#else
_Static_assert(sizeof(inv_wire_record_t) == 128U, "inv_wire_record_t must be 128 bytes");
#endif

typedef struct {
    int64_t owner_earnings_m;
    int64_t ebitda_proxy_m;
    int64_t illusion_gap_m;
    int32_t positive_oe;
} inv_owner_earnings_res_t;

typedef struct {
    int64_t cap_rate_bps;
    int64_t v_intrinsic_m;
    int64_t max_buy_mcap_m;
    int32_t rule1_oe_ok;
    int32_t rule1_leverage_ok;
    int32_t mos_ok;
    int32_t vetoed;
} inv_mos_res_t;

typedef struct {
    int64_t ivps_before_cents;
    int64_t ivps_after_cents;
    int64_t cross_delta;         /* (V - R*P)*S - V*(S - R) = R*(V - P*S) */
    int32_t verdict;             /* +1 = accretive, 0 = neutral, -1 = value-destructive, -2 = invalid */
} inv_buyback_res_t;

typedef struct {
    int64_t underwriting_profit_m;
    int64_t combined_ratio_bps;
    int64_t float_cost_bps;      /* < 0 when Combined Ratio < 10000 bps */
    int64_t float_edge_bps;      /* callable_debt_bps - float_cost_bps */
    int64_t net_float_income_m;
    int32_t negative_cost_float;
} inv_float_res_t;

typedef struct {
    int64_t deferred_gross;
    int64_t deferred_net;
    int64_t annual_net;
    int64_t compounding_edge;    /* deferred_net - annual_net */
    int64_t two_period_exact_diff_num; /* r^2 * tau * (10000 - tau) */
    int32_t edge_positive;
} inv_tax_res_t;

typedef struct {
    uint32_t total_records;
    uint32_t causal_records;
    uint32_t buffett_records;
    uint32_t buffett_oe_positive;
    uint32_t buffett_rule1_pass;
    uint32_t control_records;
    uint32_t control_rule1_vetoed;
    uint32_t control_oe_positive;
    int64_t  sum_buffett_oe_m;
    int64_t  sum_control_oe_m;
} inv_analyze_summary_t;

void inv_owner_earnings_eval(int64_t net_income_m, int64_t da_m,
                             int64_t maint_capex_m, int64_t wc_delta_m,
                             int64_t taxes_m, int64_t interest_m,
                             inv_owner_earnings_res_t *out);

void inv_mos_gate_eval(int64_t oe_m, int64_t dgs10_bps, int64_t risk_prem_bps,
                       int64_t debt_m, int64_t cash_m, int64_t interest_m,
                       int64_t op_inc_m, int64_t price_mcap_m, int64_t mos_bps,
                       inv_mos_res_t *out);

void inv_buyback_eval(int64_t v_int_m, int64_t shares_m,
                      int64_t retire_shares_m, int64_t price_cents,
                      inv_buyback_res_t *out);

void inv_float_econ_eval(int64_t premiums_m, int64_t losses_m, int64_t expenses_m,
                         int64_t float_balance_m, int64_t inv_yield_bps,
                         int64_t callable_debt_bps, inv_float_res_t *out);

void inv_tax_compound_eval(int64_t principal, int64_t annual_ret_bps,
                           int64_t tax_bps, uint32_t years,
                           inv_tax_res_t *out);

int32_t inv_punch_card_gate(int32_t oe_ok, int32_t lev_ok, int32_t dilut_ok,
                            int32_t mos_ok, uint32_t used_slots);

bool inv_analyze_flwa(const uint8_t *buf, size_t len, uint32_t as_of_yyyymmdd,
                      inv_analyze_summary_t *out);

#ifdef __cplusplus
}
#endif

#endif /* INVESTOR_RING0_H */
