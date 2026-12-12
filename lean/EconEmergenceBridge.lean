/-
  EconEmergenceBridge — Cross-Repo Formal Bridge (`INFO` × `ELE` × `ECON`)
  Pure-`Init` Lean 4 (0 `sorryAx`, 0 `axiom`, 0 `Lean.ofReduceBool`, `-DwarningAsError=true` clean).
-/
import Info.Bounds
import OpenSystemDecoherence
import EconCert

namespace EconEmergenceBridge

open Flow.FiniteSum (sumFin sumFin_congr sumFin_swap sumFin_nonneg lp_weak_duality_int)
open Info.Bounds (absDiff dpi_l1_contraction_2x2 dpi_two_step_contraction_2x2)
open Qua.WignerMagicTheory (WignerNonneg strangeDensity)
open EleOpenSystem (ampDampExcitedDensity cascaded_ampDamp_horizon cascaded_ampDamp_finite_death)

/-! ## Section 1: LP Weak Duality × Bid-Ask Arbitrage & FTAP Superhedging -/

/-- Bid-Ask Conversion/Reversal No-Arbitrage from `Info.Bounds.lp_weak_duality_int` × `EconCert`. -/
theorem bidask_lp_duality_no_arbitrage
    (m : Nat) (K cBid cAsk pBid pAsk fBid fAsk cost S : Int) (A : Fin m → Fin 2 → Int) (b q : Fin m → Int) (hq : ∀ i, 0 ≤ q i)
    (hDualConv : (EconCert.posPart (S - K) - EconCert.posPart (K - S)) + (fBid - S) + (pBid - cAsk) - cost ≤ sumFin m (fun i => q i * A i ⟨0, by omega⟩))
    (hDualRev : (S - fAsk) + (EconCert.posPart (K - S) - EconCert.posPart (S - K)) + (cBid - pAsk) - cost ≤ sumFin m (fun i => q i * A i ⟨1, by omega⟩)) :
    (∀ x : Fin 2 → Int, (∀ j, 0 ≤ x j) → (∀ i, sumFin 2 (fun j => A i j * x j) ≤ b i) →
      (fBid - (K + cAsk - pBid) - cost) * x ⟨0, by omega⟩ + ((K + cBid - pAsk) - fAsk - cost) * x ⟨1, by omega⟩ ≤ sumFin m (fun i => q i * b i)) ∧
    (sumFin m (fun i => q i * b i) ≤ 0 → (∀ i, A i ⟨0, by omega⟩ ≤ b i) → (∀ i, A i ⟨1, by omega⟩ ≤ b i) →
      fBid - cost ≤ K + cAsk - pBid ∧ K + cBid - pAsk ≤ fAsk + cost) := by
  have hArb := EconCert.bidask_conversion_reversal_arbitrage_sound K cBid cAsk pBid pAsk fBid fAsk cost
  let cVec : Fin 2 → Int := fun j => if j.val = 0 then fBid - (K + cAsk - pBid) - cost else (K + cBid - pAsk) - fAsk - cost
  have hDual : ∀ j : Fin 2, cVec j ≤ sumFin m (fun i => q i * A i j) := by
    rintro ⟨_ | _ | _, hj⟩
    · dsimp [cVec]; rw [← hArb.1 S]; exact hDualConv
    · dsimp [cVec]; rw [← hArb.2 S]; exact hDualRev
    · omega
  have hMain : ∀ x : Fin 2 → Int, (∀ j, 0 ≤ x j) → (∀ i, sumFin 2 (fun j => A i j * x j) ≤ b i) →
      (fBid - (K + cAsk - pBid) - cost) * x ⟨0, by omega⟩ + ((K + cBid - pAsk) - fAsk - cost) * x ⟨1, by omega⟩ ≤ sumFin m (fun i => q i * b i) := by
    intro x hx hP
    have hD := lp_weak_duality_int m 2 A b cVec x q hx hq hP hDual
    rw [Flow.FiniteSum.sumFin_succ 1, Flow.FiniteSum.sumFin_succ 0, Flow.FiniteSum.sumFin_zero_eq] at hD
    change 0 + (fBid - (K + cAsk - pBid) - cost) * x ⟨0, by omega⟩ +
      ((K + cBid - pAsk) - fAsk - cost) * x ⟨1, by omega⟩ ≤ sumFin m (fun i => q i * b i) at hD
    omega
  refine ⟨hMain, fun hQb hU0 hU1 => ?_⟩
  have hS : ∀ x0 x1 : Int, 0 ≤ x0 → 0 ≤ x1 → (∀ i, A i ⟨0, by omega⟩ * x0 + A i ⟨1, by omega⟩ * x1 ≤ b i) →
      (fBid - (K + cAsk - pBid) - cost) * x0 + ((K + cBid - pAsk) - fAsk - cost) * x1 ≤ 0 := fun x0 x1 hx0 hx1 hB =>
    Int.le_trans (hMain (fun j => if j.val = 0 then x0 else x1) (fun j => by split <;> omega)
      (fun i => by simp only [sumFin, Flow.FiniteSum.sumPrefix, Nat.lt_succ_self, ↓reduceDIte, Int.zero_add]; exact hB i)) hQb
  have hB0 := hS 1 0 (by omega) (by omega) (fun i => by have := hU0 i; omega)
  have hB1 := hS 0 1 (by omega) (by omega) (fun i => by have := hU1 i; omega)
  omega

