/* SPDX-License-Identifier: MIT */
#include "econ_actuary.h"
#include "econ_adverse.h"
#include "econ_agency.h"
#include "econ_cert.h"
#include "econ_clearing.h"
#include "econ_fin.h"
#include "econ_inst.h"
#include "econ_margin.h"
#include "econ_mech.h"
#include "econ_ring0.h"
#include "econ_ibnr_asl_ring0.h"

#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void) {
    printf("ECON v%s — Institutional Safety-Margin Theory & Formal Commercial DRC/LVS Auditor\n",
           ECON_VERSION_STRING);
    printf("Usage:\n");
    printf("  econ_cli --version | --help | -h | selftest | cert-verify <cert.json> [--no-hash]\n");
    printf("  econ_cli arb-scan <chain.csv> [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli mot-bound <mkt.csv> [--payoff fwd_start|var_swap|lookback] [--param P] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli risk-dro <risk.json> [--alpha A] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli ruin-bound <risk.json> [--target-ruin P] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli clear-net <net.json> [--alpha-fire A] [--searu] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli mech-verify <auc.json> [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli bilateral-ms --K <int> [--second-best] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli fisher-eq <fisher.json> [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli agency-audit <agency.json> [--beta B] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli adverse-audit <adv.json> [--take-rate R] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli margin-audit <mgn.json> [--theta T] [--alpha A] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli supply-audit <sc.json> [--tau T] [--searu] [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli audit-inst <inst.json> [--json f] [--cert c] [--emit-lean l --name M]\n");
    printf("  econ_cli pack-wire <inst.json|cert.econcert.json> <out.ecn2>\n");
    printf("  econ_cli unpack-wire <in.ecn2> [--json f]\n");
    printf("  econ_cli xol-tower <xol.json> [--gross G] [--json f]\n");
    printf("  econ_cli clear-r0 <net.json> [--scale S] [--json f]\n");
    printf("  econ_cli tvar-gate <tvar.json> [--capital C] [--alpha-num N --alpha-den D] [--json f]\n");
    printf("  econ_cli ibnr-gate <ibnr.json> [--ibnr-held H] [--json f]\n");
    printf("  econ_cli asl-gate <asl.json> [--surplus S] [--attach A] [--limit L] [--json f]\n");
    printf("  econ_cli ibnr-asl <spec.json> [--ibnr-held H] [--surplus S] [--attach A] [--limit L] [--json f]\n");
    printf("  econ_cli bench --dir <bench_dir> --out <bench.json> --cert-dir <certs_dir>\n");
}

