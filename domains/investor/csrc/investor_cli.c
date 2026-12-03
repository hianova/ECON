#include "investor_ring0.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_i64(const char *s, int64_t *out) {
    if (!s || *s == '\0' || !out) {
        return false;
    }
    errno = 0;
    char *endp = NULL;
    long long v = strtoll(s, &endp, 10);
    if (errno != 0 || endp == s || *endp != '\0') {
        return false;
    }
    *out = (int64_t)v;
    return true;
}

static bool parse_u32(const char *s, uint32_t *out) {
    int64_t v = 0;
    if (!parse_i64(s, &v) || v < 0 || v > (int64_t)UINT32_MAX) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

static void print_help(void) {
    printf(
        "investor_cli — Buffett & Munger Value-Investing Ring-0 Guardrail CLI\n"
        "Usage:\n"
        "  investor_cli --help | -h\n"
        "  investor_cli selftest\n"
        "  investor_cli analyze <investor_packed.bin> [--as-of YYYYMMDD] [--json [out.json]]\n"
        "  investor_cli owner-earnings <net_inc> <da> <maint_capex> <wc_delta> <taxes> <interest> [--json]\n"
        "  investor_cli mos-gate <oe> <dgs10_bps> <risk_prem_bps> <debt> <cash> <interest> <op_inc> <price_mcap> <mos_bps> [--json]\n"
        "  investor_cli buyback <v_int_m> <shares_m> <retire_shares_m> <price_cents> [--json]\n"
        "  investor_cli float-econ <premiums_m> <losses_m> <expenses_m> <float_m> <inv_yield_bps> <callable_debt_bps> [--json]\n"
        "  investor_cli tax-compound <principal> <ret_bps> <tax_bps> <years> [--json]\n"
        "  investor_cli punch-card <oe_ok> <lev_ok> <dilut_ok> <mos_ok> <used_slots> [--json]\n"
    );
}

static int run_selftest(void) {
    inv_owner_earnings_res_t oe;
    inv_owner_earnings_eval(1000, 200, 150, 20, 250, 50, &oe);
    if (oe.owner_earnings_m != 1030 || oe.ebitda_proxy_m != 1500 || oe.illusion_gap_m != 470 || oe.positive_oe != 1) {
        fprintf(stderr, "SELFTEST FAIL: owner_earnings\n");
        return 1;
    }

    inv_mos_res_t mos;
    inv_mos_gate_eval(1000, 425, 575, 500, 1500, 20, 1200, 6500, 3000, &mos);
    if (mos.cap_rate_bps != 1000 || mos.v_intrinsic_m != 10500 || mos.max_buy_mcap_m != 7350 || mos.mos_ok != 1 || mos.vetoed != 0) {
        fprintf(stderr, "SELFTEST FAIL: mos_gate pass\n");
        return 1;
    }

    inv_mos_res_t trap;
    inv_mos_gate_eval(-120, 425, 575, 800, 100, 60, -80, 1200, 3000, &trap);
    if (trap.vetoed != 1 || trap.rule1_oe_ok != 0) {
        fprintf(stderr, "SELFTEST FAIL: rule1 trap\n");
        return 1;
    }

    inv_buyback_res_t bb_acc, bb_dest;
    inv_buyback_eval(1000, 100, 10, 800, &bb_acc);
    inv_buyback_eval(1000, 100, 10, 1500, &bb_dest);
    if (bb_acc.verdict != 1 || bb_acc.ivps_after_cents <= bb_acc.ivps_before_cents ||
        bb_dest.verdict != -1 || bb_dest.ivps_after_cents >= bb_dest.ivps_before_cents) {
        fprintf(stderr, "SELFTEST FAIL: buyback\n");
        return 1;
    }

    inv_float_res_t flt;
    inv_float_econ_eval(10000, 6200, 3000, 165000, 450, 550, &flt);
    if (flt.underwriting_profit_m != 800 || flt.float_cost_bps != -800 || flt.negative_cost_float != 1) {
        fprintf(stderr, "SELFTEST FAIL: float_econ\n");
        return 1;
    }

    inv_tax_res_t tax;
    inv_tax_compound_eval(1000000, 2000, 3000, 10, &tax);
    if (tax.deferred_net <= tax.annual_net || tax.edge_positive != 1) {
        fprintf(stderr, "SELFTEST FAIL: tax_compound\n");
        return 1;
    }

    if (inv_punch_card_gate(1, 1, 1, 1, 19) != 1 || inv_punch_card_gate(1, 1, 1, 1, 20) != 0) {
        fprintf(stderr, "SELFTEST FAIL: punch_card\n");
        return 1;
    }

    printf("SELFTEST_PASS: owner_earnings=OK mos_rule1=OK buyback=OK float_cr=OK tax_compound=OK punch_card=OK\n");
    return 0;
}

static int cmd_analyze(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "analyze requires <file.bin>\n");
        return 1;
    }
    const char *path = argv[2];
    uint32_t as_of = UINT32_C(0);
    bool want_json = false;
    const char *json_out = NULL;
    for (int i = 3; i < argc; ++i) {
        if (strcmp(argv[i], "--as-of") == 0 && i + 1 < argc) {
            if (!parse_u32(argv[++i], &as_of)) {
                fprintf(stderr, "Invalid --as-of value\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--json") == 0) {
            want_json = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                json_out = argv[++i];
            }
        }
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "Cannot open %s\n", path);
        return 1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return 1;
    }
    long fsz = ftell(fp);
    if (fsz <= 0 || fsz > 64L * 1024L * 1024L || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        fprintf(stderr, "Invalid file size\n");
        return 1;
    }
    size_t len = (size_t)fsz;
    uint8_t *buf = (uint8_t *)malloc(len);
    if (!buf) {
        fclose(fp);
        return 1;
    }
    if (fread(buf, 1, len, fp) != len) {
        free(buf);
        fclose(fp);
        return 1;
    }
    fclose(fp);

    inv_analyze_summary_t sum;
    bool ok = inv_analyze_flwa(buf, len, as_of, &sum);
    free(buf);
    if (!ok) {
        fprintf(stderr, "Invalid or corrupted FLWA investor binary\n");
        return 1;
    }

    FILE *out_fp = stdout;
    if (json_out) {
        out_fp = fopen(json_out, "w");
        if (!out_fp) {
            fprintf(stderr, "Cannot write %s\n", json_out);
            return 1;
        }
    }

    if (want_json) {
        fprintf(out_fp,
                "{\"total_records\":%u,\"causal_records\":%u,\"as_of\":%u,"
                "\"buffett_records\":%u,\"buffett_oe_positive\":%u,\"buffett_rule1_pass\":%u,"
                "\"control_records\":%u,\"control_oe_positive\":%u,\"control_rule1_vetoed\":%u,"
                "\"sum_buffett_oe_m\":%" PRId64 ",\"sum_control_oe_m\":%" PRId64 "}\n",
                sum.total_records, sum.causal_records, as_of,
                sum.buffett_records, sum.buffett_oe_positive, sum.buffett_rule1_pass,
                sum.control_records, sum.control_oe_positive, sum.control_rule1_vetoed,
                sum.sum_buffett_oe_m, sum.sum_control_oe_m);
    } else {
        fprintf(out_fp,
                "INVESTOR_ANALYZE records=%u/%u as_of=%u buffett=%u (oe_pos=%u rule1_pass=%u sum_oe=$%" PRId64 "M) "
                "control=%u (oe_pos=%u vetoed=%u sum_oe=$%" PRId64 "M)\n",
                sum.causal_records, sum.total_records, as_of,
                sum.buffett_records, sum.buffett_oe_positive, sum.buffett_rule1_pass, sum.sum_buffett_oe_m,
                sum.control_records, sum.control_oe_positive, sum.control_rule1_vetoed, sum.sum_control_oe_m);
    }

    if (json_out) {
        fclose(out_fp);
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2 || strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        print_help();
        return 0;
    }
    const char *sub = argv[1];
    if (strcmp(sub, "selftest") == 0) {
        return run_selftest();
    }
    if (strcmp(sub, "analyze") == 0) {
        return cmd_analyze(argc, argv);
    }
    bool want_json = false;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--json") == 0) {
            want_json = true;
        }
    }

    if (strcmp(sub, "owner-earnings") == 0 && argc >= 8) {
        int64_t ni, da, cap, wc, tax, intr;
        if (!parse_i64(argv[2], &ni) || !parse_i64(argv[3], &da) ||
            !parse_i64(argv[4], &cap) || !parse_i64(argv[5], &wc) ||
            !parse_i64(argv[6], &tax) || !parse_i64(argv[7], &intr)) {
            return 1;
        }
        inv_owner_earnings_res_t r;
        inv_owner_earnings_eval(ni, da, cap, wc, tax, intr, &r);
        if (want_json) {
            printf("{\"owner_earnings_m\":%" PRId64 ",\"ebitda_proxy_m\":%" PRId64 ",\"illusion_gap_m\":%" PRId64 ",\"positive_oe\":%d}\n",
                   r.owner_earnings_m, r.ebitda_proxy_m, r.illusion_gap_m, r.positive_oe);
        } else {
            printf("OE=%" PRId64 "M EBITDA=%" PRId64 "M GAP=%" PRId64 "M POS=%d\n",
                   r.owner_earnings_m, r.ebitda_proxy_m, r.illusion_gap_m, r.positive_oe);
        }
        return 0;
    }

    if (strcmp(sub, "mos-gate") == 0 && argc >= 11) {
        int64_t oe, dgs, rp, debt, cash, intr, op, px, mos;
        if (!parse_i64(argv[2], &oe) || !parse_i64(argv[3], &dgs) ||
            !parse_i64(argv[4], &rp) || !parse_i64(argv[5], &debt) ||
            !parse_i64(argv[6], &cash) || !parse_i64(argv[7], &intr) ||
            !parse_i64(argv[8], &op) || !parse_i64(argv[9], &px) ||
            !parse_i64(argv[10], &mos)) {
            return 1;
        }
        inv_mos_res_t r;
        inv_mos_gate_eval(oe, dgs, rp, debt, cash, intr, op, px, mos, &r);
        if (want_json) {
            printf("{\"cap_rate_bps\":%" PRId64 ",\"v_intrinsic_m\":%" PRId64 ",\"max_buy_mcap_m\":%" PRId64
                   ",\"rule1_oe_ok\":%d,\"rule1_leverage_ok\":%d,\"mos_ok\":%d,\"vetoed\":%d}\n",
                   r.cap_rate_bps, r.v_intrinsic_m, r.max_buy_mcap_m,
                   r.rule1_oe_ok, r.rule1_leverage_ok, r.mos_ok, r.vetoed);
        } else {
            printf("CAP=%" PRId64 "bps V=%" PRId64 "M MAX_BUY=%" PRId64 "M VETO=%d\n",
                   r.cap_rate_bps, r.v_intrinsic_m, r.max_buy_mcap_m, r.vetoed);
        }
        return 0;
    }

    if (strcmp(sub, "buyback") == 0 && argc >= 6) {
        int64_t v, s, ret, px;
        if (!parse_i64(argv[2], &v) || !parse_i64(argv[3], &s) ||
            !parse_i64(argv[4], &ret) || !parse_i64(argv[5], &px)) {
            return 1;
        }
        inv_buyback_res_t r;
        inv_buyback_eval(v, s, ret, px, &r);
        if (want_json) {
            printf("{\"ivps_before_cents\":%" PRId64 ",\"ivps_after_cents\":%" PRId64
                   ",\"cross_delta\":%" PRId64 ",\"verdict\":%d}\n",
                   r.ivps_before_cents, r.ivps_after_cents, r.cross_delta, r.verdict);
        } else {
            printf("BEFORE=%" PRId64 "c AFTER=%" PRId64 "c VERDICT=%d\n",
                   r.ivps_before_cents, r.ivps_after_cents, r.verdict);
        }
        return 0;
    }

    if (strcmp(sub, "float-econ") == 0 && argc >= 8) {
        int64_t prem, loss, expn, flt, yld, debt;
        if (!parse_i64(argv[2], &prem) || !parse_i64(argv[3], &loss) ||
            !parse_i64(argv[4], &expn) || !parse_i64(argv[5], &flt) ||
            !parse_i64(argv[6], &yld) || !parse_i64(argv[7], &debt)) {
            return 1;
        }
        inv_float_res_t r;
        inv_float_econ_eval(prem, loss, expn, flt, yld, debt, &r);
        if (want_json) {
            printf("{\"underwriting_profit_m\":%" PRId64 ",\"combined_ratio_bps\":%" PRId64
                   ",\"float_cost_bps\":%" PRId64 ",\"float_edge_bps\":%" PRId64
                   ",\"net_float_income_m\":%" PRId64 ",\"negative_cost_float\":%d}\n",
                   r.underwriting_profit_m, r.combined_ratio_bps, r.float_cost_bps,
                   r.float_edge_bps, r.net_float_income_m, r.negative_cost_float);
        } else {
            printf("CR=%" PRId64 "bps FLOAT_COST=%" PRId64 "bps EDGE=%" PRId64 "bps NEG_COST=%d\n",
                   r.combined_ratio_bps, r.float_cost_bps, r.float_edge_bps, r.negative_cost_float);
        }
        return 0;
    }

    if (strcmp(sub, "tax-compound") == 0 && argc >= 6) {
        int64_t p, ret, tax;
        uint32_t yrs;
        if (!parse_i64(argv[2], &p) || !parse_i64(argv[3], &ret) ||
            !parse_i64(argv[4], &tax) || !parse_u32(argv[5], &yrs)) {
            return 1;
        }
        inv_tax_res_t r;
        inv_tax_compound_eval(p, ret, tax, yrs, &r);
        if (want_json) {
            printf("{\"deferred_gross\":%" PRId64 ",\"deferred_net\":%" PRId64
                   ",\"annual_net\":%" PRId64 ",\"compounding_edge\":%" PRId64
                   ",\"two_period_exact_diff_num\":%" PRId64 ",\"edge_positive\":%d}\n",
                   r.deferred_gross, r.deferred_net, r.annual_net,
                   r.compounding_edge, r.two_period_exact_diff_num, r.edge_positive);
        } else {
            printf("DEF_NET=%" PRId64 " ANN_NET=%" PRId64 " EDGE=%" PRId64 "\n",
                   r.deferred_net, r.annual_net, r.compounding_edge);
        }
        return 0;
    }

    if (strcmp(sub, "punch-card") == 0 && argc >= 7) {
        int64_t oe_ok, lev_ok, dil_ok, mos_ok;
        uint32_t slots;
        if (!parse_i64(argv[2], &oe_ok) || !parse_i64(argv[3], &lev_ok) ||
            !parse_i64(argv[4], &dil_ok) || !parse_i64(argv[5], &mos_ok) ||
            !parse_u32(argv[6], &slots)) {
            return 1;
        }
        int32_t pass = inv_punch_card_gate((int32_t)oe_ok, (int32_t)lev_ok, (int32_t)dil_ok, (int32_t)mos_ok, slots);
        if (want_json) {
            printf("{\"admitted\":%d,\"used_slots\":%u,\"max_slots\":%u}\n", pass, slots, INV_PUNCH_CARD_MAX);
        } else {
            printf("ADMITTED=%d SLOTS=%u/%u\n", pass, slots, INV_PUNCH_CARD_MAX);
        }
        return 0;
    }

    fprintf(stderr, "Unknown or malformed subcommand: %s\n", sub);
    return 1;
}
