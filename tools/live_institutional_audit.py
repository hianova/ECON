#!/usr/bin/env python3
"""Live Institutional Market Microstructure & Prediction-Market Audit (ECON Ring-0).

Fetches real public daily market returns (TradFi ETFs + Crypto spot) and active
prediction-market orderbooks (Polymarket Gamma API + Kalshi Trade API v2) with
zero API keys, audits Gaussian normality assumptions against empirical tails
using deterministic bootstrap/permutation tests (seed=20261209, n_perm=2000),
and pipes real empirical distributions into Ring-0 `build/econ_cli`.

Supports `--live` (fetch + audit + save snapshot) and `--selftest` (offline
verification against `data/live_market_audit_snapshot.json` + live `econ_cli`).
"""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import Any, Dict, List, Optional, Tuple
import urllib.error
import urllib.request

import numpy as np


REPO_ROOT = Path(__file__).resolve().parent.parent
ECON_CLI = REPO_ROOT / "build" / "econ_cli"
DEFAULT_SNAPSHOT = REPO_ROOT / "data" / "live_market_audit_snapshot.json"

SEED = 20261209
N_PERM = 2000
Z_99 = 2.3263478740408408
Z_95 = 1.6448536269514722

USER_AGENT = "Mozilla/5.0 (compatible; EconInstAudit/1.0)"


def utc_now_iso() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def assert_no_nan_inf(obj: Any, path: str = "root") -> None:
    if isinstance(obj, float):
        if math.isnan(obj) or math.isinf(obj):
            raise ValueError("Non-finite float at {}: {}".format(path, obj))
    elif isinstance(obj, dict):
        for k, v in obj.items():
            assert_no_nan_inf(v, "{}.{}".format(path, k))
    elif isinstance(obj, list):
        for idx, v in enumerate(obj):
            assert_no_nan_inf(v, "{}[{}]".format(path, idx))


def http_get_bytes(url: str, timeout: int = 15) -> Tuple[int, bytes, str]:
    req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    fetched_utc = utc_now_iso()
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        return int(resp.status), resp.read(), fetched_utc


def probe_stooq_endpoints() -> List[Dict[str, Any]]:
    probes = []
    for sym in ("spy.us", "qqq.us"):
        url = "https://stooq.com/q/d/l/?s={}&i=d".format(sym)
        try:
            status, raw, ts = http_get_bytes(url, timeout=10)
            preview = raw[:120].decode("utf-8", "replace")
            is_csv = preview.lstrip().startswith("Date,Open,High,Low,Close")
            probes.append({
                "source": "stooq",
                "symbol": sym,
                "url": url,
                "fetched_utc": ts,
                "http_status": status,
                "bytes": len(raw),
                "sha256": hashlib.sha256(raw).hexdigest(),
                "usable_csv": bool(is_csv),
                "note": "CSV OK" if is_csv else "HTML anti-bot/noscript challenge returned; bypassed=False, using fallback",
            })
        except Exception as exc:
            probes.append({
                "source": "stooq",
                "symbol": sym,
                "url": url,
                "fetched_utc": utc_now_iso(),
                "http_status": None,
                "bytes": 0,
                "sha256": None,
                "usable_csv": False,
                "note": "Fetch error: {}".format(exc),
            })
    return probes


def fetch_yahoo_daily(symbol: str) -> Dict[str, Any]:
    url = "https://query1.finance.yahoo.com/v8/finance/chart/{}?range=2y&interval=1d".format(symbol)
    status, raw, ts = http_get_bytes(url)
    sha = hashlib.sha256(raw).hexdigest()
    payload = json.loads(raw.decode("utf-8"))
    res = payload["chart"]["result"][0]
    timestamps = res["timestamp"]
    closes = res["indicators"]["quote"][0]["close"]
    dates: List[str] = []
    vals: List[float] = []
    for t, c in zip(timestamps, closes):
        if c is None or not math.isfinite(float(c)) or float(c) <= 0.0:
            continue
        d_str = datetime.fromtimestamp(int(t), tz=timezone.utc).strftime("%Y-%m-%d")
        dates.append(d_str)
        vals.append(float(c))
    if len(vals) < 201:
        raise RuntimeError("Insufficient Yahoo daily bars for {}: {}".format(symbol, len(vals)))
    return {
        "asset": symbol,
        "provider": "yahoo_finance_v8",
        "url": url,
        "fetched_utc": ts,
        "http_status": status,
        "bytes": len(raw),
        "sha256": sha,
        "dates": dates,
        "closes": vals,
    }


def fetch_kraken_daily(pair: str, asset_label: str) -> Dict[str, Any]:
    url = "https://api.kraken.com/0/public/OHLC?pair={}&interval=1440".format(pair)
    status, raw, ts = http_get_bytes(url)
    sha = hashlib.sha256(raw).hexdigest()
    payload = json.loads(raw.decode("utf-8"))
    if payload.get("error"):
        raise RuntimeError("Kraken error for {}: {}".format(pair, payload["error"]))
    result = payload["result"]
    key = [k for k in result.keys() if k != "last"][0]
    rows = sorted(result[key], key=lambda r: int(r[0]))
    dates: List[str] = []
    vals: List[float] = []
    seen_dates = set()
    for row in rows:
        d_str = datetime.fromtimestamp(int(row[0]), tz=timezone.utc).strftime("%Y-%m-%d")
        c = float(row[4])
        if d_str in seen_dates or not math.isfinite(c) or c <= 0.0:
            continue
        seen_dates.add(d_str)
        dates.append(d_str)
        vals.append(c)
    if len(vals) < 201:
        raise RuntimeError("Insufficient Kraken daily bars for {}: {}".format(pair, len(vals)))
    return {
        "asset": asset_label,
        "provider": "kraken_public_ohlc",
        "url": url,
        "fetched_utc": ts,
        "http_status": status,
        "bytes": len(raw),
        "sha256": sha,
        "dates": dates,
        "closes": vals,
    }


