# Live Institutional Market Microstructure & Prediction-Market Audit (2026)

**Audit Engine:** `ECON v2.0.0` Ring-0 Pure-GPR & Zero-FP-Trust Core ([`build/econ_cli`](../build/econ_cli))  
**Pipeline & Reproducibility:** [`tools/live_institutional_audit.py`](../tools/live_institutional_audit.py) | [`tests/test_live_institutional_audit.py`](../tests/test_live_institutional_audit.py)  
**Verified Snapshot:** [`data/live_market_audit_snapshot.json`](../data/live_market_audit_snapshot.json) (`seed = 20261209`, `n_perm = 2000`, generated `2026-12-09T13:41:22Z`)

---

## 1. Executive Summary

This institutional audit feeds **real, zero-API-key public market data** — daily OHLC/close returns across US equities/bonds (`SPY`, `QQQ`, `TLT`, `500` daily returns each) and spot crypto (`BTC-USD`, `ETH-USD` `720` daily returns each; `SOL-USD` `349` daily returns) plus live orderbooks from **Polymarket** (`45` liquid binary markets, `22` `negRisk` multi-outcome events) and **Kalshi** (`881` quoted open markets, `53` active with 24h volume `> 0`, `32` mutually-exclusive multi-outcome events) — directly into `ECON`'s Ring-0 solvers (`risk-dro`, `ruin-bound`, `tvar-gate`, `adverse-audit`, `margin-audit`).

### Key Verified Findings
1. **Naive Gaussian 99% VaR & CVaR Fail Ring-0 Integer Solvency (`tvar-gate`) Across Every Market:**
   - Using the most recent `250` real trading days (in exact integer basis points), `econ_cli tvar-gate` **VETOES** both Naive Gaussian 99% VaR and Naive Gaussian 99% CVaR capital on `tradfi_eqwt_250d` (`cap = 198 / 227 bps` vs empirical `TVaR = [294, 295] bps`, `surplus = -97 / -68 bps`), `SPY_250d` (`cap = 219 / 252 bps` vs `TVaR = [354, 355] bps`, `surplus = -136 / -103 bps`), and `BTC_USD_250d` (`cap = 561 / 642 bps` vs `TVaR = 1026 bps`, `surplus = -465 / -384 bps`).
2. **Distributionally Robust Optimization (`risk-dro`) & Cantelli Ruin (`ruin-bound`):**
   - Moment-DRO 99% CVaR exceeds Gaussian-Copula CVaR by **2.80x** on TradFi (`2.8878% -> 8.0882%`), **3.16x** on Crypto (`8.6642% -> 27.3667%`), and **3.47x** on the 5-asset Cross-Asset portfolio (`4.1990% -> 14.5798%`).
   - Exact Cantelli 99.5% ruin bounds amplify Gaussian ruin probability by **977.3x** (TradFi), **184.5x** (Cross-Asset), and **196,514.7x** (Crypto).
3. **Prediction-Market Liquidity Concentration, Spreads & Overround (`Polymarket` vs `Kalshi`):**
   - Polymarket's top liquid binary markets quote a median spread of **0.001 (10 bps)** (mean `40 bps`, `$17.02M` liquidity, `$40.93M` 24h volume; top-5 24h volume share **76.86%**).
   - Kalshi's active binary markets (`vol24 > 0`, `n = 53`) quote a median spread of **0.040 (400 bps)** (mean `447 bps`), **40x wider at the median** (`mean diff = +407 bps`, two-sided permutation `p = 0.0005`).
   - Exhaustive multi-outcome ask overround is `+2.70%` median (`+6.60%` mean, `p = 0.0005`) on Polymarket `negRisk` (`n = 19`, `sum_mid >= 0.95`) and `+16.00%` median (`+25.46%` mean, `p = 0.0005`) on Kalshi `mutually_exclusive` events (`n = 30`, `sum_ask >= 0.95`). Under `econ_cli adverse-audit`, Kalshi's `16.0%` median multi-outcome wedge causes **19/20 quality tiers to unravel** (`k_eq = 1/20`, `safety_margin_r = +0.040`).