static int run_selftest(void) {
    int pass = 0, total = 34;

    /* T01: SHA-256 NIST KAT */
    char hex[65];
    econ_sha256_bytes((const uint8_t *)"abc", 3U, hex);
    int ok1 = (strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    if (ok1) pass++;
    printf("  [T01] SHA-256 NIST KAT                : %s\n", ok1 ? "PASS" : "FAIL");

    /* T02: __int128 Cholesky+SDD & Tamper Trap */
    int64_t A2[4] = {10000, -2500, -2500, 10000};
    int64_t L2[4] = {0}, mu2 = 0;
    int rc2a = econ_cert_cholesky_sdd_i64(2, A2, L2, &mu2);
    int rc2b = econ_verify_cholesky_sdd_i64(2, A2, L2, mu2 + 5000);
    int ok2 = (rc2a == 0 && mu2 > 0 && rc2b != 0);
    if (ok2) pass++;
    printf("  [T02] 128b Cholesky+SDD & Tamper Trap : %s (mu=%" PRId64 ")\n", ok2 ? "PASS" : "FAIL", mu2);

    /* T03: Two-Phase Simplex LP Strong Duality */
    double c3[2] = {3.0, 2.0};
    double A3[4] = {1.0, 1.0, 2.0, 1.0};
    econ_lp_sense_t s3[2] = {ECON_LP_GE, ECON_LP_GE};
    double b3[2] = {4.0, 6.0}, x3[2] = {0}, y3[2] = {0}, obj3 = 0.0;
    int rc3 = econ_lp_solve(2, 2, c3, A3, s3, b3, x3, y3, &obj3);
    double dual_obj3 = 4.0 * y3[0] + 6.0 * y3[1];
    int ok3 = (rc3 == 0 && fabs(obj3 - 10.0) < 1e-6 && fabs(dual_obj3 - obj3) < 1e-6);
    if (ok3) pass++;
    printf("  [T03] Simplex LP Primal=Dual Duality  : %s (p=%.4f, d=%.4f)\n",
           ok3 ? "PASS" : "FAIL", obj3, dual_obj3);

    /* T04: Bid-Ask Spread Rejects SNIPER Mid-Price False Positive */
    econ_chain_t ch4;
    memset(&ch4, 0, sizeof(ch4));
    ch4.n_strikes = 1; ch4.spot = 22500.0; ch4.tax_div = 50000.0; ch4.fee = 1.5;
    ch4.quotes[0] = (econ_option_quote_t){22500.0, 495.0, 505.0, 498.0, 508.0, 22495.0, 22503.0};
    econ_arb_res_t r4;
    econ_arb_scan(&ch4, NULL, &r4, NULL);
    int ok4 = (r4.sniper_flags == 1 && r4.sniper_false_pos == 1 && r4.arb_found == 0);
    if (ok4) pass++;
    printf("  [T04] Bid-Ask+Tax Kills SNIPER FP     : %s (flags=%d, fp=%d, arb=%d)\n",
           ok4 ? "PASS" : "FAIL", r4.sniper_flags, r4.sniper_false_pos, r4.arb_found);

    /* T05: Conversion & Butterfly M10 Arbitrage Detection */
    econ_chain_t ch5;
    memset(&ch5, 0, sizeof(ch5));
    ch5.n_strikes = 3; ch5.spot = 22500.0; ch5.tax_div = 50000.0; ch5.fee = 1.0;
    ch5.quotes[0] = (econ_option_quote_t){22300.0, 580.0, 582.0, 380.0, 382.0, 22499.0, 22501.0};
    ch5.quotes[1] = (econ_option_quote_t){22500.0, 520.0, 522.0, 519.0, 521.0, 22499.0, 22501.0};
    ch5.quotes[2] = (econ_option_quote_t){22700.0, 350.0, 352.0, 549.0, 551.0, 22499.0, 22501.0};
    econ_arb_res_t r5;
    econ_cert_record_t *c5 = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!c5) { fprintf(stderr, "OOM in run_selftest T05\n"); return 1; }
    econ_arb_scan(&ch5, NULL, &r5, c5);
    int ok5 = (r5.arb_found == 1 && r5.best_mode == 3 && r5.sniper_false_neg >= 1 && c5->arb_edge_int > 0);
    if (ok5) pass++;
    free(c5);
    printf("  [T05] Butterfly M10 Detection (FN)    : %s (mode=%d, edge=%.2f)\n",
           ok5 ? "PASS" : "FAIL", r5.best_mode, r5.best_edge);

    /* T06: 2-Period MOT LP + Super/Sub-Hedge Duals + SOS Hankel */
    econ_mot_market_t mkt6;
    memset(&mkt6, 0, sizeof(mkt6));
    mkt6.s0 = 100.0; mkt6.fwd = 100.0; mkt6.t1 = 0.25; mkt6.t2 = 0.50; mkt6.iv_atm = 0.25;
    mkt6.n1 = 4; mkt6.n2 = 6;
    double s1_6[4] = {85.0, 95.0, 105.0, 115.0};
    double q1_6[4] = {0.15, 0.35, 0.35, 0.15};
    double s2_6[6] = {70.0, 85.0, 95.0, 105.0, 115.0, 130.0};
    double q2_6[6] = {0.07, 0.16, 0.27, 0.27, 0.16, 0.07};
    memcpy(mkt6.s1, s1_6, sizeof(s1_6)); memcpy(mkt6.q1, q1_6, sizeof(q1_6));
    memcpy(mkt6.s2, s2_6, sizeof(s2_6)); memcpy(mkt6.q2, q2_6, sizeof(q2_6));
    econ_mot_res_t r6;
    econ_mot_bound(&mkt6, ECON_PAYOFF_FWD_START, 1.0, NULL, &r6, NULL);
    int ok6 = (r6.certified && r6.frechet_lb <= r6.mot_lb + 1e-6 && r6.mot_ub <= r6.frechet_ub + 1e-6 &&
               r6.tightening_ratio < 0.99);
    if (ok6) pass++;
    printf("  [T06] 2-Period MOT LP + SOS Tightening: %s ([%.3f, %.3f], ratio=%.3f)\n",
           ok6 ? "PASS" : "FAIL", r6.mot_lb, r6.mot_ub, r6.tightening_ratio);

    /* T07: Copula-Free Risk DRO & Amplification vs Gaussian */
    econ_risk_table_t tbl7;
    memset(&tbl7, 0, sizeof(tbl7));
    tbl7.n_assets = 3; tbl7.n_bins = 32; tbl7.alpha = 0.95;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) tbl7.corr[i * 3 + j] = (i == j) ? 1.0 : 0.2;
        for (int b = 0; b < 32; ++b) {
            double u = ((double)b + 0.5) / 32.0;
            tbl7.samples[i * ECON_RISK_MAX_BINS + b] = pow(1.0 - u, -1.0 / 2.6) - 1.0;
        }
    }
    econ_dro_res_t r7;
    econ_risk_dro(&tbl7, NULL, &r7, NULL);
    int ok7 = (r7.corr_psd_ok && r7.gauss_cvar <= r7.comonotonic_cvar_ub && r7.amp_moment_vs_gauss > 1.2);
    if (ok7) pass++;
    printf("  [T07] Copula-Free DRO Risk Multiplier : %s (gauss=%.2f, momDRO=%.2f)\n",
           ok7 ? "PASS" : "FAIL", r7.gauss_cvar, r7.moment_dro_cvar_ub);

    /* T08: Cantelli One-Sided Ruin Bound vs Gaussian Normal Approx */
    econ_ruin_res_t r8;
    econ_ruin_bound(&tbl7, 0.005, NULL, &r8, NULL);
    int ok8 = (r8.cantelli_ruin_ub >= r8.gauss_ruin_prob &&
               r8.min_capital_cantelli_995 > r8.min_capital_gauss_995);
    if (ok8) pass++;
    printf("  [T08] Cantelli Ruin M13b Bound        : %s (ruin_ub=%.4f vs gauss=%.4f)\n",
           ok8 ? "PASS" : "FAIL", r8.cantelli_ruin_ub, r8.gauss_ruin_prob);

    /* T09: M15 Constructive Copula Covariance Obstruction */
    const int pA[3][3] = {{4, 1, 1}, {1, 2, 1}, {1, 1, 0}};
    const int pB[3][3] = {{3, 2, 1}, {2, 2, 0}, {1, 0, 1}};
    int eq_marg = 1, covA = 0, covB = 0;
    for (int i = 0; i < 3; ++i) {
        int ra = 0, rb = 0, ca = 0, cb = 0;
        for (int j = 0; j < 3; ++j) {
            ra += pA[i][j]; rb += pB[i][j];
            ca += pA[j][i]; cb += pB[j][i];
            covA += i * j * pA[i][j]; covB += i * j * pB[i][j];
        }
        if (ra != rb || ca != cb) eq_marg = 0;
    }
    int ok9 = (eq_marg && covA == covB && pA[2][2] == 0 && pB[2][2] == 1);
    if (ok9) pass++;
    printf("  [T09] M15 Copula Cov Obstruction      : %s (E[XY]=%d=6, crash=0 vs 1/12)\n",
           ok9 ? "PASS" : "FAIL", covA);

    /* T10: Eisenberg-Noe Clearing Tarski Fixed Point */
    econ_clearing_net_t net10;
    memset(&net10, 0, sizeof(net10));
    net10.n_banks = 4; net10.alpha_fire = 0.0; net10.beta_default = 1.0;
    net10.ext_assets[0] = 0.5; net10.ext_assets[1] = 1.5; net10.ext_assets[2] = 2.0; net10.ext_assets[3] = 50.0;
    net10.L[0 * ECON_CERT_MAX_BANKS + 1] = 6.0; net10.L[0 * ECON_CERT_MAX_BANKS + 3] = 4.0;
    net10.L[1 * ECON_CERT_MAX_BANKS + 2] = 6.0; net10.L[1 * ECON_CERT_MAX_BANKS + 3] = 4.0;
    net10.L[2 * ECON_CERT_MAX_BANKS + 0] = 6.0; net10.L[2 * ECON_CERT_MAX_BANKS + 3] = 4.0;
    econ_clearing_res_t r10;
    econ_clear_net(&net10, -1.0, 0, NULL, &r10, NULL);
    int ok10 = (fabs(r10.total_paid_lower - 10.0) < 0.05 && r10.defaults_lower == 3);
    if (ok10) pass++;
    printf("  [T10] Eisenberg-Noe Tarski Clearing   : %s (paid=%.2f/30, def=%d)\n",
           ok10 ? "PASS" : "FAIL", r10.total_paid_lower, r10.defaults_lower);

    /* T11: Fire-Sale Multi-Equilibrium + SEARU Attack */
    econ_clearing_net_t net11 = net10;
    net11.ext_assets[0] = 5.0; net11.ext_assets[1] = 5.0; net11.ext_assets[2] = 5.0;
    net11.alpha_fire = 5.0; net11.beta_default = 0.5; net11.shock_budget = 2.0;
    econ_clearing_res_t r11;
    econ_clear_net(&net11, -1.0, 1, NULL, &r11, NULL);
    int ok11 = (r11.multi_eq_gap > 10.0 && r11.adv_shock_shortfall >= r11.systemic_shortfall);
    if (ok11) pass++;
    printf("  [T11] Fire-Sale Gap & SEARU Shock     : %s (gap=%.2f, adv=%.2f)\n",
           ok11 ? "PASS" : "FAIL", r11.multi_eq_gap, r11.adv_shock_shortfall);

    /* T12: Minimum Bailout Sufficiency M18 */
    int ok12 = (r10.min_bailout_total >= 7.99 && r10.min_bailout_total <= 8.01);
    if (ok12) pass++;
    printf("  [T12] Minimum Bailout Capital M18     : %s (z*=%.2f)\n",
           ok12 ? "PASS" : "FAIL", r10.min_bailout_total);

    /* T13: VCG Combinatorial Auction DSIC + IR M5/M6 */
    econ_auction_t auc13;
    memset(&auc13, 0, sizeof(auc13));
    auc13.is_combinatorial = 1; auc13.n_agents = 3; auc13.n_items = 2;
    auc13.vals[0 * ECON_CERT_MAX_OUT + 1] = 10.0; auc13.vals[0 * ECON_CERT_MAX_OUT + 3] = 12.0;
    auc13.vals[1 * ECON_CERT_MAX_OUT + 2] = 9.0;  auc13.vals[1 * ECON_CERT_MAX_OUT + 3] = 11.0;
    auc13.vals[2 * ECON_CERT_MAX_OUT + 3] = 15.0;
    econ_vcg_res_t r13;
    econ_mech_verify(&auc13, NULL, &r13, NULL);
    int ok13 = (r13.dsic_verified && r13.ir_verified && fabs(r13.total_welfare - 19.0) < 1e-6);
    if (ok13) pass++;
    printf("  [T13] VCG Combinatorial DSIC+IR M5/M6 : %s (W=%.2f, rev=%.2f)\n",
           ok13 ? "PASS" : "FAIL", r13.total_welfare, r13.vcg_revenue);

    /* T14: Myerson-Satterthwaite Phase Transition K=4 (0) -> K=5 (-5) */
    econ_ms_res_t r14a, r14b;
    econ_bilateral_ms(4, 0, NULL, &r14a, NULL);
    econ_bilateral_ms(5, 1, NULL, &r14b, NULL);
    int ok14 = (fabs(r14a.max_budget_surplus) < 1e-5 &&
                fabs(r14b.max_budget_surplus + 5.0) < 1e-5 &&
                r14b.impossibility_holds && r14b.second_best_eff_pct > 80.0 &&
                r14b.second_best_eff_pct < 99.9);
    if (ok14) pass++;
    printf("  [T14] MS Discrete Transition K=4->5   : %s (S(4)=%.2f, S(5)=%.2f, 2nd=%.2f%%)\n",
           ok14 ? "PASS" : "FAIL", r14a.max_budget_surplus, r14b.max_budget_surplus,
           r14b.second_best_eff_pct);

    /* T15: Fisher Market Eisenberg-Gale Walras Law M8 */
    econ_fisher_mkt_t fm15;
    memset(&fm15, 0, sizeof(fm15));
    fm15.n_agents = 2; fm15.n_goods = 2;
    fm15.budgets[0] = 60.0; fm15.budgets[1] = 40.0;
    fm15.endowments[0] = 10.0; fm15.endowments[1] = 10.0;
    fm15.utils[0 * ECON_CERT_MAX_GRID + 0] = 3.0; fm15.utils[0 * ECON_CERT_MAX_GRID + 1] = 1.0;
    fm15.utils[1 * ECON_CERT_MAX_GRID + 0] = 1.0; fm15.utils[1 * ECON_CERT_MAX_GRID + 1] = 4.0;
    econ_fisher_res_t r15;
    econ_fisher_eq(&fm15, NULL, &r15, NULL);
    int ok15 = (r15.certified && r15.max_clearing_err < 1e-6 && r15.max_kkt_gap < 1e-5);
    if (ok15) pass++;
    printf("  [T15] Fisher Equilibrium Walras M8    : %s (p=[%.2f,%.2f], clr=%.1e)\n",
           ok15 ? "PASS" : "FAIL", r15.prices[0], r15.prices[1], r15.max_clearing_err);

    /* T16: Certificate Write + Exact __int128 Independent Verify */
    econ_cert_record_t *c16 = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!c16) { fprintf(stderr, "OOM in run_selftest T16\n"); return 1; }
    econ_bilateral_ms(6, 1, NULL, &r14b, c16);
    int rc16w = econ_cert_write_json("/tmp/econ_selftest_cert.json", c16);
    int rc16v = econ_cert_verify_file("/tmp/econ_selftest_cert.json", 0);
    remove("/tmp/econ_selftest_cert.json");
    free(c16);
    int ok16 = (rc16w == 0 && rc16v == 0);
    if (ok16) pass++;
    printf("  [T16] Zero-FP Cert Write & Verify     : %s\n", ok16 ? "PASS" : "FAIL");

    /* T17: Limited Liability Convexity Hazard M19 vs Clawback IC M20/M21 */
    econ_agency_spec_t ag17;
    memset(&ag17, 0, sizeof(ag17));
    ag17.n_states = 3; ag17.alpha = 0.20; ag17.beta = 0.0; ag17.strike_K = 5.0; ag17.clawback_D = 0.0;
    ag17.c_safe = 0.0; ag17.c_risk = 0.0; ag17.u_reserve = 5.0;
    ag17.returns[0] = 2.0; ag17.returns[1] = 10.0; ag17.returns[2] = -40.0;
    ag17.p_safe[0] = 1.0; ag17.p_safe[1] = 0.0; ag17.p_safe[2] = 0.0;
    ag17.p_risk[0] = 0.0; ag17.p_risk[1] = 0.8; ag17.p_risk[2] = 0.2;
    econ_agency_res_t ar17a, ar17b;
    econ_agency_audit(&ag17, 0.0, NULL, &ar17a, NULL);
    econ_agency_audit(&ag17, 0.20, NULL, &ar17b, NULL);
    int ok17 = (!ar17a.ic_satisfied && ar17a.sys_ev_gap > 0.0 && ar17b.ic_satisfied &&
                ar17a.cantelli_ruin_risk > ar17a.cantelli_ruin_safe);
    if (ok17) pass++;
    printf("  [T17] Agency Convexity vs Clawback M20: %s (ic0=%.2f -> ic1=%.2f, amp=%.1fx)\n",
           ok17 ? "PASS" : "FAIL", ar17a.ic_margin, ar17b.ic_margin, ar17a.cantelli_amp_ratio);

    /* T18: Akerlof Death Spiral M22 vs Platform Take-Rate Safety Margin M23 */
    econ_adverse_spec_t adv18;
    memset(&adv18, 0, sizeof(adv18));
    adv18.n_types = 5; adv18.take_rate = 0.15;
    double w18[5] = {1.0, 1.0, 1.0, 1.0, 1.0};
    double v18[5] = {20.0, 40.0, 60.0, 80.0, 100.0};
    double c18[5] = {12.0, 22.0, 32.0, 48.0, 82.0};
    memcpy(adv18.weights, w18, sizeof(w18));
    memcpy(adv18.values, v18, sizeof(v18));
    memcpy(adv18.costs, c18, sizeof(c18));
    econ_adverse_res_t avr18a, avr18b;
    econ_adverse_audit(&adv18, 0.15, NULL, &avr18a, NULL);
    econ_adverse_audit(&adv18, 0.45, NULL, &avr18b, NULL);
    int ok18 = (avr18a.k_eq >= 3 && avr18a.safety_margin_r > 0.0 && avr18b.k_eq == 0);
    if (ok18) pass++;
    printf("  [T18] Adverse Take-Rate Cliff M22/M23 : %s (keq=%d->%d, r*=%.3f)\n",
           ok18 ? "PASS" : "FAIL", avr18a.k_eq, avr18b.k_eq, avr18a.critical_r_star);

    /* T19: Screening Menu Single-Crossing Separation M24 */
    econ_adverse_spec_t adv19 = adv18;
    adv19.has_screening = 1;
    adv19.qH = 0.10; adv19.qL = 0.50; adv19.cH = 5.0; adv19.cL = 10.0;
    adv19.PH = 45.0; adv19.PL = 15.0; adv19.BH = 75.0; adv19.BL = 0.0;
    econ_adverse_res_t avr19;
    econ_cert_record_t *c19 = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!c19) { fprintf(stderr, "OOM in run_selftest T19\n"); return 1; }
    econ_adverse_audit(&adv19, 0.15, NULL, &avr19, c19);
    int ok19 = (avr19.screening_valid == 1 && avr19.screened_r_star >= avr19.critical_r_star &&
                econ_cert_write_json("/tmp/econ_st19.json", c19) == 0 &&
                econ_cert_verify_file("/tmp/econ_st19.json", 0) == 0);
    remove("/tmp/econ_st19.json");
    free(c19);
    if (ok19) pass++;
    printf("  [T19] Screening Menu Separation M24   : %s (valid=%d, r*_scr=%.3f)\n",
           ok19 ? "PASS" : "FAIL", avr19.screening_valid, avr19.screened_r_star);

    /* T20: Endogenous Micro-Macro Margin Paradox M25/M26 */
    econ_margin_mkt_t mg20;
    memset(&mg20, 0, sizeof(mg20));
    mg20.n_accts = 4; mg20.P0 = 100.0; mg20.Pmin = 10.0; mg20.alpha_impact = 0.20;
    mg20.theta_mm = 0.10; mg20.shock_pct = 0.0;
    for (int i = 0; i < 4; ++i) { mg20.h[i] = 100.0; mg20.c[i] = 0.0; mg20.d[i] = 7800.0 - 1000.0 * (double)i; }
    econ_margin_res_t mgr20a, mgr20b;
    econ_margin_audit(&mg20, 0.10, -1.0, NULL, &mgr20a, NULL);
    econ_margin_audit(&mg20, 0.30, -1.0, NULL, &mgr20b, NULL);
    int ok20 = (mgr20a.bad_debt == 0.0 && mgr20b.bad_debt > 10000.0 && mgr20b.paradox_detected == 1);
    if (ok20) pass++;
    printf("  [T20] Micro-Macro Margin Paradox M26  : %s (bd1=%.0f, bd2=%.0f, opt=%.2f)\n",
           ok20 ? "PASS" : "FAIL", mgr20a.bad_debt, mgr20b.bad_debt, mgr20b.theta_opt);

    /* T21: Supply-Chain Horizon M27 & SEARU Contagion */
    econ_supply_chain_t sc21;
    memset(&sc21, 0, sizeof(sc21));
    sc21.n_firms = 3; sc21.core_idx = 0; sc21.tau_horizon = 1.0; sc21.alpha_fire = 1.2; sc21.beta_default = 0.85; sc21.shock_budget = 5.0;
    sc21.ext_assets[0] = 10.0; sc21.ext_assets[1] = 4.0; sc21.ext_assets[2] = 4.0;
    sc21.L_base[0 * ECON_CERT_MAX_BANKS + 1] = 12.0;
    sc21.L_base[1 * ECON_CERT_MAX_BANKS + 2] = 10.0;
    sc21.L_base[2 * ECON_CERT_MAX_BANKS + 0] = 8.0;
    econ_supply_res_t scr21a, scr21b;
    econ_supply_chain_audit(&sc21, 1.0, 1, NULL, &scr21a, NULL);
    econ_supply_chain_audit(&sc21, 2.5, 1, NULL, &scr21b, NULL);
    int ok21 = (scr21a.searu_shortfall < 1e-6 && scr21b.searu_shortfall > 1.0 &&
                scr21a.shock_horizon_margin > scr21b.shock_horizon_margin);
    if (ok21) pass++;
    printf("  [T21] Supply-Chain Credit Horizon M27 : %s (sf1=%.2f, sf2=%.2f)\n",
           ok21 ? "PASS" : "FAIL", scr21a.searu_shortfall, scr21b.searu_shortfall);

    /* T22: 3D Institutional Weakest-Link Dominance M28/M29 */
    econ_cert_record_t *c22 = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!c22) { fprintf(stderr, "OOM in run_selftest T22\n"); return 1; }
    c22->has_inst = 1; c22->inst_scale = 10000;
    snprintf(c22->pillar, sizeof(c22->pillar), "inst");
    snprintf(c22->kind, sizeof(c22->kind), "inst");
    snprintf(c22->status, sizeof(c22->status), "VETOED");
    snprintf(c22->input_path, sizeof(c22->input_path), "synthetic");
    snprintf(c22->input_sha256, sizeof(c22->input_sha256), "0000000000000000000000000000000000000000000000000000000000000000");
    c22->inst_m_inc = -400; c22->inst_m_dro = 2000; c22->inst_m_sys = 1500;
    c22->inst_master = -400; c22->inst_target = 500;
    c22->inst_c_inc = 100; c22->inst_c_dro = 100; c22->inst_c_sys = 100;
    c22->inst_d_inc = 900; c22->inst_d_dro = 0; c22->inst_d_sys = 0;
    c22->inst_repair_cost = 90000;
    snprintf(c22->inst_weakest, sizeof(c22->inst_weakest), "INC");
    int rc22w = econ_cert_write_json("/tmp/econ_st22.json", c22);
    int rc22v = econ_cert_verify_file("/tmp/econ_st22.json", 0);
    remove("/tmp/econ_st22.json");
    free(c22);
    int ok22 = (rc22w == 0 && rc22v == 0);
    if (ok22) pass++;
    printf("  [T22] 3D Institutional Weak-Link M29  : %s\n", ok22 ? "PASS" : "FAIL");

    /* T23: Zero-FP Agency + Margin Cert Round-Trip Verification */
    econ_cert_record_t *c23a = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    econ_cert_record_t *c23b = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!c23a || !c23b) { free(c23a); free(c23b); fprintf(stderr, "OOM in run_selftest T23\n"); return 1; }
    econ_agency_audit(&ag17, 0.25, NULL, &ar17b, c23a);
    econ_margin_audit(&mg20, 0.30, -1.0, NULL, &mgr20b, c23b);
    int ok23 = (econ_cert_write_json("/tmp/econ_st23a.json", c23a) == 0 &&
                econ_cert_verify_file("/tmp/econ_st23a.json", 0) == 0 &&
                econ_cert_write_json("/tmp/econ_st23b.json", c23b) == 0 &&
                econ_cert_verify_file("/tmp/econ_st23b.json", 0) == 0);
    remove("/tmp/econ_st23a.json"); remove("/tmp/econ_st23b.json");
    free(c23a); free(c23b);
    if (ok23) pass++;
    printf("  [T23] Agency & Margin Zero-FP Certs   : %s\n", ok23 ? "PASS" : "FAIL");

    /* T24: Minimal Institutional Repair Optimality Check M30 */
    econ_cert_record_t *c24 = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!c24) { fprintf(stderr, "OOM in run_selftest T24\n"); return 1; }
    c24->has_inst = 1; c24->inst_scale = 10000;
    snprintf(c24->pillar, sizeof(c24->pillar), "inst");
    snprintf(c24->kind, sizeof(c24->kind), "inst");
    snprintf(c24->status, sizeof(c24->status), "CERTIFIED");
    snprintf(c24->input_path, sizeof(c24->input_path), "synthetic");
    snprintf(c24->input_sha256, sizeof(c24->input_sha256), "0000000000000000000000000000000000000000000000000000000000000000");
    c24->inst_m_inc = 700; c24->inst_m_dro = 850; c24->inst_m_sys = 620;
    c24->inst_master = 620; c24->inst_target = 500;
    c24->inst_c_inc = 100; c24->inst_c_dro = 100; c24->inst_c_sys = 100;
    c24->inst_d_inc = 0; c24->inst_d_dro = 0; c24->inst_d_sys = 0;
    c24->inst_repair_cost = 0;
    snprintf(c24->inst_weakest, sizeof(c24->inst_weakest), "SYS");
    int ok24 = (econ_cert_write_json("/tmp/econ_st24.json", c24) == 0 &&
                econ_cert_verify_file("/tmp/econ_st24.json", 0) == 0);
    c24->inst_repair_cost = 55;
    econ_cert_write_json("/tmp/econ_st24_bad.json", c24);
    int bad24 = econ_cert_verify_file("/tmp/econ_st24_bad.json", 0);
    remove("/tmp/econ_st24.json"); remove("/tmp/econ_st24_bad.json");
    free(c24);
    ok24 = (ok24 && bad24 != 0);
    if (ok24) pass++;
    printf("  [T24] Minimal Repair & Tamper Trap M30: %s\n", ok24 ? "PASS" : "FAIL");

    /* T25: ECN2 Canonical Packed Wire Codec Roundtrip (VETOED & CERTIFIED) */
    econ_cert_record_t *c25 = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    int ok25 = 0;
    size_t sz25_veto = 0U, sz25_cert = 0U;
    if (c25) {
        c25->has_inst = 1; c25->inst_scale = 10000;
        snprintf(c25->pillar, sizeof(c25->pillar), "inst");
        snprintf(c25->kind, sizeof(c25->kind), "inst");
        snprintf(c25->status, sizeof(c25->status), "VETOED");
        snprintf(c25->input_sha256, sizeof(c25->input_sha256),
                 "7b6ce81c5626c1558927df6389e1ef8e850fae9c1a80206f926e234a349c5dca");
        c25->inst_m_inc = -7400; c25->inst_m_dro = -34785; c25->inst_m_sys = -5063;
        c25->inst_master = -34785; c25->inst_target = 500;
        c25->inst_c_inc = 100; c25->inst_c_dro = 150; c25->inst_c_sys = 120;
        c25->inst_d_inc = 7900; c25->inst_d_dro = 35285; c25->inst_d_sys = 5563;
        c25->inst_repair_cost = 6750310;
        snprintf(c25->inst_weakest, sizeof(c25->inst_weakest), "DRO");

        econ_wire_cert_t w25a, w25a_dec;
        uint8_t wire25a[ECON_WIRE_MAX_BYTES];
        int rc25a = (econ_cert_to_wire(c25, &w25a) == 0 &&
                     econ_wire_encode_cert(&w25a, wire25a, sizeof(wire25a), &sz25_veto) == 0 &&
                     econ_wire_decode_cert(wire25a, sz25_veto, &w25a_dec) == 0);
        char hex25[65];
        econ_wire_digest32_to_hex(w25a_dec.sha256_digest, hex25);
        int eq25a = (rc25a && sz25_veto >= ECON_WIRE_MIN_BYTES && sz25_veto <= ECON_WIRE_MAX_BYTES &&
                     w25a_dec.m_inc == -7400 && w25a_dec.m_dro == -34785 && w25a_dec.m_sys == -5063 &&
                     w25a_dec.m_star == -34785 && w25a_dec.repair_cost == 6750310 &&
                     w25a_dec.status_code == ECON_WIRE_STATUS_VETOED &&
                     w25a_dec.weakest_dim == ECON_WIRE_WEAK_DRO &&
                     strcmp(hex25, c25->input_sha256) == 0);

        snprintf(c25->status, sizeof(c25->status), "CERTIFIED");
        c25->inst_m_inc = 13075; c25->inst_m_dro = 8770; c25->inst_m_sys = 7000;
        c25->inst_master = 7000; c25->inst_d_inc = 0; c25->inst_d_dro = 0; c25->inst_d_sys = 0;
        c25->inst_repair_cost = 0;
        snprintf(c25->inst_weakest, sizeof(c25->inst_weakest), "SYS");
        econ_wire_cert_t w25b, w25b_dec;
        uint8_t wire25b[ECON_WIRE_MAX_BYTES];
        int rc25b = (econ_cert_to_wire(c25, &w25b) == 0 &&
                     econ_wire_encode_cert(&w25b, wire25b, sizeof(wire25b), &sz25_cert) == 0 &&
                     econ_wire_decode_cert(wire25b, sz25_cert, &w25b_dec) == 0);
        ok25 = (eq25a && rc25b && w25b_dec.m_star == 7000 &&
                w25b_dec.status_code == ECON_WIRE_STATUS_CERTIFIED &&
                w25b_dec.weakest_dim == ECON_WIRE_WEAK_SYS);
        free(c25);
    }
    if (ok25) pass++;
    printf("  [T25] ECN2 Wire Roundtrip (VETO/CERT) : %s (veto=%zuB, cert=%zuB)\n",
           ok25 ? "PASS" : "FAIL", sz25_veto, sz25_cert);

    /* T26: ECN2 FNV-1a64 Tamper & Strict Truncation / Trailing Rejection */
    econ_wire_cert_t w26;
    memset(&w26, 0, sizeof(w26));
    w26.pillar_id = ECON_WIRE_PILLAR_INST; w26.kind_id = ECON_WIRE_KIND_INST;
    w26.status_code = ECON_WIRE_STATUS_CERTIFIED; w26.weakest_dim = ECON_WIRE_WEAK_INC;
    w26.flags = ECON_WIRE_FLAG_CERTIFIED | ECON_WIRE_FLAG_HAS_INST | ECON_WIRE_FLAG_HAS_SHA256;
    w26.scale = 10000; w26.m_inc = 600; w26.m_dro = 5843; w26.m_sys = 1765;
    w26.m_star = 600; w26.target_bps = 500; w26.repair_cost = 0;
    w26.pillar_metrics[0] = 100; w26.pillar_metrics[1] = 120; w26.pillar_metrics[2] = 200;
    uint8_t wire26[ECON_WIRE_MAX_BYTES + 4U];
    size_t sz26 = 0U;
    int ok26 = (econ_wire_encode_cert(&w26, wire26, ECON_WIRE_MAX_BYTES, &sz26) == 0);
    econ_wire_cert_t w26_out;
    for (size_t cut = 0U; cut < sz26 && ok26; ++cut) {
        if (econ_wire_decode_cert(wire26, cut, &w26_out) == 0) ok26 = 0;
    }
    if (ok26) {
        wire26[sz26] = 0x00U;
        if (econ_wire_decode_cert(wire26, sz26 + 1U, &w26_out) == 0) ok26 = 0;
        wire26[6] ^= 0x01U;
        if (econ_wire_decode_cert(wire26, sz26, &w26_out) == 0) ok26 = 0;
        wire26[6] ^= 0x01U;
        wire26[sz26 - 1U] ^= 0x80U;
        if (econ_wire_decode_cert(wire26, sz26, &w26_out) == 0) ok26 = 0;
    }
    if (ok26) pass++;
    printf("  [T26] ECN2 Tamper & Truncation Trap   : %s\n", ok26 ? "PASS" : "FAIL");

    /* T27: ECN2 Non-Canonical ULEB128 Varint Rejection (Even With Valid FNV64) */
    uint8_t noncanon27[ECON_WIRE_MAX_BYTES];
    int ok27 = 0;
    if (sz26 >= ECON_WIRE_MIN_BYTES) {
        /* Byte 5 is pillar_id=0 (0x00). Expand to non-canonical 2-byte ULEB128 [0x80, 0x00] and re-seal. */
        memcpy(noncanon27, wire26, 5U);
        noncanon27[5] = UINT8_C(0x80);
        noncanon27[6] = UINT8_C(0x00);
        size_t tail_body = sz26 - ECON_WIRE_TAG_BYTES - 6U;
        memcpy(noncanon27 + 7U, wire26 + 6U, tail_body);
        size_t nc_len = flow_ir_wire_seal_trailer(noncanon27, 7U + tail_body);
        econ_wire_cert_t w27_out;
        ok27 = (econ_wire_decode_cert(noncanon27, nc_len, &w27_out) != 0);
    }
    if (ok27) pass++;
    printf("  [T27] ECN2 Non-Canonical Varint Trap  : %s\n", ok27 ? "PASS" : "FAIL");

    /* T28: ECN2 Signed Zigzag Extreme & Invariant Mismatch Trap */
    econ_wire_cert_t w28 = w26, w28_dec;
    w28.flags = ECON_WIRE_FLAG_HAS_SHA256;
    w28.status_code = ECON_WIRE_STATUS_VETOED;
    w28.weakest_dim = ECON_WIRE_WEAK_BALANCED;
    w28.pillar_metrics[0] = INT64_MIN;
    w28.pillar_metrics[1] = INT64_MAX;
    w28.pillar_metrics[2] = -1;
    w28.pillar_metrics[3] = 0;
    uint8_t wire28[ECON_WIRE_MAX_BYTES];
    size_t sz28 = 0U;
    int ok28 = (econ_wire_encode_cert(&w28, wire28, sizeof(wire28), &sz28) == 0 &&
                econ_wire_decode_cert(wire28, sz28, &w28_dec) == 0 &&
                w28_dec.pillar_metrics[0] == INT64_MIN &&
                w28_dec.pillar_metrics[1] == INT64_MAX &&
                w28_dec.pillar_metrics[2] == -1);
    /* Inconsistent M* must be rejected by encoder */
    econ_wire_cert_t w28_bad = w26;
    w28_bad.m_star = 9999;
    if (econ_wire_encode_cert(&w28_bad, wire28, sizeof(wire28), &sz28) == 0) ok28 = 0;
    if (ok28) pass++;
    printf("  [T28] ECN2 Zigzag Extremes & M* Guard : %s\n", ok28 ? "PASS" : "FAIL");

    /* T29: Ring-0 Pure-GPR XoL Reinsurance Layering Conservation */
    econ_r0_xol_req_t xreq29;
    memset(&xreq29, 0, sizeof(xreq29));
    xreq29.gross_loss = 140000;
    xreq29.n_layers = 3U;
    xreq29.layers[0] = (econ_r0_xol_layer_t){10000, 25000};
    xreq29.layers[1] = (econ_r0_xol_layer_t){35000, 50000};
    xreq29.layers[2] = (econ_r0_xol_layer_t){90000, 30000}; /* 5k gap + 30k layer + 20k spillover */
    econ_r0_xol_res_t xres29, xres29_bad;
    int32_t xrc29 = econ_r0_xol_tower(&xreq29, &xres29);
    econ_r0_xol_req_t xbad29 = xreq29;
    xbad29.layers[1].retention = 20000; /* overlapping layer must be rejected */
    int ok29 = (xrc29 == ECON_R0_OK && xres29.conservation_ok == 1U &&
                xres29.primary_retention == 10000 && xres29.total_reinsurer == 105000 &&
                xres29.total_cedent == 35000 && xres29.top_spillover == 20000 &&
                xres29.active_layers == 3U && xres29.exhausted_layers == 3U &&
                econ_r0_xol_tower(&xbad29, &xres29_bad) != ECON_R0_OK);
    if (ok29) pass++;
    printf("  [T29] Ring-0 XoL Tower Conservation   : %s (reins=%" PRId64 ", ced=%" PRId64 ")\n",
           ok29 ? "PASS" : "FAIL", xres29.total_reinsurer, xres29.total_cedent);

    /* T30: Ring-0 Pure-GPR Eisenberg-Noe Clearing & Contagion Detection */
    econ_r0_clearing_req_t creq30;
    memset(&creq30, 0, sizeof(creq30));
    creq30.n_banks = 4U;
    /* Bank 0 defaults initially (e0=10 + 60 = 70 < 100).
     * Bank 1 (e1=35, full=115>=100) and Bank 2 (e2=42, full=102>=100) are solvent under full payment
     * but both default via cascading contagion! */
    creq30.ext_assets[0] = 10; creq30.ext_assets[1] = 35; creq30.ext_assets[2] = 42; creq30.ext_assets[3] = 500;
    creq30.L[0 * 4 + 1] = 80; creq30.L[0 * 4 + 3] = 20;
    creq30.L[1 * 4 + 2] = 60; creq30.L[1 * 4 + 3] = 40;
    creq30.L[2 * 4 + 0] = 60; creq30.L[2 * 4 + 3] = 40;
    econ_r0_clearing_res_t cres30;
    int32_t crc30 = econ_r0_clearing_solve(&creq30, &cres30);
    int ok30 = (crc30 == ECON_R0_OK && cres30.converged_lo == 1U && cres30.converged_hi == 1U &&
                cres30.priority_and_liability_ok == 1U && cres30.conservation_ok == 1U &&
                cres30.initial_default_count == 1U && cres30.default_count_lo == 3U &&
                cres30.contagion_count_lo == 2U && cres30.total_equity_lo <= cres30.total_ext_assets);
    if (ok30) pass++;
    printf("  [T30] Ring-0 Eisenberg-Noe Contagion  : %s (init=%u, def=%u, contag=%u)\n",
           ok30 ? "PASS" : "FAIL", cres30.initial_default_count,
           cres30.default_count_lo, cres30.contagion_count_lo);

    /* T31: Ring-0 Pure-GPR Tail-VaR Solvency Coverage Veto Gate */
    econ_r0_tvar_req_t treq31;
    memset(&treq31, 0, sizeof(treq31));
    treq31.n_losses = 5U;
    treq31.alpha_num = 6000; treq31.alpha_den = 10000; /* k0 = 3 -> tail {401, 500} -> sum=901, ceil=451 */
    treq31.losses[0] = 500; treq31.losses[1] = 100; treq31.losses[2] = 401;
    treq31.losses[3] = 200; treq31.losses[4] = 300;
    treq31.capital = 450;
    econ_r0_tvar_res_t tres31_veto, tres31_pass;
    int32_t trc31a = econ_r0_tvar_gate(&treq31, &tres31_veto);
    treq31.capital = 451;
    int32_t trc31b = econ_r0_tvar_gate(&treq31, &tres31_pass);
    int ok31 = (trc31a == ECON_R0_OK && trc31b == ECON_R0_OK &&
                tres31_veto.tail_start_idx == 3U && tres31_veto.tail_count == 2U &&
                tres31_veto.var_alpha == 401 && tres31_veto.tvar_floor == 450 &&
                tres31_veto.tvar_ceil == 451 && tres31_veto.vetoed == 1U &&
                tres31_veto.solvency_ok == 0U && tres31_pass.solvency_ok == 1U &&
                tres31_pass.vetoed == 0U && tres31_pass.solvency_surplus == 0);
    if (ok31) pass++;
    printf("  [T31] Ring-0 Tail-VaR Solvency Gate   : %s (VaR=%" PRId64 ", TVaR_ceil=%" PRId64 ")\n",
           ok31 ? "PASS" : "FAIL", tres31_pass.var_alpha, tres31_pass.tvar_ceil);

    /* T32: Ring-0 IBNR Development-Triangle CL/BF Adequacy & Link-Ratio Gate */
    econ_r0_ibnr_req_t ireq32;
    memset(&ireq32, 0, sizeof(ireq32));
    ireq32.n_years = 3U;
    ireq32.case_included_in_tri = 1U;
    ireq32.require_monotone_ldf = 1U;
    ireq32.factor_scale = ECON_IBNR_FACTOR_SCALE;
    ireq32.tail_factor_scaled = 1050000;
    ireq32.ldf_min_scaled = 1000000;
    ireq32.ldf_max_scaled = 2500000;
    /* Row 0: 100, 150, 180; Row 1: 200, 300; Row 2: 250 -> ldf0=1.5, ldf1=1.2 */
    ireq32.tri[0 * 3 + 0] = 100; ireq32.tri[0 * 3 + 1] = 150; ireq32.tri[0 * 3 + 2] = 180;
    ireq32.tri[1 * 3 + 0] = 200; ireq32.tri[1 * 3 + 1] = 300;
    ireq32.tri[2 * 3 + 0] = 250;
    ireq32.paid_to_date[0] = 180; ireq32.case_reserve[0] = 0;
    ireq32.paid_to_date[1] = 200; ireq32.case_reserve[1] = 100;
    ireq32.paid_to_date[2] = 150; ireq32.case_reserve[2] = 100;
    ireq32.earned_premium[0] = 300; ireq32.elr_scaled[0] = 650000;
    ireq32.earned_premium[1] = 500; ireq32.elr_scaled[1] = 700000;
    ireq32.earned_premium[2] = 700; ireq32.elr_scaled[2] = 700000;
    ireq32.ibnr_held = 350;
    econ_r0_ibnr_res_t ires32_ok, ires32_under, ires32_nonmono;
    int32_t irc32a = econ_r0_ibnr_gate(&ireq32, &ires32_ok);
    ireq32.ibnr_held = 10;
    int32_t irc32b = econ_r0_ibnr_gate(&ireq32, &ires32_under);
    econ_r0_ibnr_req_t ireq32_nm = ireq32;
    ireq32_nm.ibnr_held = 400;
    ireq32_nm.tri[0 * 3 + 2] = 240; /* ldf1 = 240/150 = 1.6 > ldf0 = 1.5 */
    ireq32_nm.paid_to_date[0] = 240;
    int32_t irc32c = econ_r0_ibnr_gate(&ireq32_nm, &ires32_nonmono);
    int ok32 = (irc32a == ECON_IBNR_OK && irc32b == ECON_IBNR_OK && irc32c == ECON_IBNR_OK &&
                ires32_ok.link_ratios_monotone == 1U && ires32_ok.link_ratios_bounded == 1U &&
                ires32_ok.ibnr_gate_ok == 1U && ires32_under.reserve_adequate == 0U &&
                ires32_under.vetoed == 1U && ires32_nonmono.link_ratios_monotone == 0U &&
                ires32_nonmono.vetoed == 1U);
    if (ok32) pass++;
    printf("  [T32] Ring-0 IBNR CL/BF Adequacy Gate  : %s (env=[%" PRId64 ",%" PRId64 "] req_ibnr=%" PRId64 ")\n",
           ok32 ? "PASS" : "FAIL", ires32_ok.envelope_ult_lo, ires32_ok.envelope_ult_hi,
           ires32_ok.required_ibnr_lb);

    /* T33: Ring-0 Multi-Peril ASL Conservation & Solvency Veto Gate */
    econ_r0_ibnr_asl_req_t jreq33;
    memset(&jreq33, 0, sizeof(jreq33));
    ireq32.ibnr_held = 350;
    jreq33.ibnr = ireq32;
    jreq33.asl.n_perils = 3U;
    jreq33.asl.deduct_retained_from_surplus = 1U;
    jreq33.asl.attachment_point = 500;
    jreq33.asl.limit = 400;
    jreq33.asl.surplus = 800;
    jreq33.asl.required_reserve = 200;
    jreq33.asl.peril_gross[0] = 300;
    jreq33.asl.peril_gross[1] = 250;
    jreq33.asl.peril_gross[2] = 200; /* gross=750 -> ret=500, ceded=250, eff_surp=300 >= 200 */
    econ_r0_ibnr_asl_res_t jres33_ok, jres33_veto;
    int32_t jrc33a = econ_r0_ibnr_asl_guardrail(&jreq33, &jres33_ok);
    jreq33.asl.surplus = 650; /* eff_surp=150 < 200 -> hard solvency veto */
    int32_t jrc33b = econ_r0_ibnr_asl_guardrail(&jreq33, &jres33_veto);
    int ok33 = (jrc33a == ECON_IBNR_OK && jrc33b == ECON_IBNR_OK &&
                jres33_ok.asl.conservation_ok == 1U && jres33_ok.asl.bounds_ok == 1U &&
                jres33_ok.asl.ceded_agg_loss == 250 && jres33_ok.asl.total_retained_loss == 500 &&
                jres33_ok.guardrail_ok == 1U && jres33_veto.asl.surplus_adequate == 0U &&
                jres33_veto.vetoed == 1U);
    if (ok33) pass++;
    printf("  [T33] Ring-0 Multi-Peril ASL Guardrail: %s (ceded=%" PRId64 ", ret=%" PRId64 ", surp=%" PRId64 ")\n",
           ok33 ? "PASS" : "FAIL", jres33_ok.asl.ceded_agg_loss,
           jres33_ok.asl.total_retained_loss, jres33_ok.asl.effective_surplus);

    /* T34: Ring-0 EIBA Explicit-pay_len Wire Codec & Tamper/Truncation Trap */
    uint8_t eiba34[256];
    size_t eiba_len34 = 0U;
    econ_ibnr_asl_wire_summary_t esum34;
    int ok34 = (econ_r0_ibnr_asl_pack_summary(20241231U, &jres33_ok, eiba34, sizeof(eiba34), &eiba_len34) == ECON_IBNR_OK &&
                econ_r0_ibnr_asl_unpack_summary(eiba34, eiba_len34, &esum34) == ECON_IBNR_OK &&
                esum34.as_of_ymd == 20241231U && esum34.guardrail_ok == 1U &&
                esum34.ceded_agg_loss == 250 && esum34.total_retained_loss == 500);
    if (ok34) {
        if (econ_r0_ibnr_asl_unpack_summary(eiba34, eiba_len34 - 1U, &esum34) == ECON_IBNR_OK) ok34 = 0;
        eiba34[16] ^= 0x01U;
        if (econ_r0_ibnr_asl_unpack_summary(eiba34, eiba_len34, &esum34) == ECON_IBNR_OK) ok34 = 0;
        eiba34[16] ^= 0x01U;
        eiba34[8] = 0xFFU; /* corrupt pay_len */
        if (econ_r0_ibnr_asl_unpack_summary(eiba34, eiba_len34, &esum34) == ECON_IBNR_OK) ok34 = 0;
    }
    if (ok34) pass++;
    printf("  [T34] Ring-0 EIBA Explicit-pay_len Wire: %s (bytes=%zu)\n",
           ok34 ? "PASS" : "FAIL", eiba_len34);

    printf("  SELFTEST SUMMARY: %d / %d PASSED\n", pass, total);
    return (pass == total) ? 0 : 1;
}