def fetch_coinbase_daily(product_id: str) -> Dict[str, Any]:
    url = "https://api.exchange.coinbase.com/products/{}/candles?granularity=86400".format(product_id)
    status, raw, ts = http_get_bytes(url)
    sha = hashlib.sha256(raw).hexdigest()
    rows = json.loads(raw.decode("utf-8"))
    rows = sorted(rows, key=lambda r: int(r[0]))
    dates: List[str] = []
    vals: List[float] = []
    seen_dates = set()
    for row in rows:
        d_str = datetime.fromtimestamp(int(row[0]), tz=timezone.utc).strftime("%Y-%m-%d")
        c = float(row[4])
        if d_str in seen_dates or not math.isfinite(c) or c <= 0.0:
            continue
        seen_dates.add(d_str)
        dates.append(d_str)
        vals.append(c)
    if len(vals) < 201:
        raise RuntimeError("Insufficient Coinbase daily bars for {}: {}".format(product_id, len(vals)))
    return {
        "asset": product_id,
        "provider": "coinbase_exchange_candles",
        "url": url,
        "fetched_utc": ts,
        "http_status": status,
        "bytes": len(raw),
        "sha256": sha,
        "dates": dates,
        "closes": vals,
    }


def fetch_polymarket_data() -> Dict[str, Any]:
    url_events = "https://gamma-api.polymarket.com/events?closed=false&order=volume24hr&ascending=false&limit=50"
    url_markets = "https://gamma-api.polymarket.com/markets?closed=false&order=volume24hr&ascending=false&limit=50"
    st_e, raw_e, ts_e = http_get_bytes(url_events)
    st_m, raw_m, ts_m = http_get_bytes(url_markets)
    events = json.loads(raw_e.decode("utf-8"))
    markets = json.loads(raw_m.decode("utf-8"))

    binary_markets: List[Dict[str, Any]] = []
    for m in markets:
        if not m.get("active") or m.get("closed") or not m.get("acceptingOrders"):
            continue
        op_raw = m.get("outcomePrices")
        if not op_raw:
            continue
        try:
            op = [float(x) for x in json.loads(op_raw)]
        except Exception:
            continue
        if len(op) != 2:
            continue
        bid = m.get("bestBid")
        ask = m.get("bestAsk")
        if bid is None or ask is None:
            continue
        bid_f = float(bid)
        ask_f = float(ask)
        spread = float(m["spread"]) if m.get("spread") is not None else max(0.0, ask_f - bid_f)
        liq = float(m.get("liquidityNum") or m.get("liquidity") or 0.0)
        vol24 = float(m.get("volume24hr") or 0.0)
        if not (math.isfinite(spread) and math.isfinite(liq) and math.isfinite(vol24)):
            continue
        binary_markets.append({
            "id": str(m.get("id", "")),
            "question": str(m.get("question", ""))[:120],
            "yes_mid": round(op[0], 6),
            "no_mid": round(op[1], 6),
            "best_bid": round(bid_f, 6),
            "best_ask": round(ask_f, 6),
            "spread": round(spread, 6),
            "mid_sum": round(op[0] + op[1], 6),
            "liquidity_usd": round(liq, 2),
            "volume_24h_usd": round(vol24, 2),
        })

    negrisk_events: List[Dict[str, Any]] = []
    for ev in events:
        if not ev.get("negRisk"):
            continue
        ms = [
            m for m in ev.get("markets", [])
            if m.get("active") and not m.get("closed") and m.get("acceptingOrders") and m.get("outcomePrices")
        ]
        if len(ms) < 2:
            continue
        sum_bid = 0.0
        sum_mid = 0.0
        sum_ask = 0.0
        total_liq = 0.0
        for m in ms:
            try:
                op = [float(x) for x in json.loads(m["outcomePrices"])]
            except Exception:
                continue
            sum_mid += op[0]
            sum_bid += float(m.get("bestBid") or 0.0)
            sum_ask += float(m.get("bestAsk") or 1.0)
            total_liq += float(m.get("liquidityNum") or m.get("liquidity") or 0.0)
        vol24 = float(ev.get("volume24hr") or 0.0)
        negrisk_events.append({
            "id": str(ev.get("id", "")),
            "title": str(ev.get("title", ""))[:120],
            "n_active_outcomes": len(ms),
            "sum_bid": round(sum_bid, 6),
            "sum_mid": round(sum_mid, 6),
            "sum_ask": round(sum_ask, 6),
            "mid_overround": round(sum_mid - 1.0, 6),
            "ask_overround": round(sum_ask - 1.0, 6),
            "bid_underround": round(sum_bid - 1.0, 6),
            "agg_spread": round(sum_ask - sum_bid, 6),
            "liquidity_usd": round(total_liq, 2),
            "volume_24h_usd": round(vol24, 2),
        })

    return {
        "sources": [
            {
                "name": "polymarket_gamma_events",
                "url": url_events,
                "fetched_utc": ts_e,
                "http_status": st_e,
                "bytes": len(raw_e),
                "sha256": hashlib.sha256(raw_e).hexdigest(),
            },
            {
                "name": "polymarket_gamma_markets",
                "url": url_markets,
                "fetched_utc": ts_m,
                "http_status": st_m,
                "bytes": len(raw_m),
                "sha256": hashlib.sha256(raw_m).hexdigest(),
            },
        ],
        "binary_markets": binary_markets,
        "negrisk_events": negrisk_events,
    }


