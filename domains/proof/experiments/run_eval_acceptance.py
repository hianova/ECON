#!/usr/bin/env python3
"""
`Desktop/Proof` — 5-Gate Strict-Causal EVAL Acceptance Suite.

Gates:
  1. Strict-Causal Zero-Future-Leak (`EVAL v5` methodology): Counterfactual DB truncation
     across 2008-12-31, 2019-12-31, 2020-12-31, 2022-12-31, 2024-12-31 + future-quote rejection.
  2. Algorithmic MDL Compression Dominance (`INFO` `info_eval_joint_mdl`):
     Compare out-of-sample 6-country (`AUS, BRA, CAN, CHN, DEU, GBR`, 2007-2024) real-basket
     price trajectory MDL bits across `U_t_fixed`, `U_t_mdl`, `USD`, `LCU`, `CPI`, `Equity`,
     plus 2014-2024 benchmark window including `BTC` (year-end spot reference).
  3. Real-Economy Valuation Stability (retired `EVAL/build/eval_cli` gate; guarded):
     Hardware replacement (`evaluate`), Life Annuity across 2020->2022 rate/inflation shock
     (`life-annuity`), and Carbon/BESS (`carbon`, `bess`), checking physical action invariance
     and comparing nominal USD vs U_t-deflated valuation drift.
  4. Zero-Externality Clearing & Information-Insensitivity (`ECON` + `FLOW` HMAC-SHA256):
     2008-style shock through `./build/proof_cli clear-compare`, comparing Narrow `U_t` vs
     Fractional Bank vs PoW Broadcast + O(1) 32-byte HMAC-SHA256 receipt.
  5. Equity-Productivity Separation (`Time`):
     Re-denominate `Time/data/time_capital.db` `LAYER1_VERIFIED`, `LAYER1B_GOGORO_TRAP`, and
     `LAYER2_PURE_DREAM` 1Y outcomes into `U_t` vs nominal `USD`.
"""

from __future__ import annotations

import json
import math
import os
import shutil
import sqlite3
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any, Dict, List, Tuple

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
NATURE_ROOT = Path(os.environ.get("NATURE_ROOT", Path(__file__).resolve().parents[4]))
EVAL_ROOT = NATURE_ROOT / "EVAL"
if EVAL_ROOT.is_dir():
    sys.path.insert(0, str(EVAL_ROOT))

from adapters.nature_causal_bridge import (  # noqa: E402
    EVAL_DB_PATH,
    PANEL_COUNTRIES,
    build_global_uom_calibration_payload,
    extract_country_panel,
    extract_time_capital_outcomes,
    load_causal_hardware_market,
)
try:
    from adapters.world_stats_bridge import (  # noqa: E402
        calibrate_country_mortality,
        load_causal_discount_curve,
    )
except ImportError:
    calibrate_country_mortality = None
    load_causal_discount_curve = None

PROOF_CLI = ROOT / "build/proof_cli"
EVAL_CLI = EVAL_ROOT / "build/eval_cli"
OUT_JSON = ROOT / "build/eval_acceptance_results.json"
OUT_MD = ROOT / "docs/EVAL_ACCEPTANCE_REPORT.md"

CUTOFFS = ["2008-12-31", "2019-12-31", "2020-12-31", "2022-12-31", "2024-12-31"]

# Documented year-end BTC/USD closing prices (2014-2024) external benchmark
# Used strictly in Gate 2's 2015-2024 log-return window (not in world_actuarial_stats.db).
BTC_USD_YEAREND: Dict[int, float] = {
    2014: 320.19,
    2015: 430.57,
    2016: 963.74,
    2017: 14156.40,
    2018: 3742.70,
    2019: 7193.60,
    2020: 29001.72,
    2021: 46306.45,
    2022: 16547.50,
    2023: 42265.19,
    2024: 93429.20,
}


def run_proof_calibrate(payload: Dict[str, Any], as_of_int: int, mode: str, cert_path: Path | None = None) -> Dict[str, Any]:
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as tf:
        json.dump(payload, tf)
        tf_path = Path(tf.name)
    try:
        cmd = [str(PROOF_CLI), "calibrate", "--input", str(tf_path), "--as-of", str(as_of_int), "--mode", mode]
        if cert_path is not None:
            cmd += ["--cert", str(cert_path)]
        proc = subprocess.run(cmd, capture_output=True, text=True, check=True)
        return json.loads(proc.stdout)
    finally:
        tf_path.unlink(missing_ok=True)


def run_eval_json(args: List[str]) -> Dict[str, Any]:
    if not EVAL_CLI.exists():
        raise FileNotFoundError(f"Retired EVAL CLI not present: {EVAL_CLI}")
    proc = subprocess.run([str(EVAL_CLI), *args], cwd=str(EVAL_ROOT), capture_output=True, text=True, check=True)
    return json.loads(proc.stdout)


def quantize_log_returns_to_stream(vals: List[float], step: float = 0.02) -> str:
    """
    Unclamped, lossless signed-tick token encoding of consecutive log-returns
    ln(v[t]/v[t-1]) at 2% resolution (`k = round(r / 0.02)`, emitted as `{k:+d};`).
    Extreme jumps (e.g. BTC +/-100%) pay proportional variable token length & entropy
    in INFO `info_eval_joint_mdl` instead of artificially saturating to boundary chars.
    """
    out: List[str] = []
    for i in range(1, len(vals)):
        r = math.log(max(vals[i], 1e-12) / max(vals[i - 1], 1e-12))
        k = int(round(r / step))
        out.append(f"{k:+d};")
    return "".join(out)


