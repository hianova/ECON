#!/usr/bin/env python3
"""Offline unit & integration tests for the ECON Live Institutional Audit."""

import json
import math
from pathlib import Path
import subprocess
import sys
import unittest


REPO_ROOT = Path(__file__).resolve().parent.parent
TOOL_PATH = REPO_ROOT / "tools" / "live_institutional_audit.py"
SNAPSHOT_PATH = REPO_ROOT / "data" / "live_market_audit_snapshot.json"
DOC_PATH = REPO_ROOT / "docs" / "LIVE_INSTITUTIONAL_MARKET_AUDIT_2026.md"
ECON_CLI = REPO_ROOT / "build" / "econ_cli"


def _walk_finite(obj, path="root"):
    if isinstance(obj, float):
        if math.isnan(obj) or math.isinf(obj):
            raise AssertionError("Non-finite float at {}: {}".format(path, obj))
    elif isinstance(obj, dict):
        for k, v in obj.items():
            _walk_finite(v, "{}.{}".format(path, k))
    elif isinstance(obj, list):
        for i, v in enumerate(obj):
            _walk_finite(v, "{}[{}]".format(path, i))


class TestLiveInstitutionalAudit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        assert SNAPSHOT_PATH.exists(), "Missing snapshot: {}".format(SNAPSHOT_PATH)
        cls.snapshot = json.loads(SNAPSHOT_PATH.read_text(encoding="utf-8"))

    def test_files_exist_and_zero_forbidden_strings(self):
        forbidden = "kuang" + "talin"
        for p in (TOOL_PATH, SNAPSHOT_PATH, DOC_PATH, Path(__file__).resolve()):
            self.assertTrue(p.exists(), "Expected file missing: {}".format(p))
            text = p.read_text(encoding="utf-8")
            self.assertNotIn(forbidden, text, "Forbidden string found in {}".format(p.name))

    def test_snapshot_finite_and_provenance(self):
        _walk_finite(self.snapshot)
        meta = self.snapshot["audit_metadata"]
        self.assertEqual(meta["seed"], 20261209)
        self.assertEqual(meta["n_perm"], 2000)
        self.assertTrue(meta["generated_utc"].endswith("Z"))

        sources = self.snapshot["data_sources"]
        urls = [s.get("url", "") for s in sources]
        self.assertTrue(any("query1.finance.yahoo.com" in u for u in urls))
        self.assertTrue(any("api.kraken.com" in u for u in urls))
        self.assertTrue(any("api.exchange.coinbase.com" in u for u in urls))
        self.assertTrue(any("gamma-api.polymarket.com" in u for u in urls))
        self.assertTrue(any("api.elections.kalshi.com" in u for u in urls))
        for s in sources:
            self.assertIn("fetched_utc", s)
            self.assertTrue(str(s["fetched_utc"]).endswith("Z"))

    def test_minimum_200_daily_observations_per_asset(self):
        assets = self.snapshot["asset_distributions"]
        for sym in ("SPY", "QQQ", "TLT", "BTC-USD", "ETH-USD", "SOL-USD"):
            self.assertIn(sym, assets)
            self.assertGreaterEqual(assets[sym]["n_obs"], 200)
            self.assertGreater(assets[sym]["std_daily_pct"], 0.0)

    def test_ring0_cli_outputs_present_and_consistent(self):
        res = self.snapshot["econ_cli_results"]
        for pname in ("tradfi_eqwt_3asset", "crypto_eqwt_3asset", "cross_asset_eqwt_5asset"):
            dro99 = res["risk_dro"][pname]["alpha_0.99"]
            self.assertGreater(dro99["moment_dro_cvar_ub"], dro99["gauss_cvar"])
            self.assertGreater(dro99["amp_moment_vs_gauss"], 1.0)
            self.assertEqual(dro99["corr_psd_ok"], 1)

            ruin = res["ruin_bound"][pname]
            self.assertGreater(ruin["cantelli_ruin_ub"], ruin["gauss_ruin_prob"])
            self.assertGreater(ruin["min_capital_cantelli"], ruin["min_capital_gauss"])

        for tname in ("tradfi_eqwt_250d", "SPY_250d", "BTC_USD_250d"):
            tg = res["tvar_gate"][tname]
            self.assertEqual(tg["gate_under_gauss_var99"]["vetoed"], 1)
            self.assertEqual(tg["gate_under_gauss_var99"]["solvency_ok"], 0)
            self.assertLess(tg["gate_under_gauss_var99"]["solvency_surplus"], 0)
            self.assertEqual(tg["gate_under_ring0_tvar_ceil"]["solvency_ok"], 1)
            self.assertEqual(tg["gate_under_ring0_tvar_ceil"]["vetoed"], 0)

        adv = res["adverse_audit"]
        self.assertGreater(
            adv["pm_binary_median_spread"]["k_eq"],
            adv["kalshi_mut_excl_median_overround"]["k_eq"],
        )

        mgn_spy = res["margin_audit"]["SPY_worst_day_stress"]
        self.assertEqual(mgn_spy["tight_30pct"]["paradox_detected"], 1)

    def test_prediction_market_microstructure_findings(self):
        pm = self.snapshot["prediction_markets"]["polymarket_summary"]
        kal = self.snapshot["prediction_markets"]["kalshi_summary"]
        comp = self.snapshot["prediction_markets"]["kalshi_vs_polymarket_spread_perm_test"]
        self.assertGreaterEqual(pm["n_binary_markets"], 30)
        self.assertGreaterEqual(pm["n_negrisk_events"], 10)
        self.assertGreaterEqual(kal["n_active_vol24_gt_0"], 30)
        self.assertGreater(comp["mean_a"], comp["mean_b"])
        self.assertLess(comp["p_two_sided_perm"], 0.01)

    def test_offline_selftest_cli(self):
        self.assertTrue(ECON_CLI.exists(), "Missing built econ_cli")
        proc = subprocess.run(
            [sys.executable, "-B", str(TOOL_PATH), "--selftest", "--snapshot", str(SNAPSHOT_PATH)],
            capture_output=True,
            text=True,
            check=True,
        )
        self.assertIn("[SELFTEST PASS]", proc.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
