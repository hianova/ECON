# MKT v4.0.0 — Pure-GPR Quantitative Microstructure, Variance Surface & Portfolio Risk Engine

Pure-GPR (`0` FPU/SIMD, `0` `udiv`/`sdiv`, `0` heap, `0` `blr`/`br`, `0` signed-overflow UB) quantitative trading, market microstructure, arbitrage-free volatility manifold, and certified portfolio risk engine built on [`../FLOW`](../FLOW/README.md) (`core/flow.h` + `core/flow_cholesky_sdd.h`).

## Architecture (`C17` + `C++20` Clean Ring-0 Headers)

- [`include/mkt_amm_ring0.h`](include/mkt_amm_ring0.h): Freestanding Q16.16 `exp`/`ln`, incremental single-`exp` 64-state LMSR (`mkt_lmsr_fast_quote_ring0`), Hybrid `mkt_clob_amm_route_ring0`, Tree LOPMM, and Fréchet firewall.
- [`include/mkt_polytope_ring0.h`](include/mkt_polytope_ring0.h): Cyclic alternating projection + exact 2D active-set KKT Cramer solver over arbitrary Boolean constraints (`MUTEX`, `IMPLIES`, `FRECHET_AB`).
- [`include/mkt_manifold_ring0.h`](include/mkt_manifold_ring0.h): Put-Call Parity & Fréchet box tightening, exact 0-ULP 4-way quote-pull healing, butterfly convexity, Carr-Madan corridor variance strip, 2-Jet Citardauq horizon solver, and fearless shadow unwind gate.
- [`include/mkt_conformal_ring0.h`](include/mkt_conformal_ring0.h): Adaptive Conformal Inference (`W=64`), anytime-valid E-Process spoofing guard, and Cantelli DRO position sizer.
- [`include/mkt_micro_ring0.h`](include/mkt_micro_ring0.h): **v4.0.0** Microstructure & Adverse-Selection engine — Avellaneda-Stoikov / Guéant-Lehalle-Tapia (GLT) inventory-aware quoting (`mkt_as_quote_ring0`, `mkt_glt_toxic_quote_ring0`), volume-synchronized VPIN (`mkt_vpin_step_ring0`), Kyle's $\lambda$ price-impact estimator (`mkt_kyle_step_ring0`), Hawkes self-exciting toxic-flow guard (`mkt_hawkes_step_ring0`), and overflow-free Almgren-Chriss optimal execution (`mkt_almgren_chriss_plan_ring0`).
- [`include/mkt_surface_ring0.h`](include/mkt_surface_ring0.h): **v4.0.0** Arbitrage-Free SVI / Total Variance Surface (`mkt_surface_audit_and_repair_ring0`, enforcing positivity, vertical, butterfly & calendar-spread no-arbitrage via PAVA + pointwise-max + Pure-GPR A&S 26.2.17 BS inversion), Multi-Asset SDD-Certified Fractional DRO-Kelly Sizer (`mkt_portfolio_sdd_kelly_ring0` backed by `flow_cholesky_sdd_floor_i64`), and Canonical `"MKTT"` Binary Market Event Wire Codec with FNV-1a-64 trailer.

## Verification, Formal Proofs & Oracles

- [`lean/MktTheory.lean`](lean/MktTheory.lean): **23 formal theorems** in pure Lean 4 `Init` (`0 sorryAx`, `0 native_decide`), checked by `lean` + `leanchecker` — LMSR bounded-loss, path-independence & Bregman divergence non-negativity; Put-Call parity, vertical, butterfly & calendar no-arbitrage; Fréchet tightening & 4-way quote-pull error ceiling; Avellaneda-Stoikov inventory skew monotonicity & SDD quadratic risk positivity.
- [`proofs/mkt_falsify.smt2`](proofs/mkt_falsify.smt2), [`ir/mkt_wire.fspec`](ir/mkt_wire.fspec), [`ir/mkt_box_width_{a,b}.fasm`](ir/mkt_box_width_a.fasm): `FLOW v10` ArenaSchema, Z3 `QF_BV` FIR equivalence miter, and 8-check Z3 `QF_LIA` theory-falsification suite (plus `0` `--check-nsw --strict` findings across 33 exported Ring-0 probes in [`src/mkt_ring0.c`](src/mkt_ring0.c)).
- [`src/mkt_cli.c`](src/mkt_cli.c) + [`oracles/mkt_oracle.py`](oracles/mkt_oracle.py): Independent stdlib `float64` oracle verifying 1,000/1,000 perturbed SVI surfaces (0 static arb violations), toxic order-flow MM, crisis correlation breakdown (`rho: 0.20 -> 0.95`), and lossless `"MKTT"` roundtrip (`119,221 B` CSV -> `21,199 B` MKTT, `5.62x` reduction; `INFO eval-bpb`: `145,023 -> 136,145` bits, `alg_hits: 4,351 -> 309`).

```sh
make clean all test demo
./build/mkt_cli demo --bin data/time_blind_events.mktt --report MKT_VERIFICATION_REPORT.md
```