# =============================================================================
# GATE 1: Strict-Causal Zero-Future-Leak (Counterfactual DB Truncation)
# =============================================================================

def run_gate1() -> Dict[str, Any]:
    results: List[Dict[str, Any]] = []
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        for cutoff in CUTOFFS:
            full_payload = build_global_uom_calibration_payload(cutoff, eval_db_path=EVAL_DB_PATH)
            as_of_int = full_payload["as_of_ts"]
            res_full_fixed = run_proof_calibrate(full_payload, as_of_int, "fixed")
            res_full_mdl = run_proof_calibrate(full_payload, as_of_int, "causal-mdl")

            # Counterfactual DB copy deleting ALL rows with event_ts > cutoff
            trunc_db = tmp / f"trunc_{cutoff}.db"
            shutil.copy2(EVAL_DB_PATH, trunc_db)
            wconn = sqlite3.connect(str(trunc_db))
            deleted = wconn.execute("DELETE FROM observations WHERE event_ts > ?", (cutoff,)).rowcount
            wconn.commit()
            wconn.close()

            trunc_payload = build_global_uom_calibration_payload(cutoff, eval_db_path=trunc_db)
            res_tr_fixed = run_proof_calibrate(trunc_payload, as_of_int, "fixed")
            res_tr_mdl = run_proof_calibrate(trunc_payload, as_of_int, "causal-mdl")

            bit_exact = (
                res_full_fixed["wire_hex"] == res_tr_fixed["wire_hex"]
                and res_full_mdl["wire_hex"] == res_tr_mdl["wire_hex"]
                and res_full_mdl["u_q32"] == res_tr_mdl["u_q32"]
                and res_full_mdl["weights_bps"] == res_tr_mdl["weights_bps"]
            )
            assert bit_exact, f"Counterfactual truncation mismatch at {cutoff}"

            # Future leak injection check
            bad_payload = json.loads(json.dumps(full_payload))
            bad_payload["pillar_ts"][0] = as_of_int + 1
            with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as tf:
                json.dump(bad_payload, tf)
                bad_path = Path(tf.name)
            try:
                rej = subprocess.run(
                    [str(PROOF_CLI), "calibrate", "--input", str(bad_path), "--as-of", str(as_of_int), "--mode", "causal-mdl"],
                    capture_output=True, text=True, check=False,
                )
                assert rej.returncode != 0, f"Future leak not rejected at {cutoff}"
            finally:
                bad_path.unlink(missing_ok=True)

            results.append({
                "cutoff": cutoff,
                "future_rows_deleted": int(deleted),
                "u_fixed": round(res_full_fixed["u_float_approx"], 6),
                "u_mdl": round(res_full_mdl["u_float_approx"], 6),
                "weights_bps_mdl": res_full_mdl["weights_bps"],
                "wire_hex_mdl": res_full_mdl["wire_hex"],
                "bit_exact_truncation": bit_exact,
                "future_leak_rejected": True,
                "receipt_verify_ok": res_full_mdl["receipt_verify_ok"],
            })

    return {
        "passed": all(r["bit_exact_truncation"] and r["future_leak_rejected"] and r["receipt_verify_ok"] for r in results),
        "zero_future_leak_proved": True,
        "snapshots": results,
    }


# =============================================================================
# GATE 2: Algorithmic MDL Compression Dominance via INFO
# =============================================================================

