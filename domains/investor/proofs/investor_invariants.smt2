; Z3 QF_NIA Invariant & Anti-Vacuity Proofs for Investor (Buffett & Munger Value Guardrails)
(set-logic QF_NIA)

; ---------------------------------------------------------------------------
; Check 0 (Anti-Vacuity SAT witness): Valid compounder passes MoS + OE + CR<100% + Tax
; ---------------------------------------------------------------------------
(push)
(declare-const netInc Int)
(declare-const da Int)
(declare-const maintCapex Int)
(declare-const wcDelta Int)
(declare-const vInt Int)
(declare-const price Int)
(declare-const scale Int)
(declare-const mos Int)
(assert (= scale 10000))
(assert (= mos 3000))
(assert (= netInc 1000))
(assert (= da 200))
(assert (= maintCapex 150))
(assert (= wcDelta 20))
(assert (> (+ (- (+ netInc da) maintCapex) (- wcDelta)) 0))
(assert (= vInt 1000))
(assert (= price 650))
(assert (<= (* price scale) (* (- scale mos) vInt)))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 1: Owner Earnings < Wall Street EBITDA whenever MaintCapEx > 0
; ---------------------------------------------------------------------------
(push)
(declare-const ni Int) (declare-const da Int) (declare-const cap Int)
(declare-const wc Int) (declare-const tax Int) (declare-const intr Int)
(assert (> cap 0)) (assert (>= wc 0)) (assert (>= tax 0)) (assert (>= intr 0))
(assert (>= (- (- (+ ni da) cap) wc) (+ ni da tax intr)))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 2: Margin of Safety cross-multiplication soundness & monotonicity
; ---------------------------------------------------------------------------
(push)
(declare-const p1 Int) (declare-const p2 Int) (declare-const v Int)
(declare-const m Int) (declare-const sc Int)
(assert (> sc 0)) (assert (<= p1 p2)) (assert (< (* (- sc m) v) (* p1 sc)))
(assert (<= (* p2 sc) (* (- sc m) v)))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 3: Buyback below intrinsic value strictly accretes IVPS
; ---------------------------------------------------------------------------
(push)
(declare-const v Int) (declare-const s Int) (declare-const r Int) (declare-const p Int)
(assert (> r 0)) (assert (< r s)) (assert (< (* p s) v))
(assert (<= (* (- v (* r p)) s) (* v (- s r))))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 4: Buyback above intrinsic value strictly destroys IVPS
; ---------------------------------------------------------------------------
(push)
(declare-const v Int) (declare-const s Int) (declare-const r Int) (declare-const p Int)
(assert (> r 0)) (assert (< r s)) (assert (> (* p s) v))
(assert (>= (* (- v (* r p)) s) (* v (- s r))))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 5: Insurance Float negative cost dominates positive callable debt
; ---------------------------------------------------------------------------
(push)
(declare-const prem Int) (declare-const loss Int) (declare-const expn Int) (declare-const debtCost Int)
(assert (< (+ loss expn) prem))
(assert (> debtCost 0))
(assert (>= (- (- (- prem loss) expn)) 0))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 6: Tax-Deferred Buy-and-Hold strictly dominates annual realization (2 periods)
; ---------------------------------------------------------------------------
(push)
(declare-const s Int) (declare-const r Int) (declare-const tau Int)
(assert (> s 0)) (assert (> r 0)) (assert (> tau 0)) (assert (< tau s))
(define-fun def2 () Int (+ (* s s s s) (* s (- s tau) (- (* (+ s r) (+ s r)) (* s s)))))
(define-fun ann2 () Int (* (+ (* s s) (* r (- s tau))) (+ (* s s) (* r (- s tau)))))
(assert (<= def2 ann2))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 7: 20-Slot Punch Card overflow & Rule #1 negative-OE veto completeness
; ---------------------------------------------------------------------------
(push)
(declare-const oe Int) (declare-const slots Int) (declare-const admitted Bool)
(assert (or (<= oe 0) (>= slots 20)))
(assert (= admitted (and (> oe 0) (< slots 20))))
(assert admitted)
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; Check 8: Increasing required MoS margin never raises max buy price
; ---------------------------------------------------------------------------
(push)
(declare-const v Int) (declare-const m1 Int) (declare-const m2 Int) (declare-const sc Int)
(assert (>= v 0)) (assert (> sc 0)) (assert (<= m1 m2))
(assert (> (* (- sc m2) v) (* (- sc m1) v)))
(check-sat)
(pop)
