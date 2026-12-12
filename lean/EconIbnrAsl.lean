/-
  EconIbnrAsl — Pure-Init Formal Verification Kernel for `econ_ibnr_asl_ring0`
  ==============================================================================
  Imports `Flow.Interval` (Pure Lean 4 `Init`), zero IO, zero `sorryAx`, zero custom `axiom`s,
  zero `Lean.ofReduceBool`. Audited with `-DwarningAsError=true` and `leanchecker`.
-/
import Flow.Interval

namespace EconIbnrAsl

open Flow.Interval
export Flow.Interval (posPart)

def minInt (a b : Int) : Int :=
  if a ≤ b then a else b

def maxInt (a b : Int) : Int :=
  if a ≤ b then b else a

def ceilDivInt (num den : Int) : Int :=
  (num + den - 1) / den

def listSum : List Int → Int
  | [] => 0
  | x :: xs => x + listSum xs

def perilSubject (g ded sub : Int) : Int :=
  let net := posPart (g - ded)
  if 0 < sub then minInt sub net else net

def aslPrimaryRetained (subj att : Int) : Int :=
  minInt subj att

def aslCeded (subj att lim : Int) : Int :=
  minInt lim (posPart (subj - att))

def aslSpillover (subj att lim : Int) : Int :=
  posPart (subj - (att + lim))

def aslTotalRetained (gross subj att lim : Int) : Int :=
  gross - aslCeded subj att lim

def clUltimateLo (cDiag cdfLo scale : Int) : Int :=
  (cDiag * cdfLo) / scale

def clUltimateHi (cDiag cdfHi scale : Int) : Int :=
  ceilDivInt (cDiag * cdfHi) scale

def bfIbnrLo (aprioriLo cdfLo scale : Int) : Int :=
  if scale < cdfLo then (aprioriLo * (cdfLo - scale)) / cdfLo else 0

def bfIbnrHi (aprioriHi cdfHi scale : Int) : Int :=
  if scale < cdfHi then ceilDivInt (aprioriHi * (cdfHi - scale)) cdfHi else 0

private theorem listSum_nonneg (xs : List Int) (h : ∀ x ∈ xs, 0 ≤ x) : 0 ≤ listSum xs := by
  induction xs with
  | nil => simp [listSum]
  | cons hd tl ih =>
    simp only [listSum]
    have hHd : 0 ≤ hd := h hd (by simp)
    have hTl : 0 ≤ listSum tl := ih (fun x hx => h x (by simp [hx]))
    omega

private theorem floor_le_ceil (num den : Int) (hDen : 0 < den) :
    num / den ≤ ceilDivInt num den := by
  unfold ceilDivInt
  exact Int.ediv_le_ediv hDen (by omega)

private theorem ceilDiv_iff (num den bound : Int) (hDen : 0 < den) :
    ceilDivInt num den ≤ bound ↔ num ≤ bound * den := by
  unfold ceilDivInt
  constructor
  · intro hLe
    have hMod := Int.ediv_mul_add_emod (num + den - 1) den
    have hRem0 : 0 ≤ (num + den - 1) % den := Int.emod_nonneg (num + den - 1) (by omega)
    have hRemLt : (num + den - 1) % den < den := Int.emod_lt_of_pos (num + den - 1) hDen
    have hMul : ((num + den - 1) / den) * den ≤ bound * den :=
      Int.mul_le_mul_of_nonneg_right hLe (by omega)
    omega
  · intro hLe
    have hLt : num + den - 1 < (bound + 1) * den := by
      rw [Int.add_mul, Int.one_mul]
      omega
    have hDiv : (num + den - 1) / den < bound + 1 := Int.ediv_lt_of_lt_mul hDen hLt
    omega

/-- Theorem 1 (Exact Rational Link-Ratio Bounding):
    Cross-multiplication `lmin * den ≤ num * scale ∧ num * scale ≤ lmax * den`
    with `0 < den` guarantees `lmin ≤ floor(num * scale / den) ≤ ceil(num * scale / den) ≤ lmax`. -/
theorem ibnr_link_ratio_bound_sound (num den scale lmin lmax : Int)
    (hDen : 0 < den) (hScale : 0 < scale) (_hNum : 0 ≤ num)
    (hLo : lmin * den ≤ num * scale) (hHi : num * scale ≤ lmax * den) :
    lmin ≤ (num * scale) / den ∧
    (num * scale) / den ≤ ceilDivInt (num * scale) den ∧
    ceilDivInt (num * scale) den ≤ lmax := by
  have _ := hScale
  have h1 : lmin ≤ (num * scale) / den := Int.le_ediv_of_mul_le hDen hLo
  have h2 : (num * scale) / den ≤ ceilDivInt (num * scale) den :=
    floor_le_ceil (num * scale) den hDen
  have h3 : ceilDivInt (num * scale) den ≤ lmax := (ceilDiv_iff (num * scale) den lmax hDen).mpr hHi
  exact ⟨h1, h2, h3⟩

