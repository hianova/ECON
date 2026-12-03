namespace Proof.UomTheory

/-- Fixed-point Q16 scale (`65536 = 1.0`). -/
def q16One : Nat := 65536

/-- Fixed-point Q32 scale (`4294967296 = 1.0`). -/
def q32One : Nat := 4294967296

/-- Minimum pillar simplex weight floor in BPS (`1000 = 10%`). -/
def minWeightBps : Nat := 1000

/-- Basis-point unity (`10000 = 100%`). -/
def bpsOne : Nat := 10000

/-- 4-pillar log/level composite basket inputs and weights (BPS summing to 10000). -/
structure BasketInput where
  p0 : Nat
  p1 : Nat
  p2 : Nat
  p3 : Nat
  w0 : Nat
  w1 : Nat
  w2 : Nat
  w3 : Nat

def validSimplex (b : BasketInput) : Prop :=
  b.w0 + b.w1 + b.w2 + b.w3 = bpsOne ∧
  b.w0 ≥ minWeightBps ∧ b.w1 ≥ minWeightBps ∧
  b.w2 ≥ minWeightBps ∧ b.w3 ≥ minWeightBps

/-- Exact numerator of weighted 4-pillar index (`U_t * 10000`). -/
def weightedSum (b : BasketInput) : Nat :=
  b.w0 * b.p0 + b.w1 * b.p1 + b.w2 * b.p2 + b.w3 * b.p3

/-- Theorem 1: Floor Safety Cap — no pillar weight in a valid 4-pillar simplex exceeds 70%. -/
theorem simplex_max_weight_bound (b : BasketInput) (h : validSimplex b) :
    b.w0 ≤ 7000 ∧ b.w1 ≤ 7000 ∧ b.w2 ≤ 7000 ∧ b.w3 ≤ 7000 := by
  rcases h with ⟨hsum, h0, h1, h2, h3⟩
  unfold bpsOne at hsum
  unfold minWeightBps at h0 h1 h2 h3
  omega

/-- Theorem 2: Uniform Scaling Homogeneity — multiplying all pillar prices by λ scales `weightedSum` by λ. -/
theorem composite_homogeneity (b : BasketInput) (lam : Nat) :
    b.w0 * (lam * b.p0) + b.w1 * (lam * b.p1) + b.w2 * (lam * b.p2) + b.w3 * (lam * b.p3) =
    lam * weightedSum b := by
  unfold weightedSum
  simp only [Nat.mul_add]
  have e0 : b.w0 * (lam * b.p0) = lam * (b.w0 * b.p0) := by
    rw [← Nat.mul_assoc, Nat.mul_comm b.w0 lam, Nat.mul_assoc]
  have e1 : b.w1 * (lam * b.p1) = lam * (b.w1 * b.p1) := by
    rw [← Nat.mul_assoc, Nat.mul_comm b.w1 lam, Nat.mul_assoc]
  have e2 : b.w2 * (lam * b.p2) = lam * (b.w2 * b.p2) := by
    rw [← Nat.mul_assoc, Nat.mul_comm b.w2 lam, Nat.mul_assoc]
  have e3 : b.w3 * (lam * b.p3) = lam * (b.w3 * b.p3) := by
    rw [← Nat.mul_assoc, Nat.mul_comm b.w3 lam, Nat.mul_assoc]
  rw [e0, e1, e2, e3]

/-- Theorem 3: Numéraire Scale Invariance — any positive price ratio `a / b` measured in `U_t` is invariant to common rescaling `(k * p)` across numerator and denominator (`(k*a)*(k*b_den) = ...`). -/
theorem ratio_cross_invariance (aPrice bPrice uLevel lam : Nat) :
    (lam * aPrice) * (lam * bPrice * uLevel) = (lam * bPrice) * (lam * aPrice * uLevel) := by
  ac_rfl

/-- Theorem 4: Simplex Convex Bounds — weightedSum is bounded between `10000 * minP` and `10000 * maxP`. -/
theorem simplex_convex_bounds (b : BasketInput) (minP maxP : Nat)
    (hsum : b.w0 + b.w1 + b.w2 + b.w3 = bpsOne)
    (hmin0 : minP ≤ b.p0) (hmin1 : minP ≤ b.p1) (hmin2 : minP ≤ b.p2) (hmin3 : minP ≤ b.p3)
    (hmax0 : b.p0 ≤ maxP) (hmax1 : b.p1 ≤ maxP) (hmax2 : b.p2 ≤ maxP) (hmax3 : b.p3 ≤ maxP) :
    bpsOne * minP ≤ weightedSum b ∧ weightedSum b ≤ bpsOne * maxP := by
  unfold weightedSum
  have lo0 := Nat.mul_le_mul_left b.w0 hmin0
  have lo1 := Nat.mul_le_mul_left b.w1 hmin1
  have lo2 := Nat.mul_le_mul_left b.w2 hmin2
  have lo3 := Nat.mul_le_mul_left b.w3 hmin3
  have hi0 := Nat.mul_le_mul_left b.w0 hmax0
  have hi1 := Nat.mul_le_mul_left b.w1 hmax1
  have hi2 := Nat.mul_le_mul_left b.w2 hmax2
  have hi3 := Nat.mul_le_mul_left b.w3 hmax3
  have hlo : (b.w0 + b.w1 + b.w2 + b.w3) * minP ≤
      b.w0 * b.p0 + b.w1 * b.p1 + b.w2 * b.p2 + b.w3 * b.p3 := by
    simp only [Nat.add_mul]
    omega
  have hhi : b.w0 * b.p0 + b.w1 * b.p1 + b.w2 * b.p2 + b.w3 * b.p3 ≤
      (b.w0 + b.w1 + b.w2 + b.w3) * maxP := by
    simp only [Nat.add_mul]
    omega
  rw [hsum] at hlo hhi
  exact ⟨hlo, hhi⟩