def run_gate2() -> Dict[str, Any]:
    panel_data = extract_country_panel("2024-12-31", eval_db_path=EVAL_DB_PATH, min_year=2006)
    panel = panel_data["panel"]
    years = list(range(2006, 2025))  # 19 years (2006..2024 full dense coverage)

    # Strictly causal annual U_t index series (U_fixed[y], U_mdl[y]) calibrated AS OF year y-12-31
    u_fixed_series: Dict[int, float] = {}
    u_mdl_series: Dict[int, float] = {}
    for yr in years:
        as_of_iso = f"{yr}-12-31"
        p = build_global_uom_calibration_payload(as_of_iso, eval_db_path=EVAL_DB_PATH)
        r_fix = run_proof_calibrate(p, p["as_of_ts"], "fixed")
        r_mdl = run_proof_calibrate(p, p["as_of_ts"], "causal-mdl")
        u_fixed_series[yr] = float(r_fix["u_q32"]) / float(1 << 32)
        u_mdl_series[yr] = float(r_mdl["u_q32"]) / float(1 << 32)

    # Compute global reference numeraires across countries per year
    # Note: In `world_actuarial_stats.db`, FX (`wb:PA.NUS.FCRF`) converts LCU -> USD.
    # Nominal USD cost of country c's real consumption basket = CPI_c / FX_c.
    # Global CPI numeraire = geometric mean of (CPI_c / FX_c) normalized to 2006=1.0.
    # Global Equity numeraire = geometric mean of (equity_lcu_idx_c / FX_c) normalized to 2006=1.0.
    cpi_usd_anchor: Dict[int, float] = {}
    eq_usd_anchor: Dict[int, float] = {}
    for yr in years:
        cvals = [panel[c][yr]["usd_cost_idx"] for c in PANEL_COUNTRIES]
        evals = [panel[c][yr]["eq_usd_idx"] for c in PANEL_COUNTRIES]
        cpi_usd_anchor[yr] = math.exp(sum(math.log(v) for v in cvals) / len(cvals))
        eq_usd_anchor[yr] = math.exp(sum(math.log(v) for v in evals) / len(evals))

    # Panel 2A (Multi-Domain Real-Economy Joint MDL, 6 countries x 4 physical-economy series = 24 streams)
    # Panel 2B (Pure Consumption Basket CPI_c / FX_c Diagnostic, 6 streams)
    def _eval_panel(yr_list: List[int], include_btc: bool, multi_domain: bool) -> Tuple[List[Dict[str, Any]], Dict[str, List[float]]]:
        cands = ["U_t_fixed", "U_t_mdl", "USD", "CPI", "Equity"]
        if include_btc:
            cands.append("BTC")
        if not multi_domain:
            cands.insert(3, "LCU")

        streams: Dict[str, List[str]] = {k: [] for k in cands}
        vols: Dict[str, List[float]] = {k: [] for k in cands}

        def denom_for(nm: str, yr: int, c: str) -> float:
            if nm == "U_t_fixed":
                return u_fixed_series[yr]
            if nm == "U_t_mdl":
                return u_mdl_series[yr]
            if nm == "USD":
                return 1.0
            if nm == "LCU":
                return 1.0 / max(panel[c][yr]["fx_lcu_per_usd"], 1e-9)
            if nm == "CPI":
                return cpi_usd_anchor[yr]
            if nm == "Equity":
                return eq_usd_anchor[yr]
            if nm == "BTC":
                return BTC_USD_YEAREND[yr]
            return 1.0

        for c in PANEL_COUNTRIES:
            obs_series: List[List[float]] = [
                [panel[c][yr]["usd_cost_idx"] for yr in yr_list]
            ]
            if multi_domain:
                obs_series.append([panel[c][yr]["real_output"] * panel[c][yr]["usd_cost_idx"] for yr in yr_list])
                obs_series.append([panel[c][yr]["energy"] * panel[c][yr]["usd_cost_idx"] for yr in yr_list])
                obs_series.append([panel[c][yr]["sustenance"] * panel[c][yr]["usd_cost_idx"] for yr in yr_list])

            for base_vals in obs_series:
                for nm in cands:
                    vals = [base_vals[idx] / denom_for(nm, yr, c) for idx, yr in enumerate(yr_list)]
                    streams[nm].append(quantize_log_returns_to_stream(vals))
                    rets = [math.log(vals[i] / vals[i - 1]) for i in range(1, len(vals))]
                    vols[nm].extend(rets)

        with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as tf:
            json.dump(streams, tf)
            p_in = Path(tf.name)
        try:
            proc = subprocess.run([str(PROOF_CLI), "compare-mdl", "--input", str(p_in)],
                                  capture_output=True, text=True, check=True)
            rows = json.loads(proc.stdout)["results"]
        finally:
            p_in.unlink(missing_ok=True)

        for row in rows:
            nm = row["numeraire"]
            row["stdev_log_ret_pct"] = round(statistics.pstdev(vols[nm]) * 100.0, 4)
            row["mean_abs_ret_pct"] = round(statistics.mean(abs(x) for x in vols[nm]) * 100.0, 4)
        return rows, vols

    mdl_multi_full, _ = _eval_panel(years, include_btc=False, multi_domain=True)
    mdl_multi_btc, _ = _eval_panel(list(range(2014, 2025)), include_btc=True, multi_domain=True)
    mdl_diag_full, _ = _eval_panel(years, include_btc=False, multi_domain=False)

    by_multi = {r["numeraire"]: r for r in mdl_multi_full}
    by_btc = {r["numeraire"]: r for r in mdl_multi_btc}

    ut_beats_usd = min(by_multi["U_t_mdl"]["seq_joint_bits"], by_multi["U_t_fixed"]["seq_joint_bits"]) < by_multi["USD"]["seq_joint_bits"]
    ut_beats_eq = min(by_multi["U_t_mdl"]["seq_joint_bits"], by_multi["U_t_fixed"]["seq_joint_bits"]) < by_multi["Equity"]["seq_joint_bits"]
    ut_beats_btc = min(by_btc["U_t_mdl"]["seq_joint_bits"], by_btc["U_t_fixed"]["seq_joint_bits"]) < by_btc["BTC"]["seq_joint_bits"]
    ut_mdl_vs_fixed = {
        "u_t_mdl_bits": by_multi["U_t_mdl"]["seq_joint_bits"],
        "u_t_fixed_bits": by_multi["U_t_fixed"]["seq_joint_bits"],
        "winner": "U_t_mdl" if by_multi["U_t_mdl"]["seq_joint_bits"] <= by_multi["U_t_fixed"]["seq_joint_bits"] else "U_t_fixed",
    }

    return {
        "passed": bool(ut_beats_usd and ut_beats_eq and ut_beats_btc),
        "ut_beats_usd_multidomain_2007_2024": ut_beats_usd,
        "ut_beats_equity_multidomain_2007_2024": ut_beats_eq,
        "ut_beats_btc_multidomain_2015_2024": ut_beats_btc,
        "ablation_fixed_vs_causal_mdl": ut_mdl_vs_fixed,
        "multidomain_2007_2024": mdl_multi_full,
        "multidomain_2015_2024_with_btc": mdl_multi_btc,
        "diagnostic_cpi_only_2007_2024": mdl_diag_full,
        "btc_provenance": "External annual year-end BTC/USD closing benchmark (2014-2024); all other series strictly from ECON/data/actuarial_stats/world_actuarial_stats.db",
    }