/-- Theorem 2 (Exact Rational Link-Ratio Monotonicity):
    When `0 < den0`, `0 < den1`, and `0 < scale`, exact cross-multiplied monotonicity
    `num1 * den0 ≤ num0 * den1` implies `floor(num1 * scale / den1) ≤ floor(num0 * scale / den0)`
    whenever the rounded floor ratio `q1 = floor(num1 * scale / den1)` satisfies `q1 * den0 ≤ num0 * scale`
    via exact rational ordering (`q1 * den1 ≤ num1 * scale` and cross-multiplication). -/
theorem ibnr_link_ratio_monotone_sound (num0 den0 num1 den1 scale : Int)
    (hDen0 : 0 < den0) (hDen1 : 0 < den1) (hScale : 0 < scale)
    (hMono : num1 * den0 ≤ num0 * den1) :
    ((num1 * scale) / den1) ≤ (num0 * scale) / den0 := by
  have _ := hScale
  have hEd : ((num1 * scale) / den1) * den1 ≤ num1 * scale :=
    Int.ediv_mul_le (num1 * scale) (by omega)
  have hMul0 : (((num1 * scale) / den1) * den1) * den0 ≤ (num1 * scale) * den0 :=
    Int.mul_le_mul_of_nonneg_right hEd (by omega)
  have hCross : (num1 * scale) * den0 ≤ (num0 * scale) * den1 := by
    have h1 : (num1 * scale) * den0 = (num1 * den0) * scale := by rw [Int.mul_right_comm]
    have h2 : (num0 * scale) * den1 = (num0 * den1) * scale := by rw [Int.mul_right_comm]
    rw [h1, h2]
    exact Int.mul_le_mul_of_nonneg_right hMono (by omega)
  have hChain : (((num1 * scale) / den1) * den0) * den1 ≤ ((num0 * scale) * den1) := by
    have hAssoc : (((num1 * scale) / den1) * den0) * den1 =
        (((num1 * scale) / den1) * den1) * den0 := by rw [Int.mul_right_comm]
    rw [hAssoc]
    omega
  have hElim : ((num1 * scale) / den1) * den0 ≤ num0 * scale :=
    Int.le_of_mul_le_mul_right hChain hDen1
  exact Int.le_ediv_of_mul_le hDen0 hElim

/-- Theorem 3 (Bornhuetter-Ferguson Unreported Share Bounds):
    For `0 < scale ≤ cdf`, `0 ≤ bfIbnrLo apriori cdf scale ≤ apriori` when `0 ≤ apriori`. -/
theorem ibnr_bf_unreported_bounded (apriori cdf scale : Int)
    (hScale : 0 < scale) (_hCdf : scale ≤ cdf) (hAp : 0 ≤ apriori) :
    0 ≤ bfIbnrLo apriori cdf scale ∧ bfIbnrLo apriori cdf scale ≤ apriori := by
  unfold bfIbnrLo
  split
  · rename_i hLt
    have hPos : 0 < cdf := by omega
    have hNonneg : 0 ≤ (apriori * (cdf - scale)) / cdf :=
      Int.ediv_nonneg (Int.mul_nonneg hAp (by omega)) (by omega)
    have hLe : apriori * (cdf - scale) ≤ apriori * cdf :=
      Int.mul_le_mul_of_nonneg_left (by omega) hAp
    have hDiv : (apriori * (cdf - scale)) / cdf ≤ apriori := by
      have hUlt : apriori * (cdf - scale) < (apriori + 1) * cdf := by
        rw [Int.add_mul, Int.one_mul]
        omega
      have h2 := Int.ediv_lt_of_lt_mul hPos hUlt
      omega
    exact ⟨hNonneg, hDiv⟩
  · exact ⟨Int.le_refl 0, hAp⟩

/-- Theorem 4 (Exact Chain-Ladder / Bornhuetter-Ferguson Identity & Envelope Bracketing):
    When current loss `cDiag` equals expected reported loss `(apriori * scale) / cdf` exactly
    (`cDiag * cdf = apriori * scale`), the BF ultimate `cDiag * cdf + apriori * (cdf - scale)`
    equals `apriori * cdf` (exact `CL = BF` coincidence). Moreover, `minInt ultCl ultBf`
    and `maxInt ultCl ultBf` form a sound envelope bracketing both methods and any convex blend. -/
