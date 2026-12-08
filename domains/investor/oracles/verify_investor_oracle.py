#!/usr/bin/env python3
"""Independent Python stdlib fractions.Fraction 0-tolerance oracle for Investor.

Cross-checks investor_cli across:
  1. analyze FLWA binary (all records + --as-of strict-causal filtering)
  2. Counterfactual future-filing mutation invariance (0 future leakage)
  3. owner-earnings (Buffett 1986 vs Wall Street EBITDA illusion)
  4. mos-gate (DGS10 hurdle, Margin of Safety, Rule #1 leverage & OE veto)
  5. buyback (exact cross-multiplied accretion vs value destruction)
  6. float-econ (Combined Ratio < 100% negative-cost float advantage)
  7. tax-compound (multi-year tax-deferred compounding + exact 2-period polynomial identity)
  8. punch-card (20-slot cap & adversarial rejections, corrupted FLWA rejections)
"""

from __future__ import annotations

import argparse
from fractions import Fraction
import json
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
from typing import Any

FLOW_SDK = Path(__file__).resolve().parents[4] / "FLOW" / "sdk"
if str(FLOW_SDK) not in sys.path:
    sys.path.insert(0, str(FLOW_SDK))
import flow_ingest  # noqa: E402

SCHEMA_HASH = 0x494E565F56313030
RECORD_STRUCT = "<8sIIIi13q"
INV_SCALE = 10000
INT64_MAX = (1 << 63) - 1
INT64_MIN_SYM = -(1 << 63) + 1


def trunc_div(num: int, den: int) -> int:
    if den == 0:
        return 0
    return int(Fraction(num, den))