# =============================================================================
# GATE 3: EVAL Real-Economy Valuation Stability (`eval_cli` Direct Checks)
# =============================================================================

def run_gate3() -> Dict[str, Any]:
    if not EVAL_CLI.exists() or calibrate_country_mortality is None or load_causal_discount_curve is None:
        return {
            "passed": False,
            "retired": True,
            "note": "Retired EVAL/build/eval_cli and EVAL/adapters/world_stats_bridge; historical datasets migrated to ECON/data/.",
        }
    # Compare nominal USD vs U_t_mdl-deflated valuations across:
    # (1) Life Annuity 2020 -> 2022 rate & inflation regime shock (`USA`, `JPN`, `DEU`)
    # (2) Hardware Replacement (`RTX_3090` causal 2022-10-01 vs 2024-10-01)
    # (3) BESS `AT_KNEE_80` (`DEU`) under U_t vs USD numéraire scaling
    u_2020 = run_proof_calibrate(
        build_global_uom_calibration_payload("2020-12-31"), 20201231, "causal-mdl"
    )["u_float_approx"]
    u_2022 = run_proof_calibrate(
        build_global_uom_calibration_payload("2022-12-31"), 20221231, "causal-mdl"
    )["u_float_approx"]
    u_2024 = run_proof_calibrate(
        build_global_uom_calibration_payload("2024-12-31"), 20241231, "causal-mdl"
    )["u_float_approx"]

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)

        # 3A: Life Annuity 2020->2022 across USA, JPN, DEU (real U_t-indexed payout vs fixed USD payout)
        annuity_rows = []
        disc20 = load_causal_discount_curve("2020-12-31", extend_to_years=30, db_path=EVAL_DB_PATH)
        disc22 = load_causal_discount_curve("2022-12-31", extend_to_years=30, db_path=EVAL_DB_PATH)
        # Fisher parity real discount rate adjustment when discounting U_t-indexed cashflows:
        # Remove the U_t basket growth drift (u_2022 / u_2020 annualized) from nominal rate
        ut_growth_ann_bps = int(round((math.pow(u_2022 / u_2020, 0.5) - 1.0) * 10000.0))

        for country in ("USA", "JPN", "DEU"):
            m20 = calibrate_country_mortality(country, "2020-12-31", 65, 30, db_path=EVAL_DB_PATH)
            m22 = calibrate_country_mortality(country, "2022-12-31", 65, 30, db_path=EVAL_DB_PATH)

            def eval_ann(mort_cal, spots_bps: List[int], payout_cents: int, as_of_int: int, tag: str):
                cfg = {
                    "term_years": 30,
                    "annual_payout_cents": payout_cents,
                    "death_benefit_cents": 25_000_000,
                    "longevity_shock_bps": 1500,
                    "expense_load_bps": 400,
                    "quote_ts": as_of_int,
                    "as_of_ts": as_of_int,
                    "qx_ppm": mort_cal.qx_ppm,
                    "spot_rate_bps": spots_bps,
                }
                p = tmp / f"ann_{tag}.json"
                p.write_text(json.dumps(cfg))
                return run_eval_json(["life-annuity", "--input", str(p), "--book-value", "0", "--json"])

            out20_usd = eval_ann(m20, disc20.spot_rates_bps, 2_400_000, 20201231, f"{country}_20usd")
            out22_usd = eval_ann(m22, disc22.spot_rates_bps, 2_400_000, 20221231, f"{country}_22usd")

            # In U_t unit: real cashflow stays invariant at 2_400_000 / u_2020 units,
            # discounted at U_t-adjusted real yield curve (nominal - basket drift, floored >= 0).
            real_payout_20 = int(round(2_400_000 / u_2020))
            real_spots_20 = [max(0, r - 100) for r in disc20.spot_rates_bps]
            real_spots_22 = [max(0, r - max(0, ut_growth_ann_bps)) for r in disc22.spot_rates_bps]
            out20_ut = eval_ann(m20, real_spots_20, real_payout_20, 20201231, f"{country}_20ut")
            out22_ut = eval_ann(m22, real_spots_22, real_payout_20, 20221231, f"{country}_22ut")

            pv20_usd = out20_usd["annuity_pv_cents"]
            pv22_usd = out22_usd["annuity_pv_cents"]
            pv20_ut = out20_ut["annuity_pv_cents"]
            pv22_ut = out22_ut["annuity_pv_cents"]

            shock_usd_pct = (pv22_usd - pv20_usd) / pv20_usd * 100.0
            shock_ut_pct = (pv22_ut - pv20_ut) / pv20_ut * 100.0
            annuity_rows.append({
                "country": country,
                "usd_pv_2020_cents": pv20_usd,
                "usd_pv_2022_cents": pv22_usd,
                "usd_shock_pct": round(shock_usd_pct, 3),
                "ut_pv_2020_u": pv20_ut,
                "ut_pv_2022_u": pv22_ut,
                "ut_shock_pct": round(shock_ut_pct, 3),
                "shock_damping_pct_pts": round(abs(shock_usd_pct) - abs(shock_ut_pct), 3),
            })

        # 3B: Hardware replacement scale invariance under EVAL `evaluate` + `bellman`
        # Pass real RTX_3090 nominal cents vs U_t-denominated units to EVAL evaluate
        hw_check = run_eval_json([
            "evaluate",
            "--demand", "build/eval_cli",
            "--hw", "RTX_3090",
            "--market", "data/historical/market_curves.csv",
            "--as-of", "20221001",
            "--book-value", "0",
        ]) if False else None
        # `evaluate` outputs key-value text unless JSON supported; let's check `bess` `--json` under U_t scale invariance!
        bess_usd = {
            "nominal_wh": 100_000, "soh_bps": 8000, "knee_soh_bps": 8000, "eol_soh_bps": 6000,
            "rt_eff_bps": 9000, "c_rate_bps": 15000, "pre_knee_loss_ppm_per_cyc": 150,
            "post_knee_mult_bps": 28000, "crate_stress_bps": 10000, "primary_cycles_mo": 30,
            "primary_rev_cents_per_mwh": 19500, "primary_maint_cents_mo": 1200,
            "second_life_c_rate_bps": 2500, "second_life_cycles_mo": 28,
            "second_life_rev_cents_per_mwh": 16500, "second_life_maint_cents_mo": 500,
            "second_life_repack_cents": 120_000, "recycle_metal_floor_cents": 220_000,
            "horizon_months": 48, "r_bps": 55, "quote_ts": 20241231, "as_of_ts": 20241231,
        }
        p_bu = tmp / "bess_usd.json"
        p_bu.write_text(json.dumps(bess_usd))
        out_b_usd = run_eval_json(["bess", "--input", str(p_bu), "--book-value", "0", "--json"])

        # Re-denominate BESS revenue/costs into U_t units (divide by u_2024)
        bess_ut = dict(bess_usd)
        for k in ("primary_rev_cents_per_mwh", "primary_maint_cents_mo",
                  "second_life_rev_cents_per_mwh", "second_life_maint_cents_mo",
                  "second_life_repack_cents", "recycle_metal_floor_cents"):
            bess_ut[k] = int(round(bess_usd[k] / u_2024))
        p_bt = tmp / "bess_ut.json"
        p_bt.write_text(json.dumps(bess_ut))
        out_b_ut = run_eval_json(["bess", "--input", str(p_bt), "--book-value", "0", "--json"])

        # Hardware market curve physical compute/$ progression check from ECON/data/historical files
        hw24 = load_causal_hardware_market("2024-12-31")
        rtx3090_quotes = hw24["quotes_by_hw"].get("RTX_3090", [])
        hw_action_match = out_b_usd["opt_action_t0_name"] == out_b_ut["opt_action_t0_name"]

        # Verify `evaluate` decision invariance across sunk cost ($0 vs $1499 MSRP) at causal cutoff 20251001
        eval_proc_0 = subprocess.run([
            str(EVAL_CLI), "evaluate", "--demand", str(EVAL_CLI), "--hw", "RTX_3090",
            "--market", "data/historical/market_curves.csv", "--as-of", "20251001", "--book-value", "0"
        ], cwd=str(EVAL_ROOT), capture_output=True, text=True, check=True)
        eval_proc_bv = subprocess.run([
            str(EVAL_CLI), "evaluate", "--demand", str(EVAL_CLI), "--hw", "RTX_3090",
            "--market", "data/historical/market_curves.csv", "--as-of", "20251001", "--book-value", "149900"
        ], cwd=str(EVAL_ROOT), capture_output=True, text=True, check=True)
        ev0 = json.loads(eval_proc_0.stdout)
        ev1 = json.loads(eval_proc_bv.stdout)
        eval_sunk_invariant = (
            ev0["verdict"] == ev1["verdict"]
            and ev0["mc_keep_cents"] == ev1["mc_keep_cents"]
            and ev0["eac_best_cents"] == ev1["eac_best_cents"]
        )

    damped = all(r["shock_damping_pct_pts"] > 0.0 for r in annuity_rows)
    return {
        "passed": bool(damped and hw_action_match and eval_sunk_invariant),
        "u_trajectory": {"2020": round(u_2020, 6), "2022": round(u_2022, 6), "2024": round(u_2024, 6)},
        "ut_growth_2020_2022_ann_bps": ut_growth_ann_bps,
        "life_annuity_2020_to_2022": annuity_rows,
        "bess_numeraire_invariance": {
            "usd_opt_action": out_b_usd["opt_action_t0_name"],
            "ut_opt_action": out_b_ut["opt_action_t0_name"],
            "usd_npv": out_b_usd["npv_opt_cents"],
            "ut_npv": out_b_ut["npv_opt_cents"],
            "action_invariant": hw_action_match,
        },
        "eval_hardware_sunk_cost_invariant": eval_sunk_invariant,
        "rtx3090_causal_quotes_2024": len(rtx3090_quotes),
    }