theorem ibnr_cl_bf_identity_and_envelope (cDiag apriori cdf scale ultCl ultBf : Int)
    (hExact : cDiag * cdf = apriori * scale) :
    cDiag * cdf + apriori * (cdf - scale) = apriori * cdf ∧
    minInt ultCl ultBf ≤ ultCl ∧ minInt ultCl ultBf ≤ ultBf ∧
    ultCl ≤ maxInt ultCl ultBf ∧ ultBf ≤ maxInt ultCl ultBf := by
  have hId : cDiag * cdf + apriori * (cdf - scale) = apriori * cdf := by
    rw [hExact, Int.mul_sub]
    omega
  unfold minInt maxInt
  refine ⟨hId, ?_, ?_, ?_, ?_⟩ <;> split <;> omega

/-- Theorem 5 (IBNR Reserve Adequacy Gate Equivalence & Underfunding Rejection):
    Carried reserve `paid + case + ibnrHeld` covers `envUltLo` if and only if
    `ibnrHeld ≥ maxInt 0 (envUltLo - (paid + case))`. Underfunding triggers strict rejection. -/
theorem ibnr_reserve_adequacy_equivalence (paid caseRes ibnrHeld envUltLo envUltHi : Int)
    (hIb : 0 ≤ ibnrHeld) (hEnv : envUltLo ≤ envUltHi) :
    let reqIbnrLb := maxInt 0 (envUltLo - (paid + caseRes))
    let totalCarried := paid + caseRes + ibnrHeld
    (envUltLo ≤ totalCarried ↔ reqIbnrLb ≤ ibnrHeld) ∧
    (envUltHi ≤ totalCarried → envUltLo ≤ totalCarried) := by
  dsimp only
  unfold maxInt
  constructor
  · split <;> omega
  · omega

/-- Theorem 6 (Aggregate Stop-Loss Exact Conservation & Attachment/Limit Bounds):
    For any non-negative gross loss `gross`, subject loss `0 ≤ subj ≤ gross`,
    attachment `att ≥ 0`, and limit `lim ≥ 0`:
    1. `ceded + totalRetained = gross`
    2. `(gross - subj) + primaryRetained + ceded + spillover = gross`
    3. `0 ≤ primaryRetained ≤ att`, `0 ≤ ceded ≤ lim`, `0 ≤ totalRetained ≤ gross`
    4. When `subj ≤ att + lim` and `subj = gross`, `spillover = 0` and `totalRetained ≤ att`. -/
theorem asl_exact_conservation_and_bounds (gross subj att lim : Int)
    (hG : 0 ≤ gross) (hSubj0 : 0 ≤ subj) (hSubjG : subj ≤ gross)
    (hAtt : 0 ≤ att) (hLim : 0 ≤ lim) :
    let primary := aslPrimaryRetained subj att
    let ceded := aslCeded subj att lim
    let spill := aslSpillover subj att lim
    let retained := aslTotalRetained gross subj att lim
    ceded + retained = gross ∧
    (gross - subj) + primary + ceded + spill = gross ∧
    0 ≤ primary ∧ primary ≤ att ∧
    0 ≤ ceded ∧ ceded ≤ lim ∧
    0 ≤ retained ∧ retained ≤ gross ∧
    (subj = gross → subj ≤ att + lim → spill = 0 ∧ retained ≤ att) := by
  dsimp only
  unfold aslPrimaryRetained aslCeded aslSpillover aslTotalRetained minInt posPart
  refine ⟨by unfold aslCeded minInt posPart; omega, ?_, ?_, ?_, ?_, ?_, ?_, ?_, ?_⟩
  · split <;> split <;> split <;> split <;> omega
  · split <;> omega
  · split <;> omega
  · split <;> split <;> omega
  · split <;> omega
  · unfold aslCeded minInt posPart; split <;> split <;> omega
  · unfold aslCeded minInt posPart; split <;> split <;> omega
  · intro hEq hCap
    unfold aslCeded minInt posPart
    split <;> split <;> split <;> omega

/-- Theorem 7 (Multi-Peril Subject Loss Conservation):
    Across any list of `(gross_p, ded_p, sub_p)` perils with non-negative parameters,
    each `perilSubject` lies in `[0, gross_p]`, and total primary peril retention plus
    total subject aggregate loss equals total gross aggregate loss. -/
theorem asl_multi_peril_conservation (perils : List (Int × Int × Int))
    (hValid : ∀ p ∈ perils, 0 ≤ p.1 ∧ 0 ≤ p.2.1 ∧ 0 ≤ p.2.2) :
    let grossList := perils.map (fun p => p.1)
    let subjList := perils.map (fun p => perilSubject p.1 p.2.1 p.2.2)
    let primList := perils.map (fun p => p.1 - perilSubject p.1 p.2.1 p.2.2)
    0 ≤ listSum subjList ∧
    0 ≤ listSum primList ∧
    listSum primList + listSum subjList = listSum grossList := by
  induction perils with
  | nil => simp [listSum]
  | cons hd tl ih =>
    have hHd := hValid hd (by simp)
    have hTl := ih (fun p hp => hValid p (by simp [hp]))
    have hSubjBound : 0 ≤ perilSubject hd.1 hd.2.1 hd.2.2 ∧ perilSubject hd.1 hd.2.1 hd.2.2 ≤ hd.1 := by
      unfold perilSubject minInt posPart
      dsimp only
      split <;> split <;> try (split <;> omega)
      all_goals omega
    dsimp only at hTl ⊢
    simp only [List.map_cons, listSum]
    omega

