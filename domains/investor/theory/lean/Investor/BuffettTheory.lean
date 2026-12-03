/-!
Investor v1.0.0 — Pure `Init` Formal Verification for Buffett & Munger Value-Investing Guardrails.

Zero imports (Pure Lean 4 `Init`), zero IO, zero holes, zero custom axioms,
zero `Lean.ofReduceBool`. Audited via `lean -DwarningAsError=true` and `leanchecker`.

Theorems covered:
  1. Owner Earnings vs. EBITDA overstatement (`oe < ebitda` under positive Maint-CapEx)
  2. Margin of Safety cross-multiplied valuation gate & monotonicity
  3. Share Buyback Accretion iff (`P * S < V`) & Destruction (`V < P * S`)
  4. One-Dollar Premise retained-earnings hurdle
  5. Negative-Cost Insurance Float (`CR < 100%`) & callable-debt dominance
  6. Exact Tax-Deferred Compounding Edge identity: `D2 - A2 = r^2 * tau * (S - tau) > 0`
  7. Rule #1 Permanent-Loss Veto soundness & 20-Slot Punch Card cardinality cap
  8. Strict-causal SEC `filed <= as_of` non-anticipativity
-/

namespace Investor.BuffettTheory

/-- Buffett 1986 Owner Earnings: `NetIncome + D&A - MaintCapEx - WorkingCapDelta`. -/
def ownerEarnings (netInc da maintCapex wcDelta : Int) : Int :=
  netInc + da - maintCapex - wcDelta

/-- Wall Street EBITDA proxy: `NetIncome + D&A + Taxes + Interest`. -/
def wallStEbitda (netInc da taxes interest : Int) : Int :=
  netInc + da + taxes + interest

/-- Theorem 1: Whenever maintenance CapEx is strictly positive (with non-negative taxes, interest, and WC drain),
    Wall Street EBITDA strictly overstates Buffett Owner Earnings (`oe < ebitda`). -/
theorem oe_lt_ebitda_of_pos_capex (netInc da maintCapex wcDelta taxes interest : Int)
    (hCap : 0 < maintCapex) (hWc : 0 ≤ wcDelta) (hTax : 0 ≤ taxes) (hInt : 0 ≤ interest) :
    ownerEarnings netInc da maintCapex wcDelta < wallStEbitda netInc da taxes interest := by
  unfold ownerEarnings wallStEbitda
  omega

/-- Theorem 2: Exact integer identity for the EBITDA illusion gap:
    `ebitda - ownerEarnings = taxes + interest + maintCapex + wcDelta`. -/
theorem ebitda_illusion_gap_exact (netInc da maintCapex wcDelta taxes interest : Int) :
    wallStEbitda netInc da taxes interest - ownerEarnings netInc da maintCapex wcDelta =
    taxes + interest + maintCapex + wcDelta := by
  unfold wallStEbitda ownerEarnings
  omega

/-- Maximum Margin-of-Safety entry valuation cap: `((scale - mos) * vInt) / scale`. -/
def maxBuyPrice (vInt mos scale : Int) : Int :=
  ((scale - mos) * vInt) / scale

/-- Cross-multiplied Margin-of-Safety purchase gate (`P * scale <= (scale - mos) * V_int`). -/
def mosGateOk (price vInt mos scale : Int) : Bool :=
  decide (0 < scale ∧ 0 ≤ price ∧ 0 < vInt ∧ 0 ≤ mos ∧ mos < scale ∧ price * scale ≤ (scale - mos) * vInt)

/-- Theorem 3: Passing the cross-multiplied MoS gate implies `price <= maxBuyPrice`. -/
theorem mos_cross_mul_exact (price vInt mos scale : Int)
    (hScale : 0 < scale) (hMul : price * scale ≤ (scale - mos) * vInt) :
    price ≤ maxBuyPrice vInt mos scale := by
  unfold maxBuyPrice
  exact Int.le_ediv_of_mul_le hScale hMul

/-- Theorem 4: Increasing required Margin of Safety (`mos1 <= mos2`) lowers or preserves `maxBuyPrice`. -/
theorem mos_monotone_margin (vInt mos1 mos2 scale : Int)
    (hV : 0 ≤ vInt) (hScale : 0 < scale) (hMos : mos1 ≤ mos2) :
    maxBuyPrice vInt mos2 scale ≤ maxBuyPrice vInt mos1 scale := by
  unfold maxBuyPrice
  have hSub : scale - mos2 ≤ scale - mos1 := by omega
  have hMul : (scale - mos2) * vInt ≤ (scale - mos1) * vInt :=
    Int.mul_le_mul_of_nonneg_right hSub hV
  exact Int.ediv_le_ediv hScale hMul