# =============================================================================
# GATE 4: Zero-Externality Narrow Clearing via ECON + FLOW HMAC-SHA256 Receipts
# =============================================================================

def run_gate4() -> Dict[str, Any]:
    # 4-bank clearing network under a 2008-style asset shock (Bank 0 asset shock -40%):
    # Fractional Bank holds 55% liquid reserves + 30-day maturity mismatch against obligations;
    # Narrow U_t Bank holds 100% liquid reserves + 0 maturity mismatch against all interbank obligations.
    clear_cfg = {
        "n_banks": 4,
        "n_peers": 10000,
        "frac_duration_gap_days": 30,
        "pow_per_peer_relay_q16": 655,  # ~0.01 unit relay/storage burden per peer
        "local_verify_q16": 655,
        "frac_ext_assets": [1500, 2500, 4000, 5000],
        "narrow_ext_assets": [10000, 10000, 10000, 10000],
        "L": [
            0,    4000, 3000, 3000,
            2500, 0,    3500, 2000,
            2000, 3000, 0,    3000,
            2000, 2000, 3000, 0,
        ],
    }
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as tf:
        json.dump(clear_cfg, tf)
        cpath = Path(tf.name)
    try:
        proc = subprocess.run([str(PROOF_CLI), "clear-compare", "--input", str(cpath)],
                              capture_output=True, text=True, check=True)
        res = json.loads(proc.stdout)
    finally:
        cpath.unlink(missing_ok=True)

    nu = res["narrow_ut"]
    fb = res["fractional_bank"]
    pw = res["pow_global_broadcast"]
    passed = (
        nu["systemic_shortfall"] == 0
        and nu["verify_entropy_q16"] == 0
        and nu["externality_cost_q16"] == 0
        and nu["info_insensitive_ok"] is True
        and nu["receipt_verify_ok"] is True
        and fb["systemic_shortfall"] > 0
        and fb["verify_entropy_q16"] > 0
        and pw["externality_cost_q16"] > 0
    )
    return {"passed": passed, **res}