def fetch_kalshi_data() -> Dict[str, Any]:
    url_events = "https://api.elections.kalshi.com/trade-api/v2/events?limit=100&status=open&with_nested_markets=true"
    st_e, raw_e, ts_e = http_get_bytes(url_events)
    payload = json.loads(raw_e.decode("utf-8"))
    events = payload.get("events", [])

    binary_markets: List[Dict[str, Any]] = []
    mut_excl_events: List[Dict[str, Any]] = []

    for ev in events:
        ms = ev.get("markets", [])
        for m in ms:
            yb = m.get("yes_bid_dollars")
            ya = m.get("yes_ask_dollars")
            nb = m.get("no_bid_dollars")
            na = m.get("no_ask_dollars")
            if yb is None or ya is None or na is None:
                continue
            yb_f = float(yb)
            ya_f = float(ya)
            nb_f = float(nb) if nb is not None else max(0.0, 1.0 - ya_f)
            na_f = float(na)
            if ya_f <= 0.0 or ya_f > 1.0 or yb_f < 0.0:
                continue
            vol24 = float(m.get("volume_24h_fp") or 0.0)
            oi = float(m.get("open_interest_fp") or 0.0)
            spread = max(0.0, ya_f - yb_f)
            ask_overround = (ya_f + na_f) - 1.0
            binary_markets.append({
                "ticker": str(m.get("ticker", "")),
                "title": str(m.get("title", ""))[:120],
                "yes_bid": round(yb_f, 6),
                "yes_ask": round(ya_f, 6),
                "no_bid": round(nb_f, 6),
                "no_ask": round(na_f, 6),
                "spread": round(spread, 6),
                "binary_ask_overround": round(ask_overround, 6),
                "open_interest": round(oi, 2),
                "volume_24h": round(vol24, 2),
            })

        if ev.get("mutually_exclusive") and len(ms) >= 2:
            sum_bid = sum(float(m.get("yes_bid_dollars") or 0.0) for m in ms)
            sum_ask = sum(float(m.get("yes_ask_dollars") or 0.0) for m in ms)
            sum_mid = 0.5 * (sum_bid + sum_ask)
            vol24 = sum(float(m.get("volume_24h_fp") or 0.0) for m in ms)
            oi_tot = sum(float(m.get("open_interest_fp") or 0.0) for m in ms)
            mut_excl_events.append({
                "event_ticker": str(ev.get("event_ticker", "")),
                "title": str(ev.get("title", ""))[:120],
                "n_outcomes": len(ms),
                "sum_bid": round(sum_bid, 6),
                "sum_mid": round(sum_mid, 6),
                "sum_ask": round(sum_ask, 6),
                "mid_overround": round(sum_mid - 1.0, 6),
                "ask_overround": round(sum_ask - 1.0, 6),
                "agg_spread": round(sum_ask - sum_bid, 6),
                "open_interest": round(oi_tot, 2),
                "volume_24h": round(vol24, 2),
            })

    binary_markets.sort(key=lambda x: (x["volume_24h"], x["open_interest"]), reverse=True)
    mut_excl_events.sort(key=lambda x: (x["volume_24h"], x["open_interest"]), reverse=True)

    return {
        "sources": [
            {
                "name": "kalshi_trade_api_v2_events",
                "url": url_events,
                "fetched_utc": ts_e,
                "http_status": st_e,
                "bytes": len(raw_e),
                "sha256": hashlib.sha256(raw_e).hexdigest(),
            }
        ],
        "binary_markets_active": [m for m in binary_markets if m["volume_24h"] > 0.0],
        "binary_markets_top50": binary_markets[:50],
        "total_open_quoted_markets": len(binary_markets),
        "mut_excl_events": mut_excl_events,
    }


def compute_returns(dates: List[str], closes: List[float]) -> Tuple[List[str], np.ndarray]:
    arr = np.asarray(closes, dtype=np.float64)
    rets = np.diff(arr) / arr[:-1]
    return dates[1:], rets


def analyze_asset_distribution(
    asset_name: str,
    dates: List[str],
    rets: np.ndarray,
    n_perm: int,
    seed: int = SEED,
) -> Dict[str, Any]:
    rng = np.random.default_rng(seed)
    n = int(rets.shape[0])
    mu = float(np.mean(rets))
    sd = float(np.std(rets, ddof=1))
    z = (rets - mu) / sd
    skew = float(np.mean(z ** 3))
    ex_kurt = float(np.mean(z ** 4) - 3.0)

    thresh_1 = mu - Z_99 * sd
    thresh_5 = mu - Z_95 * sd
    b1_count = int(np.sum(rets < thresh_1))
    b5_count = int(np.sum(rets < thresh_5))
    b1_rate = b1_count / float(n)
    b5_rate = b5_count / float(n)

    # Parametric Gaussian null simulations (n_perm x n) for exact p-values
    g_draws = rng.standard_normal(size=(n_perm, n))
    g_z = (g_draws - g_draws.mean(axis=1, keepdims=True)) / g_draws.std(axis=1, ddof=1, keepdims=True)
    g_kurt = np.mean(g_z ** 4, axis=1) - 3.0
    g_b1 = np.sum(g_z < -Z_99, axis=1)
    g_b5 = np.sum(g_z < -Z_95, axis=1)

    p_kurt_vs_gauss = float((1 + np.sum(g_kurt >= ex_kurt)) / float(n_perm + 1))
    p_b1_excess = float((1 + np.sum(g_b1 >= b1_count)) / float(n_perm + 1))
    p_b5_excess = float((1 + np.sum(g_b5 >= b5_count)) / float(n_perm + 1))

    # Non-parametric bootstrap 95% CIs (n_perm resamples)
    idx = rng.integers(0, n, size=(n_perm, n))
    boot = rets[idx]
    b_mu = boot.mean(axis=1, keepdims=True)
    b_sd = boot.std(axis=1, ddof=1, keepdims=True)
    b_z = (boot - b_mu) / b_sd
    boot_kurt = np.mean(b_z ** 4, axis=1) - 3.0
    boot_b1 = np.sum(boot < thresh_1, axis=1) / float(n)
    boot_b5 = np.sum(boot < thresh_5, axis=1) / float(n)

    # Empirical losses L = -rets
    losses = -rets
    sorted_l = np.sort(losses)
    k99 = min(n - 1, int(math.floor(0.99 * n)))
    k95 = min(n - 1, int(math.floor(0.95 * n)))
    emp_var99 = float(sorted_l[k99])
    emp_cvar99 = float(np.mean(sorted_l[k99:]))
    emp_var95 = float(sorted_l[k95])
    emp_cvar95 = float(np.mean(sorted_l[k95:]))
    gauss_var99 = float(-mu + Z_99 * sd)
    gauss_cvar99 = float(-mu + sd * (math.exp(-0.5 * Z_99 * Z_99) / (math.sqrt(2.0 * math.pi) * 0.01)))

    return {
        "asset": asset_name,
        "n_obs": n,
        "start_date": dates[0],
        "end_date": dates[-1],
        "mean_daily_pct": round(mu * 100.0, 6),
        "std_daily_pct": round(sd * 100.0, 6),
        "skewness": round(skew, 6),
        "excess_kurtosis": round(ex_kurt, 6),
        "kurtosis_boot_ci95": [
            round(float(np.percentile(boot_kurt, 2.5)), 6),
            round(float(np.percentile(boot_kurt, 97.5)), 6),
        ],
        "p_kurtosis_vs_gaussian": round(p_kurt_vs_gauss, 6),
        "min_daily_return_pct": round(float(np.min(rets)) * 100.0, 6),
        "max_daily_return_pct": round(float(np.max(rets)) * 100.0, 6),
        "breach_1pct_count": b1_count,
        "breach_1pct_rate": round(b1_rate, 6),
        "breach_1pct_excess_ratio": round(b1_rate / 0.01, 4),
        "breach_1pct_boot_ci95": [
            round(float(np.percentile(boot_b1, 2.5)), 6),
            round(float(np.percentile(boot_b1, 97.5)), 6),
        ],
        "p_breach_1pct_vs_gaussian": round(p_b1_excess, 6),
        "breach_5pct_count": b5_count,
        "breach_5pct_rate": round(b5_rate, 6),
        "breach_5pct_excess_ratio": round(b5_rate / 0.05, 4),
        "breach_5pct_boot_ci95": [
            round(float(np.percentile(boot_b5, 2.5)), 6),
            round(float(np.percentile(boot_b5, 97.5)), 6),
        ],
        "p_breach_5pct_vs_gaussian": round(p_b5_excess, 6),
        "emp_var99_pct": round(emp_var99 * 100.0, 6),
        "emp_cvar99_pct": round(emp_cvar99 * 100.0, 6),
        "gauss_var99_pct": round(gauss_var99 * 100.0, 6),
        "gauss_cvar99_pct": round(gauss_cvar99 * 100.0, 6),
        "emp_var95_pct": round(emp_var95 * 100.0, 6),
        "emp_cvar95_pct": round(emp_cvar95 * 100.0, 6),
    }


