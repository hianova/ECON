#!/usr/bin/env python3
"""Independent stdlib fractions.Fraction 0-tolerance oracle & strict-causal ECON actuarial_stats DB
cross-check for `econ_ibnr_asl_ring0` (`ibnr-gate`, `asl-gate`, `ibnr-asl`).
"""

from __future__ import annotations

import argparse
from fractions import Fraction
import json
import math
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
from typing import Any


DEFAULT_EVAL_DB = Path(__file__).resolve().parent.parent / "data/actuarial_stats/world_actuarial_stats.db"


def _run_cli_json(cli_path: str, subcmd: str, spec_path: str, extra_args: list[str] | None = None) -> dict[str, Any]:
    with tempfile.NamedTemporaryFile(suffix=".json", delete=False) as tf:
        out_p = tf.name
    try:
        cmd = [cli_path, subcmd, spec_path] + (extra_args or []) + ["--json", out_p]
        subprocess.run(cmd, check=True, capture_output=True, text=True)
        with open(out_p, "r") as f:
            return json.load(f)
    finally:
        if os.path.exists(out_p):
            os.remove(out_p)


def fraction_ibnr_oracle(spec: dict[str, Any]) -> dict[str, Any]:
    n = int(spec["n_years"])
    case_inc = int(spec.get("case_included_in_tri", 1))
    req_mono = int(spec.get("require_monotone_ldf", 1))
    S = int(spec.get("factor_scale", 1_000_000))
    tail_f = int(spec.get("tail_factor_scaled", S))
    lmin = int(spec.get("ldf_min_scaled", S))
    lmax = int(spec.get("ldf_max_scaled", 5 * S))
    tri = [int(x) for x in spec["tri"]]
    paid = [int(x) for x in spec["paid_to_date"]]
    case_res = [int(x) for x in spec["case_reserve"]]
    prem = [int(x) for x in spec["earned_premium"]]
    elr = [int(x) for x in spec["elr_scaled"]]
    ibnr_held = int(spec["ibnr_held"])

    for i in range(n):
        d = n - 1 - i
        expected_diag = (paid[i] + case_res[i]) if case_inc else paid[i]
        assert tri[i * n + d] == expected_diag

    nums: list[int] = []
    dens: list[int] = []
    ldf_bounded = True
    ldf_monotone = True
    for j in range(n - 1):
        rows = n - 1 - j
        den_j = sum(tri[i * n + j] for i in range(rows))
        num_j = sum(tri[i * n + j + 1] for i in range(rows))
        assert den_j > 0
        nums.append(num_j)
        dens.append(den_j)
        ratio = Fraction(num_j * S, den_j)
        if ratio < Fraction(lmin) or ratio > Fraction(lmax):
            ldf_bounded = False
        if j > 0 and Fraction(nums[j - 1], dens[j - 1]) < Fraction(num_j, den_j):
            ldf_monotone = False

    link_ratio_ok = 1 if (ldf_bounded and (req_mono == 0 or ldf_monotone)) else 0
    ldf_floor = [math.floor(Fraction(nums[j] * S, dens[j])) for j in range(n - 1)]
    ldf_ceil = [math.ceil(Fraction(nums[j] * S, dens[j])) for j in range(n - 1)]

    cdf_lo = [0] * n
    cdf_hi = [0] * n
    cdf_lo[n - 1] = tail_f
    cdf_hi[n - 1] = tail_f
    for j in range(n - 2, -1, -1):
        cdf_lo[j] = math.floor(Fraction(cdf_lo[j + 1] * nums[j], dens[j]))
        cdf_hi[j] = math.ceil(Fraction(cdf_hi[j + 1] * nums[j], dens[j]))

    ult_cl_lo = 0
    ult_cl_hi = 0
    ult_bf_lo = 0
    ult_bf_hi = 0
    for i in range(n):
        d = n - 1 - i
        c_diag = tri[i * n + d]
        ult_cl_lo += math.floor(Fraction(c_diag * cdf_lo[d], S))
        ult_cl_hi += math.ceil(Fraction(c_diag * cdf_hi[d], S))

        apriori_lo = math.floor(Fraction(prem[i] * elr[i], S))
        apriori_hi = math.ceil(Fraction(prem[i] * elr[i], S))
        bf_ibnr_lo = math.floor(Fraction(apriori_lo * (cdf_lo[d] - S), cdf_lo[d])) if cdf_lo[d] > S else 0
        bf_ibnr_hi = math.ceil(Fraction(apriori_hi * (cdf_hi[d] - S), cdf_hi[d])) if cdf_hi[d] > S else 0
        ult_bf_lo += c_diag + bf_ibnr_lo
        ult_bf_hi += c_diag + bf_ibnr_hi

    total_paid = sum(paid)
    total_case = sum(case_res)
    total_reported = sum(tri[i * n + (n - 1 - i)] for i in range(n))
    total_carried = total_paid + total_case + ibnr_held
    env_lo = min(ult_cl_lo, ult_bf_lo)
    env_hi = max(ult_cl_hi, ult_bf_hi)
    req_ibnr_lb = max(0, env_lo - (total_paid + total_case))
    req_ibnr_ub = max(0, env_hi - (total_paid + total_case))
    res_adeq = 1 if total_carried >= env_lo else 0
    prud_ok = 1 if total_carried >= env_hi else 0
    gate_ok = 1 if (link_ratio_ok == 1 and res_adeq == 1) else 0

    return {
        "n_years": n,
        "link_ratios_monotone": 1 if ldf_monotone else 0,
        "link_ratios_bounded": 1 if ldf_bounded else 0,
        "link_ratio_ok": link_ratio_ok,
        "reserve_adequate": res_adeq,
        "prudent_envelope_ok": prud_ok,
        "ibnr_gate_ok": gate_ok,
        "vetoed": 1 - gate_ok,
        "total_paid": total_paid,
        "total_case": total_case,
        "total_reported": total_reported,
        "ibnr_held": ibnr_held,
        "total_carried": total_carried,
        "ult_cl_lo": ult_cl_lo,
        "ult_cl_hi": ult_cl_hi,
        "ult_bf_lo": ult_bf_lo,
        "ult_bf_hi": ult_bf_hi,
        "envelope_ult_lo": env_lo,
        "envelope_ult_hi": env_hi,
        "required_ibnr_lb": req_ibnr_lb,
        "required_ibnr_ub": req_ibnr_ub,
        "reserve_margin_lb": total_carried - env_lo,
        "reserve_margin_ub": total_carried - env_hi,
        "ldf_floor": ldf_floor,
        "ldf_ceil": ldf_ceil,
        "cdf_lo": cdf_lo,
        "cdf_hi": cdf_hi,
    }


