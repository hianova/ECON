# `Desktop/Proof` v2 — Empirical Evaluation on Household Income & Corporate Credit Data

## Study A — Corporate Credit Spreads vs Realized Delinquency (`FRED BAA10Y` + `DRBLACBS` + `EVAL WB NPL`)

- Observations: `BAA10Y=6,723`, `BAMLC0A0CM=783`, `BAMLH0A0HYM2=784`, `DRBLACBS=107`
- 2023–2026 Mean OAS: IG = `87.0 bps`, HY = `305.7 bps`

| Macro Regime | Cashflows Intact? | Baa Mean / Peak (bps) | Bus. Loan Delinq Mean / Peak (bps) | Pure-MM Spread (bps) | `Proof` DCF Spread (bps) | Spread Saved (bps) | Pure MM Cliff? | `Proof` Cliff? |
| :--- | :---: | ---: | ---: | ---: | ---: | ---: | :---: | :---: |
| **Pre-GFC_2006_2007** | `True` | 176.8 / 263.0 | 124.9 / 139.0 | 301 | 180 | **+121** | `False` | `False` |
| **GFC_Panic_2008_2009** | `False` | 390.0 / 616.0 | 289.1 / 439.0 | 814 | 814 | **+0** | `True` | `True` |
| **Expansion_2015_2019** | `True` | 239.3 / 363.0 | 118.2 / 160.0 | 425 | 242 | **+183** | `True` | `False` |
| **COVID_Panic_2020** | `True` | 271.6 / 431.0 | 124.0 / 130.0 | 650 | 355 | **+295** | `True` | `False` |
| **RateHike_2022_2023** | `True` | 201.5 / 242.0 | 102.5 / 112.0 | 289 | 174 | **+115** | `False` | `False` |
| **Recent_2024_2026** | `True` | 162.1 / 202.0 | 125.8 / 134.0 | 227 | 143 | **+84** | `False` | `False` |

## Study B — US Household Real Income (`MEHOINUSA672N`), Debt Service (`TDSP`), and `U_t` Coordinate

- US Real Median Household Income (`CPI-adjusted`): `$73,620` (2006) $\to$ `$85,210` (2024) (**+15.74%** in CPI-USD vs **-13.32%** relative to global composite `U_t`)
- Household Debt Service (`TDSP`): Pre-GFC Peak **`15.85%`** $\to$ 2022 Avg **`10.62%`** $\to$ Latest (2026-04-01) **`11.11%`**
- DCF Underwriting Test: In 2007 bubble (`mkt_px > V_max`), fixed-haircut bank over-lent `2270` `U_t` units while `Proof` capped over-lending at `0` (haircut raised to `3316 bps`); in 2022 (`TDSP=10.6%`), `Proof` damped dealer spread by `+84 bps`.

| Country | 2006–2024 Real HH Consumption/cap (%) | Relative to Global `U_t` (%) |
| :--- | ---: | ---: |
| AUS | +19.13% | -10.79% |
| BRA | +40.56% | +5.26% |
| CAN | +20.55% | -9.72% |
| CHN | +306.68% | +204.56% |
| DEU | +13.91% | -14.69% |
| GBR | +7.15% | -19.76% |

## Study C — Corporate SEC EDGAR Real Cashflow DCF vs Blind 70% LTV Collateral Lending (`Time` 34 Entities)

| Bucket | Cohort Obs | Bubble-Capped (%) | Blind Bank 1Y Loss Rate | `Proof` v2 DCF Loss Rate | Loss Reduction (pp) | Bank Total Loss (`U_t*100`) | `Proof` Total Loss (`U_t*100`) |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **LAYER1B_GOGORO_TRAP** | 53 | 100.0% | 35.70% | 1.61% | **+34.09** | 15,127,454 | 44,680 |
| **LAYER1_VERIFIED** | 31 | 90.3% | 0.15% | 0.00% | **+0.15** | 640,236 | 0 |
| **LAYER2_PURE_DREAM** | 43 | 100.0% | 24.50% | 0.66% | **+23.85** | 1,595,383 | 2,752 |