def align_asset_returns(series_map: Dict[str, Tuple[List[str], np.ndarray]], names: List[str]) -> Tuple[List[str], np.ndarray]:
    date_sets = [set(series_map[n][0]) for n in names]
    common = sorted(set.intersection(*date_sets))
    if len(common) < 200:
        raise RuntimeError("Aligned common dates < 200 for {}: {}".format(names, len(common)))
    mat = np.zeros((len(names), len(common)), dtype=np.float64)
    for i, name in enumerate(names):
        d_list, r_arr = series_map[name]
        lookup = dict(zip(d_list, r_arr.tolist()))
        mat[i, :] = [lookup[d] for d in common]
    return common, mat


def build_risk_table_payload(
    rets_mat: np.ndarray,
    alpha: float = 0.99,
    n_bins: int = 64,
    ruin_mult_sd: float = 3.0,
) -> Dict[str, Any]:
    """Convert aligned asset return matrix (d x T) into ECON `risk-dro` / `ruin-bound` JSON.

    Uses equal-weight marginal loss percentages `L = -(1/d)*r*100`, quantized into
    64 equal-probability empirical quantile bins per asset (`ECON_RISK_MAX_BINS = 64`).
    """
    d, T = rets_mat.shape
    losses_pct = -(rets_mat / float(d)) * 100.0
    corr = np.corrcoef(losses_pct)
    corr = np.nan_to_num(corr, nan=0.0)
    for i in range(d):
        corr[i, i] = 1.0

    # Quantile grid at midpoints (b + 0.5) / n_bins
    q_grid = (np.arange(n_bins, dtype=np.float64) + 0.5) / float(n_bins)
    samples: List[List[float]] = []
    for i in range(d):
        qs = np.quantile(losses_pct[i], q_grid).tolist()
        samples.append([round(float(x), 6) for x in qs])

    # Portfolio daily loss in %
    port_loss = np.sum(losses_pct, axis=0)
    mu_p = float(np.mean(port_loss))
    sd_p = float(np.std(port_loss, ddof=0))
    worst_p = float(np.max(port_loss))
    ruin_u = max(worst_p, mu_p + ruin_mult_sd * sd_p)

    return {
        "n_assets": int(d),
        "n_bins": int(n_bins),
        "alpha": float(alpha),
        "pareto_tail": 3.0,
        "ruin_threshold": round(ruin_u, 6),
        "corr": [[round(float(corr[i, j]), 6) for j in range(d)] for i in range(d)],
        "samples": samples,
    }


def run_econ_cli_json(args: List[str], input_payload: Dict[str, Any]) -> Dict[str, Any]:
    if not ECON_CLI.exists():
        raise FileNotFoundError("Missing Ring-0 binary: {}".format(ECON_CLI))
    with tempfile.TemporaryDirectory() as tmpdir:
        tmp = Path(tmpdir)
        in_path = tmp / "input.json"
        out_path = tmp / "output.json"
        in_path.write_text(json.dumps(input_payload), encoding="utf-8")
        cmd = [str(ECON_CLI)] + args + [str(in_path), "--json", str(out_path)]
        # Wait: subcommand expects <subcmd> <input.json> [flags] --json <out.json>
        subcmd = args[0]
        extra = args[1:]
        cmd = [str(ECON_CLI), subcmd, str(in_path)] + extra + ["--json", str(out_path)]
        proc = subprocess.run(cmd, capture_output=True, text=True, check=True)
        res = json.loads(out_path.read_text(encoding="utf-8"))
        res["_stdout"] = proc.stdout.strip()
        return res


def hhi_concentration(weights: List[float]) -> Dict[str, float]:
    arr = np.asarray([max(0.0, float(w)) for w in weights], dtype=np.float64)
    tot = float(np.sum(arr))
    if tot <= 0.0 or arr.size == 0:
        return {"total": 0.0, "hhi": 0.0, "top1_share": 0.0, "top3_share": 0.0, "top5_share": 0.0}
    shares = np.sort(arr / tot)[::-1]
    return {
        "total": round(tot, 2),
        "hhi": round(float(np.sum(shares ** 2)), 6),
        "top1_share": round(float(shares[0]), 6),
        "top3_share": round(float(np.sum(shares[:3])), 6),
        "top5_share": round(float(np.sum(shares[:5])), 6),
    }


def signflip_and_boot_test(values: np.ndarray, n_perm: int, seed: int = SEED) -> Dict[str, Any]:
    rng = np.random.default_rng(seed)
    n = int(values.shape[0])
    if n == 0:
        return {"n": 0, "mean": 0.0, "median": 0.0, "boot_ci95_mean": [0.0, 0.0], "p_two_sided_signflip": 1.0}
    obs_mean = float(np.mean(values))
    obs_med = float(np.median(values))
    signs = rng.choice(np.array([-1.0, 1.0]), size=(n_perm, n))
    perm_means = np.mean(signs * values[None, :], axis=1)
    p_two = float((1 + np.sum(np.abs(perm_means) >= abs(obs_mean))) / float(n_perm + 1))
    p_gt_zero = float((1 + np.sum(perm_means >= obs_mean)) / float(n_perm + 1))

    idx = rng.integers(0, n, size=(n_perm, n))
    boot_means = np.mean(values[idx], axis=1)
    return {
        "n": n,
        "mean": round(obs_mean, 6),
        "median": round(obs_med, 6),
        "min": round(float(np.min(values)), 6),
        "max": round(float(np.max(values)), 6),
        "boot_ci95_mean": [
            round(float(np.percentile(boot_means, 2.5)), 6),
            round(float(np.percentile(boot_means, 97.5)), 6),
        ],
        "p_two_sided_signflip": round(p_two, 6),
        "p_one_sided_gt_zero": round(p_gt_zero, 6),
    }


