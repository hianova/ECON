# Investor — Buffett & Munger Value-Investing Empirical Report

In tribute to Warren Buffett & Charlie Munger: formalizing Owner Earnings, Margin of Safety,
Buyback Accretion, Negative-Cost Insurance Float, Tax-Deferred Compounding, and the 20-Slot Punch Card.

## 1. Aggregate Strict-Causal Separation (`investor_cli analyze`)

- **Full Dataset (`140` SEC 10-K/20-F filings + FRED `DGS10`)**:
  - Buffett Compounders (`12` iconic firms): `72` annual filings, `70/72` positive Owner Earnings, `45/72` pass Rule #1, cumulative Owner Earnings = **`$1,873,685M`**.
  - Speculative / SPAC / Bankruptcy Controls (`Time` `time_capital.db`, `mode=ro`): `68` filings, `68/68` **Rule #1 VETOed**, cumulative Owner Earnings = **`$175,325M`**.
  - Latest-filing control snapshot (`34` firms): **`34/34` VETOed** (`7/7` delisted/bankrupt controls blocked strictly ahead of collapse).
- **As-Of Cutoff `2022-06-01` (`analyze_2022`)**: `10` strictly causal filings (`filed <= 20220601`), zero future leakage.

## 2. 12 Buffett Compounders — Latest SEC EDGAR 10-K Snapshot

| Ticker | Period | Filed | FRED DGS10 | Net Income ($M) | CapEx ($M) | Owner Earnings ($M) | Conservative V_int ($M) | 30% MoS Ceiling ($M) | Rule #1 |
|---|---|---|---:|---:|---:|---:|---:|---:|---|
| `BRK-B` | 2025-12-31 | 2026-03-02 | 4.05% | 66,968 | 20,927 | **25,042** | 311,080 | 217,756 | PASS |
| `AAPL` | 2026-09-26 | 2026-11-03 | 4.95% | 132,175 | 9,041 | **136,056** | 1,488,275 | 1,041,792 | PASS |
| `KO` | 2025-12-31 | 2026-02-20 | 4.08% | 13,107 | 2,112 | **5,296** | 33,695 | 23,586 | VETO |
| `AXP` | 2025-12-31 | 2026-02-06 | 4.22% | 10,833 | 2,425 | **10,185** | 67,518 | 47,262 | VETO |
| `MCO` | 2025-12-31 | 2026-02-18 | 4.09% | 2,459 | 326 | **2,575** | 27,219 | 19,053 | PASS |
| `BAC` | 2025-12-31 | 2026-02-25 | 4.05% | 30,509 | 0 | **32,823** | 89,923 | 62,946 | VETO |
| `CVX` | 2025-12-31 | 2026-02-24 | 4.04% | 12,299 | 17,347 | **15,084** | 147,830 | 103,481 | VETO |
| `OXY` | 2025-12-31 | 2026-02-18 | 4.09% | 2,369 | 6,427 | **3,475** | 24,299 | 17,009 | VETO |
| `COST` | 2026-08-30 | 2026-10-07 | 5.28% | 9,226 | 6,435 | **5,465** | 67,036 | 46,925 | PASS |
| `MSFT` | 2026-06-30 | 2026-07-29 | 4.67% | 133,749 | 115,948 | **52,101** | 590,802 | 413,561 | PASS |
| `GOOGL` | 2025-12-31 | 2026-02-05 | 4.21% | 132,170 | 91,447 | **61,859** | 737,620 | 516,334 | PASS |
| `PG` | 2026-06-30 | 2026-08-04 | 4.63% | 16,046 | 4,409 | **14,797** | 148,618 | 104,032 | PASS |

## 3. Berkshire Economics: Float, Buybacks & Tax-Deferred Compounding

- **Negative-Cost Insurance Float** (`Prem=$85,000M, Loss=$51,000M, Exp=$25,500M, Float=$169,000M`): Combined Ratio = **`90.00%`**, Float Cost = **`-10.00%`** (edge vs 5.50% callable debt = **`+15.50%`**), Net Float Income = **`$16,105M`**.
- **Buyback Accretion (`V=$10,000M, S=100M, IVPS=$100.00`)**:
  - Retiring `10M` shares @ `$70.00` (`P < V_int`): IVPS rises `$100.00` -> **`$103.33`** (`ACCRETIVE`, verdict=`+1`).
  - Retiring `10M` shares @ `$150.00` (`P > V_int`): IVPS falls `$100.00` -> **`$94.44`** (`DESTRUCTIVE`, verdict=`-1`).
- **Tax-Deferred Buy-and-Hold vs Annual Turnover (`Principal=$1,000,000`, `15%/yr` gross, `20%` tax)**:
  - `5 Years`: Deferred Net = **`$1,809,085`** vs Annual Net = `$1,762,341` (Edge **`+$46,744`**)
  - `10 Years`: Deferred Net = **`$3,436,441`** vs Annual Net = `$3,105,844` (Edge **`+$330,597`**)
  - `20 Years`: Deferred Net = **`$13,293,202`** vs Annual Net = `$9,646,273` (Edge **`+$3,646,929`**)
