#!/usr/bin/env python3
"""Live SEC EDGAR XBRL + FRED DGS10 + Desktop archive time_capital.db (mode=ro) adapter for Investor.

Produces compact deterministic artifacts in data/:
  - data/investor_snapshot.json
  - data/investor_packed.bin (FLWA 40B envelope + N x 128B investor_wire_record_t)
  - data/MANIFEST.json

Supports --from-snapshot for zero-network deterministic offline repacking.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import io
import json
import os
import socket
import sqlite3
import struct
import subprocess
import sys
import time
import urllib.error
import urllib.request
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

FLOW_SDK = Path(__file__).resolve().parents[4] / "FLOW" / "sdk"
if str(FLOW_SDK) not in sys.path:
    sys.path.insert(0, str(FLOW_SDK))
import flow_ingest  # noqa: E402

SCHEMA_HASH = 0x494E565F56313030  # "INV_V100"
RECORD_STRUCT = "<8sIIIi13q"  # 128 bytes
assert struct.calcsize(RECORD_STRUCT) == 128

SEC_HEADERS = {
    "User-Agent": "NatureInvestorResearch/1.0 (buffett-guardrail@local-research.org)",
    "Accept-Encoding": "identity",
}
FRED_DGS10_URL = "https://fred.stlouisfed.org/graph/fredgraph.csv?id=DGS10&cosd=2015-01-01"
_TIME_DATA_DIR = os.environ.get("TIME_DATA_DIR")
DEFAULT_TIME_DB = (
    Path(_TIME_DATA_DIR) / "time_capital.db"
    if _TIME_DATA_DIR
    else next(
        (
            p
            for base in (Path.home() / "Documents" / "civil", Path.home() / "Desktop")
            for p in base.glob("* Inc/data/time_capital.db")
        ),
        Path.home() / "Documents" / "civil" / "data" / "time_capital.db",
    )
)

BUFFETT_COHORT: list[tuple[str, str]] = [
    ("BRK-B", "0001067983"),
    ("AAPL", "0000320193"),
    ("KO", "0000021344"),
    ("AXP", "0000004962"),
    ("MCO", "0001059556"),
    ("BAC", "0000070858"),
    ("CVX", "0000093410"),
    ("OXY", "0000797468"),
    ("COST", "0000909832"),
    ("MSFT", "0000789019"),
    ("GOOGL", "0001652044"),
    ("PG", "0000080424"),
]

# Ordered GAAP XBRL tag preference lists per financial metric
TAG_MAP: dict[str, tuple[str, list[str]]] = {
    "revenue": (
        "USD",
        [
            "RevenueFromContractWithCustomerExcludingAssessedTax",
            "Revenues",
            "SalesRevenueNet",
            "InterestAndDividendIncomeOperating",
            "RevenueFromContractWithCustomerIncludingAssessedTax",
        ],
    ),
    "operating_income": (
        "USD",
        [
            "OperatingIncomeLoss",
            "IncomeLossFromContinuingOperationsBeforeIncomeTaxesExtraordinaryItemsNoncontrollingInterest",
        ],
    ),
    "net_income": (
        "USD",
        [
            "NetIncomeLoss",
            "ProfitLoss",
        ],
    ),
    "da": (
        "USD",
        [
            "DepreciationDepletionAndAmortization",
            "DepreciationAndAmortization",
            "Depreciation",
            "DepreciationAmortizationAndAccretionNet",
        ],
    ),
    "capex": (
        "USD",
        [
            "PaymentsToAcquirePropertyPlantAndEquipment",
            "PaymentsToAcquireProductiveAssets",
        ],
    ),
    "ocf": (
        "USD",
        [
            "NetCashProvidedByUsedInOperatingActivities",
            "NetCashProvidedByUsedInOperatingActivitiesContinuingOperations",
        ],
    ),
    "debt": (
        "USD",
        [
            "LongTermDebtAndCapitalLeaseObligations",
            "LongTermDebtNoncurrent",
            "LongTermDebt",
            "DebtAndCapitalLeaseObligations",
        ],
    ),
    "cash": (
        "USD",
        [
            "CashAndCashEquivalentsAtCarryingValue",
            "CashCashEquivalentsAndShortTermInvestments",
            "Cash",
        ],
    ),
    "equity": (
        "USD",
        [
            "StockholdersEquity",
            "StockholdersEquityIncludingPortionAttributableToNoncontrollingInterest",
        ],
    ),
    "shares": (
        "shares",
        [
            "WeightedAverageNumberOfDilutedSharesOutstanding",
            "WeightedAverageNumberOfSharesOutstandingBasic",
            "EntityCommonStockSharesOutstanding",
            "CommonStockSharesOutstanding",
        ],
    ),
    "interest": (
        "USD",
        [
            "InterestExpense",
            "InterestExpenseDebt",
            "InterestPaidNet",
        ],
    ),
    "buyback": (
        "USD",
        [
            "PaymentsForRepurchaseOfCommonStock",
            "PaymentsForRepurchaseOfEquity",
        ],
    ),
}


def ymd_to_int(s: str) -> int:
    s = s.strip()[:10]
    if len(s) != 10 or s[4] != "-" or s[7] != "-":
        return 0
    return int(s.replace("-", ""))


def fetch_url(url: str, headers: dict[str, str] | None = None, timeout: int = 25) -> bytes:
    cmd = ["curl", "-4", "--http1.1", "-sS", "-L", "--retry", "2", "--max-time", str(timeout)]
    if headers:
        for k, v in headers.items():
            if k.lower() != "accept-encoding":
                cmd.extend(["-H", f"{k}: {v}"])
    cmd.append(url)
    return subprocess.check_output(cmd)


def fetch_fred_dgs10() -> list[tuple[int, int]]:
    """Return sorted list of (yyyymmdd, bps) observations from FRED DGS10."""
    raw = fetch_url(FRED_DGS10_URL).decode("utf-8", errors="replace")
    out: list[tuple[int, int]] = []
    reader = csv.reader(io.StringIO(raw))
    next(reader, None)
    for row in reader:
        if len(row) < 2:
            continue
        ds, vs = row[0].strip(), row[1].strip()
        if not vs or vs == ".":
            continue
        dt = ymd_to_int(ds)
        if dt > 0:
            bps = int(round(float(vs) * 100.0))
            out.append((dt, bps))
    out.sort()
    return out


def lookup_dgs10(dgs10: list[tuple[int, int]], as_of_ymd: int) -> int:
    """Strictly causal latest DGS10 <= as_of_ymd (fallback 425 bps if before series)."""
    lo, hi = 0, len(dgs10) - 1
    ans = 425
    while lo <= hi:
        mid = (lo + hi) // 2
        if dgs10[mid][0] <= as_of_ymd:
            ans = dgs10[mid][1]
            lo = mid + 1
        else:
            hi = mid - 1
    return ans


def _is_annual_flow(entry: dict[str, Any]) -> bool:
    if entry.get("form") not in ("10-K", "10-K/A", "20-F"):
        return False
    start = entry.get("start")
    end = entry.get("end")
    if not start or not end:
        return False
    try:
        d0 = datetime.strptime(start[:10], "%Y-%m-%d")
        d1 = datetime.strptime(end[:10], "%Y-%m-%d")
    except ValueError:
        return False
    days = (d1 - d0).days
    return 330 <= days <= 385


def _extract_series(facts: dict[str, Any], taxonomy_list: list[str], unit: str, tags: list[str], is_instant: bool) -> dict[str, tuple[str, float]]:
    """Map period_end -> (earliest_filed_date, val)."""
    best: dict[str, tuple[str, float]] = {}
    for tax in taxonomy_list:
        tax_map = facts.get(tax, {})
        for tag in tags:
            node = tax_map.get(tag)
            if not node:
                continue
            entries = node.get("units", {}).get(unit, [])
            for e in entries:
                form = e.get("form", "")
                if form not in ("10-K", "10-K/A", "20-F"):
                    continue
                if not is_instant and not _is_annual_flow(e):
                    continue
                end = str(e.get("end", ""))[:10]
                filed = str(e.get("filed", ""))[:10]
                if len(end) != 10 or len(filed) != 10:
                    continue
                if end < "2016-01-01":
                    continue
                val = float(e.get("val", 0.0))
                prev = best.get(end)
                # Prefer first valid tag hit per period; keep latest amendment if same tag/period or earliest tag priority
                if prev is None:
                    best[end] = (filed, val)
            if best:
                # Merge additional missing years from fallback tags only if needed
                continue
    return best


def fetch_sec_company_records(ticker: str, cik10: str, dgs10: list[tuple[int, int]]) -> list[dict[str, Any]]:
    url = f"https://data.sec.gov/api/xbrl/companyfacts/CIK{cik10}.json"
    raw = fetch_url(url, headers=SEC_HEADERS, timeout=45)
    payload = json.loads(raw.decode("utf-8"))
    facts = payload.get("facts", {})

    instant_keys = {"debt", "cash", "equity", "shares"}
    series: dict[str, dict[str, tuple[str, float]]] = {}
    for metric, (unit, tags) in TAG_MAP.items():
        taxes = ["dei", "us-gaap"] if metric == "shares" else ["us-gaap"]
        series[metric] = _extract_series(facts, taxes, unit, tags, metric in instant_keys)

    # Anchor on period_ends present in net_income & ocf (or revenue)
    periods = sorted(set(series["net_income"].keys()) & (set(series["revenue"].keys()) | set(series["ocf"].keys())))
    # Keep last 6 fiscal years per company for clean compact snapshot
    periods = periods[-6:]

    records: list[dict[str, Any]] = []
    for p_end in periods:
        filed_candidates = [series[m][p_end][0] for m in series if p_end in series[m]]
        filed = max(filed_candidates) if filed_candidates else p_end
        filed_ymd = ymd_to_int(filed)
        period_ymd = ymd_to_int(p_end)

        def m_usd(k: str) -> int:
            if p_end not in series[k]:
                return 0
            return int(round(series[k][p_end][1] / 1_000_000.0))

        shares_raw = series["shares"][p_end][1] if p_end in series["shares"] else 0.0
        shares_m = max(1, int(round(shares_raw / 1_000_000.0))) if shares_raw > 0 else 0

        records.append({
            "ticker": ticker,
            "cohort": "BUFFETT_COMPOUNDER",
            "cohort_flag": 1,
            "filed": filed,
            "filed_yyyymmdd": filed_ymd,
            "period_end": p_end,
            "period_end_yyyymmdd": period_ymd,
            "dgs10_bps": lookup_dgs10(dgs10, filed_ymd),
            "revenue_m": m_usd("revenue"),
            "operating_income_m": m_usd("operating_income"),
            "net_income_m": m_usd("net_income"),
            "da_m": max(0, m_usd("da")),
            "capex_m": abs(m_usd("capex")),
            "ocf_m": m_usd("ocf"),
            "debt_m": max(0, m_usd("debt")),
            "cash_m": max(0, m_usd("cash")),
            "equity_m": m_usd("equity"),
            "shares_m": shares_m,
            "interest_m": abs(m_usd("interest")),
            "buyback_m": abs(m_usd("buyback")),
            "mcap_m": 0,  # populated cleanly if available or computed externally
        })
    return records


def load_time_control_records(time_db: Path, dgs10: list[tuple[int, int]]) -> list[dict[str, Any]]:
    """Read Time/data/time_capital.db strictly mode=ro for the 34 control companies."""
    if not time_db.exists():
        return []
    con = sqlite3.connect(f"file:{time_db}?mode=ro", uri=True)
    try:
        rows = con.execute("""
            SELECT e.ticker, e.sector, e.is_delisted, f.metric, f.val, f.period_end, f.filed
            FROM sec_facts f
            JOIN sec_entities e ON e.cik = f.cik
            WHERE f.form IN ('10-K', '20-F')
            ORDER BY e.ticker, f.period_end, f.filed
        """).fetchall()
        prices = con.execute("SELECT ticker, price_date, close_usd FROM mkt_prices ORDER BY ticker, price_date").fetchall()
    finally:
        con.close()

    price_by_ticker: dict[str, list[tuple[int, float]]] = {}
    for t, pd, px in prices:
        price_by_ticker.setdefault(t, []).append((ymd_to_int(pd), float(px)))

    # Group by (ticker, period_end)
    grouped: dict[tuple[str, str], dict[str, Any]] = {}
    for ticker, sector, is_delisted, metric, val, p_end, filed in rows:
        key = (ticker, p_end[:10])
        g = grouped.setdefault(key, {
            "ticker": ticker,
            "sector": sector,
            "is_delisted": int(is_delisted),
            "filed": filed[:10],
            "metrics": {},
        })
        if filed[:10] > g["filed"]:
            g["filed"] = filed[:10]
        g["metrics"][metric] = float(val)

    # Keep latest 2 annual filings per control ticker with key income/cashflow metrics
    by_ticker: dict[str, list[tuple[str, dict[str, Any]]]] = {}
    for (ticker, p_end), g in grouped.items():
        if "net_income" in g["metrics"] or "op_cash_flow" in g["metrics"]:
            by_ticker.setdefault(ticker, []).append((p_end, g))

    out: list[dict[str, Any]] = []
    for ticker, items in sorted(by_ticker.items()):
        items.sort(key=lambda x: x[0])
        for p_end, g in items[-2:]:
            m = g["metrics"]
            filed = g["filed"]
            filed_ymd = ymd_to_int(filed)
            shares_raw = m.get("shares_outstanding", 0.0)
            shares_m = max(1, int(round(shares_raw / 1_000_000.0))) if shares_raw > 0 else 0
            # Causal close price <= filed_ymd
            mcap_m = 0
            plist = price_by_ticker.get(ticker, [])
            if plist and shares_raw > 0:
                px_val = 0.0
                for d_ymd, p_usd in plist:
                    if d_ymd <= filed_ymd:
                        px_val = p_usd
                    else:
                        break
                if px_val > 0.0:
                    mcap_m = int(round((px_val * shares_raw) / 1_000_000.0))

            ocf_m = int(round(m.get("op_cash_flow", 0.0) / 1_000_000.0))
            ni_m = int(round(m.get("net_income", 0.0) / 1_000_000.0))
            op_inc_m = int(round(m.get("operating_income", 0.0) / 1_000_000.0))
            out.append({
                "ticker": ticker,
                "cohort": "TIME_SPEC_CONTROL",
                "cohort_flag": 0,
                "filed": filed,
                "filed_yyyymmdd": filed_ymd,
                "period_end": p_end,
                "period_end_yyyymmdd": ymd_to_int(p_end),
                "dgs10_bps": lookup_dgs10(dgs10, filed_ymd),
                "revenue_m": int(round(m.get("revenue", 0.0) / 1_000_000.0)),
                "operating_income_m": op_inc_m,
                "net_income_m": ni_m,
                "da_m": 0,
                "capex_m": 0,
                "ocf_m": ocf_m,
                "debt_m": 0,
                "cash_m": max(0, int(round(m.get("cash", 0.0) / 1_000_000.0))),
                "equity_m": 0,
                "shares_m": shares_m,
                "interest_m": 0,
                "buyback_m": 0,
                "mcap_m": mcap_m,
                "is_delisted": g["is_delisted"],
            })
    return out


def pack_records_bin(records: list[dict[str, Any]], as_of_utc: int, out_bin: Path) -> None:
    payload = bytearray()
    for r in records:
        t_bytes = r["ticker"].encode("ascii", errors="ignore")[:8].ljust(8, b"\x00")
        payload.extend(
            struct.pack(
                RECORD_STRUCT,
                t_bytes,
                int(r["cohort_flag"]),
                int(r["filed_yyyymmdd"]),
                int(r["period_end_yyyymmdd"]),
                int(r["dgs10_bps"]),
                int(r["revenue_m"]),
                int(r["operating_income_m"]),
                int(r["net_income_m"]),
                int(r["da_m"]),
                int(r["capex_m"]),
                int(r["ocf_m"]),
                int(r["debt_m"]),
                int(r["cash_m"]),
                int(r["equity_m"]),
                int(r["shares_m"]),
                int(r["interest_m"]),
                int(r["buyback_m"]),
                int(r["mcap_m"]),
            )
        )
    envelope = flow_ingest.pack_flow_envelope(
        schema_hash=SCHEMA_HASH,
        as_of_utc=as_of_utc,
        record_size=128,
        record_count=len(records),
        payload_bytes=payload,
    )
    out_bin.write_bytes(envelope)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out-dir", type=Path, default=Path("data"))
    ap.add_argument("--from-snapshot", action="store_true")
    ap.add_argument("--time-db", type=Path, default=DEFAULT_TIME_DB)
    args = ap.parse_args()

    out_dir: Path = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)
    snap_path = out_dir / "investor_snapshot.json"
    bin_path = out_dir / "investor_packed.bin"
    man_path = out_dir / "MANIFEST.json"

    if args.from_snapshot:
        snap = json.loads(snap_path.read_text(encoding="utf-8"))
        records = snap["records"]
        as_of_utc = int(snap["as_of_utc"])
        source_mode = "offline_snapshot"
        dgs10_latest_bps = int(snap["dgs10_latest_bps"])
        dgs10_count = int(snap["dgs10_count"])
    else:
        print("[Investor] Fetching live FRED DGS10...")
        dgs10 = fetch_fred_dgs10()
        dgs10_latest_bps = dgs10[-1][1] if dgs10 else 425
        dgs10_count = len(dgs10)
        buffett_records: list[dict[str, Any]] = []
        for idx, (ticker, cik10) in enumerate(BUFFETT_COHORT):
            print(f"[Investor] Fetching SEC EDGAR CompanyFacts ({idx + 1}/{len(BUFFETT_COHORT)}): {ticker} (CIK {cik10})")
            recs = fetch_sec_company_records(ticker, cik10, dgs10)
            buffett_records.extend(recs)
            time.sleep(0.15)  # Polite SEC rate-limit pacing

        print(f"[Investor] Reading Time control DB (mode=ro): {args.time_db}")
        control_records = load_time_control_records(args.time_db, dgs10)
        records = buffett_records + control_records
        records.sort(key=lambda r: (r["filed_yyyymmdd"], -r["cohort_flag"], r["ticker"]))
        as_of_utc = int(time.time())
        source_mode = "live_sec_edgar_fred_time_ro"
        snap = {
            "schema": "INV_V100",
            "source_mode": source_mode,
            "as_of_utc": as_of_utc,
            "dgs10_count": dgs10_count,
            "dgs10_latest_bps": dgs10_latest_bps,
            "buffett_tickers": [t for t, _ in BUFFETT_COHORT],
            "records": records,
        }
        snap_path.write_text(json.dumps(snap, indent=2) + "\n", encoding="utf-8")

    pack_records_bin(records, as_of_utc, bin_path)

    snap_bytes = snap_path.read_bytes()
    bin_bytes = bin_path.read_bytes()
    buffett_cnt = sum(1 for r in records if int(r["cohort_flag"]) == 1)
    ctrl_cnt = sum(1 for r in records if int(r["cohort_flag"]) == 0)

    manifest = {
        "name": "investor",
        "source_mode": source_mode,
        "fetched_at": datetime.fromtimestamp(as_of_utc, tz=timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "as_of_utc": as_of_utc,
        "wire_format": "FLWA",
        "wire_magic": f"0x{flow_ingest.FLOW_DATA_ENV_MAGIC:08X}",
        "wire_version": flow_ingest.FLOW_DATA_ENV_VERSION,
        "schema_hash": "0x494E565F56313030",
        "counts": {
            "records": len(records),
            "buffett_compounder_records": buffett_cnt,
            "time_control_records": ctrl_cnt,
            "record_size_bytes": 128,
            "payload_bytes": len(records) * 128,
            "dgs10_observations": dgs10_count,
            "dgs10_latest_bps": dgs10_latest_bps,
        },
        "sources": {
            "sec_edgar": "https://data.sec.gov/api/xbrl/companyfacts/CIK{cik10}.json",
            "fred_dgs10": FRED_DGS10_URL,
            "time_capital_db_ro": f"$TIME_DATA_DIR/{Path(args.time_db).name}",
        },
        "snapshot_file": snap_path.name,
        "snapshot_bytes": len(snap_bytes),
        "snapshot_sha256": hashlib.sha256(snap_bytes).hexdigest(),
        "packed_file": bin_path.name,
        "packed_bytes": len(bin_bytes),
        "packed_sha256": hashlib.sha256(bin_bytes).hexdigest(),
    }
    man_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"INVESTOR_DATA_OK: total={len(records)} (buffett={buffett_cnt}, ctrl={ctrl_cnt}) packed_bytes={len(bin_bytes)} dgs10_latest_bps={dgs10_latest_bps}")


if __name__ == "__main__":
    main()