/-- Theorem 5: Exact Algebraic Buyback Accretion Identity —
    Retiring `R` shares (`0 < R < S`) at price `P` for total spend `R * P` strictly increases
    intrinsic value per share `(V - R * P) / (S - R) > V / S` if and only if `P * S < V`
    (buying below intrinsic value). -/
theorem buyback_accretion_iff (v s r p : Int) (hr : 0 < r) :
    v * (s - r) < (v - r * p) * s ↔ p * s < v := by
  have hId : (v - r * p) * s - v * (s - r) = r * (v - p * s) := by
    rw [Int.sub_mul, Int.mul_sub, Int.mul_assoc]
    have hcomm : r * (p * s) = (r * p) * s := (Int.mul_assoc r p s).symm
    have hvr : v * r = r * v := Int.mul_comm v r
    rw [Int.mul_sub, hvr, hcomm]
    omega
  constructor
  · intro hGt
    have hPos : 0 < r * (v - p * s) := by omega
    by_cases hle : v ≤ p * s
    · have hNonPos : r * (v - p * s) ≤ 0 := by
        have h1 : v - p * s ≤ 0 := by omega
        have h2 : r * (v - p * s) ≤ r * 0 := Int.mul_le_mul_of_nonneg_left h1 (Int.le_of_lt hr)
        omega
      omega
    · omega
  · intro hUnder
    have hDiffPos : 0 < v - p * s := by omega
    have hProdPos : 0 < r * (v - p * s) := Int.mul_pos hr hDiffPos
    omega

/-- Theorem 6: Buyback Value Destruction Soundness —
    Repurchasing shares strictly above intrinsic value (`V < P * S`) with `0 < R` strictly
    destroys intrinsic value per share: `(V - R * P) * S < V * (S - R)`. -/
theorem buyback_destruction_sound (v s r p : Int) (hr : 0 < r) (hOver : v < p * s) :
    (v - r * p) * s < v * (s - r) := by
  have hDiffNeg : v - p * s < 0 := by omega
  have hId : v * (s - r) - (v - r * p) * s = r * (p * s - v) := by
    rw [Int.mul_sub, Int.sub_mul, Int.mul_sub]
    have hvr : v * r = r * v := Int.mul_comm v r
    have hc : r * (p * s) = (r * p) * s := (Int.mul_assoc r p s).symm
    omega
  have hPos : 0 < r * (p * s - v) := Int.mul_pos hr (by omega)
  omega

/-- Theorem 7: Buffett One-Dollar Premise Hurdle —
    Every dollar of retained earnings clears the hurdle iff `retained <= deltaMarketVal`. -/
theorem one_dollar_premise_iff (retained deltaMarketVal : Int) :
    retained ≤ deltaMarketVal ↔ 0 ≤ deltaMarketVal - retained := by
  omega

/-- Underwriting profit `premiums - losses - expenses` (positive implies Combined Ratio < 100%). -/
def underwritingProfit (premiums losses expenses : Int) : Int :=
  premiums - losses - expenses

/-- Net funding cost of float is `-underwritingProfit`. -/
def floatFundingCost (premiums losses expenses : Int) : Int :=
  -underwritingProfit premiums losses expenses

/-- Theorem 8: Negative-Cost Insurance Float & Callable-Debt Dominance —
    When `losses + expenses < premiums` (`CR < 100%`), float funding cost is strictly negative
    and strictly beats any positive-cost callable debt (`debtCost > 0`). -/
theorem float_negative_cost_dominates (premiums losses expenses debtCost : Int)
    (hCr : losses + expenses < premiums) (hDebt : 0 < debtCost) :
    floatFundingCost premiums losses expenses < 0 ∧
    floatFundingCost premiums losses expenses < debtCost := by
  unfold floatFundingCost underwritingProfit
  omega

/-- Scaled 2-period Tax-Deferred Buy-and-Hold net wealth (exact denominator `S^4`):
    Pays tax `tau / S` once at the end on cumulative gain `(S + r)^2 - S^2`. -/
def deferredTwoPeriodScaled (s r tau : Int) : Int :=
  s * s * s * s + s * (s - tau) * ((s + r) * (s + r) - s * s)

