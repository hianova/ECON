# MKT v4.0.0 — Pure-GPR Quantitative Microstructure, Variance Surface & Risk Report

- **Engine**: Pure-GPR `0`-FPU / `0`-`udiv` / `0`-heap C17 Ring-0 (`mkt_{amm,conformal,polytope,manifold,micro,surface}_ring0.h`) + `FLOW` `flow_cholesky_sdd_floor_i64`
- **64-State LMSR Quote**: **`212.5 ns / quote`** | **5-Strike Manifold Tick**: **`120.5 ns / tick`** | **Microstructure Tick**: **`245.0 ns / tick`**

## 1. Adversarial Parlay Dutch-Book Benchmark (`300` rounds, `b = 30.0`)

| Market Maker | Worst-Case Loss | Theoretical Bound | Arbitrage Veto |
| :--- | ---: | ---: | ---: |
| Naive Independent Binary AMM | **`-65.18`** | None | 0 / 300 |
| **`MKT v4.0` Incremental LMSR + Firewall** | **`-41.60`** | **`-41.59`** (`b*ln(4)`) | **300 / 300** flagged |

## 2. Toxic Order-Flow Market-Making Stress Test (`2,000` ticks, AS/GLT + VPIN + Kyle + Hawkes)

| Strategy | Net PnL | Sharpe | Inventory Std | Max Drawdown | Adverse-Selection Loss |
| :--- | ---: | ---: | ---: | ---: | ---: |
| Naive Symmetric MM | +170.23 | 0.82 | 26.48 | 386.57 | 95.11 |
| **`MKT v4.0` AS+GLT+VPIN/Hawkes** | **+350.95** | **11.87** | **2.76** | **86.87** | **0.00** |

## 3. Arbitrage-Free SVI Surface Repair (`1,000` perturbed 5x11 surfaces vs `float64` BS)

| Metric | Value |
| :--- | ---: |
| Perturbed Surfaces with Arbitrage | 1000 / 1000 (14951 total static arb violations) |
| Ring-0 Repaired Arb Failures | **0 / 1000** |
| Independent `float64` BS Arb Failures | **0 / 1000** |
| Repair Latency | **`321.5 us / surface`** |

## 4. Crisis Correlation Breakdown (`rho: 0.20 -> 0.95`, `600` steps, `4` assets)

| Portfolio Sizer | Cumulative Return | Sharpe | Max Drawdown | Peak Gross Leverage | SDD Certified |
| :--- | ---: | ---: | ---: | ---: | ---: |
| Naive Unconstrained Kelly | -100.00% | 1.93 | 100.00% | 162.58x | 0 / 600 |
| **`MKT v4.0` SDD-Certified DRO-Kelly** | **+346.26%** | **6.32** | **11.47%** | **0.71x** | **600 / 600** |

## 5. Abrupt Regime-Shift ACI (`2,000` steps) & E-Process Spoofing Guard
- Static Split Conformal: 58.85% vs **`MKT` Ring-0 ACI (`W=64`)**: **89.20%** (`628.0 ns / step`)
- E-Process: **`0 / 500`** false alarms; spoofing burst caught in **`23` trades**

## 6. End-to-End Real Data Backtest (`Time` Blind 2024–2026 Events, `N = 2000`) & `MKTT` Binary Tape

| Metric | Value |
| :--- | ---: |
| `Time` Blind Brier Score vs Naive | **0.2487** vs 0.2605 |
| Ring-0 ACI Empirical Coverage | **88.85%** |
| Cumulative DRO-Sized PnL / Sharpe / MaxDD | **+17.51** / **15.99** / 1.97 |
| `MKTT` Binary Tape Size vs CSV | **`21199 B`** vs `119221 B` (**5.62x** reduction, 100% lossless roundtrip, `FNV-1a-64=0xf2412f011134a76d`) |

## 7. Options Manifold, Formal Lean 4 Proofs, Z3 Falsification & NSW-0 Audit
- **Options Manifold**: 4-Way Quote-Pull Carr-Madan Drift **`0` ULP** (`120.5 ns / tick`).
- **Formal Lean 4 (`lean/MktTheory.lean`)**: Pure `Init` (`0 sorryAx`, `0 native_decide`), verified via `lean` + `leanchecker`.
- **Z3 & FLOW v10**: `ir/mkt_wire.fspec` Z3 `unsat`; `ir/mkt_box_width_{a,b}.fasm` Z3 `QF_BV` `unsat`; `proofs/mkt_falsify.smt2` (8 checks) PASS.
- **Static Audit (`check-nsw --strict` & static formal scan)**: `0` signed-overflow UB, `0` violations.