/-- 2-Period FTAP Basis Superhedging from `EconCert` × two `Info.Bounds.lp_weak_duality_int` applications. -/
theorem ftap_basis_superhedging_from_info_duality
    (n1 n2 r1 r2 : Nat) (q : Fin n1 → Fin n2 → Int) (s1 delta : Fin n1 → Int) (s2 : Fin n2 → Int)
    (B1 : Fin r1 → Fin n1 → Int) (p1 y : Fin r1 → Int) (B2 : Fin r2 → Fin n2 → Int) (p2 z : Fin r2 → Int) (payoff : Fin n1 → Fin n2 → Int)
    (hq : ∀ i j, 0 ≤ q i j) (hy : ∀ r, 0 ≤ y r) (hz : ∀ t, 0 ≤ z t)
    (hMart : ∀ i, sumFin n2 (fun j => q i j * (s2 j - s1 i)) = 0)
    (hPrice1 : ∀ r, sumFin n1 (fun i => B1 r i * sumFin n2 (fun j => q i j)) ≤ p1 r)
    (hPrice2 : ∀ t, sumFin n2 (fun j => B2 t j * sumFin n1 (fun i => q i j)) ≤ p2 t)
    (hSuper : ∀ i j, payoff i j ≤ sumFin r1 (fun r => y r * B1 r i) + sumFin r2 (fun t => z t * B2 t j) + delta i * (s2 j - s1 i)) :
    sumFin n1 (fun i => sumFin n2 (fun j => q i j * payoff i j)) ≤ sumFin r1 (fun r => y r * p1 r) + sumFin r2 (fun t => z t * p2 t) := by
  let phi1 : Fin n1 → Int := fun i => sumFin r1 (fun r => y r * B1 r i)
  let phi2 : Fin n2 → Int := fun j => sumFin r2 (fun t => z t * B2 t j)
  let m1 : Fin n1 → Int := fun i => sumFin n2 (fun j => q i j)
  let m2 : Fin n2 → Int := fun j => sumFin n1 (fun i => q i j)
  have hFtap := EconCert.ftap_superhedging_dual_bound n1 n2 q s1 phi1 delta s2 phi2 payoff hq hMart hSuper
  have hE1 : sumFin n1 (fun i => sumFin n2 (fun j => q i j * phi1 i)) = sumFin n1 (fun i => phi1 i * m1 i) :=
    sumFin_congr fun i => by rw [← Flow.FiniteSum.sumFin_mul_left]; exact sumFin_congr fun j => Int.mul_comm _ _
  have hE2 : sumFin n1 (fun i => sumFin n2 (fun j => q i j * phi2 j)) = sumFin n2 (fun j => phi2 j * m2 j) := by
    rw [sumFin_swap]; exact sumFin_congr fun j => by rw [← Flow.FiniteSum.sumFin_mul_left]; exact sumFin_congr fun i => Int.mul_comm _ _
  have hD1 := lp_weak_duality_int r1 n1 B1 p1 phi1 m1 y (fun i => sumFin_nonneg n2 _ (hq i)) hy hPrice1 (fun _ => Int.le_refl _)
  have hD2 := lp_weak_duality_int r2 n2 B2 p2 phi2 m2 z (fun j => sumFin_nonneg n1 _ (fun i => hq i j)) hz hPrice2 (fun _ => Int.le_refl _)
  omega