4. **Honest Negative / Null Findings (Preserved Verbatim):**
   - **5%-Tail Breach Illusion:** Every single asset and portfolio has an empirical 5% left-tail breach rate **at or below** the `5.0%` Gaussian nominal rate (`3.20%–5.00%`, `p = 0.554–0.999`), because extreme crash outliers inflate $\hat{\sigma}$ and mask moderate-tail breaches while extreme 1%/TVaR risk explodes.
   - **Non-Significant Raw 1% Breach Counts in Crypto & Bonds:** Although `BTC-USD` (`kurt = 5.25`), `ETH-USD` (`4.59`), and `SOL-USD` (`3.15`) have highly significant excess kurtosis (`p = 0.0005`), their raw 1% breach counts (`1.39%–1.43%`, `p = 0.147–0.230`) do not reject `p < 0.05` against a stationary Gaussian null due to variance inflation.
   - **Non-Significant Mid-Price Overround Across All Polymarket `negRisk` Events:** Including incomplete-candidate political markets (`sum_mid = 0.868–0.892` where "Other" candidates are unallocated), all `22` `negRisk` events yield `mid_overround = +0.43%` (`p = 0.798`), showing that apparent negative overround in incomplete partitions reflects unenumerated outcomes rather than free Dutch-book arbitrage.
   - **Stooq Anti-Bot Gate:** `stooq.com` returned a `796 B` HTML `<noscript>` challenge rather than CSV (`usable_csv = false`), so Stooq was logged and skipped without bypassing, and US ETF daily bars were sourced cleanly from Yahoo Finance `v8/finance/chart`.

---

## 2. Public Data Provenance (Zero API Keys)

| Source | Endpoint / Symbol | Obs | Date Range (UTC) | Fetch Timestamp (UTC) | SHA-256 (prefix) |
| :--- | :--- | ---: | :--- | :--- | :--- |
| Stooq (Probed) | `spy.us`, `qqq.us` | 0 | HTML anti-bot challenge (`796 B`) | `2026-12-09T13:41:06Z` | `7342a1ea2c8f` |
| Yahoo Finance v8 | `SPY` (`range=2y&interval=1d`) | 500 | `2024-12-10` .. `2026-12-08` | `2026-12-09T13:41:09Z` | `c6a43e7ada44` |
| Yahoo Finance v8 | `QQQ` (`range=2y&interval=1d`) | 500 | `2024-12-10` .. `2026-12-08` | `2026-12-09T13:41:09Z` | `18ba0851a4f1` |
| Yahoo Finance v8 | `TLT` (`range=2y&interval=1d`) | 500 | `2024-12-10` .. `2026-12-08` | `2026-12-09T13:41:10Z` | `10bf6d4a7235` |
| Kraken Public OHLC | `XBTUSD` (`interval=1440`) | 720 | `2024-12-20` .. `2026-12-09` | `2026-12-09T13:41:10Z` | `96416045430b` |
| Kraken Public OHLC | `ETHUSD` (`interval=1440`) | 720 | `2024-12-20` .. `2026-12-09` | `2026-12-09T13:41:10Z` | `933e9dd91c08` |
| Coinbase Exchange | `SOL-USD` (`granularity=86400`) | 349 | `2025-12-26` .. `2026-12-09` | `2026-12-09T13:41:11Z` | `558bba0bec6c` |
| Polymarket Gamma | `/events` & `/markets` (`closed=false`) | 22 / 45 | Live orderbook | `2026-12-09T13:41:11Z` | `76987ede6a8a` |
| Kalshi Trade API v2 | `/events?status=open&with_nested_markets=true` | 32 / 881 | Live orderbook | `2026-12-09T13:41:20Z` | `795e9da6db97` |

---

## 3. Empirical Return Distributions & Gaussian Tail Breach Self-Audit

Bootstrap and parametric Gaussian null tests use `seed = 20261209` and `n_perm = 2000`.