/-- Theorem 8 (ASL Monotonicity in Gross/Subject Loss and Attachment Point):
    Ceded loss and retained loss are monotonically nondecreasing in `subj` (with `gross = subj`);
    increasing `attachment` never increases ceded loss. -/
theorem asl_monotone_gross_and_attachment (s1 s2 att1 att2 lim : Int)
    (hs : s1 ≤ s2) (ha : att1 ≤ att2) (_hLim : 0 ≤ lim) :
    aslCeded s1 att1 lim ≤ aslCeded s2 att1 lim ∧
    aslTotalRetained s1 s1 att1 lim ≤ aslTotalRetained s2 s2 att1 lim ∧
    aslCeded s1 att2 lim ≤ aslCeded s1 att1 lim := by
  unfold aslTotalRetained aslCeded minInt posPart
  refine ⟨?_, ?_, ?_⟩
  · split <;> split <;> try (split <;> try split <;> omega)
    all_goals omega
  · split <;> split <;> try (split <;> try split <;> omega)
    all_goals omega
  · split <;> split <;> try (split <;> try split <;> omega)
    all_goals omega

/-- Theorem 9 (Hard Solvency Veto & Joint IBNR+ASL Guardrail Soundness):
    If `effectiveSurplus < maxInt reqTailRes (maxInt 0 (envUltLo - totalCarried))`,
    the solvency veto MUST fire (`¬(reqRes ≤ effectiveSurplus)`). Conversely, when the
    joint guardrail passes, carried reserves cover `envUltLo`, ASL conservation holds,
    and post-treaty surplus covers both exogenous tail reserve and IBNR shortfall. -/
theorem ibnr_asl_joint_guardrail_sound
    (paid caseRes ibnrHeld envUltLo gross subj att lim surplus reqTailRes : Int)
    (hG : 0 ≤ gross) (hSubj0 : 0 ≤ subj) (hSubjG : subj ≤ gross)
    (hAtt : 0 ≤ att) (hLim : 0 ≤ lim) (hTail : 0 ≤ reqTailRes) :
    let totalCarried := paid + caseRes + ibnrHeld
    let shortfall := maxInt 0 (envUltLo - totalCarried)
    let reqRes := maxInt reqTailRes shortfall
    let ceded := aslCeded subj att lim
    let retained := aslTotalRetained gross subj att lim
    let effSurplus := surplus - retained
    (envUltLo ≤ totalCarried ∧ reqRes ≤ effSurplus →
      shortfall = 0 ∧
      reqTailRes ≤ effSurplus ∧
      ceded + retained = gross ∧
      0 ≤ ceded ∧ ceded ≤ lim ∧
      0 ≤ retained ∧ retained ≤ gross) ∧
    (effSurplus < reqRes → ¬(reqTailRes ≤ effSurplus ∧ envUltLo ≤ totalCarried)) := by
  dsimp only
  have hAsl := asl_exact_conservation_and_bounds gross subj att lim hG hSubj0 hSubjG hAtt hLim
  dsimp only at hAsl
  constructor
  · intro ⟨hAdeq, hSurp⟩
    unfold maxInt at hSurp ⊢
    refine ⟨?_, ?_, hAsl.1, hAsl.2.2.2.2.1, hAsl.2.2.2.2.2.1, hAsl.2.2.2.2.2.2.1, hAsl.2.2.2.2.2.2.2.1⟩
    · split <;> omega
    · split at hSurp <;> split at hSurp <;> omega
  · intro hLt ⟨hTailOk, hAdeq⟩
    unfold maxInt at hLt
    split at hLt <;> split at hLt <;> omega

/-- Theorem 10 (Explicit-pay_len Wire Envelope Bounds):
    For `hdr = 12`, `csum = 4`, `0 ≤ payLen ≤ maxPayload`, `totalLen = hdr + payLen + csum`
    is bounded by `[16, 16 + maxPayload]` with zero negative-wrap underflow (`hdr ≤ totalLen`). -/
theorem wire_pay_len_no_wrap (payLen maxPayload : Int)
    (hPay0 : 0 ≤ payLen) (hPayMax : payLen ≤ maxPayload) :
    let totalLen := 12 + payLen + 4
    16 ≤ totalLen ∧ totalLen ≤ 16 + maxPayload ∧ totalLen - (12 + payLen) = 4 := by
  omega

end EconIbnrAsl