/-- Unified FTAP + Bid-Ask Book Superhedging Bound: no-arbitrage book caps augmented portfolios. -/
theorem ftap_bidask_unified_market_bound
    (n1 n2 r1 r2 m : Nat) (K cBid cAsk pBid pAsk fBid fAsk cost S : Int)
    (A : Fin m → Fin 2 → Int) (b qBook : Fin m → Int) (hqBook : ∀ i, 0 ≤ qBook i)
    (hQbLe : sumFin m (fun i => qBook i * b i) ≤ 0) (hUnit0 : ∀ i, A i ⟨0, by omega⟩ ≤ b i) (hUnit1 : ∀ i, A i ⟨1, by omega⟩ ≤ b i)
    (hDualConv : (EconCert.posPart (S - K) - EconCert.posPart (K - S)) + (fBid - S) + (pBid - cAsk) - cost ≤ sumFin m (fun i => qBook i * A i ⟨0, by omega⟩))
    (hDualRev : (S - fAsk) + (EconCert.posPart (K - S) - EconCert.posPart (S - K)) + (cBid - pAsk) - cost ≤ sumFin m (fun i => qBook i * A i ⟨1, by omega⟩))
    (q : Fin n1 → Fin n2 → Int) (s1 delta : Fin n1 → Int) (s2 : Fin n2 → Int)
    (B1 : Fin r1 → Fin n1 → Int) (p1 y : Fin r1 → Int) (B2 : Fin r2 → Fin n2 → Int) (p2 z : Fin r2 → Int)
    (payoff : Fin n1 → Fin n2 → Int) (xConv xRev : Int) (hxConv : 0 ≤ xConv) (hxRev : 0 ≤ xRev)
    (hq : ∀ i j, 0 ≤ q i j) (hy : ∀ r, 0 ≤ y r) (hz : ∀ t, 0 ≤ z t)
    (hMart : ∀ i, sumFin n2 (fun j => q i j * (s2 j - s1 i)) = 0)
    (hPrice1 : ∀ r, sumFin n1 (fun i => B1 r i * sumFin n2 (fun j => q i j)) ≤ p1 r)
    (hPrice2 : ∀ t, sumFin n2 (fun j => B2 t j * sumFin n1 (fun i => q i j)) ≤ p2 t)
    (hSuper : ∀ i j, payoff i j ≤ sumFin r1 (fun r => y r * B1 r i) + sumFin r2 (fun t => z t * B2 t j) + delta i * (s2 j - s1 i)) :
    sumFin n1 (fun i => sumFin n2 (fun j => q i j * (payoff i j +
      xConv * ((EconCert.posPart (s2 j - K) - EconCert.posPart (K - s2 j)) + (fBid - s2 j) + (pBid - cAsk) - cost) +
      xRev * ((s2 j - fAsk) + (EconCert.posPart (K - s2 j) - EconCert.posPart (s2 j - K)) + (cBid - pAsk) - cost)))) ≤
      sumFin r1 (fun r => y r * p1 r) + sumFin r2 (fun t => z t * p2 t) := by
  have hNoArb := (bidask_lp_duality_no_arbitrage m K cBid cAsk pBid pAsk fBid fAsk cost S A b qBook hqBook hDualConv hDualRev).2 hQbLe hUnit0 hUnit1
  have hArb := EconCert.bidask_conversion_reversal_arbitrage_sound K cBid cAsk pBid pAsk fBid fAsk cost
  refine ftap_basis_superhedging_from_info_duality n1 n2 r1 r2 q s1 delta s2 B1 p1 y B2 p2 z _ hq hy hz hMart hPrice1 hPrice2 fun i j => ?_
  rw [hArb.1 (s2 j), hArb.2 (s2 j)]
  have hc := Int.mul_nonpos_of_nonneg_of_nonpos hxConv (by omega : fBid - (K + cAsk - pBid) - cost ≤ 0)
  have hr := Int.mul_nonpos_of_nonneg_of_nonpos hxRev (by omega : (K + cBid - pAsk) - fAsk - cost ≤ 0)
  have := hSuper i j; omega