static void maybe_write_json_hdr(FILE *fp) { (void)fp; }

static int run_bench_suite(const char *dir, const char *out_json, const char *cert_dir) {
    char pbuf[512], cbuf[512];
    econ_cert_record_t *rec = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    FILE *fp = fopen(out_json, "wb");
    if (!rec || !fp) { free(rec); if (fp) fclose(fp); return -1; }
    maybe_write_json_hdr(fp);
    fprintf(fp, "{\n  \"version\": \"%s\",\n", ECON_VERSION_STRING);

    /* 1. Fin: Option chains + 2-period MOT */
    static const char *chains[3] = {
        "taifex_txo_clean.csv", "taifex_txo_arb_conv.csv", "taifex_txo_arb_butterfly.csv"
    };
    fprintf(fp, "  \"arb\": [\n");
    for (int i = 0; i < 3; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/fin/%s", dir, chains[i]);
        econ_chain_t ch;
        econ_arb_res_t res;
        if (econ_parse_option_chain(pbuf, &ch) != 0 || econ_arb_scan(&ch, pbuf, &res, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/fin_%s.econcert.json", cert_dir,
                 (i == 0) ? "txo_clean" : ((i == 1) ? "txo_conv" : "txo_butterfly"));
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"n_strikes\": %d, \"arb_found\": %d, \"best_mode\": %d, "
                    "\"best_edge\": %.6f, \"sniper_flags\": %d, \"sniper_fp\": %d, \"sniper_fn\": %d, "
                    "\"butterfly_cnt\": %d}%s\n",
                chains[i], res.n_strikes, res.arb_found, res.best_mode, res.best_edge,
                res.sniper_flags, res.sniper_false_pos, res.sniper_false_neg,
                res.econ_butterfly_count, (i + 1 < 3) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    static const char *mots[2] = {"spx_2period_skew.csv", "btc_2period_fat_tail.csv"};
    fprintf(fp, "  \"mot\": [\n");
    for (int i = 0; i < 2; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/fin/%s", dir, mots[i]);
        econ_mot_market_t mkt;
        econ_mot_res_t res;
        if (econ_parse_mot_market(pbuf, &mkt) != 0 ||
            econ_mot_bound(&mkt, ECON_PAYOFF_FWD_START, 1.0, pbuf, &res, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/fin_%s.econcert.json", cert_dir,
                 (i == 0) ? "spx_mot" : "btc_mot");
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"frechet_lb\": %.6f, \"mot_lb\": %.6f, \"sos_lb\": %.6f, "
                    "\"bs_price\": %.6f, \"sos_ub\": %.6f, \"mot_ub\": %.6f, \"frechet_ub\": %.6f, "
                    "\"tightening_ratio\": %.6f, \"certified\": %d}%s\n",
                mots[i], res.frechet_lb, res.mot_lb, res.sos_lb, res.bs_price,
                res.sos_ub, res.mot_ub, res.frechet_ub, res.tightening_ratio,
                res.certified, (i + 1 < 2) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* 2. Actuary: DRO Risk + Cantelli Ruin */
    static const char *risks[3] = {
        "danish_fire_heavy_tail.json", "credit_portfolio_5d.json", "copula_obstruction_2d.json"
    };
    fprintf(fp, "  \"actuary\": [\n");
    for (int i = 0; i < 3; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/actuary/%s", dir, risks[i]);
        econ_risk_table_t tbl;
        econ_dro_res_t rd;
        econ_ruin_res_t rr;
        if (econ_parse_risk_table(pbuf, &tbl) != 0 || econ_risk_dro(&tbl, pbuf, &rd, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/act_%s.econcert.json", cert_dir,
                 (i == 0) ? "danish_dro" : ((i == 1) ? "credit_dro" : "copula_dro"));
        econ_cert_write_json(cbuf, rec);
        if (econ_ruin_bound(&tbl, 0.005, pbuf, &rr, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/act_%s_ruin.econcert.json", cert_dir,
                 (i == 0) ? "danish" : ((i == 1) ? "credit" : "copula"));
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"n_assets\": %d, \"gauss_var\": %.6f, \"gauss_cvar\": %.6f, "
                    "\"ra_var_ub\": %.6f, \"comon_cvar_ub\": %.6f, \"mom_dro_cvar_ub\": %.6f, "
                    "\"amp_copula\": %.6f, \"amp_moment\": %.6f, \"gauss_ruin\": %.8e, "
                    "\"cantelli_ruin_ub\": %.8e, \"min_cap_gauss\": %.6f, \"min_cap_cantelli\": %.6f}%s\n",
                risks[i], rd.n_assets, rd.gauss_var, rd.gauss_cvar, rd.ra_var_ub,
                rd.comonotonic_cvar_ub, rd.moment_dro_cvar_ub, rd.amp_copula_vs_gauss,
                rd.amp_moment_vs_gauss, rr.gauss_ruin_prob, rr.cantelli_ruin_ub,
                rr.min_capital_gauss_995, rr.min_capital_cantelli_995, (i + 1 < 3) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* 3. Clearing Networks */
    static const char *nets[3] = {
        "ring_network_6.json", "ecb_core_periphery_12.json", "stress_cascade_24.json"
    };
    fprintf(fp, "  \"clearing\": [\n");
    for (int i = 0; i < 3; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/clearing/%s", dir, nets[i]);
        econ_clearing_net_t net;
        econ_clearing_res_t res;
        if (econ_parse_clearing_net(pbuf, &net) != 0 ||
            econ_clear_net(&net, -1.0, 1, pbuf, &res, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/clr_%s.econcert.json", cert_dir,
                 (i == 0) ? "ring6" : ((i == 1) ? "ecb12" : "stress24"));
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"n_banks\": %d, \"total_obligations\": %.6f, "
                    "\"paid_upper\": %.6f, \"paid_lower\": %.6f, \"multi_eq_gap\": %.6f, "
                    "\"defaults_upper\": %d, \"defaults_lower\": %d, \"min_bailout\": %.6f, "
                    "\"adv_shortfall\": %.6f, \"adv_amp\": %.6f}%s\n",
                nets[i], res.n_banks, res.total_obligations, res.total_paid_upper,
                res.total_paid_lower, res.multi_eq_gap, res.defaults_upper, res.defaults_lower,
                res.min_bailout_total, res.adv_shock_shortfall, res.adv_shock_amp,
                (i + 1 < 3) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* 4. Mechanisms: VCG + MS + Fisher */
    static const char *aucs[2] = {"spectrum_comb_auction.json", "ele_lmp_dispatch_auction.json"};
    fprintf(fp, "  \"vcg\": [\n");
    for (int i = 0; i < 2; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/mech/%s", dir, aucs[i]);
        econ_auction_t auc;
        econ_vcg_res_t res;
        if (econ_parse_auction(pbuf, &auc) != 0 || econ_mech_verify(&auc, pbuf, &res, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/mech_%s.econcert.json", cert_dir,
                 (i == 0) ? "spectrum_vcg" : "ele_lmp_vcg");
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"n_agents\": %d, \"n_outcomes\": %d, "
                    "\"total_welfare\": %.6f, \"vcg_revenue\": %.6f, \"myerson_rev\": %.6f, "
                    "\"dsic_ok\": %d, \"ir_ok\": %d}%s\n",
                aucs[i], res.n_agents, res.n_outcomes, res.total_welfare, res.vcg_revenue,
                res.myerson_reserve_rev, res.dsic_verified, res.ir_verified, (i + 1 < 2) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    econ_ms_res_t ms6;
    econ_bilateral_ms(6, 1, NULL, &ms6, rec);
    snprintf(cbuf, sizeof(cbuf), "%s/mech_ms_k6.econcert.json", cert_dir);
    econ_cert_write_json(cbuf, rec);
    fprintf(fp, "  \"ms\": {\"K\": %d, \"efficient_welfare\": %.6f, \"min_rent\": %.6f, "
                "\"max_surplus\": %.6f, \"norm_ratio\": %.6f, \"formula\": %.6f, "
                "\"second_best_eff_pct\": %.6f},\n",
            ms6.K, ms6.efficient_welfare, ms6.min_rent_required, ms6.max_budget_surplus,
            ms6.norm_surplus_ratio, ms6.theoretical_formula, ms6.second_best_eff_pct);

    snprintf(pbuf, sizeof(pbuf), "%s/mech/fisher_4agent_3good.json", dir);
    econ_fisher_mkt_t fm;
    econ_fisher_res_t rf;
    if (econ_parse_fisher(pbuf, &fm) != 0 || econ_fisher_eq(&fm, pbuf, &rf, rec) != 0) {
        fclose(fp); free(rec); return -1;
    }
    snprintf(cbuf, sizeof(cbuf), "%s/mech_fisher4.econcert.json", cert_dir);
    econ_cert_write_json(cbuf, rec);
    fprintf(fp, "  \"fisher\": {\"name\": \"fisher_4agent_3good.json\", \"n_agents\": %d, \"n_goods\": %d, "
                "\"max_clearing_err\": %.8e, \"walras_residual\": %.8e, \"max_kkt_gap\": %.8e, "
                "\"eg_welfare\": %.6f, \"certified\": %d},\n",
            rf.n_agents, rf.n_goods, rf.max_clearing_err, rf.walras_residual, rf.max_kkt_gap,
            rf.social_welfare_eg, rf.certified);

    /* 5. Pillar 5: Principal-Agent Convexity & Clawback */
    static const char *ags[2] = {"fund_2and20_raw.json", "fund_2and20_clawback.json"};
    fprintf(fp, "  \"agency\": [\n");
    for (int i = 0; i < 2; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/agency/%s", dir, ags[i]);
        econ_agency_spec_t sp; econ_agency_res_t ar;
        if (econ_parse_agency_spec(pbuf, &sp) != 0 || econ_agency_audit(&sp, -1.0, pbuf, &ar, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/ag_%s.econcert.json", cert_dir, (i == 0) ? "raw" : "clawback");
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"alpha\": %.6f, \"beta\": %.6f, \"ic_margin\": %.6f, "
                    "\"ic_satisfied\": %d, \"beta_star\": %.6f, \"cantelli_safe\": %.8e, "
                    "\"cantelli_risk\": %.8e, \"amp_ratio\": %.6f}%s\n",
                ags[i], ar.alpha, ar.beta, ar.ic_margin, ar.ic_satisfied, ar.beta_star,
                ar.cantelli_ruin_safe, ar.cantelli_ruin_risk, ar.cantelli_amp_ratio, (i + 1 < 2) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* 6. Pillar 6: Adverse Selection & Platform Take-Rate */
    static const char *advs[2] = {"platform_marketplace.json", "insurance_death_spiral.json"};
    fprintf(fp, "  \"adverse\": [\n");
    for (int i = 0; i < 2; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/adverse/%s", dir, advs[i]);
        econ_adverse_spec_t sp; econ_adverse_res_t av;
        if (econ_parse_adverse_spec(pbuf, &sp) != 0 || econ_adverse_audit(&sp, -1.0, pbuf, &av, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/adv_%s.econcert.json", cert_dir, (i == 0) ? "platform" : "spiral");
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"n_types\": %d, \"k_eq\": %d, \"take_rate\": %.6f, "
                    "\"critical_r_star\": %.6f, \"safety_margin_r\": %.6f, \"revenue\": %.6f, "
                    "\"screening_valid\": %d, \"screened_r_star\": %.6f}%s\n",
                advs[i], av.n_types, av.k_eq, av.take_rate, av.critical_r_star, av.safety_margin_r,
                av.platform_revenue, av.screening_valid, av.screened_r_star, (i + 1 < 2) ? "," : "");
    }
    fprintf(fp, "  ],\n");

    /* 7. Pillar 7: Margin Cascade Paradox & Supply Chain Horizon */
    snprintf(pbuf, sizeof(pbuf), "%s/margin/exchange_perp_8acct.json", dir);
    econ_margin_mkt_t mkt7; econ_margin_res_t mr7;
    if (econ_parse_margin_market(pbuf, &mkt7) != 0 || econ_margin_audit(&mkt7, -1.0, -1.0, pbuf, &mr7, rec) != 0) {
        fclose(fp); free(rec); return -1;
    }
    snprintf(cbuf, sizeof(cbuf), "%s/mgn_perp8.econcert.json", cert_dir);
    econ_cert_write_json(cbuf, rec);
    fprintf(fp, "  \"margin\": {\"name\": \"exchange_perp_8acct.json\", \"theta_mm\": %.6f, \"P_eq\": %.6f, "
                "\"bad_debt\": %.6f, \"liq_count\": %d, \"macro_safety_margin\": %.6f, \"theta_opt\": %.6f, "
                "\"paradox_detected\": %d},\n",
            mr7.theta_mm, mr7.P_eq, mr7.bad_debt, mr7.liquidated_count,
            mr7.macro_safety_margin, mr7.theta_opt, mr7.paradox_detected);

    snprintf(pbuf, sizeof(pbuf), "%s/margin/supply_chain_tier3_10firm.json", dir);
    econ_supply_chain_t sc7; econ_supply_res_t sr7;
    if (econ_parse_supply_chain(pbuf, &sc7) != 0 || econ_supply_chain_audit(&sc7, -1.0, 1, pbuf, &sr7, rec) != 0) {
        fclose(fp); free(rec); return -1;
    }
    snprintf(cbuf, sizeof(cbuf), "%s/sup_tier3.econcert.json", cert_dir);
    econ_cert_write_json(cbuf, rec);
    fprintf(fp, "  \"supply\": {\"name\": \"supply_chain_tier3_10firm.json\", \"tau\": %.6f, \"total_payables\": %.6f, "
                "\"core_wc_gain\": %.6f, \"horizon_margin\": %.6f, \"searu_shortfall\": %.6f, "
                "\"systemic_safety_margin\": %.6f},\n",
            sr7.tau_horizon, sr7.total_payables, sr7.core_wc_apparent_gain, sr7.shock_horizon_margin,
            sr7.searu_shortfall, sr7.systemic_safety_margin);

    /* 8. Pillar 8: Unified 3D Institutional DRC/LVS Audits (4 pairs Raw vs Repaired) */
    static const char *insts[8] = {
        "inst_fund_kpi_raw.json", "inst_fund_kpi_repaired.json",
        "inst_platform_raw.json", "inst_platform_repaired.json",
        "inst_exchange_margin_raw.json", "inst_exchange_margin_repaired.json",
        "inst_supply_chain_raw.json", "inst_supply_chain_repaired.json"
    };
    static const char *inst_tags[8] = {
        "fund_raw", "fund_rep", "plat_raw", "plat_rep",
        "exch_raw", "exch_rep", "supp_raw", "supp_rep"
    };
    fprintf(fp, "  \"inst\": [\n");
    for (int i = 0; i < 8; ++i) {
        snprintf(pbuf, sizeof(pbuf), "%s/inst/%s", dir, insts[i]);
        econ_inst_spec_t ispec; econ_inst_res_t ires;
        if (econ_parse_inst_spec(pbuf, &ispec) != 0 || econ_audit_institution(&ispec, pbuf, &ires, rec) != 0) {
            fclose(fp); free(rec); return -1;
        }
        snprintf(cbuf, sizeof(cbuf), "%s/inst_%s.econcert.json", cert_dir, inst_tags[i]);
        econ_cert_write_json(cbuf, rec);
        fprintf(fp, "    {\"name\": \"%s\", \"type\": \"%s\", \"m_inc\": %.2f, \"m_dro\": %.2f, "
                    "\"m_sys\": %.2f, \"master\": %.2f, \"certified\": %d, \"verdict\": \"%s\", "
                    "\"weakest\": \"%s\", \"repair_cost\": %.2f}%s\n",
                insts[i], ires.institution_type, ires.m_inc_bps, ires.m_dro_bps, ires.m_sys_bps,
                ires.master_margin_bps, ires.certified, ires.verdict, ires.weakest_dim,
                ires.min_repair_cost, (i + 1 < 8) ? "," : "");
    }
    fprintf(fp, "  ]\n}\n");

    fclose(fp);
    free(rec);
    printf("  [BENCH] Verified 8-Pillar ECON v2.0.0 Suite (Fin + Actuary + Clearing + Mech + Agency + Adverse + Margin + Inst) -> %s\n", out_json);
    return 0;
}

static const char *wire_pillar_name(uint32_t id) {
    if (id == ECON_WIRE_PILLAR_INST) return "inst";
    if (id == ECON_WIRE_PILLAR_FIN) return "fin";
    if (id == ECON_WIRE_PILLAR_ACTUARY) return "actuary";
    if (id == ECON_WIRE_PILLAR_CLEARING) return "clearing";
    if (id == ECON_WIRE_PILLAR_MECH) return "mech";
    if (id == ECON_WIRE_PILLAR_AGENCY) return "agency";
    if (id == ECON_WIRE_PILLAR_ADVERSE) return "adverse";
    if (id == ECON_WIRE_PILLAR_MARGIN) return "margin";
    return "unknown";
}

static const char *wire_kind_name(uint32_t id) {
    if (id == ECON_WIRE_KIND_INST) return "inst";
    if (id == ECON_WIRE_KIND_ARB_SCAN) return "arb_scan";
    if (id == ECON_WIRE_KIND_MOT_SOS) return "mot_sos";
    if (id == ECON_WIRE_KIND_RISK_DRO) return "risk_dro";
    if (id == ECON_WIRE_KIND_RUIN_BOUND) return "ruin_bound";
    if (id == ECON_WIRE_KIND_CLEARING) return "clearing";
    if (id == ECON_WIRE_KIND_VCG) return "vcg";
    if (id == ECON_WIRE_KIND_MS_DEFICIT) return "ms_deficit";
    if (id == ECON_WIRE_KIND_FISHER) return "fisher";
    if (id == ECON_WIRE_KIND_AGENCY) return "agency";
    if (id == ECON_WIRE_KIND_ADVERSE) return "adverse";
    if (id == ECON_WIRE_KIND_MARGIN) return "margin";
    if (id == ECON_WIRE_KIND_SUPPLY) return "supply";
    return "unknown";
}

static const char *wire_status_name(uint32_t id) {
    if (id == ECON_WIRE_STATUS_CERTIFIED) return "CERTIFIED";
    if (id == ECON_WIRE_STATUS_ARBITRAGE) return "ARBITRAGE";
    if (id == ECON_WIRE_STATUS_OBSTRUCTION) return "OBSTRUCTION";
    return "VETOED";
}

static const char *wire_weak_name(uint32_t id) {
    if (id == ECON_WIRE_WEAK_INC) return "INC";
    if (id == ECON_WIRE_WEAK_DRO) return "DRO";
    if (id == ECON_WIRE_WEAK_SYS) return "SYS";
    return "BALANCED";
}

static void parse_common_flags(int argc, char **argv, int start_idx,
                               const char **json_out, const char **cert_out,
                               const char **lean_out, const char **mod_name) {
    for (int i = start_idx; i < argc; ++i) {
        if (strcmp(argv[i], "--json") == 0 && i + 1 < argc) *json_out = argv[++i];
        else if (strcmp(argv[i], "--cert") == 0 && i + 1 < argc) *cert_out = argv[++i];
        else if (strcmp(argv[i], "--emit-lean") == 0 && i + 1 < argc) *lean_out = argv[++i];
        else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) *mod_name = argv[++i];
    }
}

static char *read_json_file_cli(const char *path) {
    if (!path) return NULL;
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) { fclose(fp); return NULL; }
    long sz = ftell(fp);
    if (sz <= 0 || sz > 2L * 1024L * 1024L) { fclose(fp); return NULL; }
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1U);
    if (!buf) { fclose(fp); return NULL; }
    size_t nr = fread(buf, 1U, (size_t)sz, fp);
    fclose(fp);
    buf[nr] = '\0';
    return buf;
}

static const char *find_json_key_cli(const char *json, const char *key) {
    if (!json || !key) return NULL;
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return NULL;
    p += strlen(pat);
    while (*p != '\0' && isspace((unsigned char)*p)) ++p;
    if (*p != ':') return NULL;
    ++p;
    while (*p != '\0' && isspace((unsigned char)*p)) ++p;
    return p;
}

static int parse_i64_array_cli(const char *json, const char *key,
                               int64_t *out, uint32_t max_elems, uint32_t *out_count) {
    const char *v = find_json_key_cli(json, key);
    if (!v || *v != '[' || !out || !out_count) return -1;
    ++v;
    uint32_t cnt = 0U;
    while (*v != '\0') {
        while (*v != '\0' && (isspace((unsigned char)*v) || *v == ',')) ++v;
        if (*v == ']') {
            *out_count = cnt;
            return 0;
        }
        if (cnt >= max_elems) return -1;
        char *ep = NULL;
        long long val = strtoll(v, &ep, 10);
        if (ep == v) return -1;
        out[cnt++] = (int64_t)val;
        v = ep;
    }
    return -1;
}

static int parse_xol_req_cli(const char *path, econ_r0_xol_req_t *req) {
    if (!path || !req) return -1;
    char *buf = read_json_file_cli(path);
    if (!buf) return -1;
    memset(req, 0, sizeof(*req));
    const char *v = find_json_key_cli(buf, "gross_loss");
    if (!v) { free(buf); return -1; }
    req->gross_loss = (int64_t)strtoll(v, NULL, 10);

    int64_t rets[ECON_R0_MAX_XOL_LAYERS] = {0};
    int64_t lims[ECON_R0_MAX_XOL_LAYERS] = {0};
    uint32_t nr = 0U, nl = 0U;
    if (parse_i64_array_cli(buf, "retentions", rets, ECON_R0_MAX_XOL_LAYERS, &nr) != 0 ||
        parse_i64_array_cli(buf, "limits", lims, ECON_R0_MAX_XOL_LAYERS, &nl) != 0 ||
        nr == 0U || nr != nl) {
        free(buf);
        return -1;
    }
    req->n_layers = nr;
    for (uint32_t i = 0U; i < nr; ++i) {
        req->layers[i].retention = rets[i];
        req->layers[i].limit = lims[i];
    }
    free(buf);
    return 0;
}

static int parse_tvar_req_cli(const char *path, econ_r0_tvar_req_t *req) {
    if (!path || !req) return -1;
    char *buf = read_json_file_cli(path);
    if (!buf) return -1;
    memset(req, 0, sizeof(*req));
    const char *v;
    req->alpha_num = 9900;
    req->alpha_den = 10000;
    if ((v = find_json_key_cli(buf, "alpha_num")) != NULL) req->alpha_num = (int64_t)strtoll(v, NULL, 10);
    if ((v = find_json_key_cli(buf, "alpha_den")) != NULL) req->alpha_den = (int64_t)strtoll(v, NULL, 10);
    if ((v = find_json_key_cli(buf, "capital")) != NULL) req->capital = (int64_t)strtoll(v, NULL, 10);
    uint32_t nl = 0U;
    if (parse_i64_array_cli(buf, "losses", req->losses, ECON_R0_MAX_LOSSES, &nl) != 0 || nl == 0U) {
        free(buf);
        return -1;
    }
    req->n_losses = nl;
    free(buf);
    return 0;
}

static int parse_ibnr_req_buf(const char *buf, econ_r0_ibnr_req_t *req) {
    if (!buf || !req) return -1;
    memset(req, 0, sizeof(*req));
    const char *v;
    if ((v = find_json_key_cli(buf, "n_years")) == NULL) return -1;
    long long ny = strtoll(v, NULL, 10);
    if (ny < 2 || ny > (long long)ECON_IBNR_MAX_YEARS) return -1;
    req->n_years = (uint32_t)ny;
    req->case_included_in_tri = 1U;
    if ((v = find_json_key_cli(buf, "case_included_in_tri")) != NULL) {
        req->case_included_in_tri = (strtoll(v, NULL, 10) != 0) ? 1U : 0U;
    }
    req->require_monotone_ldf = 1U;
    if ((v = find_json_key_cli(buf, "require_monotone_ldf")) != NULL) {
        req->require_monotone_ldf = (strtoll(v, NULL, 10) != 0) ? 1U : 0U;
    }
    req->factor_scale = ECON_IBNR_FACTOR_SCALE;
    if ((v = find_json_key_cli(buf, "factor_scale")) != NULL) req->factor_scale = (int64_t)strtoll(v, NULL, 10);
    req->tail_factor_scaled = req->factor_scale;
    if ((v = find_json_key_cli(buf, "tail_factor_scaled")) != NULL) req->tail_factor_scaled = (int64_t)strtoll(v, NULL, 10);
    req->ldf_min_scaled = req->factor_scale;
    if ((v = find_json_key_cli(buf, "ldf_min_scaled")) != NULL) req->ldf_min_scaled = (int64_t)strtoll(v, NULL, 10);
    req->ldf_max_scaled = req->factor_scale * 5;
    if ((v = find_json_key_cli(buf, "ldf_max_scaled")) != NULL) req->ldf_max_scaled = (int64_t)strtoll(v, NULL, 10);
    if ((v = find_json_key_cli(buf, "ibnr_held")) != NULL) req->ibnr_held = (int64_t)strtoll(v, NULL, 10);

    uint32_t n_tri = 0U, n_paid = 0U, n_case = 0U, n_prem = 0U, n_elr = 0U;
    if (parse_i64_array_cli(buf, "tri", req->tri, ECON_IBNR_MAX_YEARS * ECON_IBNR_MAX_YEARS, &n_tri) != 0 ||
        n_tri != req->n_years * req->n_years) return -1;
    if (parse_i64_array_cli(buf, "paid_to_date", req->paid_to_date, ECON_IBNR_MAX_YEARS, &n_paid) != 0 ||
        n_paid != req->n_years) return -1;
    if (parse_i64_array_cli(buf, "case_reserve", req->case_reserve, ECON_IBNR_MAX_YEARS, &n_case) != 0 ||
        n_case != req->n_years) return -1;
    if (parse_i64_array_cli(buf, "earned_premium", req->earned_premium, ECON_IBNR_MAX_YEARS, &n_prem) != 0 ||
        n_prem != req->n_years) return -1;
    if (parse_i64_array_cli(buf, "elr_scaled", req->elr_scaled, ECON_IBNR_MAX_YEARS, &n_elr) != 0 ||
        n_elr != req->n_years) return -1;
    return 0;
}

static int parse_asl_req_buf(const char *buf, econ_r0_asl_req_t *req) {
    if (!buf || !req) return -1;
    memset(req, 0, sizeof(*req));
    const char *v;
    req->deduct_retained_from_surplus = 1U;
    if ((v = find_json_key_cli(buf, "deduct_retained_from_surplus")) != NULL) {
        req->deduct_retained_from_surplus = (strtoll(v, NULL, 10) != 0) ? 1U : 0U;
    }
    if ((v = find_json_key_cli(buf, "attachment_point")) != NULL) req->attachment_point = (int64_t)strtoll(v, NULL, 10);
    if ((v = find_json_key_cli(buf, "limit")) != NULL) req->limit = (int64_t)strtoll(v, NULL, 10);
    if ((v = find_json_key_cli(buf, "surplus")) != NULL) req->surplus = (int64_t)strtoll(v, NULL, 10);
    if ((v = find_json_key_cli(buf, "required_reserve")) != NULL) req->required_reserve = (int64_t)strtoll(v, NULL, 10);

    uint32_t np = 0U, nd = 0U, ns = 0U;
    if (parse_i64_array_cli(buf, "peril_gross", req->peril_gross, ECON_ASL_MAX_PERILS, &np) != 0 || np == 0U) {
        return -1;
    }
    req->n_perils = np;
    if (find_json_key_cli(buf, "peril_deductible") != NULL) {
        if (parse_i64_array_cli(buf, "peril_deductible", req->peril_deductible, ECON_ASL_MAX_PERILS, &nd) != 0 ||
            nd != np) return -1;
    }
    if (find_json_key_cli(buf, "peril_sublimit") != NULL) {
        if (parse_i64_array_cli(buf, "peril_sublimit", req->peril_sublimit, ECON_ASL_MAX_PERILS, &ns) != 0 ||
            ns != np) return -1;
    }
    return 0;
}

static void write_ibnr_json_cli(FILE *fp, const econ_r0_ibnr_res_t *r) {
    fprintf(fp, "{\"n_years\": %u, \"link_ratios_monotone\": %u, \"link_ratios_bounded\": %u, "
                "\"link_ratio_ok\": %u, \"reserve_adequate\": %u, \"prudent_envelope_ok\": %u, "
                "\"ibnr_gate_ok\": %u, \"vetoed\": %u, \"total_paid\": %" PRId64 ", "
                "\"total_case\": %" PRId64 ", \"total_reported\": %" PRId64 ", \"ibnr_held\": %" PRId64 ", "
                "\"total_carried\": %" PRId64 ", \"ult_cl_lo\": %" PRId64 ", \"ult_cl_hi\": %" PRId64 ", "
                "\"ult_bf_lo\": %" PRId64 ", \"ult_bf_hi\": %" PRId64 ", \"envelope_ult_lo\": %" PRId64 ", "
                "\"envelope_ult_hi\": %" PRId64 ", \"required_ibnr_lb\": %" PRId64 ", "
                "\"required_ibnr_ub\": %" PRId64 ", \"reserve_margin_lb\": %" PRId64 ", "
                "\"reserve_margin_ub\": %" PRId64 ", \"ldf_floor\": [",
            r->n_years, r->link_ratios_monotone, r->link_ratios_bounded, r->link_ratio_ok,
            r->reserve_adequate, r->prudent_envelope_ok, r->ibnr_gate_ok, r->vetoed,
            r->total_paid, r->total_case, r->total_reported, r->ibnr_held, r->total_carried,
            r->ult_cl_lo, r->ult_cl_hi, r->ult_bf_lo, r->ult_bf_hi, r->envelope_ult_lo,
            r->envelope_ult_hi, r->required_ibnr_lb, r->required_ibnr_ub,
            r->reserve_margin_lb, r->reserve_margin_ub);
    for (uint32_t j = 0U; j + 1U < r->n_years; ++j) {
        fprintf(fp, "%" PRId64 "%s", r->ldf_floor[j], (j + 2U < r->n_years) ? ", " : "");
    }
    fprintf(fp, "], \"ldf_ceil\": [");
    for (uint32_t j = 0U; j + 1U < r->n_years; ++j) {
        fprintf(fp, "%" PRId64 "%s", r->ldf_ceil[j], (j + 2U < r->n_years) ? ", " : "");
    }
    fprintf(fp, "], \"cdf_lo\": [");
    for (uint32_t j = 0U; j < r->n_years; ++j) {
        fprintf(fp, "%" PRId64 "%s", r->cdf_lo[j], (j + 1U < r->n_years) ? ", " : "");
    }
    fprintf(fp, "], \"cdf_hi\": [");
    for (uint32_t j = 0U; j < r->n_years; ++j) {
        fprintf(fp, "%" PRId64 "%s", r->cdf_hi[j], (j + 1U < r->n_years) ? ", " : "");
    }
    fprintf(fp, "]}");
}

static void write_asl_json_cli(FILE *fp, const econ_r0_asl_res_t *a) {
    fprintf(fp, "{\"n_perils\": %u, \"conservation_ok\": %u, \"bounds_ok\": %u, "
                "\"treaty_exhausted\": %u, \"within_attachment\": %u, \"surplus_adequate\": %u, "
                "\"asl_gate_ok\": %u, \"vetoed\": %u, \"gross_agg_loss\": %" PRId64 ", "
                "\"subject_agg_loss\": %" PRId64 ", \"primary_peril_retained\": %" PRId64 ", "
                "\"treaty_primary_ret\": %" PRId64 ", \"ceded_agg_loss\": %" PRId64 ", "
                "\"spillover_agg_loss\": %" PRId64 ", \"total_retained_loss\": %" PRId64 ", "
                "\"effective_surplus\": %" PRId64 ", \"required_reserve\": %" PRId64 ", "
                "\"surplus_margin\": %" PRId64 "}",
            a->n_perils, a->conservation_ok, a->bounds_ok, a->treaty_exhausted,
            a->within_attachment, a->surplus_adequate, a->asl_gate_ok, a->vetoed,
            a->gross_agg_loss, a->subject_agg_loss, a->primary_peril_retained,
            a->treaty_primary_ret, a->ceded_agg_loss, a->spillover_agg_loss,
            a->total_retained_loss, a->effective_surplus, a->required_reserve, a->surplus_margin);
}

int main(int argc, char **argv) {
    if (argc < 2) { print_usage(); return 1; }
    if (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0 ||
        strcmp(argv[1], "help") == 0) {
        print_usage();
        return 0;
    }
    if (strcmp(argv[1], "--version") == 0) {
        printf("ECON %s\n", ECON_VERSION_STRING);
        return 0;
    }
    if (strcmp(argv[1], "selftest") == 0) return run_selftest();

    if (strcmp(argv[1], "cert-verify") == 0 && argc >= 3) {
        int verify_hash = 1;
        for (int i = 3; i < argc; ++i) {
            if (strcmp(argv[i], "--no-hash") == 0) verify_hash = 0;
        }
        int rc = econ_cert_verify_file(argv[2], verify_hash);
        printf("[CERT-VERIFY] %s -> %s\n", argv[2], (rc == 0) ? "PASS" : "FAIL");
        return (rc == 0) ? 0 : 1;
    }

    if (strcmp(argv[1], "bench") == 0) {
        const char *dir = "benchmarks", *out = "build/econ_bench.json", *cdir = "build/certs";
        for (int i = 2; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--dir") == 0) dir = argv[++i];
            else if (strcmp(argv[i], "--out") == 0) out = argv[++i];
            else if (strcmp(argv[i], "--cert-dir") == 0) cdir = argv[++i];
        }
        return (run_bench_suite(dir, out, cdir) == 0) ? 0 : 1;
    }

    if (strcmp(argv[1], "pack-wire") == 0) {
        if (argc < 4) {
            fprintf(stderr, "Usage: econ_cli pack-wire <inst.json|cert.econcert.json> <out.ecn2>\n");
            return 1;
        }
        econ_cert_record_t *wrec = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
        if (!wrec) return 1;
        int loaded = 0;
        if (econ_cert_load_json(argv[2], wrec) == 0) {
            if (econ_cert_verify_file(argv[2], 0) != 0) {
                fprintf(stderr, "Certificate verification failed before pack-wire: %s\n", argv[2]);
                free(wrec);
                return 1;
            }
            loaded = 1;
        } else {
            econ_inst_spec_t sp;
            econ_inst_res_t ires;
            if (econ_parse_inst_spec(argv[2], &sp) == 0 &&
                econ_audit_institution(&sp, argv[2], &ires, wrec) == 0) {
                loaded = 1;
            }
        }
        if (!loaded) {
            fprintf(stderr, "Failed to load certificate or inst spec: %s\n", argv[2]);
            free(wrec);
            return 1;
        }
        econ_wire_cert_t wire;
        uint8_t wbuf[ECON_WIRE_MAX_BYTES];
        size_t wlen = 0U;
        if (econ_cert_to_wire(wrec, &wire) != 0 ||
            econ_wire_encode_cert(&wire, wbuf, sizeof(wbuf), &wlen) != 0) {
            fprintf(stderr, "Failed to encode ECN2 wire payload\n");
            free(wrec);
            return 1;
        }
        FILE *fb = fopen(argv[3], "wb");
        if (!fb) {
            fprintf(stderr, "Cannot open output binary: %s\n", argv[3]);
            free(wrec);
            return 1;
        }
        size_t wr = fwrite(wbuf, 1U, wlen, fb);
        fclose(fb);
        free(wrec);
        if (wr != wlen) return 1;
        char hex[65];
        econ_wire_digest32_to_hex(wire.sha256_digest, hex);
        printf("[PACK-WIRE] %s -> %s (pillar=%s kind=%s status=%s M=(%" PRId64 ",%" PRId64 ",%" PRId64 ") M*=%" PRId64 " bytes=%zu sha256=%s tag=0x%016" PRIx64 ") OK\n",
               argv[2], argv[3], wire_pillar_name(wire.pillar_id), wire_kind_name(wire.kind_id),
               wire_status_name(wire.status_code), wire.m_inc, wire.m_dro, wire.m_sys,
               wire.m_star, wlen, hex, (uint64_t)wire.tag);
        return 0;
    }

    if (strcmp(argv[1], "unpack-wire") == 0) {
        if (argc < 3) {
            fprintf(stderr, "Usage: econ_cli unpack-wire <in.ecn2> [--json f]\n");
            return 1;
        }
        const char *ujson = NULL;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--json") == 0) ujson = argv[++i];
        }
        FILE *fb = fopen(argv[2], "rb");
        if (!fb) {
            fprintf(stderr, "Cannot open input wire binary: %s\n", argv[2]);
            return 1;
        }
        uint8_t wbuf[ECON_WIRE_MAX_BYTES + 16U];
        size_t rd = fread(wbuf, 1U, sizeof(wbuf), fb);
        int ferr = ferror(fb);
        fclose(fb);
        if (ferr != 0 || rd < (size_t)ECON_WIRE_MIN_BYTES || rd > (size_t)ECON_WIRE_MAX_BYTES) {
            fprintf(stderr, "Invalid ECN2 wire size: %zu\n", rd);
            return 1;
        }
        econ_wire_cert_t wire;
        if (econ_wire_decode_cert(wbuf, rd, &wire) != 0) {
            fprintf(stderr, "ECN2 wire decode/validation failed\n");
            return 1;
        }
        char hex[65];
        econ_wire_digest32_to_hex(wire.sha256_digest, hex);
        printf("[UNPACK-WIRE] %s -> pillar=%s kind=%s status=%s weak=%s M=(%" PRId64 ",%" PRId64 ",%" PRId64 ") M*=%" PRId64 " target=%" PRId64 " repair=%" PRId64 " metrics=[%" PRId64 ",%" PRId64 ",%" PRId64 ",%" PRId64 "] sha256=%s bytes=%zu tag=0x%016" PRIx64 " OK\n",
               argv[2], wire_pillar_name(wire.pillar_id), wire_kind_name(wire.kind_id),
               wire_status_name(wire.status_code), wire_weak_name(wire.weakest_dim),
               wire.m_inc, wire.m_dro, wire.m_sys, wire.m_star,
               wire.target_bps, wire.repair_cost,
               wire.pillar_metrics[0], wire.pillar_metrics[1],
               wire.pillar_metrics[2], wire.pillar_metrics[3],
               hex, rd, (uint64_t)wire.tag);
        if (ujson) {
            FILE *fp = fopen(ujson, "wb");
            if (!fp) return 1;
            fprintf(fp,
                    "{\"format\": \"ecn2.v1\", \"pillar\": \"%s\", \"kind\": \"%s\", "
                    "\"status\": \"%s\", \"weakest\": \"%s\", \"flags\": %u, \"scale\": %" PRId64 ", "
                    "\"m_inc\": %" PRId64 ", \"m_dro\": %" PRId64 ", \"m_sys\": %" PRId64 ", "
                    "\"m_star\": %" PRId64 ", \"target_bps\": %" PRId64 ", \"repair_cost\": %" PRId64 ", "
                    "\"pillar_metrics\": [%" PRId64 ", %" PRId64 ", %" PRId64 ", %" PRId64 "], "
                    "\"sha256\": \"%s\", \"wire_bytes\": %zu, \"tag_hex\": \"0x%016" PRIx64 "\"}\n",
                    wire_pillar_name(wire.pillar_id), wire_kind_name(wire.kind_id),
                    wire_status_name(wire.status_code), wire_weak_name(wire.weakest_dim),
                    wire.flags, wire.scale,
                    wire.m_inc, wire.m_dro, wire.m_sys, wire.m_star,
                    wire.target_bps, wire.repair_cost,
                    wire.pillar_metrics[0], wire.pillar_metrics[1],
                    wire.pillar_metrics[2], wire.pillar_metrics[3],
                    hex, rd, (uint64_t)wire.tag);
            fclose(fp);
        }
        return 0;
    }

    const char *json_out = NULL, *cert_out = NULL, *lean_out = NULL, *mod_name = "CertEcon";
    econ_cert_record_t *rec = (econ_cert_record_t *)calloc(1, sizeof(econ_cert_record_t));
    if (!rec) return 1;
    int rc = 1;

    if (strcmp(argv[1], "arb-scan") == 0 && argc >= 3) {
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_chain_t ch; econ_arb_res_t res;
        if (econ_parse_option_chain(argv[2], &ch) == 0 && econ_arb_scan(&ch, argv[2], &res, rec) == 0) {
            printf("[ARB-SCAN] %s -> strikes=%d arb=%d mode=%d edge=%.4f sniper(flags=%d, fp=%d, fn=%d)\n",
                   argv[2], res.n_strikes, res.arb_found, res.best_mode, res.best_edge,
                   res.sniper_flags, res.sniper_false_pos, res.sniper_false_neg);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_strikes\": %d, \"arb_found\": %d, \"best_mode\": %d, \"best_edge\": %.8f, "
                                "\"best_k1\": %.4f, \"best_k2\": %.4f, \"best_k3\": %.4f, "
                                "\"sniper_flags\": %d, \"sniper_false_pos\": %d, \"sniper_false_neg\": %d, "
                                "\"econ_conv_count\": %d, \"econ_rev_count\": %d, "
                                "\"econ_vertical_count\": %d, \"econ_butterfly_count\": %d}\n",
                            res.n_strikes, res.arb_found, res.best_mode, res.best_edge,
                            res.best_k1, res.best_k2, res.best_k3,
                            res.sniper_flags, res.sniper_false_pos, res.sniper_false_neg,
                            res.econ_conv_count, res.econ_rev_count,
                            res.econ_vertical_count, res.econ_butterfly_count);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "mot-bound") == 0 && argc >= 3) {
        econ_payoff_t pk = ECON_PAYOFF_FWD_START;
        double param = 1.0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--payoff") == 0) {
                const char *ps = argv[++i];
                if (strcmp(ps, "var_swap") == 0) pk = ECON_PAYOFF_VAR_SWAP;
                else if (strcmp(ps, "lookback") == 0) pk = ECON_PAYOFF_LOOKBACK;
                else pk = ECON_PAYOFF_FWD_START;
            } else if (strcmp(argv[i], "--param") == 0) {
                param = strtod(argv[++i], NULL);
            }
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_mot_market_t mkt; econ_mot_res_t res;
        if (econ_parse_mot_market(argv[2], &mkt) == 0 && econ_mot_bound(&mkt, pk, param, argv[2], &res, rec) == 0) {
            printf("[MOT-BOUND] %s -> Frechet=[%.4f, %.4f] MOT=[%.4f, %.4f] SOS=[%.4f, %.4f] BS=%.4f ratio=%.4f\n",
                   argv[2], res.frechet_lb, res.frechet_ub, res.mot_lb, res.mot_ub,
                   res.sos_lb, res.sos_ub, res.bs_price, res.tightening_ratio);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"frechet_lb\": %.8f, \"mot_lb\": %.8f, \"sos_lb\": %.8f, "
                                "\"bs_price\": %.8f, \"sos_ub\": %.8f, \"mot_ub\": %.8f, "
                                "\"frechet_ub\": %.8f, \"tightening_ratio\": %.8f, \"certified\": %d}\n",
                            res.frechet_lb, res.mot_lb, res.sos_lb, res.bs_price,
                            res.sos_ub, res.mot_ub, res.frechet_ub, res.tightening_ratio, res.certified);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "risk-dro") == 0 && argc >= 3) {
        double alpha_ov = -1.0;
        for (int i = 3; i + 1 < argc; ++i) if (strcmp(argv[i], "--alpha") == 0) alpha_ov = strtod(argv[++i], NULL);
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_risk_table_t tbl; econ_dro_res_t res;
        if (econ_parse_risk_table(argv[2], &tbl) == 0) {
            if (alpha_ov > 0.5 && alpha_ov < 1.0) tbl.alpha = alpha_ov;
            if (econ_risk_dro(&tbl, argv[2], &res, rec) == 0) {
                printf("[RISK-DRO] %s -> GaussCVaR=%.4f ComonCVaR=%.4f MomDRO=%.4f (amp=%.2fx/%.2fx)\n",
                       argv[2], res.gauss_cvar, res.comonotonic_cvar_ub, res.moment_dro_cvar_ub,
                       res.amp_copula_vs_gauss, res.amp_moment_vs_gauss);
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        fprintf(fp, "{\"n_assets\": %d, \"alpha\": %.6f, \"gauss_var\": %.8f, "
                                    "\"gauss_cvar\": %.8f, \"ra_var_ub\": %.8f, "
                                    "\"comonotonic_cvar_ub\": %.8f, \"moment_dro_cvar_ub\": %.8f, "
                                    "\"amp_copula_vs_gauss\": %.8f, \"amp_moment_vs_gauss\": %.8f, "
                                    "\"corr_psd_ok\": %d}\n",
                                res.n_assets, res.alpha, res.gauss_var, res.gauss_cvar,
                                res.ra_var_ub, res.comonotonic_cvar_ub, res.moment_dro_cvar_ub,
                                res.amp_copula_vs_gauss, res.amp_moment_vs_gauss, res.corr_psd_ok);
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
    } else if (strcmp(argv[1], "ruin-bound") == 0 && argc >= 3) {
        double tr = 0.005;
        for (int i = 3; i + 1 < argc; ++i) if (strcmp(argv[i], "--target-ruin") == 0) tr = strtod(argv[++i], NULL);
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_risk_table_t tbl; econ_ruin_res_t res;
        if (econ_parse_risk_table(argv[2], &tbl) == 0 && econ_ruin_bound(&tbl, tr, argv[2], &res, rec) == 0) {
            printf("[RUIN-BOUND] %s -> p_gauss=%.4e p_cantelli_ub=%.4e (ratio=%.1fx, u*_995: %.2f vs %.2f)\n",
                   argv[2], res.gauss_ruin_prob, res.cantelli_ruin_ub, res.ruin_ratio_ub_over_gauss,
                   res.min_capital_gauss_995, res.min_capital_cantelli_995);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"mu_loss\": %.8f, \"sigma_loss\": %.8f, \"threshold_u\": %.8f, "
                                "\"gauss_ruin_prob\": %.10e, \"cantelli_ruin_ub\": %.10e, "
                                "\"ruin_ratio\": %.8f, \"min_capital_gauss\": %.8f, "
                                "\"min_capital_cantelli\": %.8f}\n",
                            res.mu_loss, res.sigma_loss, res.threshold_u, res.gauss_ruin_prob,
                            res.cantelli_ruin_ub, res.ruin_ratio_ub_over_gauss,
                            res.min_capital_gauss_995, res.min_capital_cantelli_995);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "clear-net") == 0 && argc >= 3) {
        double af = -1.0;
        int searu = 0;
        for (int i = 3; i < argc; ++i) {
            if (strcmp(argv[i], "--alpha-fire") == 0 && i + 1 < argc) af = strtod(argv[++i], NULL);
            else if (strcmp(argv[i], "--searu") == 0) searu = 1;
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_clearing_net_t net; econ_clearing_res_t res;
        if (econ_parse_clearing_net(argv[2], &net) == 0 &&
            econ_clear_net(&net, af, searu, argv[2], &res, rec) == 0) {
            printf("[CLEAR-NET] %s -> banks=%d p_up=%.2f p_lo=%.2f gap=%.2f def=(%d,%d) z*=%.2f adv=%.2f\n",
                   argv[2], res.n_banks, res.total_paid_upper, res.total_paid_lower, res.multi_eq_gap,
                   res.defaults_upper, res.defaults_lower, res.min_bailout_total, res.adv_shock_shortfall);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_banks\": %d, \"total_obligations\": %.8f, \"paid_upper\": %.8f, "
                                "\"paid_lower\": %.8f, \"multi_eq_gap\": %.8f, \"defaults_upper\": %d, "
                                "\"defaults_lower\": %d, \"cascade_rounds\": %d, \"systemic_shortfall\": %.8f, "
                                "\"min_bailout_total\": %.8f, \"adv_shock_shortfall\": %.8f, "
                                "\"adv_shock_amp\": %.8f}\n",
                            res.n_banks, res.total_obligations, res.total_paid_upper, res.total_paid_lower,
                            res.multi_eq_gap, res.defaults_upper, res.defaults_lower, res.cascade_rounds,
                            res.systemic_shortfall, res.min_bailout_total, res.adv_shock_shortfall,
                            res.adv_shock_amp);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "mech-verify") == 0 && argc >= 3) {
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_auction_t auc; econ_vcg_res_t res;
        if (econ_parse_auction(argv[2], &auc) == 0 && econ_mech_verify(&auc, argv[2], &res, rec) == 0) {
            printf("[MECH-VERIFY] %s -> W=%.2f rev=%.2f dsic=%d ir=%d\n",
                   argv[2], res.total_welfare, res.vcg_revenue, res.dsic_verified, res.ir_verified);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_agents\": %d, \"n_outcomes\": %d, \"chosen_outcome\": %d, "
                                "\"total_welfare\": %.8f, \"vcg_revenue\": %.8f, \"myerson_reserve_rev\": %.8f, "
                                "\"dsic_verified\": %d, \"ir_verified\": %d}\n",
                            res.n_agents, res.n_outcomes, res.chosen_outcome, res.total_welfare,
                            res.vcg_revenue, res.myerson_reserve_rev, res.dsic_verified, res.ir_verified);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "bilateral-ms") == 0) {
        int K = 6, sb = 0;
        for (int i = 2; i < argc; ++i) {
            if (strcmp(argv[i], "--K") == 0 && i + 1 < argc) K = (int)strtol(argv[++i], NULL, 10);
            else if (strcmp(argv[i], "--second-best") == 0) sb = 1;
        }
        parse_common_flags(argc, argv, 2, &json_out, &cert_out, &lean_out, &mod_name);
        econ_ms_res_t res;
        if (econ_bilateral_ms(K, sb, NULL, &res, rec) == 0) {
            printf("[BILATERAL-MS] K=%d W=%.2f rent=%.2f surplus=%.4f norm=%.6f (formula=%.6f) 2ndBest=%.2f%%\n",
                   res.K, res.efficient_welfare, res.min_rent_required, res.max_budget_surplus,
                   res.norm_surplus_ratio, res.theoretical_formula, res.second_best_eff_pct);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"K\": %d, \"efficient_welfare\": %.8f, \"min_rent_required\": %.8f, "
                                "\"max_budget_surplus\": %.8f, \"norm_surplus_ratio\": %.8f, "
                                "\"theoretical_formula\": %.8f, \"second_best_welfare\": %.8f, "
                                "\"second_best_eff_pct\": %.8f, \"impossibility_holds\": %d}\n",
                            res.K, res.efficient_welfare, res.min_rent_required, res.max_budget_surplus,
                            res.norm_surplus_ratio, res.theoretical_formula, res.second_best_welfare,
                            res.second_best_eff_pct, res.impossibility_holds);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "fisher-eq") == 0 && argc >= 3) {
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_fisher_mkt_t fm; econ_fisher_res_t res;
        if (econ_parse_fisher(argv[2], &fm) == 0 && econ_fisher_eq(&fm, argv[2], &res, rec) == 0) {
            printf("[FISHER-EQ] %s -> clr=%.2e walras=%.2e kkt=%.2e EG=%.4f (%s)\n",
                   argv[2], res.max_clearing_err, res.walras_residual, res.max_kkt_gap,
                   res.social_welfare_eg, res.certified ? "CERTIFIED" : "VETOED");
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_agents\": %d, \"n_goods\": %d, \"max_clearing_err\": %.10e, "
                                "\"walras_residual\": %.10e, \"max_kkt_gap\": %.10e, "
                                "\"social_welfare_eg\": %.8f, \"certified\": %d}\n",
                            res.n_agents, res.n_goods, res.max_clearing_err, res.walras_residual,
                            res.max_kkt_gap, res.social_welfare_eg, res.certified);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "agency-audit") == 0 && argc >= 3) {
        double beta_ov = -1.0;
        for (int i = 3; i + 1 < argc; ++i) if (strcmp(argv[i], "--beta") == 0) beta_ov = strtod(argv[++i], NULL);
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_agency_spec_t sp; econ_agency_res_t res;
        if (econ_parse_agency_spec(argv[2], &sp) == 0 &&
            econ_agency_audit(&sp, beta_ov, argv[2], &res, rec) == 0) {
            printf("[AGENCY-AUDIT] %s -> beta=%.2f beta*=%.3f ic_margin=%.4f ic=%d amp=%.2fx\n",
                   argv[2], res.beta, res.beta_star, res.ic_margin, res.ic_satisfied, res.cantelli_amp_ratio);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"alpha\": %.8f, \"beta\": %.8f, \"u_safe\": %.8f, \"u_risk\": %.8f, "
                                "\"ic_margin\": %.8f, \"ic_satisfied\": %d, \"beta_star\": %.8f, "
                                "\"sys_ev_gap\": %.8f, \"cantelli_ruin_safe\": %.10e, "
                                "\"cantelli_ruin_risk\": %.10e, \"cantelli_amp_ratio\": %.8f}\n",
                            res.alpha, res.beta, res.u_safe, res.u_risk, res.ic_margin, res.ic_satisfied,
                            res.beta_star, res.sys_ev_gap, res.cantelli_ruin_safe,
                            res.cantelli_ruin_risk, res.cantelli_amp_ratio);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "adverse-audit") == 0 && argc >= 3) {
        double tr_ov = -1.0;
        for (int i = 3; i + 1 < argc; ++i) if (strcmp(argv[i], "--take-rate") == 0) tr_ov = strtod(argv[++i], NULL);
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_adverse_spec_t sp; econ_adverse_res_t res;
        if (econ_parse_adverse_spec(argv[2], &sp) == 0 &&
            econ_adverse_audit(&sp, tr_ov, argv[2], &res, rec) == 0) {
            printf("[ADVERSE-AUDIT] %s -> r=%.3f r*=%.3f margin=%.3f keq=%d/%d rev=%.2f scr=%d (r*_scr=%.3f)\n",
                   argv[2], res.take_rate, res.critical_r_star, res.safety_margin_r, res.k_eq, res.n_types,
                   res.platform_revenue, res.screening_valid, res.screened_r_star);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_types\": %d, \"k_eq\": %d, \"unravel_rounds\": %d, \"take_rate\": %.8f, "
                                "\"critical_r_star\": %.8f, \"safety_margin_r\": %.8f, \"surviving_mass_frac\": %.8f, "
                                "\"eq_pool_price\": %.8f, \"platform_revenue\": %.8f, \"total_welfare\": %.8f, "
                                "\"full_collapse\": %d, \"screening_valid\": %d, \"screened_r_star\": %.8f}\n",
                            res.n_types, res.k_eq, res.unravel_rounds, res.take_rate, res.critical_r_star,
                            res.safety_margin_r, res.surviving_mass_frac, res.eq_pool_price, res.platform_revenue,
                            res.total_welfare, res.full_collapse, res.screening_valid, res.screened_r_star);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "margin-audit") == 0 && argc >= 3) {
        double th_ov = -1.0, al_ov = -1.0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--theta") == 0) th_ov = strtod(argv[++i], NULL);
            else if (strcmp(argv[i], "--alpha") == 0) al_ov = strtod(argv[++i], NULL);
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_margin_mkt_t mkt; econ_margin_res_t res;
        if (econ_parse_margin_market(argv[2], &mkt) == 0 &&
            econ_margin_audit(&mkt, th_ov, al_ov, argv[2], &res, rec) == 0) {
            printf("[MARGIN-AUDIT] %s -> theta=%.3f Peq=%.2f liq=%d/%d bad_debt=%.2f sys_margin=%.4f opt=%.3f paradox=%d\n",
                   argv[2], res.theta_mm, res.P_eq, res.liquidated_count, res.n_accts, res.bad_debt,
                   res.macro_safety_margin, res.theta_opt, res.paradox_detected);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_accts\": %d, \"theta_mm\": %.8f, \"alpha_impact\": %.8f, \"P_start\": %.8f, "
                                "\"P_eq\": %.8f, \"total_debt\": %.8f, \"liquidated_units\": %.8f, \"liquidated_count\": %d, "
                                "\"bad_debt\": %.8f, \"macro_safety_margin\": %.8f, \"theta_opt\": %.8f, "
                                "\"opt_safety_margin\": %.8f, \"paradox_detected\": %d}\n",
                            res.n_accts, res.theta_mm, res.alpha_impact, res.P_start, res.P_eq, res.total_debt,
                            res.liquidated_units, res.liquidated_count, res.bad_debt, res.macro_safety_margin,
                            res.theta_opt, res.opt_safety_margin, res.paradox_detected);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "supply-audit") == 0 && argc >= 3) {
        double tau_ov = -1.0; int searu = 0;
        for (int i = 3; i < argc; ++i) {
            if (strcmp(argv[i], "--tau") == 0 && i + 1 < argc) tau_ov = strtod(argv[++i], NULL);
            else if (strcmp(argv[i], "--searu") == 0) searu = 1;
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_supply_chain_t sc; econ_supply_res_t res;
        if (econ_parse_supply_chain(argv[2], &sc) == 0 &&
            econ_supply_chain_audit(&sc, tau_ov, searu, argv[2], &res, rec) == 0) {
            printf("[SUPPLY-AUDIT] %s -> tau=%.2f wc_gain=%.2f horizon=%.2f searu_sf=%.2f sys_margin=%.4f\n",
                   argv[2], res.tau_horizon, res.core_wc_apparent_gain, res.shock_horizon_margin,
                   res.searu_shortfall, res.systemic_safety_margin);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"n_firms\": %d, \"tau_horizon\": %.8f, \"total_payables\": %.8f, "
                                "\"core_wc_apparent_gain\": %.8f, \"shock_horizon_margin\": %.8f, "
                                "\"uniform_shortfall\": %.8f, \"searu_shortfall\": %.8f, \"searu_amp\": %.8f, "
                                "\"min_bailout_total\": %.8f, \"defaults_searu\": %d, \"systemic_safety_margin\": %.8f}\n",
                            res.n_firms, res.tau_horizon, res.total_payables, res.core_wc_apparent_gain,
                            res.shock_horizon_margin, res.uniform_shortfall, res.searu_shortfall,
                            res.searu_amp, res.min_bailout_total, res.defaults_searu, res.systemic_safety_margin);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "audit-inst") == 0 && argc >= 3) {
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_inst_spec_t sp; econ_inst_res_t res;
        if (econ_parse_inst_spec(argv[2], &sp) == 0 &&
            econ_audit_institution(&sp, argv[2], &res, rec) == 0) {
            printf("[AUDIT-INST] %s -> (%s) M=(inc=%.0fbps, dro=%.0fbps, sys=%.0fbps) M*=%.0fbps [%s] weak=%s repair=%.2f\n",
                   res.institution_name, res.institution_type, res.m_inc_bps, res.m_dro_bps, res.m_sys_bps,
                   res.master_margin_bps, res.verdict, res.weakest_dim, res.min_repair_cost);
            if (json_out) {
                FILE *fp = fopen(json_out, "wb");
                if (fp) {
                    fprintf(fp, "{\"institution_name\": \"%s\", \"institution_type\": \"%s\", "
                                "\"m_inc_bps\": %.4f, \"m_dro_bps\": %.4f, \"m_sys_bps\": %.4f, "
                                "\"master_margin_bps\": %.4f, \"target_margin_bps\": %.4f, "
                                "\"d_inc_bps\": %.4f, \"d_dro_bps\": %.4f, \"d_sys_bps\": %.4f, "
                                "\"min_repair_cost\": %.4f, \"certified\": %d, \"verdict\": \"%s\", "
                                "\"weakest_dim\": \"%s\", \"exploit_note\": \"%s\"}\n",
                            res.institution_name, res.institution_type, res.m_inc_bps, res.m_dro_bps,
                            res.m_sys_bps, res.master_margin_bps, res.target_margin_bps,
                            res.d_inc_bps, res.d_dro_bps, res.d_sys_bps, res.min_repair_cost,
                            res.certified, res.verdict, res.weakest_dim, res.exploit_note);
                    fclose(fp);
                }
            }
            rc = 0;
        }
    } else if (strcmp(argv[1], "xol-tower") == 0 && argc >= 3) {
        int has_gross_ov = 0;
        int64_t gross_ov = 0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--gross") == 0) {
                gross_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_gross_ov = 1;
            }
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_r0_xol_req_t xreq;
        econ_r0_xol_res_t xres;
        if (parse_xol_req_cli(argv[2], &xreq) == 0) {
            if (has_gross_ov) xreq.gross_loss = gross_ov;
            if (econ_r0_xol_tower(&xreq, &xres) == ECON_R0_OK) {
                printf("[XOL-TOWER] %s -> gross=%" PRId64 " cedent=%" PRId64 " reinsurer=%" PRId64
                       " spillover=%" PRId64 " active=%u/%u exhausted=%u cons=%u\n",
                       argv[2], xres.gross_loss, xres.total_cedent, xres.total_reinsurer,
                       xres.top_spillover, xres.active_layers, xres.n_layers,
                       xres.exhausted_layers, xres.conservation_ok);
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        fprintf(fp, "{\"gross_loss\": %" PRId64 ", \"primary_retention\": %" PRId64 ", "
                                    "\"total_reinsurer\": %" PRId64 ", \"total_cedent\": %" PRId64 ", "
                                    "\"top_spillover\": %" PRId64 ", \"n_layers\": %u, "
                                    "\"active_layers\": %u, \"exhausted_layers\": %u, "
                                    "\"conservation_ok\": %u, \"layer_ceded\": [",
                                xres.gross_loss, xres.primary_retention, xres.total_reinsurer,
                                xres.total_cedent, xres.top_spillover, xres.n_layers,
                                xres.active_layers, xres.exhausted_layers, xres.conservation_ok);
                        for (uint32_t i = 0U; i < xres.n_layers; ++i) {
                            fprintf(fp, "%" PRId64 "%s", xres.layer_ceded[i],
                                    (i + 1U < xres.n_layers) ? ", " : "");
                        }
                        fprintf(fp, "]}\n");
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
    } else if (strcmp(argv[1], "clear-r0") == 0 && argc >= 3) {
        int64_t scale = 1000;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--scale") == 0) scale = (int64_t)strtoll(argv[++i], NULL, 10);
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_clearing_net_t net;
        if (scale > 0 && scale <= 1000000 && econ_parse_clearing_net(argv[2], &net) == 0 &&
            net.n_banks > 0 && (uint32_t)net.n_banks <= ECON_R0_MAX_BANKS) {
            econ_r0_clearing_req_t creq;
            memset(&creq, 0, sizeof(creq));
            creq.n_banks = (uint32_t)net.n_banks;
            for (uint32_t i = 0U; i < creq.n_banks; ++i) {
                double ev = net.ext_assets[i] * (double)scale;
                creq.ext_assets[i] = (ev >= 0.0 && ev < 1e15) ? (int64_t)llround(ev) : 0;
                for (uint32_t j = 0U; j < creq.n_banks; ++j) {
                    double lv = net.L[(size_t)i * ECON_CERT_MAX_BANKS + (size_t)j] * (double)scale;
                    creq.L[(size_t)i * (size_t)creq.n_banks + (size_t)j] =
                        (lv >= 0.0 && lv < 1e15) ? (int64_t)llround(lv) : 0;
                }
            }
            econ_r0_clearing_res_t cres;
            if (econ_r0_clearing_solve(&creq, &cres) == ECON_R0_OK) {
                printf("[CLEAR-R0] %s -> banks=%u scale=%" PRId64 " paid=[%" PRId64 ", %" PRId64
                       "] eq_lo=%" PRId64 " def=(init=%u, lo=%u, contag=%u) cons=%u prio=%u\n",
                       argv[2], cres.n_banks, scale, cres.total_paid_lo, cres.total_paid_hi,
                       cres.total_equity_lo, cres.initial_default_count, cres.default_count_lo,
                       cres.contagion_count_lo, cres.conservation_ok, cres.priority_and_liability_ok);
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        fprintf(fp, "{\"n_banks\": %u, \"scale\": %" PRId64 ", "
                                    "\"converged_lo\": %u, \"converged_hi\": %u, "
                                    "\"rounds_lo\": %u, \"rounds_hi\": %u, "
                                    "\"total_obligations\": %" PRId64 ", \"total_ext_assets\": %" PRId64 ", "
                                    "\"total_paid_lo\": %" PRId64 ", \"total_paid_hi\": %" PRId64 ", "
                                    "\"total_equity_lo\": %" PRId64 ", \"total_equity_hi\": %" PRId64 ", "
                                    "\"systemic_shortfall_lo\": %" PRId64 ", "
                                    "\"initial_default_count\": %u, \"default_count_lo\": %u, "
                                    "\"default_count_hi\": %u, \"contagion_count_lo\": %u, "
                                    "\"contagion_count_hi\": %u, \"priority_and_liability_ok\": %u, "
                                    "\"conservation_ok\": %u, \"p_bar\": [",
                                cres.n_banks, scale, cres.converged_lo, cres.converged_hi,
                                cres.rounds_lo, cres.rounds_hi, cres.total_obligations,
                                cres.total_ext_assets, cres.total_paid_lo, cres.total_paid_hi,
                                cres.total_equity_lo, cres.total_equity_hi, cres.systemic_shortfall_lo,
                                cres.initial_default_count, cres.default_count_lo, cres.default_count_hi,
                                cres.contagion_count_lo, cres.contagion_count_hi,
                                cres.priority_and_liability_ok, cres.conservation_ok);
                        for (uint32_t i = 0U; i < cres.n_banks; ++i) {
                            fprintf(fp, "%" PRId64 "%s", cres.p_bar[i], (i + 1U < cres.n_banks) ? ", " : "");
                        }
                        fprintf(fp, "], \"p_lo\": [");
                        for (uint32_t i = 0U; i < cres.n_banks; ++i) {
                            fprintf(fp, "%" PRId64 "%s", cres.p_lo[i], (i + 1U < cres.n_banks) ? ", " : "");
                        }
                        fprintf(fp, "], \"p_hi\": [");
                        for (uint32_t i = 0U; i < cres.n_banks; ++i) {
                            fprintf(fp, "%" PRId64 "%s", cres.p_hi[i], (i + 1U < cres.n_banks) ? ", " : "");
                        }
                        fprintf(fp, "], \"equity_lo\": [");
                        for (uint32_t i = 0U; i < cres.n_banks; ++i) {
                            fprintf(fp, "%" PRId64 "%s", cres.equity_lo[i], (i + 1U < cres.n_banks) ? ", " : "");
                        }
                        fprintf(fp, "]}\n");
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
    } else if (strcmp(argv[1], "tvar-gate") == 0 && argc >= 3) {
        int has_cap_ov = 0, has_anum = 0, has_aden = 0;
        int64_t cap_ov = 0, anum_ov = 0, aden_ov = 0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--capital") == 0) {
                cap_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_cap_ov = 1;
            } else if (strcmp(argv[i], "--alpha-num") == 0) {
                anum_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_anum = 1;
            } else if (strcmp(argv[i], "--alpha-den") == 0) {
                aden_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_aden = 1;
            }
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        econ_r0_tvar_req_t treq;
        econ_r0_tvar_res_t tres;
        if (parse_tvar_req_cli(argv[2], &treq) == 0) {
            if (has_cap_ov) treq.capital = cap_ov;
            if (has_anum) treq.alpha_num = anum_ov;
            if (has_aden) treq.alpha_den = aden_ov;
            if (econ_r0_tvar_gate(&treq, &tres) == ECON_R0_OK) {
                printf("[TVAR-GATE] %s -> n=%u k0=%u cnt=%u VaR=%" PRId64 " TVaR=[%" PRId64 ", %" PRId64
                       "] cap=%" PRId64 " surplus=%" PRId64 " [%s]\n",
                       argv[2], tres.n_losses, tres.tail_start_idx, tres.tail_count,
                       tres.var_alpha, tres.tvar_floor, tres.tvar_ceil, tres.capital,
                       tres.solvency_surplus, tres.solvency_ok ? "PASS" : "VETOED");
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        fprintf(fp, "{\"n_losses\": %u, \"alpha_num\": %" PRId64 ", \"alpha_den\": %" PRId64 ", "
                                    "\"tail_start_idx\": %u, \"tail_count\": %u, \"var_alpha\": %" PRId64 ", "
                                    "\"tvar_floor\": %" PRId64 ", \"tvar_ceil\": %" PRId64 ", "
                                    "\"tvar_tail_sum\": %" PRId64 ", \"capital\": %" PRId64 ", "
                                    "\"solvency_surplus\": %" PRId64 ", \"solvency_ok\": %u, "
                                    "\"vetoed\": %u, \"min_loss\": %" PRId64 ", \"max_loss\": %" PRId64 "}\n",
                                tres.n_losses, treq.alpha_num, treq.alpha_den, tres.tail_start_idx,
                                tres.tail_count, tres.var_alpha, tres.tvar_floor, tres.tvar_ceil,
                                tres.tvar_tail_sum, tres.capital, tres.solvency_surplus,
                                tres.solvency_ok, tres.vetoed, tres.min_loss, tres.max_loss);
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
    } else if (strcmp(argv[1], "ibnr-gate") == 0 && argc >= 3) {
        int has_ibnr_ov = 0;
        int64_t ibnr_ov = 0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--ibnr-held") == 0) {
                ibnr_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_ibnr_ov = 1;
            }
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        char *buf = read_json_file_cli(argv[2]);
        econ_r0_ibnr_req_t *ireq = (econ_r0_ibnr_req_t *)calloc(1, sizeof(*ireq));
        econ_r0_ibnr_res_t *ires = (econ_r0_ibnr_res_t *)calloc(1, sizeof(*ires));
        if (buf && ireq && ires && parse_ibnr_req_buf(buf, ireq) == 0) {
            if (has_ibnr_ov) ireq->ibnr_held = ibnr_ov;
            if (econ_r0_ibnr_gate(ireq, ires) == ECON_IBNR_OK) {
                printf("[IBNR-GATE] %s -> n=%u carried=%" PRId64 " env=[%" PRId64 ", %" PRId64
                       "] req_ibnr=%" PRId64 " mono=%u bnd=%u [%s]\n",
                       argv[2], ires->n_years, ires->total_carried, ires->envelope_ult_lo,
                       ires->envelope_ult_hi, ires->required_ibnr_lb,
                       ires->link_ratios_monotone, ires->link_ratios_bounded,
                       ires->ibnr_gate_ok ? "PASS" : "VETOED");
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        write_ibnr_json_cli(fp, ires);
                        fprintf(fp, "\n");
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
        free(buf);
        free(ireq);
        free(ires);
    } else if (strcmp(argv[1], "asl-gate") == 0 && argc >= 3) {
        int has_surp_ov = 0, has_att_ov = 0, has_lim_ov = 0;
        int64_t surp_ov = 0, att_ov = 0, lim_ov = 0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--surplus") == 0) {
                surp_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_surp_ov = 1;
            } else if (strcmp(argv[i], "--attach") == 0) {
                att_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_att_ov = 1;
            } else if (strcmp(argv[i], "--limit") == 0) {
                lim_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_lim_ov = 1;
            }
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        char *buf = read_json_file_cli(argv[2]);
        econ_r0_asl_req_t *areq = (econ_r0_asl_req_t *)calloc(1, sizeof(*areq));
        econ_r0_asl_res_t *ares = (econ_r0_asl_res_t *)calloc(1, sizeof(*ares));
        if (buf && areq && ares && parse_asl_req_buf(buf, areq) == 0) {
            if (has_surp_ov) areq->surplus = surp_ov;
            if (has_att_ov) areq->attachment_point = att_ov;
            if (has_lim_ov) areq->limit = lim_ov;
            if (econ_r0_asl_gate(areq, ares) == ECON_IBNR_OK) {
                printf("[ASL-GATE] %s -> perils=%u gross=%" PRId64 " ceded=%" PRId64
                       " retained=%" PRId64 " eff_surplus=%" PRId64 " req=%" PRId64 " [%s]\n",
                       argv[2], ares->n_perils, ares->gross_agg_loss, ares->ceded_agg_loss,
                       ares->total_retained_loss, ares->effective_surplus,
                       ares->required_reserve, ares->asl_gate_ok ? "PASS" : "VETOED");
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        write_asl_json_cli(fp, ares);
                        fprintf(fp, "\n");
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
        free(buf);
        free(areq);
        free(ares);
    } else if (strcmp(argv[1], "ibnr-asl") == 0 && argc >= 3) {
        int has_ibnr_ov = 0, has_surp_ov = 0, has_att_ov = 0, has_lim_ov = 0;
        int64_t ibnr_ov = 0, surp_ov = 0, att_ov = 0, lim_ov = 0;
        for (int i = 3; i + 1 < argc; ++i) {
            if (strcmp(argv[i], "--ibnr-held") == 0) {
                ibnr_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_ibnr_ov = 1;
            } else if (strcmp(argv[i], "--surplus") == 0) {
                surp_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_surp_ov = 1;
            } else if (strcmp(argv[i], "--attach") == 0) {
                att_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_att_ov = 1;
            } else if (strcmp(argv[i], "--limit") == 0) {
                lim_ov = (int64_t)strtoll(argv[++i], NULL, 10);
                has_lim_ov = 1;
            }
        }
        parse_common_flags(argc, argv, 3, &json_out, &cert_out, &lean_out, &mod_name);
        char *buf = read_json_file_cli(argv[2]);
        econ_r0_ibnr_asl_req_t *jreq = (econ_r0_ibnr_asl_req_t *)calloc(1, sizeof(*jreq));
        econ_r0_ibnr_asl_res_t *jres = (econ_r0_ibnr_asl_res_t *)calloc(1, sizeof(*jres));
        if (buf && jreq && jres &&
            parse_ibnr_req_buf(buf, &jreq->ibnr) == 0 &&
            parse_asl_req_buf(buf, &jreq->asl) == 0) {
            if (has_ibnr_ov) jreq->ibnr.ibnr_held = ibnr_ov;
            if (has_surp_ov) jreq->asl.surplus = surp_ov;
            if (has_att_ov) jreq->asl.attachment_point = att_ov;
            if (has_lim_ov) jreq->asl.limit = lim_ov;
            if (econ_r0_ibnr_asl_guardrail(jreq, jres) == ECON_IBNR_OK) {
                printf("[IBNR-ASL] %s -> carried=%" PRId64 " env=[%" PRId64 ",%" PRId64
                       "] gross=%" PRId64 " ceded=%" PRId64 " ret=%" PRId64
                       " req_res=%" PRId64 " eff_surp=%" PRId64 " [%s]\n",
                       argv[2], jres->ibnr.total_carried, jres->ibnr.envelope_ult_lo,
                       jres->ibnr.envelope_ult_hi, jres->asl.gross_agg_loss,
                       jres->asl.ceded_agg_loss, jres->asl.total_retained_loss,
                       jres->required_tail_ibnr_reserve, jres->asl.effective_surplus,
                       jres->guardrail_ok ? "PASS" : "VETOED");
                if (json_out) {
                    FILE *fp = fopen(json_out, "wb");
                    if (fp) {
                        fprintf(fp, "{\"guardrail_ok\": %u, \"vetoed\": %u, "
                                    "\"ibnr_shortfall\": %" PRId64 ", "
                                    "\"required_tail_ibnr_reserve\": %" PRId64 ", \"ibnr\": ",
                                jres->guardrail_ok, jres->vetoed, jres->ibnr_shortfall,
                                jres->required_tail_ibnr_reserve);
                        write_ibnr_json_cli(fp, &jres->ibnr);
                        fprintf(fp, ", \"asl\": ");
                        write_asl_json_cli(fp, &jres->asl);
                        fprintf(fp, "}\n");
                        fclose(fp);
                    }
                }
                rc = 0;
            }
        }
        free(buf);
        free(jreq);
        free(jres);
    } else {
        print_usage();
    }

    if (rc == 0) {
        if (cert_out && econ_cert_write_json(cert_out, rec) != 0) rc = 1;
        if (lean_out && econ_cert_emit_lean(lean_out, mod_name, rec) != 0) rc = 1;
    }
    free(rec);
    return rc;
}
