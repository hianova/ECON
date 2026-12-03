# Investor — Buffett & Munger Value-Investing Formal Guardrails

> *"Rule No. 1: Never lose money. Rule No. 2: Never forget Rule No. 1."*

A `HEALTHY_FRONTIER` Ring-0 value-investing verification repository honoring **Warren Buffett & Charlie Munger**, contrasting long-term compounding guardrails against Wall Street accounting illusions and speculative traps:

1. **Live SEC EDGAR 10-K + FRED `DGS10` + `Time` Read-Only Controls (`adapters/fetch_investor_data.py` -> `data/`)**:
   - Live SEC EDGAR XBRL CompanyFacts for **12 Buffett / compounder benchmarks** (`BRK-B`, `AAPL`, `KO`, `AXP`, `MCO`, `BAC`, `CVX`, `OXY`, `COST`, `MSFT`, `GOOGL`, `PG`), paired with live **FRED `DGS10`** 10-Year US Treasury opportunity-cost yields and strictly read-only (`mode=ro`) **34 speculative / SPAC / bankruptcy controls** from `../Time/data/time_capital.db`.
   - Compact tracked wire artifacts: `data/investor_snapshot.json`, `data/investor_packed.bin` (`FLWA` 40-byte envelope + 128-byte `inv_wire_record_t` records with strict-causal `filed_yyyymmdd`), and `data/MANIFEST.json`.

2. **Pure-Init Lean 4 & Z3 `QF_NIA` Value-Investing Axioms (`theory/lean/Investor/BuffettTheory.lean`, `proofs/investor_invariants.smt2`)**:
   - **14 Pure-Init Lean 4 theorems** (`0 sorry`, `0 axiom`, `0 native_decide`, verified with `lean -DwarningAsError=true` and `leanchecker`):
     - **Owner Earnings vs EBITDA**: Proves `MaintCapEx > 0` forces Wall Street EBITDA to overstate true Owner Earnings.
     - **Margin of Safety**: Cross-multiplied valuation ceiling & monotonicity (`mos_cross_mul_exact`, `mos_monotone_margin`, `mos_price_monotone_veto`).
     - **Buyback Accretion iff**: Proves `(V - R*P)/ (S - R) > V/S` iff `P * S < V` (`buyback_accretion_iff` & `buyback_destruction_sound`).
     - **Negative-Cost Insurance Float**: Proves Combined Ratio `< 100%` makes float funding strictly negative-cost (`float_negative_cost_dominates`).
     - **Exact Tax-Deferred Compounding Edge**: Proves `Deferred2 - Annual2 = r^2 * tau * (S - tau) > 0` identically in integers (`tax_deferred_exact_identity`, `tax_deferred_strictly_dominates`).
     - **Rule #1 & 20-Slot Punch Card**: `punch_card_veto_sound` + `sec_causal_non_anticipativity` (`filed <= as_of`).
   - **Z3 `QF_NIA`**: `1 sat` anti-vacuity witness + `8/8 unsat` invariants.

3. **Ring-0 Pure-GPR C17 Engine (`include/investor_ring0.h`, `csrc/investor_ring0.c`, `csrc/investor_cli.c`)**:
   - Reuses [`FLOW/sdk/flow_data_envelope.h`](../FLOW/sdk/flow_data_envelope.h) and [`MATH/include/math_solver_ring0.h`](../MATH/include/math_solver_ring0.h) with zero heap, zero libc, zero FPU/SIMD/div/blr, `0` undef symbols (`nm -u`), and `0` NSW findings (`auditor bug --check-nsw --strict`).

4. **Independent `fractions.Fraction` Oracle & Report (`oracles/verify_investor_oracle.py`, `experiments/run_buffett_empirical.py`)**:
   - Bit-exact `max_diff == 0`, strict-causal `--as-of` future-mutation invariance, `FLWA` CRC rejections, and generated reports at [`docs/BUFFETT_VALUE_REPORT.md`](docs/BUFFETT_VALUE_REPORT.md) and [`docs/index.html`](docs/index.html).

## Quick Start

```sh
make verify       # Ring-0 Pure-GPR + C17/C++20 headers + selftest + Lean 4 + Z3 + Fraction oracle + report + auditor
make fetch-data   # Refresh live SEC EDGAR (12 compounders) + FRED DGS10 + Time DB controls
./build/investor_cli --help
./build/investor_cli analyze data/investor_packed.bin
```