/-! ## Section 2: DPI Signal Garbling × Screening Separation & Akerlof Death Spiral -/

/-- Signal Garbling Contracts Screening Separation Bandwidth (`dpi_l1_contraction_2x2` × `screening_deductible_separation_ic`). -/
theorem dpi_garbling_contracts_screening_band
    (S k00 k01 k10 k11 p0 p1 q0 q1 : Nat) (hRow0 : k00 + k01 = S) (hRow1 : k10 + k11 = S)
    (scale qH qL cH cL PH PL BH BL : Int) (hScale : 0 < scale) (hQ0 : 0 ≤ qH) (hQ : qH < qL)
    (hIrH : 0 ≤ EconCert.screenUtil scale qH cH PH BH) (hIrL : 0 ≤ EconCert.screenUtil scale qL cL PL BL)
    (hIcH : EconCert.screenUtil scale qH cH PL BL ≤ EconCert.screenUtil scale qH cH PH BH)
    (hIcL : EconCert.screenUtil scale qL cL PH BH ≤ EconCert.screenUtil scale qL cL PL BL)
    (hGap : qL - qH ≤ ((absDiff (k00 * p0 + k10 * p1) (k00 * q0 + k10 * q1) + absDiff (k01 * p0 + k11 * p1) (k01 * q0 + k11 * q1) : Nat) : Int)) :
    BL ≤ BH ∧ PL ≤ PH ∧ qH * (BH - BL) ≤ scale * (PH - PL) ∧ scale * (PH - PL) ≤ qL * (BH - BL) ∧
    scale * (PH - PL) - qH * (BH - BL) ≤ ((S * (absDiff p0 q0 + absDiff p1 q1) : Nat) : Int) * (BH - BL) := by
  have hSep := EconCert.screening_deductible_separation_ic scale qH qL cH cL PH PL BH BL hScale hQ0 hQ hIrH hIrL hIcH hIcL
  have hDpi := Int.ofNat_le.mpr (dpi_l1_contraction_2x2 S k00 k01 k10 k11 p0 p1 q0 q1 hRow0 hRow1)
  unfold EconCert.screenUtil at hIcH hIcL
  have hW := Int.mul_le_mul_of_nonneg_right (Int.le_trans hGap hDpi) (by omega : 0 ≤ BH - BL)
  refine ⟨hSep.1, hSep.2.2, by grind, by grind, Int.le_trans (by grind : scale * (PH - PL) - qH * (BH - BL) ≤ (qL - qH) * (BH - BL)) hW⟩

