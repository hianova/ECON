#!/usr/bin/env python3
"""Unit and schema tests for ECON Live Scanner & Margin-Paradox Safe Corridor Tool."""
from __future__ import annotations

import json
import sys
import unittest
from pathlib import Path

ECON_ROOT = Path(__file__).resolve().parents[1]
TOOLS_DIR = ECON_ROOT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from econ_live_scanner import (  # noqa: E402
    DEFAULT_SCANNER_SNAPSHOT,
    SCHEMA_VERSION,
    assert_no_nan_inf,
    match_cross_venue_contracts,
    normalize_contract_tokens,
    run_selftest,
)


class TestEconLiveScanner(unittest.TestCase):
    def test_token_normalization_and_year_guard(self) -> None:
        toks, nums = normalize_contract_tokens("Will the Fed cut rates in December 2026?")
        self.assertIn("federal_reserve", toks)
        self.assertIn("2026", nums)

        pm = [{"id": "a", "question": "Will BTC hit 200k in 2026?", "best_bid": 0.2, "best_ask": 0.22, "spread": 0.02, "liquidity_usd": 1e5, "volume_24h_usd": 1e5}]
        kal = [{"ticker": "BTC27", "title": "Bitcoin hit 200k in 2027", "yes_bid": 0.3, "yes_ask": 0.32, "no_bid": 0.68, "no_ask": 0.70}]
        self.assertEqual(match_cross_venue_contracts(pm, kal), [])

    def test_selftest_and_ring0_parity(self) -> None:
        res = run_selftest()
        self.assertEqual(res["status"], "PASS")
        self.assertTrue(res["matcher_year_guard"])

    def test_live_scanner_snapshot_if_present(self) -> None:
        if not DEFAULT_SCANNER_SNAPSHOT.exists():
            return
        snap = json.loads(DEFAULT_SCANNER_SNAPSHOT.read_text(encoding="utf-8"))
        assert_no_nan_inf(snap)
        self.assertEqual(snap["schema_version"], SCHEMA_VERSION)
        self.assertGreater(snap["cross_venue_scan"]["pm_contracts_scanned"], 0)
        self.assertGreater(snap["cross_venue_scan"]["kalshi_contracts_scanned"], 0)
        self.assertGreaterEqual(len(snap["margin_safe_corridors"]), 3)
        for al in snap["tvar_alert_feed"]:
            self.assertTrue(al["tvar_ceil_pass"])


if __name__ == "__main__":
    unittest.main()
