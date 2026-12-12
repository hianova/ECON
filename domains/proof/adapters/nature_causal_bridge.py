#!/usr/bin/env python3
"""
Read-only, strictly causal bridge to the `nature/` workspace.

Enforces:
  - SQLite URI read-only mode (`mode=ro`, `uri=True`) for `ECON` actuarial_stats & `Time` DBs.
  - Strict causal cutoff (`event_ts <= as_of` / `filed <= as_of` / `quote_ts <= as_of_int`).
  - Zero modification to any repository under `nature/`.
"""

from __future__ import annotations

import csv
import datetime as dt
import json
import os
import sqlite3
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

NATURE_ROOT = Path(os.environ.get("NATURE_ROOT", Path(__file__).resolve().parents[4]))
ECON_DATA_DIR = Path(__file__).resolve().parents[3] / "data"
EVAL_DB_PATH = ECON_DATA_DIR / "actuarial_stats/world_actuarial_stats.db"
TIME_DB_PATH = NATURE_ROOT / "Time/data/time_capital.db"
EVAL_HIST_DIR = ECON_DATA_DIR / "historical"

PANEL_COUNTRIES = ("AUS", "BRA", "CAN", "CHN", "DEU", "GBR")
BASE_YEAR = "2008"  # Causal common anchor for normalizing Q16 index across countries

PILLAR_INDICATORS = {
    "energy": "owid:per-capita-energy-use",
    "clean_grid": "owid:carbon-intensity-electricity",  # inverted: clean throughput 1000 / max(ci, 50)
    "real_output": "owid:gdp-per-capita-worldbank",
    "sustenance": "owid:cereal-yield",
}

REF_INDICATORS = {
    "cpi": "wb:FP.CPI.TOTL",
    "fx_lcu_per_usd": "wb:PA.NUS.FCRF",
    "equity_pct": "wb:CM.MKT.INDX.ZG",
    "real_cons": "wb:NE.CON.TOTL.KD",
}


def iso_to_int(as_of_iso: str) -> int:
    return int(as_of_iso.replace("-", "")[:8])


def _ro_connect(db_path: Path) -> sqlite3.Connection:
    if not db_path.exists():
        raise FileNotFoundError(f"Missing DB: {db_path}")
    return sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)


def query_latest_causal_obs(
    conn: sqlite3.Connection,
    indicator_uid: str,
    geo_code: str,
    as_of_iso: str,
) -> Optional[Tuple[str, float]]:
    row = conn.execute(
        """
        SELECT event_ts, value
        FROM observations
        WHERE indicator_uid = ? AND geo_code = ? AND event_ts <= ?
        ORDER BY event_ts DESC
        LIMIT 1
        """,
        (indicator_uid, geo_code, as_of_iso),
    ).fetchone()
    if not row:
        return None
    if str(row[0]) > as_of_iso:
        raise AssertionError(f"Causal leak detected: {row[0]} > {as_of_iso}")
    return str(row[0]), float(row[1])


def query_causal_series(
    conn: sqlite3.Connection,
    indicator_uid: str,
    geo_code: str,
    as_of_iso: str,
) -> List[Tuple[str, str, float]]:
    rows = conn.execute(
        """
        SELECT period, event_ts, value
        FROM observations
        WHERE indicator_uid = ? AND geo_code = ? AND event_ts <= ?
        ORDER BY period ASC, event_ts ASC
        """,
        (indicator_uid, geo_code, as_of_iso),
    ).fetchall()
    out: List[Tuple[str, str, float]] = []
    for period, ev_ts, val in rows:
        if str(ev_ts) > as_of_iso:
            raise AssertionError(f"Causal leak detected: {ev_ts} > {as_of_iso}")
        out.append((str(period), str(ev_ts), float(val)))
    return out


def _clean_grid_efficiency(ci_gco2_kwh: float) -> float:
    return 1000.0 / max(ci_gco2_kwh, 50.0)


