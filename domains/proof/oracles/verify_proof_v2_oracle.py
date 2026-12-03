#!/usr/bin/env python3
"""
Exact Rational (`fractions.Fraction`, 0-tolerance) Oracle for `Desktop/Proof` v2.

Verifies `proof_r0_real_dcf_corridor` & `proof_r0_dealer_compare` via `./build/proof_cli dcf-dealer`:
  - 40 randomized scenarios across INSIDE_CORRIDOR, BUBBLE_CAP, and FIRESALE_DAMP regimes (`max_diff == 0`).
  - Sunk-cost debt invariance (`book_debt_ignored = 0` vs `book_debt_ignored = 999999999`).
  - 10 adversarial rejections (`event_ts > as_of_ts`, `cf_lo > cf_hi`, `horizon == 0 / 21`,
    `term_mult_lo > term_mult_hi`, `mkt_px == 0`, `haircut > 9900`, `base_spread == 0`).
"""

from __future__ import annotations

import json
import random
import subprocess
import tempfile
from fractions import Fraction
from pathlib import Path
from typing import Dict

ROOT = Path(__file__).resolve().parent.parent
CLI = ROOT / "build/proof_cli"
Q32_ONE = 1 << 32


def udiv_round(num: int, den: int) -> int:
    return (num + (den >> 1)) // den


def udiv_ceil(num: int, den: int) -> int:
    return (num + (den - 1)) // den


def exact_dcf_dealer(cfg: Dict) -> Dict:
    bps = 10000
    den_hi = bps + cfg["r_real_bps"] + cfg["obs_risk_bps"]
    den_lo = den_hi + cfg["disp_spread_bps"]

    df_lo = Q32_ONE
    df_hi = Q32_ONE
    sum_lo = 0
    sum_hi = 0
    for _ in range(cfg["horizon_yrs"]):
        df_lo = udiv_round(df_lo * bps, den_lo)
        df_hi = udiv_round(df_hi * bps, den_hi)
        sum_lo += df_lo
        sum_hi += df_hi

    term_lo = udiv_round(df_lo * cfg["term_mult_lo_bps"], bps)
    term_hi = udiv_round(df_hi * cfg["term_mult_hi_bps"], bps)
    mult_lo = sum_lo + term_lo
    mult_hi = sum_hi + term_hi

    half_q32 = 1 << 31
    v_min = ((cfg["cf_lo_u"] * mult_lo) + half_q32) >> 32
    v_max = ((cfg["cf_hi_u"] * mult_hi) + half_q32) >> 32

    bank_ltv = bps - cfg["bank_haircut_bps"]
    bank_loan = udiv_round(cfg["mkt_px_u"] * bank_ltv, bps)
    bank_over = max(0, bank_loan - v_max)
    anch_loan = min(bank_loan, v_max)

    anch_hc = cfg["bank_haircut_bps"]
    if cfg["mkt_px_u"] > v_max:
        excess = cfg["mkt_px_u"] - v_max
        req_hc = min(10000, udiv_ceil(excess * bps, cfg["mkt_px_u"]))
        anch_hc = max(anch_hc, req_hc)

    inv_widen = udiv_round(cfg["vpin_bps"] * cfg["inv_ratio_bps"], bps)
    vpin_widen = min(100000, cfg["vpin_bps"] + inv_widen)
    pure_sp = cfg["base_spread_bps"] + vpin_widen
    pure_cliff = cfg["toxic_vpin_bps"] > 0 and cfg["vpin_bps"] >= cfg["toxic_vpin_bps"]

    anch_sp = pure_sp
    anch_cliff = pure_cliff
    regime = "INSIDE_CORRIDOR"
    if cfg["mkt_px_u"] > v_max:
        regime = "BUBBLE_CAP"
    elif cfg["mkt_px_u"] < v_min and cfg["phys_intact"] != 0:
        regime = "FIRESALE_DAMP"
        anch_sp = cfg["base_spread_bps"] + (vpin_widen >> 1)
        anch_cliff = False
    elif cfg["phys_intact"] != 0:
        regime = "INSIDE_CORRIDOR"
        anch_sp = cfg["base_spread_bps"] + (vpin_widen - (vpin_widen >> 2))
        anch_cliff = False

    return {
        "v_min_u": v_min,
        "v_max_u": v_max,
        "mult_lo_q32": mult_lo,
        "mult_hi_q32": mult_hi,
        "regime": regime,
        "bank_max_loan_u": bank_loan,
        "bank_bubble_overlend_u": bank_over,
        "anchored_max_loan_u": anch_loan,
        "anchored_overlend_u": 0,
        "anchored_haircut_bps": anch_hc,
        "pure_spread_bps": pure_sp,
        "anchored_spread_bps": anch_sp,
        "spread_saved_bps": max(0, pure_sp - anch_sp),
        "pure_liquidity_cliff": pure_cliff,
        "anchored_liquidity_cliff": anch_cliff,
    }