def two_sample_perm_test(a: np.ndarray, b: np.ndarray, n_perm: int, seed: int = SEED) -> Dict[str, Any]:
    rng = np.random.default_rng(seed)
    na, nb = int(a.shape[0]), int(b.shape[0])
    obs_diff = float(np.mean(a) - np.mean(b))
    obs_med_diff = float(np.median(a) - np.median(b))
    pooled = np.concatenate([a, b])
    diffs = np.empty(n_perm, dtype=np.float64)
    for i in range(n_perm):
        perm = rng.permutation(pooled)
        diffs[i] = float(np.mean(perm[:na]) - np.mean(perm[na:]))
    p_two = float((1 + np.sum(np.abs(diffs) >= abs(obs_diff))) / float(n_perm + 1))
    return {
        "n_a": na,
        "n_b": nb,
        "mean_a": round(float(np.mean(a)), 6),
        "mean_b": round(float(np.mean(b)), 6),
        "median_a": round(float(np.median(a)), 6),
        "median_b": round(float(np.median(b)), 6),
        "mean_diff_a_minus_b": round(obs_diff, 6),
        "median_diff_a_minus_b": round(obs_med_diff, 6),
        "p_two_sided_perm": round(p_two, 6),
    }


def build_adverse_spec_from_pm(binary_markets: List[Dict[str, Any]]) -> Tuple[Dict[str, Any], Dict[str, Any]]:
    """Build an ECON adverse-audit spec (n_types <= 20) from top liquid prediction markets."""
    ranked = sorted(binary_markets, key=lambda m: m["volume_24h_usd"], reverse=True)[:20]
    if len(ranked) < 5:
        raise RuntimeError("Need at least 5 active binary Polymarket markets")
    # Order ascending by quality (tightest markets = highest quality value; widest = lowest quality)
    by_spread_desc = sorted(ranked, key=lambda m: m["spread"], reverse=True)
    max_sp = max(m["spread"] for m in by_spread_desc)
    max_sp = max(max_sp, 1e-4)

    weights: List[float] = []
    values: List[float] = []
    costs: List[float] = []
    for m in by_spread_desc:
        sp_norm = m["spread"] / max_sp
        val = 100.0 - 25.0 * sp_norm
        cost = val * (0.94 - 0.14 * sp_norm)  # tighter markets have thinner net margin above adverse-selection cost
        w = max(1.0, math.log1p(m["liquidity_usd"]))
        weights.append(round(w, 6))
        values.append(round(val, 6))
        costs.append(round(cost, 6))

    spec = {
        "n_types": len(by_spread_desc),
        "take_rate": round(float(np.median([m["spread"] for m in ranked])), 6),
        "weights": weights,
        "values": values,
        "costs": costs,
        "has_screening": 0,
    }
    meta = {
        "n_markets_used": len(by_spread_desc),
        "median_spread": round(float(np.median([m["spread"] for m in ranked])), 6),
        "max_spread": round(max_sp, 6),
    }
    return spec, meta


def build_margin_spec(spot_close: float, worst_day_loss_frac: float) -> Dict[str, Any]:
    """Build an 8-account staggered-leverage perp market calibrated to real worst-day shock."""
    leverages = [4.0, 5.0, 6.0, 8.0, 10.0, 12.0, 16.0, 20.0]
    h_unit = 10.0
    p0 = round(float(spot_close), 4)
    h = [h_unit for _ in leverages]
    d = [round(h_unit * p0 * (1.0 - 1.0 / lev), 4) for lev in leverages]
    c = [0.0 for _ in leverages]
    return {
        "n_accts": len(leverages),
        "P0": p0,
        "Pmin": round(0.1 * p0, 4),
        "alpha_impact": round(0.0015 * p0, 6),
        "theta_mm": 0.12,
        "shock_pct": round(float(worst_day_loss_frac), 6),
        "equity_target": 0.1,
        "h": h,
        "d": d,
        "c": c,
    }


def run_econ_audits_on_snapshot_inputs(
    aligned_portfolios: Dict[str, Dict[str, Any]],
    tvar_series_bps: Dict[str, Dict[str, Any]],
    adverse_spec: Dict[str, Any],
    adverse_take_rates: Dict[str, float],
    margin_specs: Dict[str, Dict[str, Any]],
) -> Dict[str, Any]:
    dro_results: Dict[str, Any] = {}
    ruin_results: Dict[str, Any] = {}
    for pname, pdata in aligned_portfolios.items():
        risk_tbl_99 = pdata["risk_table_99"]
        risk_tbl_95 = pdata["risk_table_95"]
        dro_99 = run_econ_cli_json(["risk-dro", "--alpha", "0.99"], risk_tbl_99)
        dro_95 = run_econ_cli_json(["risk-dro", "--alpha", "0.95"], risk_tbl_95)
        ruin_res = run_econ_cli_json(["ruin-bound", "--target-ruin", "0.005"], risk_tbl_99)
        dro_results[pname] = {"alpha_0.99": dro_99, "alpha_0.95": dro_95}
        ruin_results[pname] = ruin_res

    tvar_results: Dict[str, Any] = {}
    for tname, tdata in tvar_series_bps.items():
        losses_i = tdata["losses_bps"]
        g_var_bps = int(tdata["gauss_var99_bps"])
        g_cvar_bps = int(tdata["gauss_cvar99_bps"])
        req_var = {
            "alpha_num": 9900,
            "alpha_den": 10000,
            "capital": g_var_bps,
            "losses": losses_i,
        }
        res_var = run_econ_cli_json(["tvar-gate"], req_var)
        req_cvar = {
            "alpha_num": 9900,
            "alpha_den": 10000,
            "capital": g_cvar_bps,
            "losses": losses_i,
        }
        res_cvar = run_econ_cli_json(["tvar-gate"], req_cvar)
        repaired_cap = int(res_var["tvar_ceil"])
        req_rep = {
            "alpha_num": 9900,
            "alpha_den": 10000,
            "capital": repaired_cap,
            "losses": losses_i,
        }
        res_rep = run_econ_cli_json(["tvar-gate"], req_rep)
        tvar_results[tname] = {
            "n_losses": len(losses_i),
            "gauss_var99_capital_bps": g_var_bps,
            "gauss_cvar99_capital_bps": g_cvar_bps,
            "repaired_tvar_ceil_capital_bps": repaired_cap,
            "gate_under_gauss_var99": res_var,
            "gate_under_gauss_cvar99": res_cvar,
            "gate_under_ring0_tvar_ceil": res_rep,
        }

    adverse_results: Dict[str, Any] = {}
    for label, tr in adverse_take_rates.items():
        adverse_results[label] = run_econ_cli_json(
            ["adverse-audit", "--take-rate", "{:.6f}".format(tr)],
            adverse_spec,
        )

    margin_results: Dict[str, Any] = {}
    for mname, mspec in margin_specs.items():
        thetas = mspec["thetas_to_test"]
        per_theta: Dict[str, Any] = {}
        for th_label, th_val in thetas.items():
            per_theta[th_label] = run_econ_cli_json(
                ["margin-audit", "--theta", "{:.6f}".format(th_val)],
                mspec["spec"],
            )
        margin_results[mname] = per_theta

    return {
        "risk_dro": dro_results,
        "ruin_bound": ruin_results,
        "tvar_gate": tvar_results,
        "adverse_audit": adverse_results,
        "margin_audit": margin_results,
    }


