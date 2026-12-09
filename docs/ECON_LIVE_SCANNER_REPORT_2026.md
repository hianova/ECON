# ECON Live Institutional Market & Prediction Scanner Report (2026)

- **Schema**: `econ.live_scanner.v1` | **Generated**: `2026-12-09T13:52:45Z`
- **Engine**: Ring-0 `ECON/build/econ_cli` (`adverse-audit`, `margin-audit`, `tvar-gate`)

## 1. Cross-Venue Prediction-Market Scanner (`Polymarket` vs `Kalshi`)

- Scanned `93` Polymarket binary contracts vs `52` Kalshi open contracts: matched **1** high-precision pairs (`min_jaccard=0.70`), **risk-free net arbitrages (`>0` after 1.5% Kalshi fee proxy) = 0**.
- Best observed gross bundle edge = `+0.0020`, best net edge = `-0.0130`.

| Polymarket Contract | Kalshi Ticker | Jaccard | `PM_Y+K_N` / `K_Y+PM_N` Best Cost | Gross Edge | Net Edge | Arb? |
| --- | --- | ---: | ---: | ---: | ---: | --- |
| Will Avigdor Lieberman be the next Prime Minister of | `KXNEXTISRAELPM-45JAN01-ALIE` | 1.000 | 0.9980 | +0.0020 | -0.0130 | `False` |

## 2. Within-Venue Complete-Set Dutch-Book & Ring-0 `adverse-audit`

- **Polymarket `negRisk` (`n=19` exhaustive)**: Dutch-book buy-all (`sum_ask < 0.999`) = `0`, sell-all (`sum_bid > 1.001`) = `2`, min `sum_ask` = `1.0040`.
- **Kalshi `mutually_exclusive` (`n=30` exhaustive)**: Dutch-book buy-all = `3`, sell-all = `0`, min `sum_ask` = `0.9700`.
- **`adverse-audit` `pm_binary_median_spread`**: `k_eq = 20/20`, `safety_margin_r = 0.199`
- **`adverse-audit` `pm_negrisk_median_overround`**: `k_eq = 20/20`, `safety_margin_r = 0.169`
- **`adverse-audit` `kalshi_mut_excl_median_overround`**: `k_eq = 1/20`, `safety_margin_r = 0.04`

## 3. Ring-0 `margin-audit` Safe Corridor Sweep (`theta = 0.02 .. 0.30`)

| Stress Shock | Safe Corridor `thetas` | Paradox Cliff `theta` | Min Bad Debt (`@theta`) | Max Bad Debt | Amp |
| --- | --- | ---: | ---: | ---: | ---: |
| `SPY_worst_day` (`-5.85%`) | `[0.02, 0.04]` | `0.06` | `1788.31` (`@0.02`) | `3504.15` | **1.96x** |
| `QQQ_worst_day` (`-6.49%`) | `[0.02, 0.04]` | `0.06` | `1741.32` (`@0.02`) | `3261.46` | **1.87x** |
| `tradfi_eqwt_worst_day` (`-3.80%`) | `[0.02, 0.04]` | `0.06` | `98.09` (`@0.02`) | `369.03` | **3.76x** |
| `BTC_USD_worst_day` (`-13.91%`) | `[0.02, 0.3]` | `None` | `515559.07` (`@0.02`) | `515559.07` | **1.00x** |

## 4. Ring-0 `tvar-gate` Capital Alert Feed (`250d`, $\alpha=99\%$)

| Series | Gauss 99% VaR (`surplus`) | Gauss 99% CVaR (`surplus`) | Ring-0 `tvar_ceil` | Status |
| --- | ---: | ---: | ---: | --- |
| `tradfi_eqwt_250d` | 198 (`-97`) | 227 (`-68`) | 295 | **`VETO_BREACH`** |
| `SPY_250d` | 219 (`-136`) | 252 (`-103`) | 355 | **`VETO_BREACH`** |
| `BTC_USD_250d` | 562 (`-464`) | 642 (`-384`) | 1026 | **`VETO_BREACH`** |

## 5. Honest Negative Findings & Provenance

- **Zero Net Cross-Venue Risk-Free Arbitrage Observed**: Even across `1` matched contracts, net cross-venue bundle arbitrage after fees remains `<= -0.0130` (`0` risk-free trades).