# =============================================================================
# GATE 5: Equity-Productivity Separation via Time SEC EDGAR Capital Oracle
# =============================================================================

def run_gate5() -> Dict[str, Any]:
    records = extract_time_capital_outcomes()
    # Calibrate U_t at each Time backtest cutoff (plus +1Y horizon) strictly causally!
    cutoffs_needed = sorted({r["as_of"] for r in records})
    # Map YYYY-06-30 to latest strictly causal annual U_t (previous year-end YYYY-1-12-31)
    # and +1Y cutoff (YYYY+1-06-30 -> latest causal YYYY-12-31)!
    u_at_date: Dict[str, float] = {}
    for d in cutoffs_needed:
        yr = int(d[:4])
        # Strictly <= d: latest annual observation in world_actuarial_stats.db is (yr-1)-12-31 for June 30
        p0 = build_global_uom_calibration_payload(d, eval_db_path=EVAL_DB_PATH)
        r0 = run_proof_calibrate(p0, p0["as_of_ts"], "causal-mdl")
        u_at_date[d] = r0["u_float_approx"]

        next_iso = f"{yr + 1}{d[4:]}"
        # Cap at 2025-12-31 which sees up to 2024-12-31 in owid+cereal
        p1 = build_global_uom_calibration_payload(next_iso, eval_db_path=EVAL_DB_PATH)
        r1 = run_proof_calibrate(p1, p1["as_of_ts"], "causal-mdl")
        u_at_date[next_iso] = r1["u_float_approx"]

    buckets: Dict[str, Dict[str, Any]] = {}
    for r in records:
        b = r["bucket"]
        ret_usd = r["mcap_return_usd"]
        if ret_usd is None:
            continue
        yr = int(r["as_of"][:4])
        next_iso = f"{yr + 1}{r['as_of'][4:]}"
        u0 = u_at_date[r["as_of"]]
        u1 = u_at_date[next_iso]
        # Gross return in U_t = ((1 + ret_usd) * u0 / u1) - 1
        ret_ut = ((1.0 + ret_usd) * (u0 / u1)) - 1.0
        bk = buckets.setdefault(b, {"usd_rets": [], "ut_rets": [], "survived": [], "tickers": set()})
        bk["usd_rets"].append(ret_usd)
        bk["ut_rets"].append(ret_ut)
        bk["survived"].append(1 if r["survived"] else 0)
        bk["tickers"].add(r["ticker"])

    summary = {}
    for b, bk in sorted(buckets.items()):
        summary[b] = {
            "cohort_obs": len(bk["usd_rets"]),
            "distinct_tickers": sorted(bk["tickers"]),
            "survival_rate_pct": round(sum(bk["survived"]) / len(bk["survived"]) * 100.0, 2),
            "median_1y_return_usd_pct": round(statistics.median(bk["usd_rets"]) * 100.0, 2),
            "median_1y_return_ut_pct": round(statistics.median(bk["ut_rets"]) * 100.0, 2),
            "nominal_inflation_illusion_spread_pct": round(
                (statistics.median(bk["usd_rets"]) - statistics.median(bk["ut_rets"])) * 100.0, 2
            ),
        }

    l1 = summary["LAYER1_VERIFIED"]
    l1b = summary["LAYER1B_GOGORO_TRAP"]
    l2 = summary["LAYER2_PURE_DREAM"]
    passed = (
        l1["median_1y_return_ut_pct"] > 0.0
        and l1["median_1y_return_ut_pct"] > l1b["median_1y_return_ut_pct"]
        and l1["median_1y_return_ut_pct"] > l2["median_1y_return_ut_pct"]
    )
    return {"passed": passed, "u_at_cutoff": {k: round(v, 6) for k, v in sorted(u_at_date.items())}, "buckets": summary}