def run_live_audit(snapshot_path: Path) -> Dict[str, Any]:
    stooq_probes = probe_stooq_endpoints()

    tradfi_raw = {
        "SPY": fetch_yahoo_daily("SPY"),
        "QQQ": fetch_yahoo_daily("QQQ"),
        "TLT": fetch_yahoo_daily("TLT"),
    }
    crypto_raw = {
        "BTC-USD": fetch_kraken_daily("XBTUSD", "BTC-USD"),
        "ETH-USD": fetch_kraken_daily("ETHUSD", "ETH-USD"),
        "SOL-USD": fetch_coinbase_daily("SOL-USD"),
    }
    all_raw = {}
    all_raw.update(tradfi_raw)
    all_raw.update(crypto_raw)

    series_map: Dict[str, Tuple[List[str], np.ndarray]] = {}
    asset_audits: Dict[str, Any] = {}
    source_records: List[Dict[str, Any]] = list(stooq_probes)

    for idx_a, (name, rec) in enumerate(all_raw.items()):
        ret_dates, rets = compute_returns(rec["dates"], rec["closes"])
        series_map[name] = (ret_dates, rets)
        asset_audits[name] = analyze_asset_distribution(name, ret_dates, rets, N_PERM, SEED + 10 + idx_a)
        source_records.append({
            "source": rec["provider"],
            "symbol": name,
            "url": rec["url"],
            "fetched_utc": rec["fetched_utc"],
            "http_status": rec["http_status"],
            "bytes": rec["bytes"],
            "sha256": rec["sha256"],
            "n_return_obs": int(rets.shape[0]),
            "start_date": ret_dates[0],
            "end_date": ret_dates[-1],
        })

    # Aligned portfolios
    port_specs = {
        "tradfi_eqwt_3asset": ["SPY", "QQQ", "TLT"],
        "crypto_eqwt_3asset": ["BTC-USD", "ETH-USD", "SOL-USD"],
        "cross_asset_eqwt_5asset": ["SPY", "QQQ", "TLT", "BTC-USD", "ETH-USD"],
    }
    aligned_portfolios: Dict[str, Dict[str, Any]] = {}
    for idx_p, (pname, assets) in enumerate(port_specs.items()):
        dates_al, mat = align_asset_returns(series_map, assets)
        port_rets = np.mean(mat, axis=0)
        port_audit = analyze_asset_distribution(pname, dates_al, port_rets, N_PERM, SEED + 100 + idx_p)
        aligned_portfolios[pname] = {
            "assets": assets,
            "n_aligned_obs": int(mat.shape[1]),
            "start_date": dates_al[0],
            "end_date": dates_al[-1],
            "distribution_audit": port_audit,
            "risk_table_99": build_risk_table_payload(mat, alpha=0.99, n_bins=64),
            "risk_table_95": build_risk_table_payload(mat, alpha=0.95, n_bins=64),
        }

    # Recent 250-day integer bps loss sequences for Ring-0 Pure-GPR tvar-gate
    tvar_targets = {
        "tradfi_eqwt_250d": align_asset_returns(series_map, ["SPY", "QQQ", "TLT"])[1].mean(axis=0)[-250:],
        "SPY_250d": series_map["SPY"][1][-250:],
        "BTC_USD_250d": series_map["BTC-USD"][1][-250:],
    }
    tvar_series_bps: Dict[str, Dict[str, Any]] = {}
    for tname, r_vec in tvar_targets.items():
        mu = float(np.mean(r_vec))
        sd = float(np.std(r_vec, ddof=1))
        g_var99 = (-mu + Z_99 * sd) * 10000.0
        g_cvar99 = (-mu + sd * (math.exp(-0.5 * Z_99 * Z_99) / (math.sqrt(2.0 * math.pi) * 0.01))) * 10000.0
        losses_bps = [int(round(-float(r) * 10000.0)) for r in r_vec]
        tvar_series_bps[tname] = {
            "losses_bps": losses_bps,
            "gauss_var99_bps": int(round(g_var99)),
            "gauss_cvar99_bps": int(round(g_cvar99)),
        }

    # Prediction markets: Polymarket + Kalshi
    pm = fetch_polymarket_data()
    kal = fetch_kalshi_data()
    source_records.extend(pm["sources"])
    source_records.extend(kal["sources"])

    pm_spreads = np.array([m["spread"] for m in pm["binary_markets"]], dtype=np.float64)
    kal_active_spreads = np.array([m["spread"] for m in kal["binary_markets_active"]], dtype=np.float64)
    kal_top50_spreads = np.array([m["spread"] for m in kal["binary_markets_top50"]], dtype=np.float64)

    pm_nr_ask_ov = np.array([e["ask_overround"] for e in pm["negrisk_events"]], dtype=np.float64)
    pm_nr_mid_ov = np.array([e["mid_overround"] for e in pm["negrisk_events"]], dtype=np.float64)
    pm_nr_exhaustive = [e for e in pm["negrisk_events"] if e["sum_mid"] >= 0.95]
    pm_nr_exh_ask_ov = np.array([e["ask_overround"] for e in pm_nr_exhaustive], dtype=np.float64)
    pm_nr_exh_mid_ov = np.array([e["mid_overround"] for e in pm_nr_exhaustive], dtype=np.float64)

    kal_mut_ask_ov = np.array([e["ask_overround"] for e in kal["mut_excl_events"]], dtype=np.float64)
    kal_mut_exhaustive = [e for e in kal["mut_excl_events"] if e["sum_ask"] >= 0.95]
    kal_mut_exh_ask_ov = np.array([e["ask_overround"] for e in kal_mut_exhaustive], dtype=np.float64)

    pm_stats = {
        "n_binary_markets": len(pm["binary_markets"]),
        "binary_spread_summary": signflip_and_boot_test(pm_spreads, N_PERM, SEED + 200),
        "binary_liquidity_concentration": hhi_concentration([m["liquidity_usd"] for m in pm["binary_markets"]]),
        "binary_volume24h_concentration": hhi_concentration([m["volume_24h_usd"] for m in pm["binary_markets"]]),
        "n_negrisk_events": len(pm["negrisk_events"]),
        "negrisk_all_ask_overround_test": signflip_and_boot_test(pm_nr_ask_ov, N_PERM, SEED),
        "negrisk_all_mid_overround_test": signflip_and_boot_test(pm_nr_mid_ov, N_PERM, SEED + 201),
        "n_negrisk_exhaustive_sum_mid_ge_095": len(pm_nr_exhaustive),
        "negrisk_exhaustive_ask_overround_test": signflip_and_boot_test(pm_nr_exh_ask_ov, N_PERM, SEED + 202),
        "negrisk_exhaustive_mid_overround_test": signflip_and_boot_test(pm_nr_exh_mid_ov, N_PERM, SEED + 203),
    }

    kal_stats = {
        "total_open_quoted_markets": kal["total_open_quoted_markets"],
        "n_active_vol24_gt_0": len(kal["binary_markets_active"]),
        "active_binary_spread_summary": signflip_and_boot_test(kal_active_spreads, N_PERM, SEED + 300),
        "top50_binary_spread_summary": signflip_and_boot_test(kal_top50_spreads, N_PERM, SEED + 301),
        "top50_volume24h_concentration": hhi_concentration([m["volume_24h"] for m in kal["binary_markets_top50"]]),
        "top50_open_interest_concentration": hhi_concentration([m["open_interest"] for m in kal["binary_markets_top50"]]),
        "n_mut_excl_events": len(kal["mut_excl_events"]),
        "mut_excl_all_ask_overround_test": signflip_and_boot_test(kal_mut_ask_ov, N_PERM, SEED + 302),
        "n_mut_excl_near_complete_sum_ask_ge_095": len(kal_mut_exhaustive),
        "mut_excl_near_complete_ask_overround_test": signflip_and_boot_test(kal_mut_exh_ask_ov, N_PERM, SEED + 303),
    }

    spread_comparison = two_sample_perm_test(kal_active_spreads, pm_spreads, N_PERM, SEED + 400)

    adverse_spec, adverse_meta = build_adverse_spec_from_pm(pm["binary_markets"])
    pm_med_spread = float(np.median(pm_spreads)) if pm_spreads.size else 0.001
    pm_exh_ask_med = float(np.median(pm_nr_exh_ask_ov)) if pm_nr_exh_ask_ov.size else 0.022
    kal_exh_ask_med = float(np.median(kal_mut_exh_ask_ov)) if kal_mut_exh_ask_ov.size else 0.17

    adverse_take_rates = {
        "pm_binary_median_spread": round(pm_med_spread, 6),
        "pm_negrisk_exhaustive_median_overround": round(max(0.0, pm_exh_ask_med), 6),
        "kalshi_mut_excl_median_overround": round(max(0.0, kal_exh_ask_med), 6),
    }

    # Margin-audit specs calibrated from real BTC and SPY worst-day drawdowns
    btc_worst_loss = abs(float(np.min(series_map["BTC-USD"][1])))
    btc_vol = float(np.std(series_map["BTC-USD"][1], ddof=1))
    spy_worst_loss = abs(float(np.min(series_map["SPY"][1])))
    spy_vol = float(np.std(series_map["SPY"][1], ddof=1))

    margin_specs = {
        "BTC_USD_worst_day_stress": {
            "spec": build_margin_spec(all_raw["BTC-USD"]["closes"][-1], btc_worst_loss),
            "thetas_to_test": {
                "naive_gauss_99_var_margin": round(Z_99 * btc_vol, 6),
                "balanced_12pct": 0.12,
                "tight_30pct": 0.30,
            },
        },
        "SPY_worst_day_stress": {
            "spec": build_margin_spec(all_raw["SPY"]["closes"][-1], spy_worst_loss),
            "thetas_to_test": {
                "naive_gauss_99_var_margin": round(Z_99 * spy_vol, 6),
                "balanced_12pct": 0.12,
                "tight_30pct": 0.30,
            },
        },
    }

    econ_cli_results = run_econ_audits_on_snapshot_inputs(
        aligned_portfolios=aligned_portfolios,
        tvar_series_bps=tvar_series_bps,
        adverse_spec=adverse_spec,
        adverse_take_rates=adverse_take_rates,
        margin_specs=margin_specs,
    )

    snapshot: Dict[str, Any] = {
        "audit_metadata": {
            "audit_name": "ECON Live Institutional Market Microstructure & Prediction-Market Audit",
            "generated_utc": utc_now_iso(),
            "seed": SEED,
            "n_perm": N_PERM,
            "python_version": sys.version.split()[0],
            "econ_cli_relpath": "build/econ_cli",
        },
        "data_sources": source_records,
        "asset_distributions": asset_audits,
        "aligned_portfolios": aligned_portfolios,
        "tvar_gate_inputs_bps": tvar_series_bps,
        "prediction_markets": {
            "polymarket_summary": pm_stats,
            "polymarket_top10_binary": pm["binary_markets"][:10],
            "polymarket_negrisk_events": pm["negrisk_events"],
            "kalshi_summary": kal_stats,
            "kalshi_top10_active_binary": kal["binary_markets_active"][:10],
            "kalshi_mut_excl_events": kal["mut_excl_events"][:15],
            "kalshi_vs_polymarket_spread_perm_test": spread_comparison,
            "adverse_spec_calibration_meta": adverse_meta,
            "adverse_spec_input": adverse_spec,
            "adverse_take_rates": adverse_take_rates,
        },
        "margin_audit_inputs": margin_specs,
        "econ_cli_results": econ_cli_results,
    }

    assert_no_nan_inf(snapshot)
    snapshot_path.parent.mkdir(parents=True, exist_ok=True)
    snapshot_path.write_text(json.dumps(snapshot, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    return snapshot


def run_selftest(snapshot_path: Path) -> None:
    if not snapshot_path.exists():
        raise FileNotFoundError("Snapshot missing for --selftest: {}".format(snapshot_path))
    if not ECON_CLI.exists():
        raise FileNotFoundError("Ring-0 econ_cli missing: {}".format(ECON_CLI))

    # 1. Run built-in Ring-0 econ_cli selftest
    st_proc = subprocess.run([str(ECON_CLI), "selftest"], capture_output=True, text=True, check=True)
    if "34 / 34 PASSED" not in st_proc.stdout:
        raise AssertionError("econ_cli selftest did not report 34 / 34 PASSED")

    # 2. Load saved snapshot & validate invariants
    snap = json.loads(snapshot_path.read_text(encoding="utf-8"))
    assert_no_nan_inf(snap)

    assets = snap["asset_distributions"]
    for req_asset in ("SPY", "QQQ", "TLT", "BTC-USD", "ETH-USD", "SOL-USD"):
        if req_asset not in assets:
            raise AssertionError("Missing asset {}".format(req_asset))
        if assets[req_asset]["n_obs"] < 200:
            raise AssertionError("Asset {} has <200 obs".format(req_asset))

    # 3. Re-invoke real econ_cli offline against saved snapshot inputs and verify exact match
    recomputed = run_econ_audits_on_snapshot_inputs(
        aligned_portfolios=snap["aligned_portfolios"],
        tvar_series_bps=snap["tvar_gate_inputs_bps"],
        adverse_spec=snap["prediction_markets"]["adverse_spec_input"],
        adverse_take_rates=snap["prediction_markets"]["adverse_take_rates"],
        margin_specs=snap["margin_audit_inputs"],
    )
    saved = snap["econ_cli_results"]

    for pname in snap["aligned_portfolios"]:
        for ak in ("alpha_0.99", "alpha_0.95"):
            for fld in ("gauss_cvar", "comonotonic_cvar_ub", "moment_dro_cvar_ub", "amp_moment_vs_gauss"):
                d_val = abs(recomputed["risk_dro"][pname][ak][fld] - saved["risk_dro"][pname][ak][fld])
                if d_val > 1e-6:
                    raise AssertionError("Mismatch risk_dro {}.{}.{}: {}".format(pname, ak, fld, d_val))
        for fld in ("gauss_ruin_prob", "cantelli_ruin_ub", "min_capital_cantelli"):
            d_val = abs(recomputed["ruin_bound"][pname][fld] - saved["ruin_bound"][pname][fld])
            if d_val > 1e-6:
                raise AssertionError("Mismatch ruin_bound {}.{}: {}".format(pname, fld, d_val))

    for tname in snap["tvar_gate_inputs_bps"]:
        for mode in ("gate_under_gauss_var99", "gate_under_gauss_cvar99", "gate_under_ring0_tvar_ceil"):
            for fld in ("var_alpha", "tvar_floor", "tvar_ceil", "solvency_ok", "vetoed", "solvency_surplus"):
                if recomputed["tvar_gate"][tname][mode][fld] != saved["tvar_gate"][tname][mode][fld]:
                    raise AssertionError("Exact integer mismatch tvar_gate {}.{}.{}".format(tname, mode, fld))

    for label in snap["prediction_markets"]["adverse_take_rates"]:
        for fld in ("critical_r_star", "safety_margin_r", "k_eq"):
            if abs(recomputed["adverse_audit"][label][fld] - saved["adverse_audit"][label][fld]) > 1e-6:
                raise AssertionError("Mismatch adverse_audit {}.{}".format(label, fld))

    for mname in snap["margin_audit_inputs"]:
        for th_label in snap["margin_audit_inputs"][mname]["thetas_to_test"]:
            for fld in ("liquidated_count", "bad_debt", "macro_safety_margin", "paradox_detected"):
                if abs(recomputed["margin_audit"][mname][th_label][fld] - saved["margin_audit"][mname][th_label][fld]) > 1e-6:
                    raise AssertionError("Mismatch margin_audit {}.{}.{}".format(mname, th_label, fld))

    # 4. Deterministic seed=20261209 permutation/bootstrap check on saved Polymarket overround
    nr_ov = np.array(
        [e["ask_overround"] for e in snap["prediction_markets"]["polymarket_negrisk_events"]],
        dtype=np.float64,
    )
    re_test = signflip_and_boot_test(nr_ov, N_PERM, SEED)
    saved_test = snap["prediction_markets"]["polymarket_summary"]["negrisk_all_ask_overround_test"]
    if re_test["p_two_sided_signflip"] != saved_test["p_two_sided_signflip"]:
        raise AssertionError("Permutation determinism mismatch on negrisk ask overround")

    print(
        "[SELFTEST PASS] offline snapshot + Ring-0 econ_cli (34/34 + risk-dro/ruin-bound/tvar-gate/adverse-audit/margin-audit) "
        "+ seed={} n_perm={} determinism verified.".format(SEED, N_PERM)
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="ECON Live Market & Prediction-Market Institutional Audit")
    parser.add_argument("--live", action="store_true", help="Fetch live public data and run full Ring-0 audit")
    parser.add_argument("--selftest", action="store_true", help="Run offline verification on saved snapshot + Ring-0 econ_cli")
    parser.add_argument("--snapshot", type=Path, default=DEFAULT_SNAPSHOT, help="Path to JSON snapshot")
    args = parser.parse_args()

    if args.selftest:
        run_selftest(args.snapshot)
        return 0

    snap = run_live_audit(args.snapshot)
    print(
        "[LIVE AUDIT COMPLETE] assets={} pm_binary={} pm_negrisk={} kal_active={} snapshot={}".format(
            len(snap["asset_distributions"]),
            snap["prediction_markets"]["polymarket_summary"]["n_binary_markets"],
            snap["prediction_markets"]["polymarket_summary"]["n_negrisk_events"],
            snap["prediction_markets"]["kalshi_summary"]["n_active_vol24_gt_0"],
            args.snapshot,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