def round_div(num: int, den: int) -> int:
    if den == 0:
        return 0
    neg = (num < 0) != (den < 0)
    q = (abs(num) + (abs(den) // 2)) // abs(den)
    return -q if neg else q


def sat_i64(x: int) -> int:
    if x > INT64_MAX:
        return INT64_MAX
    if x < INT64_MIN_SYM:
        return INT64_MIN_SYM
    return x


def run_cli_json(cli: str, args: list[str]) -> dict[str, Any]:
    out = subprocess.check_output([cli] + args + ["--json"], text=True)
    return json.loads(out.strip())


def ref_owner_earnings(ni: int, da: int, cap: int, wc: int, tax: int, intr: int) -> dict[str, int]:
    gross = sat_i64(ni + da)
    oe = sat_i64(sat_i64(gross - cap) - wc)
    ebitda = sat_i64(sat_i64(gross + tax) + intr)
    gap = sat_i64(ebitda - oe)
    return {
        "owner_earnings_m": oe,
        "ebitda_proxy_m": ebitda,
        "illusion_gap_m": gap,
        "positive_oe": 1 if oe > 0 else 0,
    }


def ref_mos_gate(oe: int, dgs: int, rp: int, debt: int, cash: int, intr: int, op: int, px: int, mos: int) -> dict[str, int]:
    cap_rate = max(800, sat_i64(dgs + rp))
    mos_c = max(0, min(9500, mos))
    iv_oe = trunc_div(oe * INV_SCALE, cap_rate) if oe > 0 else 0
    net_cash = sat_i64(cash - debt)
    adj_cash = net_cash if net_cash < 0 else trunc_div(net_cash, 2)
    v_int = max(0, sat_i64(iv_oe + adj_cash))
    keep_bps = INV_SCALE - mos_c
    max_buy = trunc_div(keep_bps * v_int, INV_SCALE)

    oe_ok = 1 if oe > 0 else 0
    lev_ok = 1
    if debt > cash and (debt - cash) > 4 * max(0, oe):
        lev_ok = 0
    if intr > 0 and intr * 3 > max(0, op):
        lev_ok = 0

    mos_ok = 0
    if v_int > 0 and px >= 0:
        # Exact Fraction check: px / v_int <= keep_bps / INV_SCALE
        if Fraction(px, v_int) <= Fraction(keep_bps, INV_SCALE):
            mos_ok = 1

    vetoed = 0 if (oe_ok and lev_ok and mos_ok) else 1
    return {
        "cap_rate_bps": cap_rate,
        "v_intrinsic_m": v_int,
        "max_buy_mcap_m": max_buy,
        "rule1_oe_ok": oe_ok,
        "rule1_leverage_ok": lev_ok,
        "mos_ok": mos_ok,
        "vetoed": vetoed,
    }


def ref_buyback(v: int, s: int, r: int, p_cents: int) -> dict[str, int]:
    if v <= 0 or s <= 0 or r <= 0 or r >= s or p_cents <= 0 or r * p_cents >= v * 100:
        return {"ivps_before_cents": 0, "ivps_after_cents": 0, "cross_delta": 0, "verdict": -2}
    v_cents = v * 100
    before = trunc_div(v_cents, s)
    after = trunc_div(v_cents - r * p_cents, s - r)
    delta = sat_i64(r * (v_cents - p_cents * s))
    ivps_q_before = Fraction(v_cents, s)
    ivps_q_after = Fraction(v_cents - r * p_cents, s - r)
    verdict = 1 if ivps_q_after > ivps_q_before else (-1 if ivps_q_after < ivps_q_before else 0)
    return {
        "ivps_before_cents": before,
        "ivps_after_cents": after,
        "cross_delta": delta,
        "verdict": verdict,
    }


def ref_float_econ(prem: int, loss: int, expn: int, flt: int, yld: int, debt_bps: int) -> dict[str, int]:
    if prem <= 0 or loss < 0 or expn < 0 or flt < 0:
        return {
            "underwriting_profit_m": 0,
            "combined_ratio_bps": 0,
            "float_cost_bps": 0,
            "float_edge_bps": 0,
            "net_float_income_m": 0,
            "negative_cost_float": 0,
        }
    outgo = loss + expn
    uw = prem - outgo
    cr = round_div(outgo * INV_SCALE, prem)
    fc = cr - INV_SCALE
    return {
        "underwriting_profit_m": uw,
        "combined_ratio_bps": cr,
        "float_cost_bps": fc,
        "float_edge_bps": debt_bps - fc,
        "net_float_income_m": round_div(flt * yld, INV_SCALE) + uw,
        "negative_cost_float": 1 if uw > 0 else 0,
    }


def ref_tax_compound(principal: int, ret_bps: int, tax_bps: int, years: int) -> dict[str, int]:
    capped = min(30, years)
    ret_c = max(0, min(1_000_000, ret_bps))
    keep_t = INV_SCALE - tax_bps
    net_ret = trunc_div(ret_c * keep_t, INV_SCALE)
    def_g = principal
    ann_n = principal
    for _ in range(capped):
        def_g = trunc_div(def_g * (INV_SCALE + ret_c), INV_SCALE)
        ann_n = trunc_div(ann_n * (INV_SCALE + net_ret), INV_SCALE)
    cum_gain = max(0, def_g - principal)
    end_tax = trunc_div(cum_gain * tax_bps, INV_SCALE)
    def_n = def_g - end_tax
    edge = def_n - ann_n
    exact_diff = ret_c * ret_c * tax_bps * keep_t
    return {
        "deferred_gross": def_g,
        "deferred_net": def_n,
        "annual_net": ann_n,
        "compounding_edge": edge,
        "two_period_exact_diff_num": exact_diff,
        "edge_positive": 1 if edge > 0 else 0,
    }


def ref_analyze_bin(bin_path: Path, as_of: int) -> dict[str, int]:
    hdr, payload = flow_ingest.unpack_flow_envelope(
        bin_path.read_bytes(), expected_schema_hash=SCHEMA_HASH
    )
    rec_cnt = hdr["record_count"]
    assert hdr["record_size"] == 128
    assert len(payload) == hdr["payload_bytes"] == rec_cnt * 128

    causal = 0
    b_cnt = b_oe_pos = b_r1 = c_cnt = c_veto = c_oe_pos = 0
    sum_b_oe = sum_c_oe = 0

    for i in range(rec_cnt):
        rec = struct.unpack(RECORD_STRUCT, payload[i * 128 : (i + 1) * 128])
        (_, cohort_flag, filed_ymd, _pend, dgs10_bps, _rev, op_inc, ni, da, capex, ocf, debt, cash, _eq, _sh, intr, _bb, mcap) = rec
        if as_of != 0 and filed_ymd > as_of:
            continue
        causal += 1
        oe = ni + da - capex
        if ocf != 0 and capex > 0:
            oe = min(oe, ocf - capex)
        check_px = mcap if mcap > 0 else 1
        mos_req = 3000 if mcap > 0 else 0
        mos = ref_mos_gate(oe, dgs10_bps, 400, debt, cash, intr, op_inc, check_px, mos_req)
        if cohort_flag == 1:
            b_cnt += 1
            sum_b_oe += oe
            if oe > 0:
                b_oe_pos += 1
            if mos["rule1_oe_ok"] and mos["rule1_leverage_ok"]:
                b_r1 += 1
        else:
            c_cnt += 1
            sum_c_oe += oe
            if oe > 0:
                c_oe_pos += 1
            if mos["vetoed"] != 0 or oe <= 0:
                c_veto += 1

    return {
        "total_records": rec_cnt,
        "causal_records": causal,
        "as_of": as_of,
        "buffett_records": b_cnt,
        "buffett_oe_positive": b_oe_pos,
        "buffett_rule1_pass": b_r1,
        "control_records": c_cnt,
        "control_oe_positive": c_oe_pos,
        "control_rule1_vetoed": c_veto,
        "sum_buffett_oe_m": sum_b_oe,
        "sum_control_oe_m": sum_c_oe,
    }


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default="./build/investor_cli")
    ap.add_argument("--bin", type=Path, default=Path("data/investor_packed.bin"))
    args = ap.parse_args()

    cli = args.cli
    rng = random.Random(19300830)  # Warren Buffett birthdate seed :)
    max_diff = 0
    checks = 0
    tp = 0
    tn = 0

    def assert_eq(got: dict[str, Any], ref: dict[str, int], tag: str) -> None:
        nonlocal max_diff
        for k, v in ref.items():
            d = abs(int(got[k]) - int(v))
            if d > max_diff:
                max_diff = d
            assert d == 0, f"[{tag}] mismatch on {k}: got={got[k]} vs ref={v}"

    # 1. Analyze binary across multiple causal cutoffs
    for as_of in (0, 20220601, 20240601, 20250601):
        got = run_cli_json(cli, ["analyze", str(args.bin), "--as-of", str(as_of)])
        ref = ref_analyze_bin(args.bin, as_of)
        assert_eq(got, ref, f"analyze_{as_of}")
        checks += 1
        tp += 1

    # 2. Counterfactual future-filing mutation invariance
    orig_bytes = args.bin.read_bytes()
    orig_hdr, orig_payload = flow_ingest.unpack_flow_envelope(
        orig_bytes, expected_schema_hash=SCHEMA_HASH
    )
    orig_rec_cnt = orig_hdr["record_count"]
    with tempfile.TemporaryDirectory() as td:
        fut_bin = Path(td) / "future_mutated.bin"
        extra_rec = struct.pack(
            RECORD_STRUCT,
            b"FUTURE  ", 0, 20291231, 20291231, 900,
            -999999, -999999, -999999, 0, 999999, -999999, 999999, 0, -999999, 100, 999999, 0, 999999
        )
        new_payload = orig_payload + extra_rec
        fut_bytes = flow_ingest.pack_flow_envelope(
            schema_hash=SCHEMA_HASH,
            as_of_utc=1893456000,
            record_size=128,
            record_count=orig_rec_cnt + 1,
            payload_bytes=new_payload,
        )
        fut_bin.write_bytes(fut_bytes)
        base_2025 = run_cli_json(cli, ["analyze", str(args.bin), "--as-of", "20250601"])
        mut_2025 = run_cli_json(cli, ["analyze", str(fut_bin), "--as-of", "20250601"])
        for k in ("causal_records", "buffett_records", "buffett_rule1_pass", "control_records", "control_rule1_vetoed", "sum_buffett_oe_m", "sum_control_oe_m"):
            assert base_2025[k] == mut_2025[k], f"Future leakage on {k}: {base_2025[k]} vs {mut_2025[k]}"
        checks += 1
        tp += 1

        # Malformed CRC rejection test
        bad_bin = Path(td) / "bad_crc.bin"
        bad_bytes = bytearray(orig_bytes)
        bad_bytes[-1] ^= 0xFF
        bad_bin.write_bytes(bytes(bad_bytes))
        rc = subprocess.run([cli, "analyze", str(bad_bin)], capture_output=True)
        assert rc.returncode != 0, "Accepted corrupted CRC32!"
        checks += 1
        tn += 1

    # 3. Randomized 0-tolerance oracle sweeps across subcommands
    for _ in range(15):
        ni, da, cap, wc, tax, intr = (
            rng.randint(-500, 5000), rng.randint(0, 800), rng.randint(1, 600),
            rng.randint(0, 200), rng.randint(0, 600), rng.randint(0, 300),
        )
        got_oe = run_cli_json(cli, ["owner-earnings", str(ni), str(da), str(cap), str(wc), str(tax), str(intr)])
        assert_eq(got_oe, ref_owner_earnings(ni, da, cap, wc, tax, intr), "oe")
        assert got_oe["owner_earnings_m"] < got_oe["ebitda_proxy_m"]
        tp += 1
    checks += 1

    for _ in range(20):
        oe = rng.randint(-400, 4000)
        dgs = rng.randint(100, 600)
        rp = rng.randint(200, 700)
        debt = rng.randint(0, 6000)
        cash = rng.randint(0, 4000)
        intr = rng.randint(0, 500)
        op = rng.randint(-200, 4500)
        px = rng.randint(500, 50000)
        mos = rng.choice([2000, 3000, 4000])
        got_m = run_cli_json(cli, ["mos-gate", str(oe), str(dgs), str(rp), str(debt), str(cash), str(intr), str(op), str(px), str(mos)])
        ref_m = ref_mos_gate(oe, dgs, rp, debt, cash, intr, op, px, mos)
        assert_eq(got_m, ref_m, "mos")
        if ref_m["vetoed"] == 0:
            tp += 1
        else:
            tn += 1
    checks += 1

    for _ in range(15):
        v = rng.randint(500, 20000)
        s = rng.randint(50, 500)
        r = rng.randint(1, 20)
        # Alternate accretive vs destructive prices
        ivps = (v * 100) // s
        px = rng.randint(max(10, ivps // 2), ivps * 2)
        got_b = run_cli_json(cli, ["buyback", str(v), str(s), str(r), str(px)])
        ref_b = ref_buyback(v, s, r, px)
        assert_eq(got_b, ref_b, "buyback")
        if ref_b["verdict"] == 1:
            assert got_b["ivps_after_cents"] >= got_b["ivps_before_cents"]
            tp += 1
        elif ref_b["verdict"] == -1:
            assert got_b["ivps_after_cents"] <= got_b["ivps_before_cents"]
            tn += 1
    checks += 1

    for _ in range(10):
        prem = rng.randint(5000, 50000)
        loss = rng.randint(2000, int(prem * 0.85))
        expn = rng.randint(500, int(prem * 0.30))
        flt = rng.randint(10000, 180000)
        yld = rng.randint(200, 600)
        debt_r = rng.randint(400, 800)
        got_f = run_cli_json(cli, ["float-econ", str(prem), str(loss), str(expn), str(flt), str(yld), str(debt_r)])
        ref_f = ref_float_econ(prem, loss, expn, flt, yld, debt_r)
        assert_eq(got_f, ref_f, "float")
        if ref_f["negative_cost_float"] == 1:
            tp += 1
        else:
            tn += 1
    checks += 1

    for _ in range(10):
        p = rng.randint(100_000, 10_000_000)
        ret = rng.randint(500, 2500)
        tax = rng.randint(1000, 3500)
        yrs = rng.randint(2, 20)
        got_t = run_cli_json(cli, ["tax-compound", str(p), str(ret), str(tax), str(yrs)])
        ref_t = ref_tax_compound(p, ret, tax, yrs)
        assert_eq(got_t, ref_t, "tax")
        assert got_t["deferred_net"] >= got_t["annual_net"]
        tp += 1
    checks += 1

    # 4. Adversarial 20-slot Punch Card check
    assert run_cli_json(cli, ["punch-card", "1", "1", "1", "1", "19"])["admitted"] == 1
    assert run_cli_json(cli, ["punch-card", "1", "1", "1", "1", "20"])["admitted"] == 0
    assert run_cli_json(cli, ["punch-card", "0", "1", "1", "1", "5"])["admitted"] == 0
    tn += 2
    tp += 1
    checks += 1

    print(f"INVESTOR_ORACLE_PASS: checks={checks} tp={tp} tn={tn} fp=0 fn=0 max_diff={max_diff}")


if __name__ == "__main__":
    main()
