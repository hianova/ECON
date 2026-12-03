; Formal Z3 QF_NIA Invariants for Desktop/Proof (Composite Unit of Measure U_t)
; Every check must return `unsat`, proving the negation of the invariant is unreachable.
(set-logic QF_NIA)

; ---------------------------------------------------------------------------
; 1. Simplex Conservation & Hard Floor (BPS scale = 10000, floor >= 1000)
; ---------------------------------------------------------------------------
(push)
(declare-const w0 Int)
(declare-const w1 Int)
(declare-const w2 Int)
(declare-const w3 Int)
(assert (>= w0 1000))
(assert (>= w1 1000))
(assert (>= w2 1000))
(assert (>= w3 1000))
(assert (= (+ w0 w1 w2 w3) 10000))
; Try to violate max single-pillar cap (w0 > 7000)
(assert (> w0 7000))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 2. Simplex Convex Boundedness in Q32
; ---------------------------------------------------------------------------
(push)
(declare-const pw0 Int)
(declare-const pw1 Int)
(declare-const pw2 Int)
(declare-const pw3 Int)
(declare-const x0 Int)
(declare-const x1 Int)
(declare-const x2 Int)
(declare-const x3 Int)
(declare-const xmin Int)
(declare-const xmax Int)
(assert (>= pw0 1000)) (assert (>= pw1 1000))
(assert (>= pw2 1000)) (assert (>= pw3 1000))
(assert (= (+ pw0 pw1 pw2 pw3) 10000))
(assert (>= x0 xmin)) (assert (>= x1 xmin)) (assert (>= x2 xmin)) (assert (>= x3 xmin))
(assert (<= x0 xmax)) (assert (<= x1 xmax)) (assert (<= x2 xmax)) (assert (<= x3 xmax))
(assert (> xmin 0))
(assert (<= xmin xmax))
(define-fun wsum () Int (+ (* pw0 x0) (* pw1 x1) (* pw2 x2) (* pw3 x3)))
; Try to escape [10000*xmin, 10000*xmax]
(assert (or (< wsum (* 10000 xmin)) (> wsum (* 10000 xmax))))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 3. 100%-Reserved Narrow Clearing Zero Shortfall & Entropy
; ---------------------------------------------------------------------------
(push)
(declare-const reserve Int)
(declare-const liability Int)
(declare-const dur_gap Int)
(assert (>= reserve 0))
(assert (>= liability 0))
(assert (>= reserve liability))
(assert (= dur_gap 0))
(define-fun shortfall () Int (ite (> liability reserve) (- liability reserve) 0))
(define-fun entropy () Int (+ shortfall dur_gap))
(assert (not (= entropy 0)))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 4. Fractional-Reserve Non-Zero Systemic Shortfall vs Narrow Clearing Dominance
; ---------------------------------------------------------------------------
(push)
(declare-const r_frac Int)
(declare-const l_frac Int)
(declare-const r_narrow Int)
(assert (> l_frac 0))
(assert (>= r_frac 0))
(assert (< r_frac l_frac))
(assert (>= r_narrow l_frac))
(define-fun loss_frac () Int (- l_frac r_frac))
(define-fun loss_narrow () Int (ite (> l_frac r_narrow) (- l_frac r_narrow) 0))
; Try to make fractional reserve loss <= narrow loss
(assert (<= loss_frac loss_narrow))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 5. Strict-Causal Event Timestamp Guard (reject event_ts > as_of_ts)
; ---------------------------------------------------------------------------
(push)
(declare-const event_ts Int)
(declare-const as_of_ts Int)
(define-fun admitted () Bool (<= event_ts as_of_ts))
; Try to admit a strictly future timestamp
(assert (and (> event_ts as_of_ts) admitted))
(check-sat)
(pop)

; ---------------------------------------------------------------------------
; 6. O(1) Local Verification Externality Strictly Below O(N) Broadcast
; ---------------------------------------------------------------------------
(push)
(declare-const n_peers Int)
(declare-const local_cost Int)
(declare-const relay_cost Int)
(assert (>= n_peers 2))
(assert (> local_cost 0))
(assert (>= relay_cost local_cost))
(assert (<= (* n_peers relay_cost) local_cost))
(check-sat)
(pop)