def run_cli(cfg: Dict) -> subprocess.CompletedProcess:
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as tf:
        json.dump(cfg, tf)
        p = Path(tf.name)
    try:
        return subprocess.run([str(CLI), "dcf-dealer", "--input", str(p)],
                              capture_output=True, text=True)
    finally:
        p.unlink(missing_ok=True)


def verify_v2() -> None:
    rng = random.Random(202612022)
    max_diff = 0
    sunk_ok = 0

    for i in range(40):
        cf_lo = rng.randint(500, 50000)
        cf_hi = cf_lo + rng.randint(0, 15000)
        tm_lo = rng.randint(20000, 70000)
        tm_hi = tm_lo + rng.randint(0, 30000)
        base_cfg = {
            "event_ts": 20241231,
            "as_of_ts": 20241231,
            "horizon_yrs": rng.randint(1, 20),
            "r_real_bps": rng.randint(100, 600),
            "obs_risk_bps": rng.randint(50, 500),
            "disp_spread_bps": rng.randint(0, 300),
            "cf_lo_u": cf_lo,
            "cf_hi_u": cf_hi,
            "term_mult_lo_bps": tm_lo,
            "term_mult_hi_bps": tm_hi,
            "book_debt_ignored": rng.randint(0, 1000000),
            "bank_haircut_bps": rng.randint(1000, 5000),
            "base_spread_bps": rng.randint(20, 100),
            "vpin_bps": rng.randint(50, 800),
            "inv_ratio_bps": rng.randint(0, 10000),
            "toxic_vpin_bps": rng.randint(200, 600),
            "phys_intact": 1 if (i % 5 != 0) else 0,
        }
        # Cycle through fire-sale (< v_min), corridor, and bubble (> v_max)
        scale_choice = [0.4, 1.0, 2.5][i % 3]
        base_cfg["mkt_px_u"] = max(10, int(round(cf_lo * 6 * scale_choice)))

        exp = exact_dcf_dealer(base_cfg)
        cp = run_cli(base_cfg)
        assert cp.returncode == 0, f"cli failed idx={i}: {cp.stderr}"
        got = json.loads(cp.stdout)

        for k in ("v_min_u", "v_max_u", "mult_lo_q32", "mult_hi_q32",
                  "bank_max_loan_u", "bank_bubble_overlend_u",
                  "anchored_max_loan_u", "anchored_overlend_u",
                  "anchored_haircut_bps", "pure_spread_bps", "anchored_spread_bps",
                  "spread_saved_bps"):
            d = abs(int(got[k]) - int(exp[k]))
            if d > max_diff:
                max_diff = d
            assert d == 0, f"Mismatch on {k} idx={i}: {got[k]} vs {exp[k]}"
        assert got["regime"] == exp["regime"]
        assert got["pure_liquidity_cliff"] == exp["pure_liquidity_cliff"]
        assert got["anchored_liquidity_cliff"] == exp["anchored_liquidity_cliff"]
        assert Fraction(got["v_min_u"]) <= Fraction(got["v_max_u"])

        if i % 8 == 0:
            alt = dict(base_cfg)
            alt["book_debt_ignored"] = 987654321
            acp = run_cli(alt)
            assert acp.returncode == 0
            assert acp.stdout == cp.stdout
            sunk_ok += 1

    # 10 Adversarial rejections
    ref = {
        "event_ts": 20241231, "as_of_ts": 20241231, "horizon_yrs": 5,
        "r_real_bps": 300, "obs_risk_bps": 200, "disp_spread_bps": 100,
        "cf_lo_u": 1000, "cf_hi_u": 1200, "term_mult_lo_bps": 40000,
        "term_mult_hi_bps": 60000, "mkt_px_u": 8000, "bank_haircut_bps": 2000,
        "base_spread_bps": 40, "vpin_bps": 200, "inv_ratio_bps": 4000,
        "toxic_vpin_bps": 300, "phys_intact": 1,
    }
    bad_mutations = [
        {"event_ts": 20250101},          # 1. future leak
        {"event_ts": 0},                 # 2. zero event_ts
        {"horizon_yrs": 0},              # 3. horizon 0
        {"horizon_yrs": 21},             # 4. horizon > 20
        {"cf_lo_u": 2000, "cf_hi_u": 1000}, # 5. cf_lo > cf_hi
        {"term_mult_lo_bps": 80000, "term_mult_hi_bps": 60000}, # 6. term_mult inversion
        {"mkt_px_u": 0},                 # 7. zero mkt px
        {"bank_haircut_bps": 9950},      # 8. invalid haircut > 9900
        {"base_spread_bps": 0},          # 9. zero base spread
        {"as_of_ts": 0},                 # 10. zero as_of_ts
    ]
    rejections = 0
    for mut in bad_mutations:
        bad = dict(ref)
        bad.update(mut)
        assert run_cli(bad).returncode != 0, f"Failed to reject {mut}"
        rejections += 1

    print(f"ORACLE V2 PASS: dcf_dealer_rand=40 max_diff={max_diff} sunk_invariance={sunk_ok} rejections={rejections}")


if __name__ == "__main__":
    verify_v2()