def extract_country_panel(
    as_of_iso: str,
    eval_db_path: Path = EVAL_DB_PATH,
    countries: Tuple[str, ...] = PANEL_COUNTRIES,
    min_year: int = 2006,
) -> Dict[str, Any]:
    """
    Extract strictly causal (`event_ts <= as_of_iso`) annual physical pillars and
    macro comparators (CPI, FX LCU/USD, S&P Equity YoY%) across countries.
    """
    conn = _ro_connect(eval_db_path)
    try:
        panel: Dict[str, Dict[int, Dict[str, Any]]] = {}
        for c in countries:
            by_yr: Dict[int, Dict[str, Any]] = {}
            for key, uid in {**PILLAR_INDICATORS, **REF_INDICATORS}.items():
                for period, ev_ts, val in query_causal_series(conn, uid, c, as_of_iso):
                    if not period.isdigit():
                        continue
                    yr = int(period)
                    if yr < min_year:
                        continue
                    rec = by_yr.setdefault(yr, {"event_ts": ev_ts})
                    if ev_ts > rec["event_ts"]:
                        rec["event_ts"] = ev_ts
                    if key == "clean_grid":
                        rec[key] = _clean_grid_efficiency(val)
                        rec["carbon_intensity_raw"] = val
                    else:
                        rec[key] = val

            # Construct cumulative LCU equity index from YoY % changes strictly causally
            yrs = sorted(by_yr.keys())
            eq_idx = 100.0
            for idx_i, yr in enumerate(yrs):
                rec = by_yr[yr]
                if "equity_pct" in rec and idx_i > 0:
                    eq_idx = eq_idx * max(0.05, 1.0 + rec["equity_pct"] / 100.0)
                rec["equity_lcu_idx"] = eq_idx
                # Nominal USD GDP-per-capita approx via FX & CPI ratio relative to USA/CPI baseline:
                # Nominal LCU domestic price index = cpi; USD-converted CPI cost = cpi / fx
                if "cpi" in rec and "fx_lcu_per_usd" in rec and rec["fx_lcu_per_usd"] > 0:
                    rec["usd_cost_idx"] = rec["cpi"] / rec["fx_lcu_per_usd"]
                    rec["eq_usd_idx"] = rec["equity_lcu_idx"] / rec["fx_lcu_per_usd"]
            panel[c] = by_yr

        return {
            "as_of": as_of_iso,
            "db_path": str(eval_db_path),
            "countries": list(countries),
            "panel": panel,
        }
    finally:
        conn.close()


def build_global_uom_calibration_payload(
    as_of_iso: str,
    eval_db_path: Path = EVAL_DB_PATH,
    countries: Tuple[str, ...] = PANEL_COUNTRIES,
    base_year: int = 2006,
) -> Dict[str, Any]:
    """
    Build a `proof_cli calibrate` JSON payload averaging causal country-level
    physical pillar ratios relative to their causal earliest anchor (`base_year`),
    producing both current `pillar_q16[4]` and strictly causal trailing `hist_q16`.
    """
    extracted = extract_country_panel(as_of_iso, eval_db_path=eval_db_path, countries=countries, min_year=base_year)
    panel = extracted["panel"]

    req_keys = ("energy", "clean_grid", "real_output", "sustenance")
    # Common years across all target countries where all 4 pillars exist strictly causally
    common_years: Optional[set[int]] = None
    for c in countries:
        c_yrs = {
            yr for yr, rec in panel[c].items()
            if all(k in rec and rec[k] > 0.0 for k in req_keys)
        }
        common_years = c_yrs if common_years is None else (common_years & c_yrs)

    if not common_years:
        raise ValueError(f"No common complete 4-pillar causal years <= {as_of_iso}")

    yrs_sorted = sorted(common_years)
    anchor_yr = yrs_sorted[0]

    # Compute normalized 4-pillar vector for each causal year relative to anchor_yr = 65536 (1.0 in Q16)
    hist_q16: List[List[int]] = []
    hist_ts: List[int] = []
    for yr in yrs_sorted:
        means_ratio = [0.0, 0.0, 0.0, 0.0]
        max_ev_ts = 0
        for c in countries:
            rec = panel[c][yr]
            base_rec = panel[c][anchor_yr]
            ev_int = iso_to_int(rec["event_ts"])
            if ev_int > max_ev_ts:
                max_ev_ts = ev_int
            for idx, k in enumerate(req_keys):
                means_ratio[idx] += (rec[k] / base_rec[k])
        q16_row = [max(1, int(round((m / len(countries)) * 65536.0))) for m in means_ratio]
        hist_q16.append(q16_row)
        hist_ts.append(max_ev_ts)

    latest_q16 = hist_q16[-1]
    latest_ts = [hist_ts[-1]] * 4

    return {
        "as_of_ts": iso_to_int(as_of_iso),
        "anchor_year": anchor_yr,
        "latest_year": yrs_sorted[-1],
        "pillar_names": list(req_keys),
        "pillar_q16": latest_q16,
        "pillar_ts": latest_ts,
        "hist_q16": hist_q16[-64:],
        "hist_ts": hist_ts[-64:],
        "years": yrs_sorted[-64:],
    }