/-- Two-Step Signal Garbling Triggers Akerlof Market Collapse (`dpi_two_step_contraction_2x2` × `akerlof_death_spiral_monotone_unraveling`). -/
theorem dpi_two_step_garbling_triggers_akerlof_collapse
    (N : Nat) (w v c : Fin N → Int) (T : Nat → Nat) (S1 S2 k00 k01 k10 k11 m00 m01 m10 m11 p0 p1 q0 q1 : Nat)
    (hK0 : k00 + k01 = S1) (hK1 : k10 + k11 = S1) (hM0 : m00 + m01 = S2) (hM1 : m10 + m11 = S2)
    (hw : ∀ i, 0 ≤ w i) (hv : ∀ i j : Fin N, i.val ≤ j.val → v i ≤ v j)
    (hMassPos : ∀ k, 0 < k → k ≤ N → 0 < EconCert.prefixMass N w k) (hT0 : T 0 = 0)
    (hExit : ∀ k, (hk1 : 0 < k) → (hkN : k ≤ N) →
      let d2 := absDiff (m00 * (k00 * p0 + k10 * p1) + m10 * (k01 * p0 + k11 * p1))
                        (m00 * (k00 * q0 + k10 * q1) + m10 * (k01 * q0 + k11 * q1)) +
                absDiff (m01 * (k00 * p0 + k10 * p1) + m11 * (k01 * p0 + k11 * p1))
                        (m01 * (k00 * q0 + k10 * q1) + m11 * (k01 * q0 + k11 * q1))
      EconCert.prefixVal N w v k + (d2 : Int) * EconCert.prefixMass N w k < c ⟨k - 1, by omega⟩ * EconCert.prefixMass N w k → T k < k)
    (cMin : Int) (hCMin : ∀ i : Fin N, cMin ≤ c i)
    (hFullCollapse : EconCert.prefixVal N w v N + ((S2 * (S1 * (absDiff p0 q0 + absDiff p1 q1)) : Nat) : Int) * EconCert.prefixMass N w N < cMin * EconCert.prefixMass N w N) :
    let d2 := absDiff (m00 * (k00 * p0 + k10 * p1) + m10 * (k01 * p0 + k11 * p1))
                      (m00 * (k00 * q0 + k10 * q1) + m10 * (k01 * q0 + k11 * q1)) +
              absDiff (m01 * (k00 * p0 + k10 * p1) + m11 * (k01 * p0 + k11 * p1))
                      (m01 * (k00 * q0 + k10 * q1) + m11 * (k01 * q0 + k11 * q1))
    d2 ≤ S2 * (S1 * (absDiff p0 q0 + absDiff p1 q1)) ∧ EconCert.iterNat T N N = 0 := by
  have hDpi2 := dpi_two_step_contraction_2x2 S1 S2 k00 k01 k10 k11 m00 m01 m10 m11 p0 p1 q0 q1 hK0 hK1 hM0 hM1
  dsimp only at hDpi2
  refine ⟨hDpi2, EconCert.akerlof_death_spiral_monotone_unraveling T N hT0 ?_⟩
  intro k hk1 hkN
  let d2 := absDiff (m00 * (k00 * p0 + k10 * p1) + m10 * (k01 * p0 + k11 * p1))
                    (m00 * (k00 * q0 + k10 * q1) + m10 * (k01 * q0 + k11 * q1)) +
            absDiff (m01 * (k00 * p0 + k10 * p1) + m11 * (k01 * p0 + k11 * p1))
                    (m01 * (k00 * q0 + k10 * q1) + m11 * (k01 * q0 + k11 * q1))
  apply hExit k hk1 hkN
  have hMk := hMassPos k hk1 hkN
  have hMN := hMassPos N (Nat.lt_of_lt_of_le hk1 hkN) (Nat.le_refl N)
  have hAvg := EconCert.prefix_avg_monotone N w v k N hkN hw hv
  have hScaleFull := Int.mul_lt_mul_of_pos_right hFullCollapse hMk
  have hProd0 : 0 ≤ EconCert.prefixMass N w N * EconCert.prefixMass N w k := Int.mul_nonneg (by omega) (by omega)
  have hCMinK := Int.mul_le_mul_of_nonneg_right (hCMin ⟨k - 1, by omega⟩) hProd0
  have hDpiScaled := Int.mul_le_mul_of_nonneg_right (Int.ofNat_le.mpr hDpi2) hProd0
  by_cases hContra : c ⟨k - 1, by omega⟩ * EconCert.prefixMass N w k ≤ EconCert.prefixVal N w v k + (d2 : Int) * EconCert.prefixMass N w k
  · have hM := Int.mul_le_mul_of_nonneg_right hContra (by omega : 0 ≤ EconCert.prefixMass N w N); dsimp only [d2] at hM; grind
  · dsimp only [d2] at hContra; omega

/-! ## Section 3: Open-System `(τ/d)^L` Geometric Haircut Isomorphism & Finite Horizon -/