| Asset / Portfolio | $N$ | Daily $\hat{\sigma}$ | Excess Kurtosis (95% Boot CI) | $p_{\text{kurt}}$ | 1% Tail Breaches ($p_{1\%}$) | 5% Tail Breaches ($p_{5\%}$) | Worst 1-Day |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `SPY` | 500 | 1.108% | **18.745** `[1.787, 30.896]` | 0.0005 | **9/500 = 1.80%** (`0.0405`) | 16/500 = 3.20% (`0.9985`) | -5.854% |
| `QQQ` | 500 | 1.501% | **10.002** `[1.454, 17.777]` | 0.0005 | **10/500 = 2.00%** (`0.0105`) | 21/500 = 4.20% (`0.9105`) | -6.493% |
| `TLT` | 500 | 0.711% | **0.724** `[0.119, 1.434]` | 0.0030 | 7/500 = 1.40% (`0.2009`) | 25/500 = 5.00% (`0.5537`) | -3.020% |
| `BTC-USD` | 720 | 2.373% | **5.254** `[2.055, 8.704]` | 0.0005 | 10/720 = 1.39% (`0.1469`) | 27/720 = 3.75% (`0.9905`) | -13.913% |
| `ETH-USD` | 720 | 3.608% | **4.586** `[1.964, 7.674]` | 0.0005 | 10/720 = 1.39% (`0.1479`) | 28/720 = 3.89% (`0.9810`) | -14.887% |
| `SOL-USD` | 349 | 3.366% | **3.153** `[1.035, 5.217]` | 0.0005 | 5/349 = 1.43% (`0.2304`) | 17/349 = 4.87% (`0.6222`) | -16.178% |
| `tradfi_eqwt_3asset` | 500 | 0.912% | **11.585** `[1.836, 20.025]` | 0.0005 | 8/500 = 1.60% (`0.0900`) | 23/500 = 4.60% (`0.7726`) | -3.797% |
| `crypto_eqwt_3asset` | 349 | 2.931% | **4.570** `[1.862, 6.420]` | 0.0005 | 6/349 = 1.72% (`0.1014`) | 14/349 = 4.01% (`0.9195`) | -14.577% |
| `cross_asset_eqwt_5asset` | 492 | 1.565% | **3.791** `[1.472, 6.193]` | 0.0005 | 8/492 = 1.63% (`0.0845`) | 18/492 = 3.66% (`0.9820`) | -6.080% |

---

## 4. Ring-0 `econ_cli` Solvency, DRO & Margin Audits

### 4.1 `risk-dro` & `ruin-bound` on Real Aligned Portfolios (`64` Quantile Bins)

| Portfolio | $\alpha$ | Gauss CVaR | Comonotonic CVaR | Moment-DRO CVaR | Amp (Mom / Gauss) | Cantelli vs Gauss Ruin Ratio | 99.5% Min Capital (Gauss vs Cantelli) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `tradfi_eqwt_3asset` | 0.99 | 2.8878% | 3.4869% | 8.0882% | **2.80x** | **977.3x** (`6.55e-5` vs `6.40e-2`) | 2.55% vs **14.04%** |
| `tradfi_eqwt_3asset` | 0.95 | 1.9864% | 2.2652% | 3.5366% | **1.78x** | — | — |
| `crypto_eqwt_3asset` | 0.99 | 8.6642% | 9.1357% | 27.3667% | **3.16x** | **196,514.7x** (`1.90e-7` vs `3.73e-2`) | 7.45% vs **40.28%** |
| `crypto_eqwt_3asset` | 0.95 | 6.2981% | 6.2361% (`0.99x`) | 12.0566% | **1.91x** | — | — |
| `cross_asset_eqwt_5asset` | 0.99 | 4.1990% | 5.7972% | 14.5798% | **3.47x** | **184.5x** (`4.51e-4` vs `8.32e-2`) | 4.72% vs **25.74%** |
| `cross_asset_eqwt_5asset` | 0.95 | 3.1753% | 3.9034% | 6.4041% | **2.02x** | — | — |

*Note on Crypto `alpha=0.95`:* Because `BTC-USD`, `ETH-USD`, and `SOL-USD` are already tightly co-moving in the 5% shoulder, comonotonic CVaR (`6.2361%`) is `0.99x` Gaussian-copula CVaR (`6.2981%`), whereas Moment-DRO still requires `1.91x` capital.

### 4.2 Ring-0 Pure-GPR Integer `tvar-gate` (`250` Daily Losses in Basis Points, $\alpha = 99\%$)

| Series (`n = 250`) | Empirical VaR / TVaR (`bps`) | Under Gauss 99% VaR Cap | Under Gauss 99% CVaR Cap | Under Ring-0 `tvar_ceil` Cap |
| :--- | ---: | :--- | :--- | :--- |
| `tradfi_eqwt_250d` | `263` / `[294, 295]` | `cap=198`, `surplus=-97` **[VETOED]** | `cap=227`, `surplus=-68` **[VETOED]** | `cap=295`, `surplus=0` **[PASS]** |
| `SPY_250d` | `258` / `[354, 355]` | `cap=219`, `surplus=-136` **[VETOED]** | `cap=252`, `surplus=-103` **[VETOED]** | `cap=355`, `surplus=0` **[PASS]** |
| `BTC_USD_250d` | `652` / `[1026, 1026]` | `cap=561`, `surplus=-465` **[VETOED]** | `cap=642`, `surplus=-384` **[VETOED]** | `cap=1026`, `surplus=0` **[PASS]** |

### 4.3 `margin-audit` Under Real Worst-Day Drawdown Stress