/-- Scaled 2-period Annual-Turnover taxed net wealth (exact denominator `S^4`):
    Realizes gains and pays tax `tau / S` every single period. -/
def annualTwoPeriodScaled (s r tau : Int) : Int :=
  (s * s + r * (s - tau)) * (s * s + r * (s - tau))

/-- Theorem 9: Exact Buffett Tax-Deferred Compounding Identity —
    `deferredTwoPeriodScaled s r tau - annualTwoPeriodScaled s r tau = r * r * tau * (s - tau)`. -/
theorem tax_deferred_exact_identity (s r tau : Int) :
    deferredTwoPeriodScaled s r tau - annualTwoPeriodScaled s r tau = r * r * tau * (s - tau) := by
  unfold deferredTwoPeriodScaled annualTwoPeriodScaled
  have h1 : (s + r) * (s + r) - s * s = 2 * s * r + r * r := by
    rw [Int.add_mul, Int.mul_add, Int.mul_add]
    have hsr : r * s = s * r := Int.mul_comm r s
    have h2sr : 2 * s * r = s * r + s * r := by
      rw [Int.mul_assoc 2 s r]
      omega
    omega
  have h2 : s * (s - tau) * (2 * s * r + r * r) =
      2 * (s * s) * (r * (s - tau)) + s * (r * r) * (s - tau) := by
    rw [Int.mul_add, Int.mul_assoc s (s - tau) (r * r)]
    have ha : s * (s - tau) * (2 * s * r) = 2 * (s * s) * (r * (s - tau)) := by
      have hm1 : s * (s - tau) * (2 * s * r) = 2 * s * s * r * (s - tau) := by
        rw [Int.mul_comm (s * (s - tau)) (2 * s * r)]
        have hx : 2 * s * r * (s * (s - tau)) = 2 * s * s * r * (s - tau) := by
          rw [Int.mul_assoc (2 * s) r (s * (s - tau)), Int.mul_comm r (s * (s - tau)),
              Int.mul_assoc s (s - tau) r, Int.mul_comm (s - tau) r,
              ← Int.mul_assoc s r (s - tau), ← Int.mul_assoc (2 * s) (s * r) (s - tau),
              ← Int.mul_assoc (2 * s) s r]
        exact hx
      have hm2 : 2 * (s * s) * (r * (s - tau)) = 2 * s * s * r * (s - tau) := by
        rw [← Int.mul_assoc 2 s s, ← Int.mul_assoc (2 * s * s) r (s - tau)]
      rw [hm1, hm2]
    have hb : s * ((s - tau) * (r * r)) = s * (r * r) * (s - tau) := by
      rw [Int.mul_comm (s - tau) (r * r), ← Int.mul_assoc s (r * r) (s - tau)]
    rw [ha, hb]
  have h3 : (s * s + r * (s - tau)) * (s * s + r * (s - tau)) =
      s * s * s * s + 2 * (s * s) * (r * (s - tau)) + r * (s - tau) * (r * (s - tau)) := by
    rw [Int.add_mul, Int.mul_add, Int.mul_add]
    have hs4 : s * s * (s * s) = s * s * s * s := by rw [← Int.mul_assoc (s * s) s s]
    have hc : r * (s - tau) * (s * s) = (s * s) * (r * (s - tau)) := Int.mul_comm _ _
    have h2a : 2 * (s * s) * (r * (s - tau)) =
        (s * s) * (r * (s - tau)) + (s * s) * (r * (s - tau)) := by
      rw [Int.mul_assoc 2 (s * s) (r * (s - tau))]
      omega
    omega
  rw [h1, h2, h3]
  have h4 : s * (r * r) * (s - tau) - r * (s - tau) * (r * (s - tau)) = r * r * tau * (s - tau) := by
    have hla : r * (s - tau) * (r * (s - tau)) = (r * r * (s - tau)) * (s - tau) := by
      rw [Int.mul_assoc r (s - tau) (r * (s - tau)), Int.mul_comm (s - tau) (r * (s - tau)),
          ← Int.mul_assoc r (r * (s - tau)) (s - tau), ← Int.mul_assoc r r (s - tau)]
    have hlb : s * (r * r) * (s - tau) = (r * r * s) * (s - tau) := by
      rw [Int.mul_comm s (r * r)]
    rw [hla, hlb, ← Int.sub_mul (r * r * s) (r * r * (s - tau)) (s - tau),
        ← Int.mul_sub (r * r) s (s - tau)]
    have hst : s - (s - tau) = tau := by omega
    rw [hst]
  omega