/-- Exact `(τ/d)^L` Geometric-Haircut Isomorphism across KYP & Supply Chains. -/
theorem geometric_haircut_kyp_horizon_isomorphism
    (τ d : Int) (hd : 0 < d) (hτ0 : 0 ≤ τ) (hτd : τ ≤ d) (L : Nat)
    (n : Nat) (pBar ext shock : Fin n → Int) (piScaled : Fin n → Fin n → Int) (hBarPos : ∀ i, 0 ≤ pBar i)
    (hHorizon : ∀ i, (pBar i + shock i) * d ^ L ≤ ext i * d ^ L + sumFin n (fun j => piScaled j i * pBar j)) :
    (WignerNonneg (ampDampExcitedDensity (d ^ L - τ ^ L) (d ^ L) (Int.pow_pos hd) strangeDensity) ↔ 2 * τ ^ L ≤ d ^ L) ∧
    (∀ V : Int, 0 < V →
      (WignerNonneg (ampDampExcitedDensity (d ^ L - τ ^ L) (d ^ L) (Int.pow_pos hd) strangeDensity) ↔ 2 * (V * τ ^ L) ≤ V * d ^ L)) ∧
    (∀ i, EconCert.minInt (pBar i) ((ext i - shock i) + sumFin n (fun j => piScaled j i * pBar j) / d ^ L) = pBar i) := by
  have hKyp := cascaded_ampDamp_horizon τ d hd hτ0 hτd L
  refine ⟨hKyp, fun V hV => ⟨fun hW => ?_, fun hVLe => hKyp.mpr ?_⟩,
    EconCert.supply_chain_credit_horizon_bound n (d ^ L) pBar ext shock piScaled (Int.pow_pos hd) hBarPos hHorizon⟩
  · have := Int.mul_le_mul_of_nonneg_left (hKyp.mp hW) (by omega : 0 ≤ V); grind
  · exact Int.le_of_mul_le_mul_left (by grind : V * (2 * τ ^ L) ≤ V * d ^ L) hV

/-- Constructive Finite Visibility/Solvency Horizon & Eisenberg-Noe Clearing Conservation. -/
theorem constructive_finite_solvency_and_clearing_horizon
    (τ d : Int) (hd : 0 < d) (hτ0 : 0 ≤ τ) (hτd : τ < d) (n : Nat) (Lmat : Fin n → Fin n → Int) (e pStar : Fin n → Int)
    (hL : ∀ j i, 0 ≤ Lmat j i) (hp : ∀ j, 0 ≤ pStar j) (hFix : EconCert.clearStepExact n Lmat e pStar = pStar) (heNonneg : 0 ≤ sumFin n e)
    (pBar ext shock : Fin n → Int) (recv : Fin n → Fin n → Int) (hBarPos : ∀ i, 0 ≤ pBar i)
    (hBuffer : ∀ L' : Nat, ∀ i : Fin n, (pBar i + shock i) * d ^ L' ≤ ext i * d ^ L' + τ ^ L' * sumFin n (fun j => recv j i * pBar j)) :
    ∃ L : Nat,
      WignerNonneg (ampDampExcitedDensity (d ^ L - τ ^ L) (d ^ L) (Int.pow_pos hd) strangeDensity) ∧ 2 * τ ^ L ≤ d ^ L ∧
      (let equity : Fin n → Int := fun i =>
        (e i + sumFin n (fun j => EconCert.clearShare (Lmat j i) (EconCert.clearRowSum n Lmat j) (pStar j))) - pStar i
       sumFin n equity ≤ sumFin n e ∧ 2 * (τ ^ L * sumFin n equity) ≤ d ^ L * sumFin n e) ∧
      (∀ i : Fin n, EconCert.minInt (pBar i) ((ext i - shock i) + sumFin n (fun j => (τ ^ L * recv j i) * pBar j) / d ^ L) = pBar i) := by
  obtain ⟨L, hWig⟩ := cascaded_ampDamp_finite_death τ d hd hτ0 hτd
  have hHalf := (cascaded_ampDamp_horizon τ d hd hτ0 (Int.le_of_lt hτd) L).mp hWig
  have hCons := EconCert.eisenberg_noe_exact_system_conservation n Lmat e pStar hL hp hFix
  have hτL0 : 0 ≤ τ ^ L := Int.pow_nonneg hτ0
  have hEq1 := Int.mul_le_mul_of_nonneg_left hCons (by omega : 0 ≤ 2 * τ ^ L)
  have hEq2 := Int.mul_le_mul_of_nonneg_right hHalf heNonneg
  have hSupH : ∀ i, (pBar i + shock i) * d ^ L ≤ ext i * d ^ L + sumFin n (fun j => (τ ^ L * recv j i) * pBar j) := fun i => by
    have hEq : sumFin n (fun j => (τ ^ L * recv j i) * pBar j) = τ ^ L * sumFin n (fun j => recv j i * pBar j) := by
      rw [← Flow.FiniteSum.sumFin_mul_left]; exact sumFin_congr fun j => Int.mul_assoc _ _ _
    rw [hEq]; exact hBuffer L i
  exact ⟨L, hWig, hHalf, ⟨hCons, by grind⟩,
    EconCert.supply_chain_credit_horizon_bound n (d ^ L) pBar ext shock (fun j i => τ ^ L * recv j i) (Int.pow_pos hd) hBarPos hSupH⟩