def load_causal_hardware_market(as_of_iso: str) -> Dict[str, Any]:
    """Read hardware specs & strictly causal (`quote_ts <= as_of_int`) GPU curves from ECON/data/historical."""
    as_of_int = iso_to_int(as_of_iso)
    specs = json.loads((EVAL_HIST_DIR / "hardware_specs.json").read_text())
    elec = json.loads((EVAL_HIST_DIR / "cloud_and_electricity_rates.json").read_text())

    quotes_by_hw: Dict[str, List[Dict[str, Any]]] = {}
    with (EVAL_HIST_DIR / "market_curves.csv").open("r", newline="") as f:
        for row in csv.DictReader(f):
            qts = int(row["quote_ts"])
            if qts <= as_of_int:
                quotes_by_hw.setdefault(row["hw_id"], []).append({
                    "quote_ts": qts,
                    "market_type": row["market_type"],
                    "price_cents": int(row["price_cents"]),
                    "haircut_bps": int(row["haircut_bps"]),
                    "friction_cents": int(row["friction_cents"]),
                })

    elec_causal = [
        r for r in elec.get("electricity_rates", [])
        if int(r["quote_ts"]) <= as_of_int
    ]
    return {
        "as_of_ts": as_of_int,
        "hardware": specs.get("hardware", []),
        "quotes_by_hw": quotes_by_hw,
        "electricity_rates": elec_causal,
    }


def extract_time_capital_outcomes(
    time_db_path: Path = TIME_DB_PATH,
) -> List[Dict[str, Any]]:
    """
    Run Time's own strict-causal 2-layer / 3-axis classifier read-only and join with
    capital_outcomes across all SEC entities (`LAYER1_VERIFIED` vs `LAYER1B_GOGORO_TRAP` vs `LAYER2_PURE_DREAM`).
    """
    time_py_dir = str(NATURE_ROOT / "Time/py")
    if time_py_dir not in sys.path:
        sys.path.insert(0, time_py_dir)
    import capital_oracle  # type: ignore

    conn = _ro_connect(time_db_path)
    try:
        entities = conn.execute(
            "SELECT cik, ticker, name, sector, is_delisted, cohort_note FROM sec_entities ORDER BY ticker"
        ).fetchall()
        outcomes = conn.execute(
            """
            SELECT o.cik, e.ticker, e.sector, e.is_delisted, o.as_of, o.horizon_days,
                   o.rev_t0, o.rev_t1, o.rev_growth, o.mcap_t0, o.mcap_t1, o.mcap_return, o.survived
            FROM capital_outcomes o
            JOIN sec_entities e ON e.cik = o.cik
            WHERE o.horizon_days = 365
            ORDER BY o.as_of ASC, e.ticker ASC
            """
        ).fetchall()

        records: List[Dict[str, Any]] = []
        cls_cache: Dict[Tuple[str, str], Optional[Dict[str, Any]]] = {}
        for (cik, ticker, sector, is_delisted, as_of, hdays,
             rev_t0, rev_t1, rev_growth, mcap_t0, mcap_t1, mcap_ret, survived) in outcomes:
            if (cik, as_of) not in cls_cache:
                cls_cache[(cik, as_of)] = capital_oracle.score_entity_pit(conn, cik, as_of)
            cls_info = cls_cache[(cik, as_of)]
            if cls_info is None:
                continue
            records.append({
                "cik": cik,
                "ticker": ticker,
                "sector": sector,
                "is_delisted": bool(is_delisted),
                "as_of": as_of,
                "horizon_days": int(hdays),
                "bucket": cls_info["bucket"],
                "rev_t0": rev_t0,
                "rev_t1": rev_t1,
                "rev_growth": rev_growth,
                "mcap_t0": mcap_t0,
                "mcap_t1": mcap_t1,
                "mcap_return_usd": mcap_ret,
                "survived": bool(survived),
            })
        return records
    finally:
        conn.close()


if __name__ == "__main__":
    p = build_global_uom_calibration_payload("2024-12-31")
    print(json.dumps({k: v for k, v in p.items() if k != "hist_q16"}, indent=2))
    print(f"hist_rows={len(p['hist_q16'])} years={p['years'][0]}..{p['years'][-1]}")