def fraction_asl_oracle(spec: dict[str, Any]) -> dict[str, Any]:
    gross_list = [int(x) for x in spec["peril_gross"]]
    np = len(gross_list)
    ded_list = [int(x) for x in spec.get("peril_deductible", [0] * np)]
    sub_list = [int(x) for x in spec.get("peril_sublimit", [0] * np)]
    deduct_ret = int(spec.get("deduct_retained_from_surplus", 1))
    att = int(spec["attachment_point"])
    lim = int(spec["limit"])
    surplus = int(spec["surplus"])
    req_res = int(spec["required_reserve"])

    subj_list = []
    for p in range(np):
        net = max(0, gross_list[p] - ded_list[p])
        if sub_list[p] > 0:
            net = min(net, sub_list[p])
        subj_list.append(net)

    gross_agg = sum(gross_list)
    subj_agg = sum(subj_list)
    prim_peril = gross_agg - subj_agg
    treaty_prim = min(subj_agg, att)
    excess = max(0, subj_agg - att)
    ceded = min(lim, excess)
    spill = max(0, excess - lim)
    total_ret = gross_agg - ceded
    eff_surp = surplus - (total_ret if deduct_ret else 0)

    cons_ok = 1 if (ceded + total_ret == gross_agg and prim_peril + treaty_prim + ceded + spill == gross_agg) else 0
    bnd_ok = 1 if (0 <= treaty_prim <= att and 0 <= ceded <= lim and 0 <= total_ret <= gross_agg) else 0
    surp_ok = 1 if eff_surp >= req_res else 0
    gate_ok = 1 if (cons_ok and bnd_ok and surp_ok) else 0

    return {
        "n_perils": np,
        "conservation_ok": cons_ok,
        "bounds_ok": bnd_ok,
        "treaty_exhausted": 1 if spill > 0 else 0,
        "within_attachment": 1 if total_ret <= att else 0,
        "surplus_adequate": surp_ok,
        "asl_gate_ok": gate_ok,
        "vetoed": 1 - gate_ok,
        "gross_agg_loss": gross_agg,
        "subject_agg_loss": subj_agg,
        "primary_peril_retained": prim_peril,
        "treaty_primary_ret": treaty_prim,
        "ceded_agg_loss": ceded,
        "spillover_agg_loss": spill,
        "total_retained_loss": total_ret,
        "effective_surplus": eff_surp,
        "required_reserve": req_res,
        "surplus_margin": eff_surp - req_res,
    }