/-! ## Section 4: 3D Institutional Safety Margin × Ring-0 TVaR Solvency & Anti-Vacuity -/

/-- 3D Institutional Safety Margin × Ring-0 TVaR Solvency Equivalence. -/
theorem institution_3d_tvar_joint_solvency_sound
    (n k0 : Nat) (lossA lossB : Fin n → Int) (capitalA capitalB mInc mSys : Int) (hCnt : 0 < EconCert.tailCountInt n k0) :
    let cnt := EconCert.tailCountInt n k0
    let ceilAB := (EconCert.tailSumInt n k0 (fun i => lossA i + lossB i) + cnt - 1) / cnt
    let m : EconCert.SafetyMargin3D := ⟨mInc, (capitalA + capitalB) - ceilAB, mSys⟩
    ((0 < mInc ∧ 0 < mSys ∧ (EconCert.tailSumInt n k0 lossA + cnt - 1) / cnt ≤ capitalA ∧
        (EconCert.tailSumInt n k0 lossB + cnt - 1) / cnt ≤ capitalB ∧ ceilAB < capitalA + capitalB) →
      EconCert.solvencyGateOk n k0 lossA capitalA ∧ EconCert.solvencyGateOk n k0 lossB capitalB ∧
      EconCert.solvencyGateOk n k0 (fun i => lossA i + lossB i) (capitalA + capitalB) ∧ 0 < EconCert.masterSafetyIndex m) ∧
    (0 < EconCert.masterSafetyIndex m →
      0 < mInc ∧ 0 < mSys ∧ EconCert.solvencyGateOk n k0 (fun i => lossA i + lossB i) (capitalA + capitalB)) ∧
    (capitalA + capitalB ≤ ceilAB →
      ∀ d1 d3 : Int, EconCert.masterSafetyIndex ⟨mInc + d1, (capitalA + capitalB) - ceilAB, mSys + d3⟩ ≤ 0) := by
  dsimp only
  have hTvar := EconCert.tvar_solvency_gate_equivalence_and_additivity n k0 lossA lossB capitalA capitalB
  have h3d := EconCert.institution_3d_safety_margin_sound ⟨mInc, (capitalA + capitalB) -
    (EconCert.tailSumInt n k0 (fun i => lossA i + lossB i) + EconCert.tailCountInt n k0 - 1) / EconCert.tailCountInt n k0, mSys⟩
  have hDom := EconCert.composite_exploit_dominance ⟨mInc, (capitalA + capitalB) -
    (EconCert.tailSumInt n k0 (fun i => lossA i + lossB i) + EconCert.tailCountInt n k0 - 1) / EconCert.tailCountInt n k0, mSys⟩
  dsimp only at h3d hDom
  refine ⟨?_, ?_, fun hFail d1 d3 => hDom.2.1 (by omega) d1 d3⟩
  · rintro ⟨hmInc, hmSys, hCeilA, hCeilB, hStrict⟩
    have hGA := (hTvar.1 _ _ capitalA hCnt).mpr hCeilA
    have hGB := (hTvar.1 _ _ capitalB hCnt).mpr hCeilB
    exact ⟨hGA, hGB, hTvar.2 hGA hGB, h3d.mpr ⟨hmInc, by omega, hmSys⟩⟩
  · intro hMaster
    obtain ⟨hmInc, hmDro, hmSys⟩ := h3d.mp hMaster
    exact ⟨hmInc, hmSys, (hTvar.1 _ _ (capitalA + capitalB) hCnt).mpr (by omega)⟩

