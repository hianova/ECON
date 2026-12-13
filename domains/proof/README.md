# Proof — Composite Unit of Measure (`U_t`) & Zero-Externality Clearing Engine

`Desktop/Proof` is a formal verification and empirical research engine for a **Composite Unit of Measure (`U_t`)** that decouples:

1. **Ruler (`U_t`)**: A balance-sheet-free, strictly causal (`event_ts <= as_of`) composite physical/real-economy coordinate anchored on 4 orthogonal pillars (`Energy`, `Clean-Grid Efficiency`, `Real Output`, `Biological Sustenance`) from `ECON/data/actuarial_stats/world_actuarial_stats.db`.
2. **Store of Productive Value**: Real productive equity (`Time` SEC EDGAR `LAYER1_VERIFIED`) denominated in `U_t`.
3. **Zero-Externality Medium of Exchange**: 100%-reserved narrow multilateral clearing (`ECON` Eisenberg–Noe) with $O(1)$ local integrity receipts (`FLOW` `HMAC-SHA256` over `"PRF1"` wire packets), achieving zero counterfactual verification entropy and eliminating $O(N)$ global broadcast / PoW externalities.

Zero files inside `nature/` are modified; all `nature/` dependencies are referenced strictly read-only.

---

## 1. Architecture & `nature/` Integration

| Layer | Files | Reused `nature/` Foundations |
| :--- | :--- | :--- |
| **Layer 0: Formal Proofs** | [UomTheory.lean](theory/lean/Proof/UomTheory.lean), [proof_uom_invariants.smt2](proofs/proof_uom_invariants.smt2) | Pure-Init Lean 4 (`0 sorry`, `0 axiom`, `leanchecker` verified) + Z3 `QF_NIA` (`6/6 unsat`) |
| **Layer 1: Pure-GPR Ring-0** | [proof_uom_ring0.h](include/proof_uom_ring0.h), [proof_uom_ring0.c](csrc/proof_uom_ring0.c) | `MATH/include/math_solver_ring0.h`, `FLOW/sdk/flow_wire_pack.h` (`0` undef, `0` FPU/SIMD/`udiv`/`sdiv`/`blr`, `Auditor` NSW-0 `findings=0`) |
| **Layer 2: CLI & Causal Bridge** | [proof_cli.c](csrc/proof_cli.c), [nature_causal_bridge.py](adapters/nature_causal_bridge.py) | `INFO` (`info_eval_joint_mdl`), `ECON` (`econ_r0_clearing_solve`), `FLOW` (`flow_hmac_sha256_bytes`), `ECON/data/actuarial_stats` (`mode=ro`) |
| **Layer 3: Exact Oracle & EVAL Acceptance** | [verify_proof_oracle.py](oracles/verify_proof_oracle.py), [run_eval_acceptance.py](experiments/run_eval_acceptance.py) | `fractions.Fraction` 0-tolerance oracle + **5-Gate Historical Acceptance** (Gate 3 `EVAL/build/eval_cli` retired) |

---

## 2. Build, Verify & Usage

```sh
make verify       # pure-gpr -> cli -> z3 -> lean -> audit -> oracle -> eval-accept
```

CLI subcommands (`./build/proof_cli`):
- `./build/proof_cli selftest`
- `./build/proof_cli calibrate --input <json> --as-of YYYYMMDD [--mode fixed|causal-mdl] [--cert out.proofcert.json]`
- `./build/proof_cli verify-cert --cert <out.proofcert.json>`
- `./build/proof_cli compare-mdl --input <streams.json>`
- `./build/proof_cli clear-compare --input <clear.json>`
- `./build/proof_cli dcf-dealer --input <dcf_dealer.json>`

---

## 3. Verified Acceptance Snapshot

See [docs/EVAL_ACCEPTANCE_REPORT.md](docs/EVAL_ACCEPTANCE_REPORT.md) and [docs/CREDIT_HOUSEHOLD_REPORT.md](docs/CREDIT_HOUSEHOLD_REPORT.md) for the complete empirical tables:
- **Gate 1 (Strict-Causal Truncation)**: `zero_future_leak_proved=True` across `2008`, `2019`, `2020`, `2022`, `2024` (up to `78,379` deleted future rows, bit-exact `"PRF1"` + `FLOW` HMAC-SHA256 receipts).
- **Gate 2 (`INFO` Joint MDL)**: Multi-domain real-economy MDL beats `USD`, `Equity`, and `BTC` (`2015–2024`: `U_t_mdl = 1,513.32` bits vs `USD = 1,516.16`, `Equity = 1,721.64`, `BTC = 2,106.84`; `2007–2024`: `U_t_fixed = 2,468.73` vs `USD = 2,480.18`, `Equity = 3,093.82`). Pure CPI naturally compresses nominal CPI better (`676.78` vs `768.31` bits) because `U_t` captures secular real-productivity growth (`+33.5%` since 2006).
- **Gate 3 (`EVAL` `eval_cli` Stability)**: `2020 -> 2022` `life-annuity` shock damped by `+16.33 pp` (`USA`), `+24.04 pp` (`JPN`), `+22.91 pp` (`DEU`); `bess` & `evaluate` optimal decisions strictly invariant.
- **Gate 4 (`ECON` + `FLOW` Narrow Clearing)**: `defaults=0`, `systemic_shortfall=0`, `verify_entropy_q16=0`, `externality_cost_q16=0`, `32 B` $O(1)$ HMAC-SHA256 receipt (vs Fractional Bank `default=1, shortfall=2000` and PoW Broadcast `externality_cost_q16=6,549,345`).
- **Gate 5 (`Time` SEC EDGAR Separation)**: `LAYER1_VERIFIED` earns `+58.78%` real `U_t` compounding (`+61.95%` USD, `+3.17%` drift stripped), whereas `LAYER1B_GOGORO_TRAP` falls from `+0.00%` USD to `-1.35%` in `U_t` and `LAYER2_PURE_DREAM` drops from `-7.84%` to `-11.97%`.
- **v2 Credit & Household Evaluation**:
  - **FRED Corporate Spreads vs Delinquencies (`2000–2026`)**: Damps COVID-2020 panic spread by `+295 bps` (`650 -> 355 bps`, `cashflows intact`) while strictly preserving full spread (`814 bps`) during GFC 2008 true delinquency surge (`439 bps` peak).
  - **FRED Real Household Income (`MEHOINUSA672N`) & `TDSP`**: CPI-adjusted US median household income grew `+15.74%` (`2006–2024`), but fell **`-13.32%`** relative to global physical composite `U_t` (`DEU -14.69%`, `GBR -19.76%` vs `CHN +204.56%`).
  - **SEC EDGAR Collateral Lending (`Time` 34 Entities)**: Caps 1Y credit loss rate on `LAYER1B_GOGORO_TRAP` (`35.70% -> 1.61%`, `-34.09 pp`) and `LAYER2_PURE_DREAM` (`24.50% -> 0.66%`, `-23.85 pp`).