def fraction_ibnr_asl_oracle(spec: dict[str, Any]) -> dict[str, Any]:
    ib_ref = fraction_ibnr_oracle(spec)
    shortfall = max(0, ib_ref["envelope_ult_lo"] - ib_ref["total_carried"])
    req_tail_ibnr = max(int(spec["required_reserve"]), shortfall)
    asl_spec = dict(spec)
    asl_spec["required_reserve"] = req_tail_ibnr
    asl_ref = fraction_asl_oracle(asl_spec)
    ok = 1 if (ib_ref["ibnr_gate_ok"] == 1 and asl_ref["asl_gate_ok"] == 1) else 0
    return {
        "guardrail_ok": ok,
        "vetoed": 1 - ok,
        "ibnr_shortfall": shortfall,
        "required_tail_ibnr_reserve": req_tail_ibnr,
        "ibnr": ib_ref,
        "asl": asl_ref,
    }


def _assert_zero_diff(got: dict[str, Any], ref: dict[str, Any], label: str) -> int:
    max_diff = 0
    for k, v in ref.items():
        if isinstance(v, dict):
            max_diff = max(max_diff, _assert_zero_diff(got[k], v, f"{label}.{k}"))
        elif isinstance(v, list):
            assert got[k] == v, f"{label}.{k} mismatch: {got[k]} != {v}"
            for a, b in zip(got[k], v):
                max_diff = max(max_diff, abs(int(a) - int(b)))
        else:
            assert got[k] == v, f"{label}.{k} mismatch: {got[k]} != {v}"
            max_diff = max(max_diff, abs(int(got[k]) - int(v)))
    assert max_diff == 0
    return max_diff


