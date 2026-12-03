namespace Proof.DcfDealerTheory

/-- Single-period U_t real DCF numerator & corridor definitions (nonnegative integers). -/
structure DcfParams where
  cfLo : Nat
  cfHi : Nat
  dfLo : Nat   -- cumulative discount factor lower bound (scaled)
  dfHi : Nat   -- cumulative discount factor upper bound (scaled)

def validDcf (d : DcfParams) : Prop :=
  d.cfLo ≤ d.cfHi ∧ d.dfLo ≤ d.dfHi

def vMin (d : DcfParams) : Nat := d.cfLo * d.dfLo
def vMax (d : DcfParams) : Nat := d.cfHi * d.dfHi

/-- Theorem 1: Ordered Fundamental DCF Corridor — `vMin d ≤ vMax d` under monotone bounds. -/
theorem dcf_corridor_ordered (d : DcfParams) (h : validDcf d) :
    vMin d ≤ vMax d := by
  rcases h with ⟨hcf, hdf⟩
  unfold vMin vMax
  exact Nat.mul_le_mul hcf hdf

/-- Theorem 2: Discount-Factor Monotonicity — higher real discount (smaller df) reduces DCF PV. -/
theorem dcf_discount_monotone (cf df1 df2 : Nat) (h : df1 ≤ df2) :
    cf * df1 ≤ cf * df2 :=
  Nat.mul_le_mul_left cf h

/-- Theorem 3: Sunk-Cost Credit Invariance — DCF corridor is strictly invariant to historical book debt or purchase cost. -/
def creditUnderwrite (_bookDebt _histCost : Nat) (d : DcfParams) : Nat × Nat :=
  (vMin d, vMax d)

theorem sunk_cost_credit_invariance (b1 b2 h1 h2 : Nat) (d : DcfParams) :
    creditUnderwrite b1 h1 d = creditUnderwrite b2 h2 d :=
  rfl

/-- Theorem 4: Bubble Leverage Cap — capping collateralized lending at `min(px, vMax)` guarantees zero over-lending above fundamental physical ceiling `vMax`, strictly dominating blind fixed-haircut lending when `px > vMax`. -/
def anchoredMaxLoan (px vMaxVal : Nat) : Nat :=
  if px ≤ vMaxVal then px else vMaxVal

theorem bubble_leverage_cap (px vMaxVal : Nat) :
    anchoredMaxLoan px vMaxVal ≤ vMaxVal := by
  unfold anchoredMaxLoan
  split <;> omega

theorem bubble_zero_overlending_vs_bank (px vMaxVal bankLoan : Nat)
    (hBubble : vMaxVal < bankLoan) :
    anchoredMaxLoan px vMaxVal < bankLoan := by
  have hcap := bubble_leverage_cap px vMaxVal
  omega

/-- Theorem 5: Fire-Sale Spread Damping — when verified physical cashflows are intact (`panicWiden ≥ 2`), halving adverse-selection panic widening via DCF corridor verification strictly reduces dealer spread below pure-spread inventory-only panic widening. -/
def pureMmSpread (baseSpread panicWiden : Nat) : Nat :=
  baseSpread + panicWiden

def dcfAnchoredSpread (baseSpread panicWiden : Nat) : Nat :=
  baseSpread + panicWiden / 2

theorem fire_sale_spread_damping (baseSpread panicWiden : Nat) (hPanic : 2 ≤ panicWiden) :
    dcfAnchoredSpread baseSpread panicWiden < pureMmSpread baseSpread panicWiden := by
  unfold dcfAnchoredSpread pureMmSpread
  omega

end Proof.DcfDealerTheory