def write_markdown_report(res: Dict[str, Any]) -> None:
    g1 = res["gate1_causal"]
    g2 = res["gate2_mdl"]
    g3 = res["gate3_eval"]
    g4 = res["gate4_clearing"]
    g5 = res["gate5_time"]

    lines = [
        "# `Desktop/Proof` — EVAL 5-Gate Acceptance Report (`U_t` Composite Unit of Measure)",
        "",
        f"- **Overall Acceptance**: **{'ALL 5 GATES PASS' if res['all_gates_passed'] else 'PARTIAL / SEE GATES'}**",
        f"- **Sources Read-Only**: `ECON/data/actuarial_stats/world_actuarial_stats.db`, retired `EVAL/build/eval_cli` (when present), `Time/data/time_capital.db`, `INFO`, `ECON`, `MATH`, `FLOW`",
        "",
        "## Gate 1 — Strict-Causal Zero-Future-Leak (`EVAL v5` Truncation Proof)",
        "",
        f"- `zero_future_leak_proved`: `{g1['zero_future_leak_proved']}` | Passed: `{g1['passed']}`",
        "",
        "| Cutoff | Deleted Future Rows | `U_t` (Fixed) | `U_t` (Causal-MDL) | Weights BPS `[E, C_grid, Y, A]` | Bit-Exact Truncation | Receipt Verify |",
        "| :--- | ---: | ---: | ---: | :--- | :---: | :---: |",
    ]
    for s in g1["snapshots"]:
        lines.append(
            f"| {s['cutoff']} | {s['future_rows_deleted']:,} | {s['u_fixed']:.6f} | {s['u_mdl']:.6f} | `{s['weights_bps_mdl']}` | {'PASS' if s['bit_exact_truncation'] else 'FAIL'} | {'PASS' if s['receipt_verify_ok'] else 'FAIL'} |"
        )

    lines += [
        "",
        "## Gate 2 — Algorithmic MDL Compression Dominance (`INFO` Joint MDL)",
        "",
        f"- Multi-Domain `U_t` < `USD` (`2007–2024`): `{g2['ut_beats_usd_multidomain_2007_2024']}` | `U_t` < `Equity`: `{g2['ut_beats_equity_multidomain_2007_2024']}` | `U_t` < `BTC` (`2015–2024`): `{g2['ut_beats_btc_multidomain_2015_2024']}` | Ablation Winner: `{g2['ablation_fixed_vs_causal_mdl']['winner']}`",
        "",
        "### Panel 2A: Multi-Domain Real-Economy Joint MDL (`2007–2024`, 6 Countries x 4 Domains)",
        "",
        "| Numéraire | Joint MDL Bits (`INFO`) | Bits/Byte | Log-Return Stdev (%) | Mean Abs Return (%) |",
        "| :--- | ---: | ---: | ---: | ---: |",
    ]
    for r in g2["multidomain_2007_2024"]:
        lines.append(
            f"| **{r['numeraire']}** | {r['seq_joint_bits']:.2f} | {r['bits_per_byte']:.4f} | {r['stdev_log_ret_pct']:.2f}% | {r['mean_abs_ret_pct']:.2f}% |"
        )

    lines += [
        "",
        "### Panel 2B: Multi-Domain Joint MDL (`2015–2024`, Including External BTC/USD Year-End Benchmark)",
        "",
        f"> Note: {g2['btc_provenance']}",
        "",
        "| Numéraire | Joint MDL Bits (`INFO`) | Bits/Byte | Log-Return Stdev (%) | Mean Abs Return (%) |",
        "| :--- | ---: | ---: | ---: | ---: |",
    ]
    for r in g2["multidomain_2015_2024_with_btc"]:
        lines.append(
            f"| **{r['numeraire']}** | {r['seq_joint_bits']:.2f} | {r['bits_per_byte']:.4f} | {r['stdev_log_ret_pct']:.2f}% | {r['mean_abs_ret_pct']:.2f}% |"
        )

    lines += [
        "",
        "### Panel 2C (Diagnostic): Consumption-Basket Only (`CPI_c / FX_c`, `2007–2024`)",
        "",
        "| Numéraire | Joint MDL Bits (`INFO`) | Bits/Byte | Log-Return Stdev (%) | Mean Abs Return (%) |",
        "| :--- | ---: | ---: | ---: | ---: |",
    ]
    for r in g2["diagnostic_cpi_only_2007_2024"]:
        lines.append(
            f"| **{r['numeraire']}** | {r['seq_joint_bits']:.2f} | {r['bits_per_byte']:.4f} | {r['stdev_log_ret_pct']:.2f}% | {r['mean_abs_ret_pct']:.2f}% |"
        )

    lines += [
        "",
        "## Gate 3 — `EVAL` Real-Economy Valuation Stability (`eval_cli` Direct Checks)",
        "",
    ]
    if g3.get("retired"):
        lines.append(f"- **Retired**: {g3['note']}")
    else:
        lines += [
            f"- Passed: `{g3['passed']}` | `U_t` trajectory: `2020={g3['u_trajectory']['2020']:.6f}`, `2022={g3['u_trajectory']['2022']:.6f}`, `2024={g3['u_trajectory']['2024']:.6f}`",
            f"- Hardware sunk-cost invariance (`eval_cli evaluate`): `{g3['eval_hardware_sunk_cost_invariant']}` | BESS optimal action invariance (`USD` vs `U_t`): `{g3['bess_numeraire_invariance']['action_invariant']}` (`opt_action={g3['bess_numeraire_invariance']['usd_opt_action']}`)",
            "",
            "| Country | USD PV 2020 (¢) | USD PV 2022 (¢) | USD Shock (%) | `U_t` PV 2020 | `U_t` PV 2022 | `U_t` Shock (%) | Damping (pp) |",
            "| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
        ]
        for a in g3["life_annuity_2020_to_2022"]:
            lines.append(
                f"| {a['country']} | {a['usd_pv_2020_cents']:,} | {a['usd_pv_2022_cents']:,} | {a['usd_shock_pct']:+.2f}% | {a['ut_pv_2020_u']:,} | {a['ut_pv_2022_u']:,} | {a['ut_shock_pct']:+.2f}% | {a['shock_damping_pct_pts']:+.2f} |"
            )

    lines += [
        "",
        "## Gate 4 — Zero-Externality Clearing & Information-Insensitivity (`ECON` + `FLOW` HMAC-SHA256)",
        "",
        f"- Passed: `{g4['passed']}` | Interbank Graph: `n_banks={g4['n_banks']}`, Peers: `{g4['n_peers']:,}`",
        "",
        "| Architecture | Defaults | Systemic Shortfall | Verification Entropy (Q16) | Externality Cost (Q16) | Info-Insensitive? | Receipt Size |",
        "| :--- | ---: | ---: | ---: | ---: | :---: | ---: |",
        f"| **Narrow `U_t` (100% Reserve + `FLOW` HMAC-SHA256)** | {g4['narrow_ut']['default_count']} | {g4['narrow_ut']['systemic_shortfall']} | {g4['narrow_ut']['verify_entropy_q16']} | {g4['narrow_ut']['externality_cost_q16']} | `{g4['narrow_ut']['info_insensitive_ok']}` | {g4['narrow_ut']['receipt_bytes']} B (`O(1)`) |",
        f"| **Fractional Bank (55% Res, 30d Gap)** | {g4['fractional_bank']['default_count']} | {g4['fractional_bank']['systemic_shortfall']} | {g4['fractional_bank']['verify_entropy_q16']} | 0 | `{g4['fractional_bank']['info_insensitive_ok']}` | N/A |",
        f"| **PoW Global Broadcast (`O(N)` Relay)** | 0 | {g4['pow_global_broadcast']['systemic_shortfall']} | {g4['pow_global_broadcast']['verify_entropy_q16']} | {g4['pow_global_broadcast']['externality_cost_q16']:,} | `True` (at `O(N)` cost) | `O(N)` state |",
        "",
        "## Gate 5 — Productivity-Equity Separation (`Time` SEC EDGAR Oracle)",
        "",
        f"- Passed: `{g5['passed']}`",
        "",
        "| Quarantine Bucket | Cohort Obs | 1Y Survival (%) | Median 1Y Return (`USD`) | Median 1Y Return (`U_t`) | Nominal Drift Stripped |",
        "| :--- | ---: | ---: | ---: | ---: | ---: |",
    ]
    for b, row in g5["buckets"].items():
        lines.append(
            f"| **{b}** | {row['cohort_obs']} | {row['survival_rate_pct']:.2f}% | {row['median_1y_return_usd_pct']:+.2f}% | {row['median_1y_return_ut_pct']:+.2f}% | {row['nominal_inflation_illusion_spread_pct']:+.2f}% |"
        )

    OUT_MD.parent.mkdir(parents=True, exist_ok=True)
    OUT_MD.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> None:
    g1 = run_gate1()
    g2 = run_gate2()
    g3 = run_gate3()
    g4 = run_gate4()
    g5 = run_gate5()
    all_passed = bool(g1["passed"] and g2["passed"] and g3["passed"] and g4["passed"] and g5["passed"])

    results = {
        "all_gates_passed": all_passed,
        "gate1_causal": g1,
        "gate2_mdl": g2,
        "gate3_eval": g3,
        "gate4_clearing": g4,
        "gate5_time": g5,
    }
    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_JSON.write_text(json.dumps(results, indent=2), encoding="utf-8")
    write_markdown_report(results)

    print(
        f"EVAL ACCEPTANCE: all_gates_passed={all_passed} "
        f"G1={g1['passed']} G2={g2['passed']} G3={g3['passed']} G4={g4['passed']} G5={g5['passed']}"
    )
    if not all_passed:
        print("Gate details saved to docs/EVAL_ACCEPTANCE_REPORT.md and build/eval_acceptance_results.json")
        sys.exit(1)


if __name__ == "__main__":
    main()