Calibrated across 8 leveraged accounts (`4x–20x`) against actual worst single-day crashes (`SPY`: `-5.854%`, `BTC-USD`: `-13.913%`):
- **`SPY_worst_day_stress` (`P0 = 724.36`, `shock = 5.854%`):**
  - Naive Gaussian 99% VaR maintenance margin (`theta = 0.0258`): `5/8` accounts liquidated, `P_eq = 627.63`, `bad_debt = 1,788.31`, `sys_margin = -0.3610`.
  - Tightening maintenance margin (`theta = 0.120` or `0.300`) triggers **`paradox_detected = 1`**: `8/8` accounts cascade, `P_eq` drops to `595.03`, and `bad_debt` nearly doubles to `3,504.15` (`sys_margin = -0.4548`).
- **`BTC_USD_worst_day_stress` (`P0 = 49,801.50`, `shock = 13.913%`):**
  - A `-13.913%` single-day jump overwhelms all tested leverage schedules (`4x–20x`) across `theta in {0.0552, 0.120, 0.300}` (`8/8` liquidated, `P_eq = 36,898.38`, `bad_debt = 515,559.07`, `sys_margin = -0.6560` to `-0.6188`).

---

## 5. Prediction-Market Microstructure & `adverse-audit` (`Polymarket` vs `Kalshi`)

- **Binary Bid-Ask Spreads & Concentration:**
  - **Polymarket (`n = 45` active binary markets):** median spread `0.001` (`10 bps`), mean `0.0040` (`40 bps`, 95% CI `[0.0026, 0.0056]`, `p = 0.0005`). Top-5 24h volume share is **76.86%** (`HHI = 0.1250`), top-5 liquidity share **39.37%** (`HHI = 0.0588`).
  - **Kalshi (`n = 53` active binary markets with `vol24 > 0`):** median spread `0.040` (`400 bps`), mean `0.0447` (`447 bps`, 95% CI `[0.0375, 0.0526]`, `p = 0.0005`). Top-5 24h volume share (`top50`) is **72.90%** (`HHI = 0.1426`).
  - **Two-Sample Permutation Test (`Kalshi - Polymarket`):** Kalshi active spreads exceed Polymarket by `+0.0407` mean (`+0.0390` median, `p = 0.0005`).
- **Multi-Outcome Sum-to-One Overround:**
  - **Polymarket `negRisk` (`n = 22` active events, `19` exhaustive with `sum_mid >= 0.95`):**
    - Exhaustive `ask_overround`: median `+2.70%`, mean `+6.60%` (`95% CI [2.35%, 13.94%]`, `p = 0.0005`); `mid_overround`: median `+0.45%`, mean `+2.08%` (`p = 0.0350`). Tightest flagship book: *Fed Decision in December?* (`5` outcomes, `$31.46M` 24h vol, `sum_bid = 0.9990`, `sum_mid = 1.0015`, `sum_ask = 1.0040`).
    - All `22` events (including incomplete US 2028 nominee lists `sum_mid = 0.868–0.892`): `ask_overround` mean `+4.85%` (`p = 0.0295`), `mid_overround` mean `+0.43%` (`p = 0.7981`, null).
  - **Kalshi `mutually_exclusive` (`n = 32` events, `30` near-complete with `sum_ask >= 0.95`):**
    - Near-complete `ask_overround`: median `+16.00%`, mean `+25.46%` (`95% CI [15.92%, 36.97%]`, `p = 0.0005`). E.g., *Who will succeed Netanyahu as PM?* (`13` outcomes, `sum_bid = 0.974`, `sum_ask = 1.218`, `+21.8%` ask overround).
- **`econ_cli adverse-audit` (Calibrated to Top-20 Liquid Markets, $r^* = 0.200$):**
  - Polymarket binary median spread (`r = 0.001`): `k_eq = 20/20`, `safety_margin_r = +0.199` (healthy).
  - Polymarket `negRisk` median overround (`r = 0.027`): `k_eq = 20/20`, `safety_margin_r = +0.173`.
  - Kalshi `mutually_exclusive` median overround (`r = 0.160`): **19/20 tiers unravel**, `k_eq = 1/20`, `safety_margin_r = +0.040` (near collapse cliff).

---

## 6. Reproducibility & Verification Commands

```bash
# Offline deterministic selftest (validates snapshot + invokes Ring-0 econ_cli)
/usr/bin/python3 -B tools/live_institutional_audit.py --selftest

# Full unit & integration test suite
/usr/bin/python3 -B tests/test_live_institutional_audit.py

# Refresh snapshot from live public APIs (requires internet)
/usr/bin/python3 -B tools/live_institutional_audit.py --live
```