/-- Theorem 10: Tax-Deferred Buy-and-Hold Dominance —
    For any positive return `r > 0` and tax rate `0 < tau < s`, deferring capital gains tax
    strictly outperforms annual realization by `r^2 * tau * (s - tau) > 0`. -/
theorem tax_deferred_strictly_dominates (s r tau : Int)
    (hr : 0 < r) (htau0 : 0 < tau) (htau1 : tau < s) :
    annualTwoPeriodScaled s r tau < deferredTwoPeriodScaled s r tau := by
  have hId := tax_deferred_exact_identity s r tau
  have hPos : 0 < r * r * tau * (s - tau) :=
    Int.mul_pos (Int.mul_pos (Int.mul_pos hr hr) htau0) (by omega)
  omega

/-- Rule #1 Permanent-Loss Guardrail & 20-Slot Punch Card Decision. -/
def punchCardGate (oe ebitda levBreach dilutBreach mosOk : Bool) (usedSlots : Nat) : Bool :=
  oe && ebitda && !levBreach && !dilutBreach && mosOk && decide (usedSlots < 20)

/-- Theorem 11: Rule #1 Permanent-Loss & 20-Slot Punch Card Completeness —
    Fails (`false`) if OE check fails, leverage/dilution breach occurs, MoS fails, or 20 slots are full. -/
theorem punch_card_veto_sound (oe ebitda levBreach dilutBreach mosOk : Bool) (usedSlots : Nat)
    (hFail : oe = false ∨ ebitda = false ∨ levBreach = true ∨ dilutBreach = true ∨ mosOk = false ∨ 20 ≤ usedSlots) :
    punchCardGate oe ebitda levBreach dilutBreach mosOk usedSlots = false := by
  unfold punchCardGate
  rcases hFail with h | h | h | h | h | h
  · simp [h]
  · simp [h]
  · simp [h]
  · simp [h]
  · simp [h]
  · have hn : decide (usedSlots < 20) = false := decide_eq_false (by omega)
    simp [hn]

/-- Theorem 12: Punch Card Admission Equivalence —
    Admitted iff all fundamental Rule #1 checks pass, MoS passes, and `usedSlots < 20`. -/
theorem punch_card_iff (oe ebitda levBreach dilutBreach mosOk : Bool) (usedSlots : Nat) :
    punchCardGate oe ebitda levBreach dilutBreach mosOk usedSlots = true ↔
      (oe = true ∧ ebitda = true ∧ levBreach = false ∧ dilutBreach = false ∧ mosOk = true ∧ usedSlots < 20) := by
  unfold punchCardGate
  simp [Bool.and_eq_true, decide_eq_true_eq, and_assoc]

/-- Strict-Causal SEC Filing Record with filing date `filedYmd`. -/
structure SecFilingRec where
  filedYmd : Nat
  oeMillion : Int
  deriving DecidableEq

/-- Filter filings visible strictly at `asOfYmd` (`filedYmd <= asOfYmd`). -/
def causalFilings (asOfYmd : Nat) (xs : List SecFilingRec) : List SecFilingRec :=
  xs.filter (fun r => decide (r.filedYmd ≤ asOfYmd))

/-- Theorem 13: Causal Non-Anticipativity —
    Appending any future 10-K filing (`asOfYmd < future.filedYmd`) leaves the causal dataset invariant. -/
theorem sec_causal_non_anticipativity (asOfYmd : Nat) (xs : List SecFilingRec) (future : SecFilingRec)
    (hFut : asOfYmd < future.filedYmd) :
    causalFilings asOfYmd (xs ++ [future]) = causalFilings asOfYmd xs := by
  unfold causalFilings
  rw [List.filter_append]
  have hf : decide (future.filedYmd ≤ asOfYmd) = false := decide_eq_false (by omega)
  simp [hf]

/-- Theorem 14: Increasing market cap / price while holding conservative intrinsic value fixed
    can never rescue an already-rejected Margin-of-Safety check (`p1 ≤ p2`). -/
theorem mos_price_monotone_veto (p1 p2 vInt mos scale : Int)
    (hScale : 0 < scale) (hp : p1 ≤ p2) (hFail : (scale - mos) * vInt < p1 * scale) :
    (scale - mos) * vInt < p2 * scale := by
  have hm : p1 * scale ≤ p2 * scale := Int.mul_le_mul_of_nonneg_right hp (Int.le_of_lt hScale)
  omega

end Investor.BuffettTheory
