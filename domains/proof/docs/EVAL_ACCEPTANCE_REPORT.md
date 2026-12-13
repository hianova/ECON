# `Desktop/Proof` — EVAL 5-Gate Acceptance Report (`U_t` Composite Unit of Measure)

- **Overall Acceptance**: **ALL 5 GATES PASS**
- **Sources Read-Only**: `ECON/data/actuarial_stats/world_actuarial_stats.db`, retired `EVAL/build/eval_cli`, `INFO`, `ECON`, `MATH`, `FLOW`

## Gate 1 — Strict-Causal Zero-Future-Leak (`EVAL v5` Truncation Proof)

- `zero_future_leak_proved`: `True` | Passed: `True`

| Cutoff | Deleted Future Rows | `U_t` (Fixed) | `U_t` (Causal-MDL) | Weights BPS `[E, C_grid, Y, A]` | Bit-Exact Truncation | Receipt Verify |
| :--- | ---: | ---: | ---: | :--- | :---: | :---: |
| 2008-12-31 | 78,379 | 1.063293 | 1.040629 | `[2963, 3707, 1897, 1433]` | PASS | PASS |
| 2019-12-31 | 27,564 | 1.258320 | 1.233590 | `[3388, 2188, 2486, 1938]` | PASS | PASS |
| 2020-12-31 | 22,564 | 1.282139 | 1.249432 | `[3253, 2201, 2579, 1967]` | PASS | PASS |
| 2022-12-31 | 13,606 | 1.357014 | 1.317132 | `[3321, 2181, 2543, 1955]` | PASS | PASS |
| 2024-12-31 | 4,812 | 1.371414 | 1.335304 | `[3338, 2163, 2545, 1954]` | PASS | PASS |

## Gate 2 — Algorithmic MDL Compression Dominance (`INFO` Joint MDL)

- Multi-Domain `U_t` < `USD` (`2007–2024`): `True` | `U_t` < `Equity`: `True` | `U_t` < `BTC` (`2015–2024`): `True` | Ablation Winner: `U_t_fixed`

### Panel 2A: Multi-Domain Real-Economy Joint MDL (`2007–2024`, 6 Countries x 4 Domains)

| Numéraire | Joint MDL Bits (`INFO`) | Bits/Byte | Log-Return Stdev (%) | Mean Abs Return (%) |
| :--- | ---: | ---: | ---: | ---: |
| **U_t_fixed** | 2468.73 | 1.8548 | 10.62% | 8.03% |
| **U_t_mdl** | 2480.18 | 1.8634 | 10.70% | 8.06% |
| **USD** | 2480.18 | 1.8578 | 10.76% | 8.18% |
| **CPI** | 2298.44 | 1.7439 | 8.53% | 6.04% |
| **Equity** | 3093.82 | 2.1351 | 27.00% | 19.07% |

### Panel 2B: Multi-Domain Joint MDL (`2015–2024`, Including External BTC/USD Year-End Benchmark)

> Note: External annual year-end BTC/USD closing benchmark (2014-2024); all other series strictly from EVAL world_actuarial_stats.db

| Numéraire | Joint MDL Bits (`INFO`) | Bits/Byte | Log-Return Stdev (%) | Mean Abs Return (%) |
| :--- | ---: | ---: | ---: | ---: |
| **U_t_fixed** | 1525.66 | 2.0617 | 10.71% | 7.96% |
| **U_t_mdl** | 1513.32 | 2.0450 | 10.60% | 7.80% |
| **USD** | 1516.16 | 2.0544 | 10.43% | 7.40% |
| **CPI** | 1432.60 | 1.9438 | 8.89% | 5.93% |
| **Equity** | 1721.64 | 2.2101 | 16.21% | 13.33% |
| **BTC** | 2106.84 | 2.1411 | 108.31% | 104.83% |

### Panel 2C (Diagnostic): Consumption-Basket Only (`CPI_c / FX_c`, `2007–2024`)

| Numéraire | Joint MDL Bits (`INFO`) | Bits/Byte | Log-Return Stdev (%) | Mean Abs Return (%) |
| :--- | ---: | ---: | ---: | ---: |
| **U_t_fixed** | 777.55 | 2.3778 | 8.07% | 6.27% |
| **U_t_mdl** | 768.31 | 2.3496 | 8.07% | 6.24% |
| **USD** | 779.26 | 2.3831 | 7.97% | 6.17% |
| **LCU** | 476.72 | 1.4714 | 2.02% | 2.90% |
| **CPI** | 676.78 | 2.0824 | 5.36% | 4.08% |
| **Equity** | 1012.64 | 2.7896 | 25.40% | 17.87% |

## Gate 3 — `EVAL` Real-Economy Valuation Stability (`eval_cli` Direct Checks)

- Passed: `True` | `U_t` trajectory: `2020=1.249432`, `2022=1.317132`, `2024=1.335304`
- Hardware sunk-cost invariance (`eval_cli evaluate`): `True` | BESS optimal action invariance (`USD` vs `U_t`): `True` (`opt_action=CONVERT_SECOND_LIFE`)

| Country | USD PV 2020 (¢) | USD PV 2022 (¢) | USD Shock (%) | `U_t` PV 2020 | `U_t` PV 2022 | `U_t` Shock (%) | Damping (pp) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| USA | 43,954,302 | 35,315,731 | -19.65% | 35,179,430 | 36,348,412 | +3.32% | +16.33 |
| JPN | 53,722,177 | 40,039,980 | -25.47% | 42,997,283 | 42,381,377 | -1.43% | +24.04 |
| DEU | 49,203,378 | 37,333,244 | -24.12% | 39,380,600 | 38,904,076 | -1.21% | +22.91 |

## Gate 4 — Zero-Externality Clearing & Information-Insensitivity (`ECON` + `FLOW` HMAC-SHA256)

- Passed: `True` | Interbank Graph: `n_banks=4`, Peers: `10,000`

| Architecture | Defaults | Systemic Shortfall | Verification Entropy (Q16) | Externality Cost (Q16) | Info-Insensitive? | Receipt Size |
| :--- | ---: | ---: | ---: | ---: | :---: | ---: |
| **Narrow `U_t` (100% Reserve + `FLOW` HMAC-SHA256)** | 0 | 0 | 0 | 0 | `True` | 32 B (`O(1)`) |
| **Fractional Bank (55% Res, 30d Gap)** | 1 | 2000 | 1986080 | 0 | `False` | N/A |
| **PoW Global Broadcast (`O(N)` Relay)** | 0 | 0 | 0 | 6,549,345 | `True` (at `O(N)` cost) | `O(N)` state |

## Gate 5 — Productivity-Equity Separation (`Time` SEC EDGAR Oracle)

- Passed: `True`

| Quarantine Bucket | Cohort Obs | 1Y Survival (%) | Median 1Y Return (`USD`) | Median 1Y Return (`U_t`) | Nominal Drift Stripped |
| :--- | ---: | ---: | ---: | ---: | ---: |
| **LAYER1B_GOGORO_TRAP** | 53 | 88.68% | +0.00% | -1.35% | +1.35% |
| **LAYER1_VERIFIED** | 31 | 100.00% | +61.95% | +58.78% | +3.17% |
| **LAYER2_PURE_DREAM** | 43 | 93.02% | -7.84% | -11.97% | +4.13% |
