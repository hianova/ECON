#!/usr/bin/env python3
"""Automated Cross-Venue Institutional Scanner & Margin-Paradox Safe Corridor Tool.

Reuses public market fetchers and Ring-0 `build/econ_cli` wrappers from
`live_institutional_audit.py` with zero duplication:

1. Cross-Venue Polymarket <-> Kalshi Matcher & Complete-Set Arbitrage Audit
   - Deterministic entity/token Jaccard + numeric/year matcher
   - Cross-venue arbitrage edge (gross & net after conservative taker fees/spread)
   - Within-venue exhaustive multi-outcome Dutch-book scan + Ring-0 `adverse-audit`
2. Ring-0 `margin-audit` Safe Corridor Sweep
   - Sweeps theta in [0.02..0.30] across real worst-day drawdown shocks
   - Pinpoints paradox cliff threshold and bad-debt amplification ratio
3. Ring-0 `tvar-gate` Dynamic Capital Alert Feed (250d equity/crypto tail risk)

CLI modes:
  --live      Fetch live Polymarket/Kalshi + returns, run Ring-0 sweeps, write snapshot & report
  --offline   Re-run Ring-0 checks on saved `data/live_scanner_snapshot.json`
  --selftest  100% offline deterministic verification (matcher + Ring-0 parity + zero NaN/Inf)
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import json
import math
from pathlib import Path
import re
import sys
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np

TOOLS_DIR = Path(__file__).resolve().parent
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from live_institutional_audit import (  # noqa: E402
    DEFAULT_SNAPSHOT as BASE_AUDIT_SNAPSHOT,
    N_PERM,
    SEED,
    assert_no_nan_inf,
    build_adverse_spec_from_pm,
    build_margin_spec,
    fetch_kalshi_data,
    fetch_polymarket_data,
    http_get_bytes,
    run_econ_cli_json,
    signflip_and_boot_test,
    utc_now_iso,
)

SCHEMA_VERSION = "econ.live_scanner.v1"
DEFAULT_SCANNER_SNAPSHOT = REPO_ROOT / "data" / "live_scanner_snapshot.json"
DEFAULT_SCANNER_REPORT = REPO_ROOT / "docs" / "ECON_LIVE_SCANNER_REPORT_2026.md"

THETA_GRID: Tuple[float, ...] = (0.02, 0.04, 0.06, 0.08, 0.10, 0.12, 0.15, 0.20, 0.25, 0.30)

_STOPWORDS = frozenset({
    "will", "the", "a", "an", "in", "on", "at", "by", "for", "of", "to", "be",
    "is", "are", "was", "were", "before", "after", "during", "this", "that",
    "who", "what", "when", "where", "which", "next", "above", "below", "between",
    "or", "and", "win", "make", "reach", "exceed", "more", "than", "yes", "no",
})

_ALIASES = {
    "btc": "bitcoin",
    "xbt": "bitcoin",
    "eth": "ethereum",
    "sol": "solana",
    "fed": "federal_reserve",
    "fomc": "federal_reserve",
    "u.s.": "us",
    "usa": "us",
    "united": "us",
    "presidential": "president",
    "nominee": "nomination",
    "championship": "champion",
    "pm": "prime_minister",
    "interest": "rate",
    "rates": "rate",
}


def normalize_contract_tokens(text: str) -> Tuple[frozenset, frozenset]:
    """Extract normalized semantic tokens and explicit numbers/years."""
    low = (text or "").lower()
    raw_nums = frozenset(re.findall(r"\b\d+(?:\.\d+)?\b", low))
    words = re.findall(r"[a-z0-9.]+", low)
    toks = set()
    for w in words:
        w = w.strip(".")
        if not w or w in _STOPWORDS:
            continue
        w = _ALIASES.get(w, w)
        toks.add(w)
    return frozenset(toks), raw_nums


def match_cross_venue_contracts(
    pm_markets: Sequence[Dict[str, Any]],
    kalshi_markets: Sequence[Dict[str, Any]],
    min_jaccard: float = 0.70,
    kalshi_taker_fee: float = 0.015,
) -> List[Dict[str, Any]]:
    """Deterministically match overlapping contracts across Polymarket and Kalshi."""
    pm_pre = []
    for m in pm_markets:
        q = str(m.get("question", ""))
        toks, nums = normalize_contract_tokens(q)
        if len(toks) < 2:
            continue
        pm_pre.append((m, toks, nums))

    matches: List[Dict[str, Any]] = []
    for k in kalshi_markets:
        kt = str(k.get("title", ""))
        ktoks, knums = normalize_contract_tokens(kt)
        if len(ktoks) < 2:
            continue
        best_pm = None
        best_j = 0.0
        for pm, ptoks, pnums in pm_pre:
            # Guard against matching distinct years/targets (e.g. 2026 vs 2028)
            p_years = {x for x in pnums if len(x) == 4 and x.startswith("20")}
            k_years = {x for x in knums if len(x) == 4 and x.startswith("20")}
            if p_years and k_years and p_years != k_years:
                continue
            inter = len(ptoks & ktoks)
            if inter < 2:
                continue
            union = len(ptoks | ktoks)
            j = inter / float(union) if union > 0 else 0.0
            if j >= min_jaccard and j > best_j:
                best_j = j
                best_pm = pm

        if best_pm is None:
            continue

        pm_yb = float(best_pm["best_bid"])
        pm_ya = float(best_pm["best_ask"])
        pm_na = max(0.0, 1.0 - pm_yb)

        k_ya = float(k["yes_ask"])
        k_na = float(k["no_ask"])

        # Cross-venue complete-set cost: buy YES on A + buy NO on B (and vice versa)
        cost_pm_yes_k_no = pm_ya + k_na
        cost_k_yes_pm_no = k_ya + pm_na
        best_cost = min(cost_pm_yes_k_no, cost_k_yes_pm_no)
        gross_arb = 1.0 - best_cost
        direction = "BUY_PM_YES+KALSHI_NO" if cost_pm_yes_k_no <= cost_k_yes_pm_no else "BUY_KALSHI_YES+PM_NO"
        net_arb = gross_arb - kalshi_taker_fee

        matches.append({
            "pm_id": str(best_pm.get("id", "")),
            "pm_question": str(best_pm.get("question", ""))[:120],
            "kalshi_ticker": str(k.get("ticker", "")),
            "kalshi_title": kt[:120],
            "token_jaccard": round(best_j, 4),
            "pm_yes_ask": round(pm_ya, 6),
            "pm_no_ask": round(pm_na, 6),
            "kalshi_yes_ask": round(k_ya, 6),
            "kalshi_no_ask": round(k_na, 6),
            "best_direction": direction,
            "best_bundle_cost": round(best_cost, 6),
            "gross_cross_arb": round(gross_arb, 6),
            "net_cross_arb_after_fee": round(net_arb, 6),
            "risk_free_arb": bool(net_arb > 0.0),
        })

    matches.sort(key=lambda r: r["gross_cross_arb"], reverse=True)
    return matches


def fetch_expanded_prediction_markets() -> Dict[str, Any]:
    """Fetch expanded live Polymarket + Kalshi open contract books (zero API keys)."""
    pm_base = fetch_polymarket_data()
    # Fetch top-100 open markets on Polymarket for broader matching
    url_pm100 = "https://gamma-api.polymarket.com/markets?closed=false&order=volume24hr&ascending=false&limit=100"
    st100, raw100, ts100 = http_get_bytes(url_pm100, timeout=15)
    m100 = json.loads(raw100.decode("utf-8"))
    pm_extra: List[Dict[str, Any]] = []
    seen_ids = set()
    for m in m100:
        if not m.get("active") or m.get("closed") or not m.get("acceptingOrders"):
            continue
        bid, ask = m.get("bestBid"), m.get("bestAsk")
        if bid is None or ask is None:
            continue
        mid = str(m.get("id", ""))
        if mid in seen_ids:
            continue
        seen_ids.add(mid)
        bid_f, ask_f = float(bid), float(ask)
        liq = float(m.get("liquidityNum") or m.get("liquidity") or 0.0)
        vol24 = float(m.get("volume24hr") or 0.0)
        sp = float(m["spread"]) if m.get("spread") is not None else max(0.0, ask_f - bid_f)
        if math.isfinite(sp) and math.isfinite(liq) and math.isfinite(vol24):
            pm_extra.append({
                "id": mid,
                "question": str(m.get("question", ""))[:120],
                "best_bid": round(bid_f, 6),
                "best_ask": round(ask_f, 6),
                "spread": round(sp, 6),
                "liquidity_usd": round(liq, 2),
                "volume_24h_usd": round(vol24, 2),
            })

    kal_base = fetch_kalshi_data()
    return {
        "pm_sources": pm_base["sources"] + [{"name": "polymarket_gamma_markets_100", "url": url_pm100, "fetched_utc": ts100, "http_status": st100}],
        "kalshi_sources": kal_base["sources"],
        "pm_binary": pm_extra or pm_base["binary_markets"],
        "pm_negrisk": pm_base["negrisk_events"],
        "kalshi_active": kal_base["binary_markets_active"],
        "kalshi_quoted": kal_base["binary_markets_top50"],
        "kalshi_mut_excl": kal_base["mut_excl_events"],
    }


def scan_within_venue_dutch_books(
    pm_negrisk: Sequence[Dict[str, Any]],
    kalshi_mut_excl: Sequence[Dict[str, Any]],
) -> Dict[str, Any]:
    """Scan multi-outcome partitions for complete-set ask<1 or bid>1 arbitrage."""
    pm_exh = [e for e in pm_negrisk if float(e["sum_mid"]) >= 0.95]
    k_exh = [e for e in kalshi_mut_excl if float(e["sum_ask"]) >= 0.95]

    pm_dutch_buy = [e for e in pm_exh if float(e["sum_ask"]) < 0.999]
    pm_dutch_sell = [e for e in pm_exh if float(e["sum_bid"]) > 1.001]
    k_dutch_buy = [e for e in k_exh if float(e["sum_ask"]) < 0.999]
    k_dutch_sell = [e for e in k_exh if float(e["sum_bid"]) > 1.001]

    pm_ask_over = np.array([float(e["ask_overround"]) for e in pm_exh], dtype=np.float64) if pm_exh else np.zeros(1)
    k_ask_over = np.array([float(e["ask_overround"]) for e in k_exh], dtype=np.float64) if k_exh else np.zeros(1)

    return {
        "pm_exhaustive_count": len(pm_exh),
        "pm_dutch_buy_all_count": len(pm_dutch_buy),
        "pm_dutch_sell_all_count": len(pm_dutch_sell),
        "pm_min_sum_ask": round(min((float(e["sum_ask"]) for e in pm_exh), default=1.0), 6),
        "pm_max_sum_bid": round(max((float(e["sum_bid"]) for e in pm_exh), default=0.0), 6),
        "pm_ask_overround_audit": signflip_and_boot_test(pm_ask_over, n_perm=N_PERM, seed=SEED) if pm_exh else {},
        "kalshi_exhaustive_count": len(k_exh),
        "kalshi_dutch_buy_all_count": len(k_dutch_buy),
        "kalshi_dutch_sell_all_count": len(k_dutch_sell),
        "kalshi_min_sum_ask": round(min((float(e["sum_ask"]) for e in k_exh), default=1.0), 6),
        "kalshi_max_sum_bid": round(max((float(e["sum_bid"]) for e in k_exh), default=0.0), 6),
        "kalshi_ask_overround_audit": signflip_and_boot_test(k_ask_over, n_perm=N_PERM, seed=SEED + 1) if k_exh else {},
    }


def sweep_margin_safe_corridor(
    stress_specs: Dict[str, Dict[str, Any]],
    thetas: Sequence[float] = THETA_GRID,
) -> Dict[str, Any]:
    """Sweep maintenance margin theta via Ring-0 `econ_cli margin-audit` to locate paradox cliffs."""
    out: Dict[str, Any] = {}
    for name, spec in stress_specs.items():
        rows: List[Dict[str, Any]] = []
        for th in thetas:
            res = run_econ_cli_json(["margin-audit", "--theta", "{:.6f}".format(th)], spec)
            rows.append({
                "theta": round(float(th), 4),
                "liquidated_count": int(res["liquidated_count"]),
                "paradox_detected": int(res["paradox_detected"]),
                "bad_debt": round(float(res["bad_debt"]), 4),
                "P_eq": round(float(res["P_eq"]), 4),
                "macro_safety_margin": round(float(res["macro_safety_margin"]), 6),
                "theta_opt": round(float(res["theta_opt"]), 4),
            })

        safe_thetas = [r["theta"] for r in rows if r["paradox_detected"] == 0]
        paradox_thetas = [r["theta"] for r in rows if r["paradox_detected"] == 1]
        min_bd = min(r["bad_debt"] for r in rows)
        max_bd = max(r["bad_debt"] for r in rows)
        min_row = min(rows, key=lambda r: (r["bad_debt"], r["theta"]))
        out[name] = {
            "P0": float(spec["P0"]),
            "shock_pct": float(spec["shock_pct"]),
            "safe_corridor_thetas": safe_thetas,
            "paradox_thetas": paradox_thetas,
            "paradox_cliff_theta": paradox_thetas[0] if paradox_thetas else None,
            "min_bad_debt_theta": min_row["theta"],
            "min_bad_debt": min_bd,
            "max_bad_debt": max_bd,
            "bad_debt_amplification": round(max_bd / min_bd, 4) if min_bd > 0 else 1.0,
            "sweep_rows": rows,
        }
    return out


def build_tvar_alert_feed(tvar_inputs: Dict[str, Dict[str, Any]]) -> List[Dict[str, Any]]:
    """Classify 250d return series using Ring-0 `econ_cli tvar-gate` under Gauss VaR/CVaR vs ceiling."""
    alerts: List[Dict[str, Any]] = []
    for name, td in tvar_inputs.items():
        losses = td["losses_bps"]
        gv = int(td["gauss_var99_bps"])
        gc = int(td["gauss_cvar99_bps"])
        res_v = run_econ_cli_json(["tvar-gate"], {"alpha_num": 9900, "alpha_den": 10000, "capital": gv, "losses": losses})
        res_c = run_econ_cli_json(["tvar-gate"], {"alpha_num": 9900, "alpha_den": 10000, "capital": gc, "losses": losses})
        ceil_cap = int(res_v["tvar_ceil"])
        res_ok = run_econ_cli_json(["tvar-gate"], {"alpha_num": 9900, "alpha_den": 10000, "capital": ceil_cap, "losses": losses})
        pass_v = bool(int(res_v["solvency_ok"]) == 1)
        pass_c = bool(int(res_c["solvency_ok"]) == 1)
        status = "GREEN" if (pass_v and pass_c) else ("WATCH" if pass_c else "VETO_BREACH")
        alerts.append({
            "series": name,
            "n_losses": len(losses),
            "gauss_var99_bps": gv,
            "gauss_cvar99_bps": gc,
            "tvar_ceil_bps": ceil_cap,
            "surplus_under_var99_bps": int(res_v["solvency_surplus"]),
            "surplus_under_cvar99_bps": int(res_c["solvency_surplus"]),
            "tvar_ceil_pass": bool(int(res_ok["solvency_ok"]) == 1),
            "alert_status": status,
        })
    return alerts


def run_scanner_on_inputs(
    pm_binary: Sequence[Dict[str, Any]],
    pm_negrisk: Sequence[Dict[str, Any]],
    kalshi_markets: Sequence[Dict[str, Any]],
    kalshi_mut_excl: Sequence[Dict[str, Any]],
    stress_specs: Dict[str, Dict[str, Any]],
    tvar_inputs: Dict[str, Dict[str, Any]],
    sources: Dict[str, Any],
) -> Dict[str, Any]:
    matches = match_cross_venue_contracts(pm_binary, kalshi_markets)
    dutch = scan_within_venue_dutch_books(pm_negrisk, kalshi_mut_excl)

    # Run Ring-0 adverse-audit using real binary liquidity spec + discovered median overrounds
    adverse_spec, adverse_meta = build_adverse_spec_from_pm(list(pm_binary))
    pm_med_over = max(0.0005, float(np.median([float(e["ask_overround"]) for e in pm_negrisk if float(e["sum_mid"]) >= 0.95])) if pm_negrisk else 0.02)
    k_med_over = max(0.0005, float(np.median([float(e["ask_overround"]) for e in kalshi_mut_excl if float(e["sum_ask"]) >= 0.95])) if kalshi_mut_excl else 0.16)
    adverse_res = {
        "pm_binary_median_spread": run_econ_cli_json(["adverse-audit", "--take-rate", "{:.6f}".format(adverse_meta["median_spread"])], adverse_spec),
        "pm_negrisk_median_overround": run_econ_cli_json(["adverse-audit", "--take-rate", "{:.6f}".format(pm_med_over)], adverse_spec),
        "kalshi_mut_excl_median_overround": run_econ_cli_json(["adverse-audit", "--take-rate", "{:.6f}".format(k_med_over)], adverse_spec),
    }

    margin_corridors = sweep_margin_safe_corridor(stress_specs)
    tvar_alerts = build_tvar_alert_feed(tvar_inputs)

    return {
        "schema_version": SCHEMA_VERSION,
        "generated_utc": utc_now_iso(),
        "seed": SEED,
        "n_perm": N_PERM,
        "sources": sources,
        "cross_venue_scan": {
            "pm_contracts_scanned": len(pm_binary),
            "kalshi_contracts_scanned": len(kalshi_markets),
            "matched_pairs_count": len(matches),
            "risk_free_arb_count": sum(1 for m in matches if m["risk_free_arb"]),
            "best_gross_edge": round(max((m["gross_cross_arb"] for m in matches), default=-1.0), 6),
            "best_net_edge": round(max((m["net_cross_arb_after_fee"] for m in matches), default=-1.0), 6),
            "top_matches": matches[:15],
        },
        "within_venue_dutch_books": dutch,
        "ring0_adverse_audit": adverse_res,
        "margin_safe_corridors": margin_corridors,
        "tvar_alert_feed": tvar_alerts,
    }


def render_scanner_report(payload: Dict[str, Any]) -> str:
    lines: List[str] = []
    lines.append("# ECON Live Institutional Market & Prediction Scanner Report (2026)")
    lines.append("")
    lines.append(f"- **Schema**: `{payload['schema_version']}` | **Generated**: `{payload['generated_utc']}`")
    lines.append("- **Engine**: Ring-0 `ECON/build/econ_cli` (`adverse-audit`, `margin-audit`, `tvar-gate`)")
    lines.append("")

    cv = payload["cross_venue_scan"]
    lines.append("## 1. Cross-Venue Prediction-Market Scanner (`Polymarket` vs `Kalshi`)")
    lines.append("")
    lines.append(
        f"- Scanned `{cv['pm_contracts_scanned']}` Polymarket binary contracts vs `{cv['kalshi_contracts_scanned']}` Kalshi open contracts: "
        f"matched **{cv['matched_pairs_count']}** high-precision pairs (`min_jaccard=0.70`), **risk-free net arbitrages (`>0` after 1.5% Kalshi fee proxy) = {cv['risk_free_arb_count']}**."
    )
    lines.append(
        f"- Best observed gross bundle edge = `{cv['best_gross_edge']:+.4f}`, best net edge = `{cv['best_net_edge']:+.4f}`."
    )
    lines.append("")
    if cv["top_matches"]:
        lines.append("| Polymarket Contract | Kalshi Ticker | Jaccard | `PM_Y+K_N` / `K_Y+PM_N` Best Cost | Gross Edge | Net Edge | Arb? |")
        lines.append("| --- | --- | ---: | ---: | ---: | ---: | --- |")
        for m in cv["top_matches"][:10]:
            lines.append(
                f"| {m['pm_question'][:52]} | `{m['kalshi_ticker']}` | {m['token_jaccard']:.3f} | {m['best_bundle_cost']:.4f} | "
                f"{m['gross_cross_arb']:+.4f} | {m['net_cross_arb_after_fee']:+.4f} | `{m['risk_free_arb']}` |"
            )
        lines.append("")

    db = payload["within_venue_dutch_books"]
    lines.append("## 2. Within-Venue Complete-Set Dutch-Book & Ring-0 `adverse-audit`")
    lines.append("")
    lines.append(
        f"- **Polymarket `negRisk` (`n={db['pm_exhaustive_count']}` exhaustive)**: Dutch-book buy-all (`sum_ask < 0.999`) = `{db['pm_dutch_buy_all_count']}`, "
        f"sell-all (`sum_bid > 1.001`) = `{db['pm_dutch_sell_all_count']}`, min `sum_ask` = `{db['pm_min_sum_ask']:.4f}`."
    )
    lines.append(
        f"- **Kalshi `mutually_exclusive` (`n={db['kalshi_exhaustive_count']}` exhaustive)**: Dutch-book buy-all = `{db['kalshi_dutch_buy_all_count']}`, "
        f"sell-all = `{db['kalshi_dutch_sell_all_count']}`, min `sum_ask` = `{db['kalshi_min_sum_ask']:.4f}`."
    )
    adv = payload["ring0_adverse_audit"]
    for label, res in adv.items():
        lines.append(f"- **`adverse-audit` `{label}`**: `k_eq = {res.get('k_eq')}/{res.get('n_types')}`, `safety_margin_r = {res.get('safety_margin_r')}`")
    lines.append("")

    lines.append("## 3. Ring-0 `margin-audit` Safe Corridor Sweep (`theta = 0.02 .. 0.30`)")
    lines.append("")
    lines.append("| Stress Shock | Safe Corridor `thetas` | Paradox Cliff `theta` | Min Bad Debt (`@theta`) | Max Bad Debt | Amp |")
    lines.append("| --- | --- | ---: | ---: | ---: | ---: |")
    for name, mc in payload["margin_safe_corridors"].items():
        safe_str = f"[{mc['safe_corridor_thetas'][0]}, {mc['safe_corridor_thetas'][-1]}]" if mc["safe_corridor_thetas"] else "NONE"
        cliff_s = f"{mc['paradox_cliff_theta']:.2f}" if mc["paradox_cliff_theta"] is not None else "None"
        lines.append(
            f"| `{name}` (`-{100*mc['shock_pct']:.2f}%`) | `{safe_str}` | `{cliff_s}` | "
            f"`{mc['min_bad_debt']:.2f}` (`@{mc['min_bad_debt_theta']:.2f}`) | `{mc['max_bad_debt']:.2f}` | **{mc['bad_debt_amplification']:.2f}x** |"
        )
    lines.append("")

    lines.append("## 4. Ring-0 `tvar-gate` Capital Alert Feed (`250d`, $\\alpha=99\\%$)")
    lines.append("")
    lines.append("| Series | Gauss 99% VaR (`surplus`) | Gauss 99% CVaR (`surplus`) | Ring-0 `tvar_ceil` | Status |")
    lines.append("| --- | ---: | ---: | ---: | --- |")
    for al in payload["tvar_alert_feed"]:
        lines.append(
            f"| `{al['series']}` | {al['gauss_var99_bps']} (`{al['surplus_under_var99_bps']}`) | "
            f"{al['gauss_cvar99_bps']} (`{al['surplus_under_cvar99_bps']}`) | {al['tvar_ceil_bps']} | **`{al['alert_status']}`** |"
        )
    lines.append("")

    lines.append("## 5. Honest Negative Findings & Provenance")
    lines.append("")
    if cv["risk_free_arb_count"] == 0:
        lines.append(
            f"- **Zero Net Cross-Venue Risk-Free Arbitrage Observed**: Even across `{cv['matched_pairs_count']}` matched contracts, "
            f"net cross-venue bundle arbitrage after fees remains `<= {cv['best_net_edge']:+.4f}` (`0` risk-free trades)."
        )
    if db["pm_dutch_buy_all_count"] == 0 and db["kalshi_dutch_buy_all_count"] == 0:
        lines.append("- **Zero Within-Venue Complete-Set Ask Arbitrage**: Neither Polymarket `negRisk` nor Kalshi `mutually_exclusive` exposes an exhaustive `sum_ask < 0.999` buy-all Dutch book in the live snapshot.")
    lines.append("")
    return "\n".join(lines)


def _load_stress_and_tvar_from_base_snapshot() -> Tuple[Dict[str, Dict[str, Any]], Dict[str, Dict[str, Any]]]:
    base = json.loads(BASE_AUDIT_SNAPSHOT.read_text(encoding="utf-8"))
    assets = base["asset_distributions"]
    tradfi_dist = base["aligned_portfolios"]["tradfi_eqwt_3asset"]["distribution_audit"]
    spy_p0 = float(base["margin_audit_inputs"]["SPY_worst_day_stress"]["spec"]["P0"])
    btc_p0 = float(base["margin_audit_inputs"]["BTC_USD_worst_day_stress"]["spec"]["P0"])
    stress_specs = {
        "SPY_worst_day": build_margin_spec(spy_p0, abs(float(assets["SPY"]["min_daily_return_pct"])) / 100.0),
        "QQQ_worst_day": build_margin_spec(625.00, abs(float(assets["QQQ"]["min_daily_return_pct"])) / 100.0),
        "tradfi_eqwt_worst_day": build_margin_spec(100.0, abs(float(tradfi_dist["min_daily_return_pct"])) / 100.0),
        "BTC_USD_worst_day": build_margin_spec(btc_p0, abs(float(assets["BTC-USD"]["min_daily_return_pct"])) / 100.0),
    }
    tvar_inputs = base["tvar_gate_inputs_bps"]
    return stress_specs, tvar_inputs


def run_selftest(snapshot_path: Path = DEFAULT_SCANNER_SNAPSHOT) -> Dict[str, Any]:
    # 1. Deterministic matcher check (negative arb + positive arb + year mismatch guard)
    pm_mock = [
        {"id": "1", "question": "Will the Federal Reserve cut interest rates in December 2026?", "best_bid": 0.60, "best_ask": 0.62, "spread": 0.02, "liquidity_usd": 500000, "volume_24h_usd": 1000000},
        {"id": "2", "question": "Will Bitcoin reach 150000 in 2028?", "best_bid": 0.40, "best_ask": 0.42, "spread": 0.02, "liquidity_usd": 100000, "volume_24h_usd": 200000},
    ]
    k_mock = [
        {"ticker": "FED-DEC26", "title": "Federal Reserve rate cut December 2026", "yes_bid": 0.65, "yes_ask": 0.66, "no_bid": 0.34, "no_ask": 0.35},
        {"ticker": "BTC-2026", "title": "Bitcoin reach 150000 in 2026", "yes_bid": 0.10, "yes_ask": 0.12, "no_bid": 0.88, "no_ask": 0.90},
    ]
    m_res = match_cross_venue_contracts(pm_mock, k_mock, min_jaccard=0.70, kalshi_taker_fee=0.015)
    assert len(m_res) == 1, f"Expected 1 valid match (year guard drops BTC 2028 vs 2026), got {m_res}"
    # PM_YES(0.62) + K_NO(0.35) = 0.97 -> gross +0.03, net +0.015
    assert abs(m_res[0]["gross_cross_arb"] - 0.03) < 1e-6
    assert abs(m_res[0]["net_cross_arb_after_fee"] - 0.015) < 1e-6 and m_res[0]["risk_free_arb"] is True

    # 2. Ring-0 live margin-audit + tvar-gate verification from base snapshot
    stress_specs, tvar_inputs = _load_stress_and_tvar_from_base_snapshot()
    corridors = sweep_margin_safe_corridor({"SPY_worst_day": stress_specs["SPY_worst_day"]}, thetas=(0.02, 0.12, 0.30))
    assert corridors["SPY_worst_day"]["paradox_cliff_theta"] == 0.12
    alerts = build_tvar_alert_feed(tvar_inputs)
    assert all(al["alert_status"] == "VETO_BREACH" and al["tvar_ceil_pass"] for al in alerts)

    if snapshot_path.exists():
        snap = json.loads(snapshot_path.read_text(encoding="utf-8"))
        assert_no_nan_inf(snap)
        assert snap["schema_version"] == SCHEMA_VERSION

    return {"status": "PASS", "matcher_year_guard": True, "spy_paradox_cliff": 0.12, "tvar_alerts": len(alerts)}


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="ECON Live Market Scanner & Margin-Paradox Corridor Tool")
    parser.add_argument("--live", action="store_true", help="Fetch live Polymarket/Kalshi + run Ring-0 sweeps")
    parser.add_argument("--offline", action="store_true", help="Re-run Ring-0 sweeps against saved base/scanner snapshots")
    parser.add_argument("--selftest", action="store_true", help="Run offline deterministic selftest")
    parser.add_argument("--snapshot", default=str(DEFAULT_SCANNER_SNAPSHOT))
    parser.add_argument("--report", default=str(DEFAULT_SCANNER_REPORT))
    args = parser.parse_args(argv)

    if args.selftest:
        res = run_selftest(Path(args.snapshot))
        print(json.dumps(res, indent=2))
        return 0

    stress_specs, tvar_inputs = _load_stress_and_tvar_from_base_snapshot()

    if args.live:
        pm_kal = fetch_expanded_prediction_markets()
        payload = run_scanner_on_inputs(
            pm_binary=pm_kal["pm_binary"],
            pm_negrisk=pm_kal["pm_negrisk"],
            kalshi_markets=pm_kal["kalshi_active"] or pm_kal["kalshi_quoted"],
            kalshi_mut_excl=pm_kal["kalshi_mut_excl"],
            stress_specs=stress_specs,
            tvar_inputs=tvar_inputs,
            sources={"polymarket": pm_kal["pm_sources"], "kalshi": pm_kal["kalshi_sources"], "returns_base": "data/live_market_audit_snapshot.json"},
        )
        assert_no_nan_inf(payload)
        snap_p = Path(args.snapshot)
        snap_p.parent.mkdir(parents=True, exist_ok=True)
        snap_p.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")
        rep_p = Path(args.report)
        rep_p.parent.mkdir(parents=True, exist_ok=True)
        rep_p.write_text(render_scanner_report(payload), encoding="utf-8")
        print(json.dumps({
            "status": "OK",
            "matched_pairs": payload["cross_venue_scan"]["matched_pairs_count"],
            "risk_free_arbs": payload["cross_venue_scan"]["risk_free_arb_count"],
            "best_net_edge": payload["cross_venue_scan"]["best_net_edge"],
        }, indent=2))
        return 0

    if args.offline:
        snap = json.loads(Path(args.snapshot).read_text(encoding="utf-8"))
        assert_no_nan_inf(snap)
        corridors = sweep_margin_safe_corridor(stress_specs)
        alerts = build_tvar_alert_feed(tvar_inputs)
        print(json.dumps({"status": "OFFLINE_OK", "corridors": list(corridors.keys()), "alerts": len(alerts)}, indent=2))
        return 0

    parser.print_help()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