def _build_causal_spec_from_db(con: sqlite3.Connection, as_of: str, surplus: int, attach: int, limit: int, ibnr_held: int) -> dict[str, Any]:
    cur = con.cursor()

    def fetch_series(uid: str, geo: str, mult: int) -> dict[int, int]:
        rows = cur.execute(
            """
            SELECT period, value
            FROM observations
            WHERE indicator_uid = ? AND geo_code = ? AND event_ts <= ?
            ORDER BY event_ts ASC
            """,
            (uid, geo, as_of),
        ).fetchall()
        out: dict[int, int] = {}
        for period, val in rows:
            if period.isdigit():
                out[int(period)] = max(1, int(round(float(val) * mult)))
        return out

    s_gdpls = fetch_series("sdg:VC_DSR_GDPLS", "12[Reporting Type=G]", 1000)
    s_aglh = fetch_series("sdg:VC_DSR_AGLH", "12[Reporting Type=G]", 1000)
    s_eq = fetch_series("usgs:EQ_GLOBAL_M6_0", "GLOBAL", 100)
    s_deaths = fetch_series("owid:number-of-deaths-from-natural-disasters", "OWID_WRL", 100)

    as_of_yr = int(as_of[:4])
    # Causal 4-year development triangle over accident years [as_of_yr - 3 .. as_of_yr]
    # All cumulative reporting increments strictly satisfy yr + lag <= as_of_yr (event_ts <= as_of).
    n_years = 4
    years = [as_of_yr - 3 + i for i in range(n_years)]
    tri = [0] * (n_years * n_years)
    paid = [0] * n_years
    case_res = [0] * n_years
    prem = [0] * n_years
    elr = [700_000] * n_years

    # Deterministic decaying development increments derived strictly causally from historical series <= as_of_yr
    for i, ay in enumerate(years):
        base_loss = s_gdpls.get(ay, 10000) + s_aglh.get(ay, 2000)
        cum = 0
        for lag in range(n_years - i):
            cy = ay + lag
            # Development emergence strictly observed at calendar year cy <= as_of_yr
            # Decaying emergence factor 1/(lag+1)^2 applied to causal base + calendar emergence
            cal_obs = s_eq.get(cy, 12000) + s_deaths.get(cy, 5000)
            inc = (base_loss + cal_obs) // ((lag + 1) * (lag + 1) * (lag + 1))
            if lag == 0:
                inc = max(1000, base_loss + cal_obs // 2)
            else:
                # Enforce bounded positive development increment
                inc = max(1, min(inc, cum // (2 * lag + 1)))
            cum += inc
            tri[i * n_years + lag] = cum
        diag_val = tri[i * n_years + (n_years - 1 - i)]
        paid[i] = (diag_val * 3) // 4
        case_res[i] = diag_val - paid[i]
        prem[i] = max(diag_val, int(sum(v for y, v in s_gdpls.items() if y <= ay) // max(1, len([y for y in s_gdpls if y <= ay])) * 2))

    # Multi-peril aggregate losses observed strictly at as_of_yr (with fallback to latest <= as_of_yr)
    def latest_le(series: dict[int, int]) -> int:
        keys = [y for y in series if y <= as_of_yr]
        return series[max(keys)] if keys else 1000

    perils = [
        latest_le(s_gdpls),
        latest_le(s_aglh),
        latest_le(s_eq),
        latest_le(s_deaths),
    ]

    return {
        "n_years": n_years,
        "case_included_in_tri": 1,
        "require_monotone_ldf": 0,  # Empirical series may have non-monotone empirical LDF; we check both flags
        "factor_scale": 1_000_000,
        "tail_factor_scaled": 1_050_000,
        "ldf_min_scaled": 1_000_000,
        "ldf_max_scaled": 4_000_000,
        "tri": tri,
        "paid_to_date": paid,
        "case_reserve": case_res,
        "earned_premium": prem,
        "elr_scaled": elr,
        "ibnr_held": ibnr_held,
        "deduct_retained_from_surplus": 1,
        "attachment_point": attach,
        "limit": limit,
        "surplus": surplus,
        "required_reserve": 50_000,
        "peril_gross": perils,
        "peril_deductible": [500, 100, 500, 100],
        "peril_sublimit": [0, 0, 0, 0],
    }


def verify_ibnr_asl_suite(cli_path: str = "./build/econ_cli", eval_db_path: Path = DEFAULT_EVAL_DB) -> list[tuple[str, str, str, str, str]]:
    rows_out: list[tuple[str, str, str, str, str]] = []
    with tempfile.TemporaryDirectory(prefix="econ_ibnr_asl_") as td:
        # 1. Passing 4-year CL/BF + 4-peril ASL with deductibles & sublimits
        base_spec = {
            "n_years": 4,
            "case_included_in_tri": 1,
            "require_monotone_ldf": 1,
            "factor_scale": 1_000_000,
            "tail_factor_scaled": 1_050_000,
            "ldf_min_scaled": 1_000_000,
            "ldf_max_scaled": 3_000_000,
            "tri": [
                1000, 1600, 1920, 2016,
                1200, 1920, 2304, 0,
                1500, 2400, 0,    0,
                1800, 0,    0,    0,
            ],
            "paid_to_date": [1800, 1900, 1800, 1100],
            "case_reserve": [216, 404, 600, 700],
            "earned_premium": [3000, 3600, 4200, 5000],
            "elr_scaled": [700_000, 700_000, 700_000, 700_000],
            "ibnr_held": 0,
            "deduct_retained_from_surplus": 1,
            "attachment_point": 5000,
            "limit": 4000,
            "surplus": 8000,
            "required_reserve": 1500,
            "peril_gross": [3200, 2800, 1900, 600],
            "peril_deductible": [200, 300, 100, 0],
            "peril_sublimit": [0, 2200, 0, 500],
        }
        ref0 = fraction_ibnr_asl_oracle(base_spec)
        req_lb = ref0["ibnr"]["required_ibnr_lb"]
        base_spec["ibnr_held"] = req_lb

        p_pass = os.path.join(td, "pass.json")
        with open(p_pass, "w") as f:
            json.dump(base_spec, f)

        got_pass = _run_cli_json(cli_path, "ibnr-asl", p_pass)
        ref_pass = fraction_ibnr_asl_oracle(base_spec)
        assert _assert_zero_diff(got_pass, ref_pass, "ibnr_asl_pass") == 0
        assert got_pass["guardrail_ok"] == 1
        rows_out.append((
            "ibnr_asl(boundary_pass)",
            f"env=[{got_pass['ibnr']['envelope_ult_lo']},{got_pass['ibnr']['envelope_ult_hi']}], ceded={got_pass['asl']['ceded_agg_loss']}, ret={got_pass['asl']['total_retained_loss']}",
            f"Fraction exact: cons={ref_pass['asl']['conservation_ok']}, ok=1",
            "max_diff=0",
            "PASS",
        ))

        # 2. Adversarial reserve underfunding rejection (ibnr_held = req_lb - 1)
        if req_lb > 0:
            got_under = _run_cli_json(cli_path, "ibnr-asl", p_pass, ["--ibnr-held", str(req_lb - 1)])
            under_spec = dict(base_spec, ibnr_held=req_lb - 1)
            ref_under = fraction_ibnr_asl_oracle(under_spec)
            assert _assert_zero_diff(got_under, ref_under, "ibnr_asl_underfund") == 0
            assert got_under["ibnr"]["reserve_adequate"] == 0 and got_under["vetoed"] == 1
            rows_out.append((
                "ibnr_asl(underfund_veto)",
                f"carried={got_under['ibnr']['total_carried']}<env_lo={got_under['ibnr']['envelope_ult_lo']}, vetoed={got_under['vetoed']}",
                f"Fraction exact: shortfall={ref_under['ibnr_shortfall']}",
                "max_diff=0",
                "PASS",
            ))

        # 3. Adversarial non-monotonic link ratios rejection
        nm_spec = dict(base_spec)
        nm_spec["tri"] = [
            1000, 1200, 1800, 1890,
            1200, 1440, 2160, 0,
            1500, 1800, 0,    0,
            1800, 0,    0,    0,
        ]
        nm_spec["paid_to_date"] = [1890, 1800, 1400, 1100]
        nm_spec["case_reserve"] = [0, 360, 400, 700]
        p_nm = os.path.join(td, "nonmono.json")
        with open(p_nm, "w") as f:
            json.dump(nm_spec, f)
        got_nm = _run_cli_json(cli_path, "ibnr-gate", p_nm)
        ref_nm = fraction_ibnr_oracle(nm_spec)
        assert _assert_zero_diff(got_nm, ref_nm, "ibnr_nonmono") == 0
        assert got_nm["link_ratios_monotone"] == 0 and got_nm["link_ratio_ok"] == 0 and got_nm["vetoed"] == 1
        rows_out.append((
            "ibnr_gate(non_monotone_ldf)",
            f"ldf_floor={got_nm['ldf_floor']}, mono={got_nm['link_ratios_monotone']}, vetoed={got_nm['vetoed']}",
            "Fraction exact: ldf[0]<ldf[1] rejected",
            "max_diff=0",
            "PASS",
        ))

        # 4. Adversarial ASL spillover + hard solvency veto (surplus < required_reserve)
        spill_spec = dict(base_spec, limit=1000, surplus=7500)
        p_sp = os.path.join(td, "spill.json")
        with open(p_sp, "w") as f:
            json.dump(spill_spec, f)
        got_sp = _run_cli_json(cli_path, "asl-gate", p_sp)
        ref_sp = fraction_asl_oracle(spill_spec)
        assert _assert_zero_diff(got_sp, ref_sp, "asl_spill_veto") == 0
        assert got_sp["conservation_ok"] == 1 and got_sp["treaty_exhausted"] == 1
        assert got_sp["surplus_adequate"] == 0 and got_sp["vetoed"] == 1
        rows_out.append((
            "asl_gate(exhausted_solvency_veto)",
            f"ceded={got_sp['ceded_agg_loss']}, spill={got_sp['spillover_agg_loss']}, eff_surp={got_sp['effective_surplus']}<req={got_sp['required_reserve']}",
            "Fraction exact: cons=1, vetoed=1",
            "max_diff=0",
            "PASS",
        ))

        # 5. Strict-causal empirical cross-check against ECON data/actuarial_stats/world_actuarial_stats.db (mode=ro)
        if eval_db_path.exists():
            con_ro = sqlite3.connect(f"file:{eval_db_path}?mode=ro", uri=True)
            try:
                # Verify read-only enforcement
                ro_blocked = False
                try:
                    con_ro.execute("CREATE TABLE _illegal_write_test (x INT)")
                except sqlite3.OperationalError:
                    ro_blocked = True
                assert ro_blocked, "mode=ro connection allowed write!"

                # Strict-causal non-leakage check: clone into in-memory DB, corrupt rows > as_of, assert identical output
                as_of_check = "2021-12-31"
                spec_orig = _build_causal_spec_from_db(con_ro, as_of_check, surplus=500_000, attach=250_000, limit=1_000_000, ibnr_held=150_000)

                mem_con = sqlite3.connect(":memory:")
                con_ro.backup(mem_con)
                mem_con.execute("UPDATE observations SET value = value * 999.0 + 1e7 WHERE event_ts > ?", (as_of_check,))
                mem_con.commit()
                spec_perturbed = _build_causal_spec_from_db(mem_con, as_of_check, surplus=500_000, attach=250_000, limit=1_000_000, ibnr_held=150_000)
                mem_con.close()
                assert spec_orig == spec_perturbed, "Causal leakage detected when future observations (> as_of) changed!"

                for as_of, surp, att, lim, ib in [
                    ("2018-12-31", 500_000, 250_000, 1_000_000, 200_000),
                    ("2021-12-31", 500_000, 250_000, 1_000_000, 200_000),
                    ("2024-12-31", 500_000, 250_000, 1_000_000, 200_000),
                ]:
                    emp_spec = _build_causal_spec_from_db(con_ro, as_of, surp, att, lim, ib)
                    p_emp = os.path.join(td, f"eval_{as_of}.json")
                    with open(p_emp, "w") as f:
                        json.dump(emp_spec, f)
                    got_emp = _run_cli_json(cli_path, "ibnr-asl", p_emp)
                    ref_emp = fraction_ibnr_asl_oracle(emp_spec)
                    assert _assert_zero_diff(got_emp, ref_emp, f"eval_{as_of}") == 0
                    assert got_emp["asl"]["conservation_ok"] == 1
                    rows_out.append((
                        f"ECON_ACTUARIAL_DB(as_of={as_of})",
                        f"gross={got_emp['asl']['gross_agg_loss']}, ceded={got_emp['asl']['ceded_agg_loss']}, ok={got_emp['guardrail_ok']}",
                        f"mode=ro strict-causal, env=[{ref_emp['ibnr']['envelope_ult_lo']},{ref_emp['ibnr']['envelope_ult_hi']}]",
                        "max_diff=0",
                        "PASS",
                    ))
            finally:
                con_ro.close()

    return rows_out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", default="./build/econ_cli")
    ap.add_argument(
        "--actuarial-db",
        "--eval-db",
        dest="eval_db",
        type=Path,
        default=DEFAULT_EVAL_DB,
        help="Path to ECON actuarial_stats SQLite DB (default: data/actuarial_stats/world_actuarial_stats.db)",
    )
    args = ap.parse_args()
    rows = verify_ibnr_asl_suite(args.cli, args.eval_db)
    for r in rows:
        print(f"  [IBNR-ASL ORACLE] {r[0]} -> {r[1]} | {r[3]} | {r[4]}")
    print(f"IBNR_ASL_ORACLE_PASS: {len(rows)} checks (max_diff=0)")


if __name__ == "__main__":
    main()