/-- Narrow vs Fractional Clearing model (all quantities nonnegative integers). -/
structure ClearingNode where
  reserve : Nat
  liability : Nat
  durationGapDays : Nat

def isNarrowReserved (c : ClearingNode) : Prop :=
  c.liability ≤ c.reserve ∧ c.durationGapDays = 0

/-- Tail shortfall under 100% liquidity shock: `max(0, liability - reserve)`. -/
def shockShortfall (c : ClearingNode) : Nat :=
  c.liability - c.reserve

/-- Verification bit-cost proxy: shortfall + duration-mismatch risk charge (0 iff narrow). -/
def counterpartyVerifyEntropy (c : ClearingNode) : Nat :=
  shockShortfall c + c.durationGapDays

/-- Theorem 5: Information-Insensitivity — 100%-reserved zero-duration narrow clearing has strictly zero shortfall and zero counterparty verification entropy. -/
theorem narrow_clearing_zero_entropy (c : ClearingNode) (h : isNarrowReserved c) :
    shockShortfall c = 0 ∧ counterpartyVerifyEntropy c = 0 := by
  rcases h with ⟨hres, hdur⟩
  unfold counterpartyVerifyEntropy shockShortfall
  have hsub : c.liability - c.reserve = 0 := Nat.sub_eq_zero_of_le hres
  omega

/-- Theorem 6: Fractional-Reserve Strictly Positive Entropy — any fractional reserve (`reserve < liability`) forces strictly positive counterparty verification entropy. -/
theorem fractional_reserve_positive_entropy (c : ClearingNode) (hfrac : c.reserve < c.liability) :
    0 < counterpartyVerifyEntropy c := by
  unfold counterpartyVerifyEntropy shockShortfall
  omega

/-- Causal Observation with timestamp `eventTs`. -/
structure CausalObs where
  eventTs : Nat
  value : Nat

def causalFilter (asOf : Nat) (obs : List CausalObs) : List CausalObs :=
  obs.filter (fun o => decide (o.eventTs ≤ asOf))

/-- Theorem 7: Causal Non-Anticipativity — appending a strictly future observation (`eventTs > asOf`) does not change the causal filtered observation list at `asOf`. -/
theorem causal_non_anticipativity_append (asOf : Nat) (obs : List CausalObs) (future : CausalObs)
    (hFut : asOf < future.eventTs) :
    causalFilter asOf (obs ++ [future]) = causalFilter asOf obs := by
  unfold causalFilter
  rw [List.filter_append]
  have hf : decide (future.eventTs ≤ asOf) = false := by
    simp [Nat.not_le_of_gt hFut]
  simp [hf]

/-- Network externality cost model: local O(1) proof verification vs O(N) global broadcast. -/
def localProofCost (verifyFee : Nat) : Nat := verifyFee
def globalBroadcastCost (peers perPeerRelayCost : Nat) : Nat := peers * perPeerRelayCost

/-- Theorem 8: Externality Isolation — for any network with `peers > 1` and `perPeerRelayCost ≥ verifyFee > 0`, global broadcast cost strictly exceeds local O(1) verification cost. -/
theorem externality_isolation (peers verifyFee perPeerRelayCost : Nat)
    (hPeers : 1 < peers) (hPos : 0 < verifyFee) (hCost : verifyFee ≤ perPeerRelayCost) :
    localProofCost verifyFee < globalBroadcastCost peers perPeerRelayCost := by
  unfold localProofCost globalBroadcastCost
  have h1 : verifyFee < peers * verifyFee := by
    calc
      verifyFee = 1 * verifyFee := (Nat.one_mul verifyFee).symm
      _ < peers * verifyFee := Nat.mul_lt_mul_of_pos_right hPeers hPos
  have h2 : peers * verifyFee ≤ peers * perPeerRelayCost :=
    Nat.mul_le_mul_left peers hCost
  exact Nat.lt_of_lt_of_le h1 h2

end Proof.UomTheory