/-- Concrete Decidable Anti-Vacuity Witness across All 4 Emergence Pillars. -/
theorem econ_emergence_bridge_anti_vacuity_witness :
    ((100 - (100 + 5 - 3) - 1 ≤ 0) ∧ ((100 + 3 - 5) - 100 - 1 ≤ 0)) ∧
    (let u0 := 3 * 4 + 1 * 0; let u1 := 1 * 4 + 3 * 0; let v0 := 3 * 2 + 1 * 2; let v1 := 1 * 2 + 3 * 2
     let d2 := absDiff (3 * u0 + 1 * u1) (3 * v0 + 1 * v1) + absDiff (1 * u0 + 3 * u1) (1 * v0 + 3 * v1)
     d2 ≤ 4 * (4 * (absDiff 4 2 + absDiff 0 2)) ∧ EconCert.checkScreeningMenu 1 1 3 1 1 30 20 10 5 = true ∧
     EconCert.iterNat (fun k => if k = 0 then 0 else k - 1) 3 3 = 0) ∧
    (WignerNonneg (ampDampExcitedDensity (2 ^ 1 - 1 ^ 1) (2 ^ 1) (Int.pow_pos (by omega)) strangeDensity) ∧
      EconCert.checkSupplyChainMargin 2 2 [10, 10] [12, 12] [1, 1] [[1, 0], [0, 1]] = true) ∧
    (let lossA : Fin 4 → Int := fun i => ([100, 200, 400, 500] : List Int).getD i.val 0
     let lossB : Fin 4 → Int := fun i => ([50, 100, 400, 500] : List Int).getD i.val 0
     0 < EconCert.tailCountInt 4 2 ∧ EconCert.solvencyGateOk 4 2 (fun i => lossA i + lossB i) (450 + 451) ∧
     0 < EconCert.masterSafetyIndex ⟨7000, (450 + 451) -
       (EconCert.tailSumInt 4 2 (fun i => lossA i + lossB i) + EconCert.tailCountInt 4 2 - 1) / EconCert.tailCountInt 4 2, 600⟩) := by
  let lossA : Fin 4 → Int := fun i => ([100, 200, 400, 500] : List Int).getD i.val 0
  let lossB : Fin 4 → Int := fun i => ([50, 100, 400, 500] : List Int).getD i.val 0
  have hCnt : 0 < EconCert.tailCountInt 4 2 := by decide
  have hD := (institution_3d_tvar_joint_solvency_sound 4 2 lossA lossB 450 451 7000 600 hCnt).1
    ⟨by omega, by omega, by decide, by decide, by decide⟩
  exact ⟨by omega,
    ⟨dpi_two_step_contraction_2x2 4 4 3 1 1 3 3 1 1 3 4 0 2 2 (by decide) (by decide) (by decide) (by decide),
     by decide, EconCert.akerlof_death_spiral_monotone_unraveling _ 3 rfl fun _ _ _ => by split <;> omega⟩,
    ⟨(cascaded_ampDamp_horizon 1 2 (by omega) (by omega) (by omega) 1).mpr (by decide), by decide⟩,
    ⟨hCnt, hD.2.2.1, hD.2.2.2⟩⟩

end EconEmergenceBridge
